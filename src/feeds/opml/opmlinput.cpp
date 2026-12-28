// SPDX-License-Identifier: GPL-3.0-or-later
#include "opmlinput.h"
#include "feeds/update/feedxml.h"
#include "network/feedurl.h"
#include "network/networkpolicy.h"
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStack>
#include <QXmlStreamReader>

QString OpmlInput::prepare(const QByteArray &xmlData)
{
  QString decoded = FeedXml::decode(xmlData, QString());
  // Some exporters put blank lines before the declaration. Decode first so
  // the BOM and declared encoding still apply, including for legacy files.
  int start = 0;
  while (start < decoded.size() && decoded.at(start).isSpace()) ++start;
  if (start && decoded.size() - start > 5 && decoded.at(start + 5).isSpace() &&
      decoded.mid(start, 5) == QLatin1String("<?xml"))
    decoded.remove(0, start);
  QXmlStreamReader xml(decoded);
  while (!xml.atEnd()) xml.readNext();
  return xml.hasError() ? FeedXml::repair(decoded, false) : decoded;
}

bool OpmlInput::inspect(const QString &data, int &httpCount, QString &error)
{
  httpCount = 0;
  QXmlStreamReader xml(data);
  bool rootSeen = false;
  while (!xml.atEnd()) {
    xml.readNext();
    if (!xml.isStartElement()) continue;
    if (!rootSeen) {
      rootSeen = true;
      if (xml.name() != QLatin1String("opml")) {
        error = QObject::tr("The file is not an OPML document.");
        return false;
      }
    }
    if (xml.name() != QLatin1String("outline")) continue;
    const QString value = xml.attributes().value("xmlUrl").toString();
    if (value.isEmpty()) continue;
    const QUrl url = FeedUrl::normalize(value);
    if (!NetworkPolicy::isRequestUrl(url)) {
      error = QObject::tr("The OPML file contains an invalid feed URL: %1").arg(value);
      return false;
    }
    if (url.scheme() == "http") ++httpCount;
  }
  if (xml.hasError() || !rootSeen) {
    error = QObject::tr("Invalid OPML at line %1: %2").arg(xml.lineNumber()).arg(xml.errorString());
    return false;
  }
  return true;
}

bool OpmlInput::insertOutlines(QSqlQuery &q, const QString &data, bool upgradeHttp,
                               ImportResult &result, QString &error)
{
  result = {};
  QSet<QString> knownUrls;
  // Only folders present before import are candidates. Consume equal names
  // once each in sibling order so intentionally repeated folders stay distinct.
  QHash<QPair<int, QString>, QQueue<int>> folders;
  if (!q.exec("SELECT id, parentId, text, xmlUrl FROM feeds ORDER BY parentId, rowToParent, id"))
    return false;
  while (q.next()) {
    const QString url = q.value(3).toString();
    if (url.isEmpty())
      folders[qMakePair(q.value(1).toInt(), q.value(2).toString())].enqueue(q.value(0).toInt());
    else
      knownUrls.insert(FeedUrl::identity(FeedUrl::normalize(url)));
  }
  if (q.lastError().isValid()) return false;
  q.finish();

  // One entry per open outline, holding only the nearest folder ID (0 at root).
  QStack<int> parents;
  parents.push(0);
  QXmlStreamReader xml(data);
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.name() != QLatin1String("outline")) continue;
    if (xml.isEndElement()) {
      parents.pop();
      continue;
    }
    if (!xml.isStartElement()) continue;

    const int parentId = parents.top();
    const auto attributes = xml.attributes();
    const QString title = attributes.value("title").toString();
    QString text = attributes.value("text").toString();
    if (text.isEmpty()) text = title;
    const QString xmlUrl = attributes.value("xmlUrl").toString();
    if (xmlUrl.isEmpty()) {
      auto existing = folders.find(qMakePair(parentId, text));
      if (existing != folders.end() && !existing.value().isEmpty()) {
        parents.push(existing.value().dequeue());
        continue;
      }
      if (!q.prepare("INSERT INTO feeds(text, title, xmlUrl, created, f_Expanded, parentId, rowToParent) "
                     "VALUES (?, ?, '', ?, 0, ?, (SELECT count(*) FROM feeds WHERE parentId=?))")) return false;
      q.addBindValue(text);
      q.addBindValue(text);
      q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
      q.addBindValue(parentId);
      q.addBindValue(parentId);
      if (!q.exec()) return false;
      parents.push(q.lastInsertId().toInt());
      ++result.folders;
      continue;
    }

    // Feeds are leaves. Even a skipped duplicate must keep its descendants
    // in this OPML folder, never under the existing subscription.
    parents.push(parentId);
    QUrl url = FeedUrl::normalize(xmlUrl);
    if (upgradeHttp) url = FeedUrl::upgrade(url);
    const QString identity = FeedUrl::identity(url);
    if (knownUrls.contains(identity)) {
      ++result.duplicates;
      continue;
    }

    if (!q.prepare("INSERT INTO feeds(text, title, description, xmlUrl, htmlUrl, created, parentId, rowToParent) "
                   "VALUES (?, ?, ?, ?, ?, ?, ?, (SELECT count(*) FROM feeds WHERE parentId=?))")) return false;
    q.addBindValue(text);
    q.addBindValue(title);
    q.addBindValue(attributes.value("description").toString());
    q.addBindValue(url.toString());
    q.addBindValue(attributes.value("htmlUrl").toString());
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    q.addBindValue(parentId);
    q.addBindValue(parentId);
    if (!q.exec()) return false;
    knownUrls.insert(identity);
    result.feeds.append({q.lastInsertId().toInt(), url.toString()});
  }
  if (xml.hasError()) {
    error = xml.errorString();
    return false;
  }
  return true;
}
