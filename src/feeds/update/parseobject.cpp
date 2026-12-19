/* ============================================================
* QuiteRSS is an open-source cross-platform RSS/Atom news feeds reader
* © 2011-2020 QuiteRSS Project
* © 2026 Artem S. Tashkinov <aros@gmx.com> and ChatGPT
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <https://www.gnu.org/licenses/>.
* ============================================================ */
#include "feeddate.h"
#include "database/transaction.h"
#include "feedxml.h"
#include "common/logfile.h"
#include "projectmetadata.h"
#include <utility>
#include "parseobject.h"

#include "app/mainapplication.h"
#include "database/database.h"
#include "feeds/feedcounters.h"
#include "articles/cleanup/newsretention.h"
#include "preferences/settings.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QThread>
#include <QDesktopServices>
#include <QTextDocumentFragment>
#if defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace {
QString literalTitlePattern(QString title)
{
  // Escape the escape character first, then SQL LIKE wildcards. Keep LIKE's
  // existing case matching while treating every title character literally.
  title.replace(QLatin1String("!"), QLatin1String("!!"));
  title.replace(QLatin1String("%"), QLatin1String("!%"));
  title.replace(QLatin1String("_"), QLatin1String("!_"));
  return title;
}

bool hasCommonArticle(const QHash<QString, QSet<int>> &first, const QString &firstValue,
                      const QHash<QString, QSet<int>> &second, const QString &secondValue)
{
  const auto firstRows = first.constFind(firstValue);
  const auto secondRows = second.constFind(secondValue);
  return firstRows != first.cend() && secondRows != second.cend() &&
      firstRows.value().intersects(secondRows.value());
}

enum class FilterMatchOp {
  Contains,
  NotContains,
  Is,
  IsNot,
  BeginsWith,
  EndsWith,
  RegExp,
};

struct FilterFieldSpec {
  const char *column;
  const char *secondaryColumn;
  bool caseInsensitive;
  int opCount;
  FilterMatchOp ops[7];
};

constexpr FilterFieldSpec kFilterFields[] = {
  // 0: Title
  {"title", nullptr, true, 7,
   {FilterMatchOp::Contains, FilterMatchOp::NotContains, FilterMatchOp::Is,
    FilterMatchOp::IsNot, FilterMatchOp::BeginsWith, FilterMatchOp::EndsWith,
    FilterMatchOp::RegExp}},
  // 1: Description
  {"description", nullptr, true, 3,
   {FilterMatchOp::Contains, FilterMatchOp::NotContains, FilterMatchOp::RegExp}},
  // 2: Author
  {"author_name", nullptr, true, 5,
   {FilterMatchOp::Contains, FilterMatchOp::NotContains, FilterMatchOp::Is,
    FilterMatchOp::IsNot, FilterMatchOp::RegExp}},
  // 3: Category
  {"category", nullptr, true, 7,
   {FilterMatchOp::Contains, FilterMatchOp::NotContains, FilterMatchOp::Is,
    FilterMatchOp::IsNot, FilterMatchOp::BeginsWith, FilterMatchOp::EndsWith,
    FilterMatchOp::RegExp}},
  // 4: State (handled separately via kStatePredicates)
  {nullptr, nullptr, false, 0, {}},
  // 5: Link
  {"link_href", nullptr, false, 7,
   {FilterMatchOp::Contains, FilterMatchOp::NotContains, FilterMatchOp::Is,
    FilterMatchOp::IsNot, FilterMatchOp::BeginsWith, FilterMatchOp::EndsWith,
    FilterMatchOp::RegExp}},
  // 6: News (title + description)
  {"title", "description", true, 3,
   {FilterMatchOp::Contains, FilterMatchOp::NotContains, FilterMatchOp::RegExp}},
};

QString buildColumnPredicate(const char *column, FilterMatchOp op, bool caseInsensitive,
                             const QString &content, const QString &likeContent,
                             const QString &upperLikeContent)
{
  const QString col = QLatin1String(column);
  if (op == FilterMatchOp::RegExp) {
    return col + QLatin1String(" REGEXP '") + content + QLatin1Char('\'');
  }

  const QString lhs = caseInsensitive ? QStringLiteral("UPPER(%1)").arg(col) : col;
  const QString &val = caseInsensitive ? upperLikeContent : likeContent;
  switch (op) {
  case FilterMatchOp::Contains:
    return lhs + QLatin1String(" LIKE '%") + val + QLatin1String("%' ESCAPE '!'");
  case FilterMatchOp::NotContains:
    return lhs + QLatin1String(" NOT LIKE '%") + val + QLatin1String("%' ESCAPE '!'");
  case FilterMatchOp::Is:
    return lhs + QLatin1String(" LIKE '") + val + QLatin1String("' ESCAPE '!'");
  case FilterMatchOp::IsNot:
    return lhs + QLatin1String(" NOT LIKE '") + val + QLatin1String("' ESCAPE '!'");
  case FilterMatchOp::BeginsWith:
    return lhs + QLatin1String(" LIKE '") + val + QLatin1String("%' ESCAPE '!'");
  case FilterMatchOp::EndsWith:
    return lhs + QLatin1String(" LIKE '%") + val + QLatin1String("' ESCAPE '!'");
  case FilterMatchOp::RegExp:
    break;
  }
  return {};
}

// Invalid indexes must not become zero (the unconditional match mode).
int filterIndex(const QString &value)
{
  bool ok = false;
  const int index = value.toInt(&ok);
  return ok ? index : -1;
}

QString conditionPredicate(int field, int cond, QString content)
{
  if (field == 4) {
    static constexpr const char *states[2][3] = {
      {"new==1", "read>=1", "starred==1"},
      {"new==0", "read==0", "starred==0"}
    };
    const int state = filterIndex(content);
    if (cond < 0 || cond >= 2 || state < 0 || state >= 3) return {};
    return QString::fromLatin1(states[cond][state]);
  }

  if (field < 0 || field >= int(sizeof(kFilterFields) / sizeof(kFilterFields[0]))) return {};
  const FilterFieldSpec &spec = kFilterFields[field];
  if (cond < 0 || cond >= spec.opCount || content.isEmpty() || content.contains(QLatin1Char('\0')))
    return {};

  const FilterMatchOp op = spec.ops[cond];
  if (op == FilterMatchOp::RegExp &&
      !QRegularExpression(content, QRegularExpression::DotMatchesEverythingOption |
                                   QRegularExpression::CaseInsensitiveOption).isValid())
    return {};

  content.replace("'", "''");
  const QString likeContent = literalTitlePattern(content);
  const QString upperLikeContent = likeContent.toUpper();
  const auto predicate = [&](const char *column) {
    return buildColumnPredicate(column, op, spec.caseInsensitive, content, likeContent, upperLikeContent);
  };
  const QString primary = predicate(spec.column);
  if (!spec.secondaryColumn) return primary;
  const QLatin1String joiner = (op == FilterMatchOp::NotContains)
      ? QLatin1String(" AND ") : QLatin1String(" OR ");
  return QLatin1Char('(') + primary + joiner + predicate(spec.secondaryColumn) + QLatin1Char(')');
}
}

ParseObject::ParseObject(QObject *parent)
  : QObject(parent)
{
  setObjectName("parseObject_");

  parseTimer_ = new QTimer(this);
  parseTimer_->setSingleShot(true);
  parseTimer_->setInterval(10);
  connect(parseTimer_, &QTimer::timeout, this, &ParseObject::getQueuedXml, Qt::QueuedConnection);

  connect(this, &ParseObject::signalReadyParse, this, &ParseObject::slotParse);
}

ParseObject::~ParseObject()
{

}

void ParseObject::setDatabase(const QSqlDatabase &database)
{
  Q_ASSERT(QThread::currentThread() == thread());
  Q_ASSERT(database.driver()->thread() == thread());
  db_ = database;
}

void ParseObject::setArticleSettings(bool markIdenticalNewsRead, bool avoidOldNews,
                                     QDate avoidedOldNewsDate)
{
  Q_ASSERT(QThread::currentThread() == thread());
  markIdenticalNewsRead_ = markIdenticalNewsRead;
  avoidOldNews_ = avoidOldNews;
  avoidedOldNewsDate_ = avoidedOldNewsDate;
}

void ParseObject::disconnectObjects()
{
  disconnect(this);
}

/** @brief Queueing xml-data
 *----------------------------------------------------------------------------*/
void ParseObject::parseXml(QByteArray data, int feedId,
                           QDateTime dtReply, QString codecName)
{
  idsQueue_.enqueue(feedId);
  xmlsQueue_.enqueue(data);
  dtReadyQueue_.enqueue(dtReply);
  codecNameQueue_.enqueue(codecName);
  qDebug() << "xmlsQueue_ <<" << feedId << "count=" << xmlsQueue_.count();

  if (!parseTimer_->isActive())
    parseTimer_->start();
}

/** @brief Process xml-data queue
 *----------------------------------------------------------------------------*/
void ParseObject::getQueuedXml()
{
  if (!mutex_.tryLock())
    return;

  if (idsQueue_.count()) {
    int feedId = idsQueue_.dequeue();
    QByteArray currentXml_ = xmlsQueue_.dequeue();
    QDateTime currentDtReady_ = dtReadyQueue_.dequeue();
    QString currentCodecName_ = codecNameQueue_.dequeue();
    qDebug() << "xmlsQueue_ >>" << feedId << "count=" << xmlsQueue_.count();

    emit signalReadyParse(currentXml_, feedId, currentDtReady_, currentCodecName_);
  }

  mutex_.unlock();

  if (idsQueue_.count())
    parseTimer_->start();
}

/** @brief Parse xml-data
 *----------------------------------------------------------------------------*/
void ParseObject::slotParse(const QByteArray &xmlData, const int &feedId,
                            const QDateTime &dtReply, const QString &codecName)
{
  if (mainApp->isSaveDataLastFeed()) {
    QFile file(mainApp->dataDir()  + ("/" + ProjectMetadata::lastFeed()));
    if (file.open(QIODevice::WriteOnly)) {
      file.write(xmlData);
      file.close();
    }
  }

  qDebug() << "=================== parseXml:start ============================";

  parseFeedId_ = feedId;
  // Decode and build the XML document before reserving SQLite's writer.
  feedChanged_ = false;
  lastBuildDate_ = dtReply;

  QElapsedTimer parseTimer;
  parseTimer.start();

  QString feedType;
  QDomDocument doc;
  QString errorStr;
  int errorLine;
  int errorColumn;

  const QString convertData = FeedXml::decode(xmlData, codecName);
  const qint64 decodeMs = parseTimer.restart();
  const bool parsed = FeedXml::parse(doc, convertData, errorStr, errorLine, errorColumn);
  const qint64 xmlDomMs = parseTimer.elapsed();
  if (parsed) feedType = doc.documentElement().tagName();
  if (!parsed || (feedType != "feed" && feedType != "rss" && feedType != "rdf:RDF")) {
    const QString detail = !parsed
        ? tr("Invalid XML at line %1, column %2: %3").arg(errorLine).arg(errorColumn).arg(errorStr)
        : tr("The response is not a supported RSS or Atom feed (root element: %1).").arg(feedType);
    emit signalFinishUpdate(feedId, false, 0, "-6 " + detail);
    return;
  }

  if (xmlData.size() <= 256 * 1024) {
    const QString itemTag = (feedType == QLatin1String("feed"))
        ? QStringLiteral("entry") : QStringLiteral("item");
    const int itemCount = doc.elementsByTagName(itemTag).count();
    const qint64 totalParseMs = decodeMs + xmlDomMs;
    if (itemCount <= 100 && totalParseMs >= 20) {
      qInfo().noquote() << QStringLiteral(
          "[perf] ParseObject::slotParse(feed=%1): total=%2 ms (decode=%3, xmlDom=%4, bytes=%5, items=%6)")
          .arg(feedId).arg(totalParseMs).arg(decodeMs).arg(xmlDomMs)
          .arg(xmlData.size()).arg(itemCount);
    }
  }

  auto databaseAccess = Database::backgroundAccess();
  sqlError_ = QSqlError();
  UpdateEffects effects;
  int newCount = 0;
  QString error;
  const bool success = DbTransaction::run(db_, "Store feed", [&](QSqlQuery &) {
    if (storeFeed(doc, feedId, newCount, effects)) return true;
    error = sqlError_.text();
    return false;
  }, &error);
  guidIndex_.clear();
  titleIndex_.clear();
  publishedIndex_.clear();
  linkIndex_.clear();

  if (!success) {
    qWarning() << "Feed update failed:" << feedId << error;
    // The add-feed wizard may immediately clean up its provisional feed.
    if (databaseAccess.owns_lock()) databaseAccess.unlock();
    emit signalFinishUpdate(feedId, false, 0,
                            "-6 " + tr("Database update failed: %1").arg(error));
    return;
  }
  publishEffects(effects);
  emit signalFinishUpdate(feedId, feedChanged_, newCount, "0");
  qDebug() << "=================== parseXml:finish ===========================";
}

bool ParseObject::storeFeed(const QDomDocument &doc, int feedId, int &newCount,
                            UpdateEffects &effects)
{
  // extract feed id, duplicate news mode and date to avoid from feed table
  parseFeedId_ = feedId;
  firstInsertedId_ = 0;
  lastInsertedId_ = 0;
  insertedCount_ = 0;
  QString feedUrl;
  duplicateNewsMode_ = false;
  addSingleNewsAnyDate_ = false;
  avoidedOldSingleNews_ = false;
  avoidedOldSingleNewsDate_ = QDate::currentDate();
  QSqlQuery q(db_);
  q.setForwardOnly(true);
  retentionCutoff_ = QDateTime();
  if (!checkQuery(q.exec(QString("SELECT duplicateNewsMode, xmlUrl, addSingleNewsAnyDateOn, avoidedOldSingleNewsDateOn, avoidedOldSingleNewsDate, updated"
                 " FROM feeds WHERE id=='%1'").arg(parseFeedId_)), q)) return false;
  if (q.first()) {
    duplicateNewsMode_ = q.value(0).toBool();
    feedUrl = q.value(1).toString();
    addSingleNewsAnyDate_ = q.value(2).toBool();
    avoidedOldSingleNews_ = q.value(3).toBool();
    avoidedOldSingleNewsDate_ = q.value(4).toDate();
    // An actual new feed gets its initial history, even if every entry is old.
    // An emptied existing feed still has an update timestamp.
    Settings settings;
    if (!q.value(5).toString().isEmpty() &&
        settings.value("Settings/cleanupOnShutdown", true).toBool() &&
        settings.value("Settings/dayClearUpOn", true).toBool()) {
      retentionCutoff_ = NewsRetention::cutoff(
          settings.value("Settings/maxDayClearUp", 30).toInt());
    }
  }

  if (!checkQuery(!q.lastError().isValid(), q)) return false;

  // id not found (ex. feed deleted while updating)
  if (feedUrl.isEmpty()) {
    qWarning() << QString("Feed with id = '%1' not found").arg(parseFeedId_);
    return true;
  }

  qDebug() << QString("Feed '%1' found with id = %2").arg(LogFile::urlForLog(QUrl(feedUrl))).arg(parseFeedId_);

  if (!checkQuery(q.exec(QString("SELECT guid, title, published, link_href FROM news WHERE feedId='%1'").arg(feedId)), q)) return false;
  // Build once per feed update, without adding newly inserted articles to
  // the snapshot: duplicate handling within the incoming feed stays unchanged.
  int articleRow = 0;

  while (q.next()) {
    guidIndex_[q.value(0).toString()].insert(articleRow);
    titleIndex_[q.value(1).toString()].insert(articleRow);
    publishedIndex_[q.value(2).toString()].insert(articleRow);
    linkIndex_[q.value(3).toString()].insert(articleRow);
    ++articleRow;
  }
  if (!checkQuery(!q.lastError().isValid(), q)) return false;
  q.finish();

  if (doc.documentElement().tagName() == "feed")
    parseAtom(feedUrl, doc);
  else
    parseRss(feedUrl, doc);
  if (sqlError_.isValid()) return false;

  const QString updated = QLocale::c().toString(QDateTime::currentDateTimeUtc(),
                                               "yyyy-MM-ddTHH:mm:ss");
  const QString lastBuildDate = lastBuildDate_.toString(Qt::ISODate);
  if (!checkQuery(q.prepare("UPDATE feeds SET updated=?, lastBuildDate=? WHERE id=?"), q)) return false;
  q.addBindValue(updated);
  q.addBindValue(lastBuildDate);
  q.addBindValue(feedId);
  if (!checkQuery(q.exec(), q)) return false;
  q.finish();

  if (feedChanged_) {
    if (insertedCount_ <= 0 || firstInsertedId_ <= 0 ||
        lastInsertedId_ < firstInsertedId_ ||
        (lastInsertedId_ - firstInsertedId_) != (insertedCount_ - 1)) {
      qWarning() << "Inserted article ID range invariant violated for feed" << feedId
                 << "first=" << firstInsertedId_
                 << "last=" << lastInsertedId_
                 << "count=" << insertedCount_;
      if (!sqlError_.isValid()) {
        sqlError_ = QSqlError(
            QString(),
            tr("Inserted article ID range check failed while filtering feed."),
            QSqlError::StatementError);
      }
      return false;
    }
    applyUserFilter(feedId, -1, effects, firstInsertedId_, lastInsertedId_);
    if (sqlError_.isValid()) return false;
    newCount = recountFeedCounts(feedId, feedUrl, updated, lastBuildDate, effects);
  }
  return !sqlError_.isValid();
}

void ParseObject::parseAtom(const QString &feedUrl, const QDomDocument &doc)
{
  QDomElement rootElem = doc.documentElement();
  FeedItemStruct feedItem;

  feedItem.linkBase = rootElem.attribute("xml:base");
  feedItem.title = toPlainText(FeedXml::atomText(rootElem.namedItem("title").toElement()));
  feedItem.description = rootElem.namedItem("subtitle").toElement().text();
  feedItem.updated = parseDate(rootElem.namedItem("updated").toElement().text(), feedUrl);
  parseAtomAuthor(rootElem, feedItem.author, feedItem.authorUri, feedItem.authorEmail);
  feedItem.language = rootElem.namedItem("language").toElement().text();
  QDomNodeList linksList = rootElem.elementsByTagName("link");
  for (int j = 0; j < linksList.size(); j++) {
    if (linksList.at(j).toElement().attribute("rel") == "alternate") {
      feedItem.link = linksList.at(j).toElement().attribute("href");
      break;
    }
  }
  if (feedItem.link.isEmpty()) {
    for (int j = 0; j < linksList.size(); j++) {
      if (linksList.at(j).toElement().attribute("rel") != "self") {
        feedItem.link = linksList.at(j).toElement().attribute("href");
        break;
      }
    }
  }

  if (QUrl(feedItem.link).host().isEmpty() || (QUrl(feedItem.link).host().indexOf('.')) == -1) {
    if (!feedItem.linkBase.isEmpty() && !QUrl(feedItem.linkBase).host().isEmpty())
      feedItem.link = QUrl(feedItem.linkBase).scheme() % "://" % QUrl(feedItem.linkBase).host();
    else
      feedItem.link = QUrl(feedUrl).scheme() % "://" % QUrl(feedUrl).host();
  }
  if (feedItem.linkBase.isEmpty() && !QUrl(feedItem.link).host().isEmpty())
    feedItem.linkBase = QUrl(feedItem.link).scheme() % "://" % QUrl(feedItem.link).host();
  if (QUrl(feedItem.link).host().isEmpty())
    feedItem.link = feedItem.linkBase + feedItem.link;
  feedItem.link = toPlainText(feedItem.link);
  QUrl url = QUrl(feedItem.link);
  if (url.scheme().isEmpty())
    url.setScheme(QUrl(feedUrl).scheme());
  feedItem.link = url.toString();

  if (!updateFeedMetadata(feedItem, true)) return;

  QDomNodeList newsList = doc.elementsByTagName("entry");
  for (int i = 0; i < newsList.size(); i++) {
    const QDomNode itemNode = newsList.item(i);
    ParsedNewsItem newsItem;
    newsItem.isAtom = true;
    newsItem.id = itemNode.namedItem("id").toElement().text();
    newsItem.title = toPlainText(FeedXml::atomText(itemNode.namedItem("title").toElement()));
    newsItem.updated = itemNode.namedItem("published").toElement().text();
    if (newsItem.updated.isEmpty())
      newsItem.updated = itemNode.namedItem("updated").toElement().text();
    newsItem.updated = parseDate(newsItem.updated, feedUrl);
    parseAtomAuthor(itemNode, newsItem.author, newsItem.authorUri, newsItem.authorEmail);

    newsItem.description = FeedXml::atomText(itemNode.namedItem("summary").toElement());
    newsItem.content = FeedXml::atomText(itemNode.namedItem("content").toElement());
    applyMediaAndBody(itemNode, newsItem, true);

    QDomNodeList categoryElem = itemNode.toElement().elementsByTagName("category");
    for (int j = 0; j < categoryElem.size(); j++) {
      if (!newsItem.category.isEmpty()) newsItem.category.append(", ");
      QString category = categoryElem.at(j).toElement().attribute("label");
      if (category.isEmpty())
        category = categoryElem.at(j).toElement().attribute("term");
      newsItem.category.append(toPlainText(category));
    }
    parseEnclosure(itemNode, newsItem);

    QDomNodeList linksList = itemNode.toElement().elementsByTagName("link");
    for (int j = 0; j < linksList.size(); j++) {
      const QDomElement linkElem = linksList.at(j).toElement();
      const QString rel = linkElem.attribute("rel");
      if (linkElem.attribute("type") == "text/html") {
        if (rel == "self")
          newsItem.link = linkElem.attribute("href");
        if (rel == "alternate")
          newsItem.linkAlternate = linkElem.attribute("href");
        if (rel == "replies")
          newsItem.comments = linkElem.attribute("href");
      } else if (newsItem.linkAlternate.isEmpty() && rel == "alternate") {
        newsItem.linkAlternate = linkElem.attribute("href");
      }
    }
    for (int j = 0; j < linksList.size(); j++) {
      if (!newsItem.linkAlternate.isEmpty()) break;
      const QDomElement linkElem = linksList.at(j).toElement();
      if (linkElem.attribute("rel") != "self") {
        newsItem.linkAlternate = linkElem.attribute("href");
        break;
      }
    }

    if (!newsItem.link.isEmpty() && QUrl(newsItem.link).host().isEmpty())
      newsItem.link = feedItem.linkBase + newsItem.link;
    newsItem.link = toPlainText(newsItem.link);
    if (!newsItem.linkAlternate.isEmpty() && QUrl(newsItem.linkAlternate).host().isEmpty())
      newsItem.linkAlternate = feedItem.linkBase + newsItem.linkAlternate;
    newsItem.linkAlternate = toPlainText(newsItem.linkAlternate);
    if (newsItem.link.isEmpty()) {
      newsItem.link = newsItem.linkAlternate;
      newsItem.linkAlternate.clear();
    }
    url = QUrl(newsItem.link);
    if (url.scheme().isEmpty())
      url.setScheme(QUrl(feedUrl).scheme());
    newsItem.link = url.toString();

    insertParsedNews(newsItem);
    if (sqlError_.isValid()) return;
  }
}

void ParseObject::parseRss(const QString &feedUrl, const QDomDocument &doc)
{
  QDomNode channel = doc.documentElement().namedItem("channel");
  if (channel.isNull())
    channel = doc.documentElement().namedItem("rss:channel");
  FeedItemStruct feedItem;

  feedItem.title = toPlainText(channel.namedItem("title").toElement().text());
  if (feedItem.title.isEmpty())
    feedItem.title = toPlainText(channel.namedItem("rss:title").toElement().text());
  feedItem.description = channel.namedItem("description").toElement().text();
  if (feedItem.description.isEmpty())
    feedItem.description = toPlainText(channel.namedItem("rss:description").toElement().text());
  feedItem.link = toPlainText(channel.namedItem("link").toElement().text());
  if (feedItem.link.isEmpty())
    feedItem.link = toPlainText(channel.namedItem("rss:link").toElement().text());
  QUrl url = QUrl(feedItem.link);
  if (url.host().isEmpty())
    url.setHost(QUrl(feedUrl).host());
  if (url.scheme().isEmpty())
    url.setScheme(QUrl(feedUrl).scheme());
  feedItem.link = url.toString();

  feedItem.updated = channel.namedItem("pubDate").toElement().text();
  if (feedItem.updated.isEmpty())
    feedItem.updated = channel.namedItem("pubdate").toElement().text();
  feedItem.updated = parseDate(feedItem.updated, feedUrl);
  feedItem.author = toPlainText(channel.namedItem("author").toElement().text());
  feedItem.language = channel.namedItem("language").toElement().text();
  if (feedItem.language.isEmpty())
    feedItem.language = channel.namedItem("dc:language").toElement().text();

  if (!updateFeedMetadata(feedItem, false)) return;

  QDomNodeList newsList = doc.elementsByTagName("item");
  if (newsList.isEmpty())
    newsList = doc.elementsByTagName("rss:item");
  for (int i = 0; i < newsList.size(); i++) {
    const QDomNode itemNode = newsList.item(i);
    ParsedNewsItem newsItem;
    newsItem.id = itemNode.namedItem("guid").toElement().text();
    newsItem.title = toPlainText(itemNode.namedItem("title").toElement().text());
    if (newsItem.title.isEmpty())
      newsItem.title = toPlainText(itemNode.namedItem("rss:title").toElement().text());
    newsItem.updated = itemNode.namedItem("pubDate").toElement().text();
    if (newsItem.updated.isEmpty())
      newsItem.updated = itemNode.namedItem("pubdate").toElement().text();
    if (newsItem.updated.isEmpty())
      newsItem.updated = itemNode.namedItem("dc:date").toElement().text();
    newsItem.updated = parseDate(newsItem.updated, feedUrl);
    newsItem.author = toPlainText(itemNode.namedItem("author").toElement().text());
    if (newsItem.author.isEmpty())
      newsItem.author = toPlainText(itemNode.namedItem("dc:creator").toElement().text());
    newsItem.link = toPlainText(itemNode.namedItem("link").toElement().text());
    if (newsItem.link.isEmpty()) {
      newsItem.link = toPlainText(itemNode.namedItem("rss:link").toElement().text());
      if (newsItem.link.isEmpty() &&
          itemNode.namedItem("guid").toElement().attribute("isPermaLink") == "true") {
        newsItem.link = newsItem.id;
      }
    }
    // Keep an absent article link absent: inventing the feed's website URL
    // would give every linkless entry the same duplicate identity.
    if (!newsItem.link.isEmpty()) {
      url = QUrl(newsItem.link);
      if (url.host().isEmpty())
        url.setHost(QUrl(feedUrl).host());
      if (url.scheme().isEmpty())
        url.setScheme(QUrl(feedUrl).scheme());
      newsItem.link = url.toString();
    }

    QDomNode nodeSummary = itemNode.namedItem("description");
    newsItem.description = nodeSummary.toElement().text();
    if (!nodeSummary.isNull() && newsItem.description.isEmpty()) {
      QTextStream in(&newsItem.description);
      nodeSummary.save(in, 0);
    }
    QDomNode nodeContent = itemNode.namedItem("content:encoded");
    newsItem.content = nodeContent.toElement().text();
    if (!nodeContent.isNull() && newsItem.content.isEmpty()) {
      QTextStream in(&newsItem.content);
      nodeContent.save(in, 0);
    }
    applyMediaAndBody(itemNode, newsItem, false);

    QDomNodeList categoryElem = itemNode.toElement().elementsByTagName("category");
    for (int j = 0; j < categoryElem.size(); j++) {
      if (!newsItem.category.isEmpty()) newsItem.category.append(", ");
      newsItem.category.append(toPlainText(categoryElem.at(j).toElement().text()));
    }
    newsItem.comments = itemNode.namedItem("comments").toElement().text();
    parseEnclosure(itemNode, newsItem);

    if (newsItem.title.isEmpty()) {
      newsItem.title = toPlainText(newsItem.description);
      if (newsItem.title.size() > 50) {
        newsItem.title.resize(50);
        newsItem.title = newsItem.title % "...";
      }
    }

    insertParsedNews(newsItem);
    if (sqlError_.isValid()) return;
  }
}

bool ParseObject::updateFeedMetadata(const FeedItemStruct &feedItem, bool includeAuthorDetails)
{
  QSqlQuery q(db_);
  q.setForwardOnly(true);
  const QString sql = includeAuthorDetails
      ? QStringLiteral("UPDATE feeds "
                       "SET title=?, description=?, htmlUrl=?, "
                       "author_name=?, author_email=?, "
                       "author_uri=?, pubdate=?, language=? "
                       "WHERE id==?")
      : QStringLiteral("UPDATE feeds "
                       "SET title=?, description=?, htmlUrl=?, "
                       "author_name=?, pubdate=?, language=? "
                       "WHERE id==?");
  if (!checkQuery(q.prepare(sql), q))
    return false;
  q.addBindValue(feedItem.title);
  q.addBindValue(feedItem.description);
  q.addBindValue(feedItem.link);
  q.addBindValue(feedItem.author);
  if (includeAuthorDetails) {
    q.addBindValue(feedItem.authorEmail);
    q.addBindValue(feedItem.authorUri);
  }
  q.addBindValue(feedItem.updated);
  q.addBindValue(feedItem.language);
  q.addBindValue(parseFeedId_);
  return checkQuery(q.exec(), q);
}

void ParseObject::parseAtomAuthor(const QDomNode &parent, QString &author,
                                  QString &authorUri, QString &authorEmail)
{
  const QDomElement authorElem = parent.namedItem(QStringLiteral("author")).toElement();
  if (authorElem.isNull()) return;
  author = toPlainText(authorElem.namedItem(QStringLiteral("name")).toElement().text());
  if (author.isEmpty()) author = toPlainText(authorElem.text());
  authorUri = authorElem.namedItem(QStringLiteral("uri")).toElement().text();
  authorEmail = authorElem.namedItem(QStringLiteral("email")).toElement().text();
}

void ParseObject::applyMediaAndBody(const QDomNode &itemNode, ParsedNewsItem &newsItem,
                                    bool preferContentOverSummary)
{
  QString imgUrl = itemNode.namedItem(QStringLiteral("media:thumbnail")).toElement().attribute(QStringLiteral("url"));
  QString community = getCommunity(itemNode.namedItem(QStringLiteral("media:community")));
  const QDomNode nodeContent = itemNode.namedItem(QStringLiteral("media:group"));
  bool plainMediaDescription = false;
  if (!nodeContent.isNull()) {
    const QDomElement mediaDescription = nodeContent.namedItem(QStringLiteral("media:description")).toElement();
    const QString description = mediaDescription.text();
    if (description.length() > newsItem.content.length()) {
      newsItem.content = description;
      plainMediaDescription = mediaDescription.attribute(QStringLiteral("type")).compare(
          QStringLiteral("html"), Qt::CaseInsensitive) != 0;
    }
    if (imgUrl.isEmpty())
      imgUrl = nodeContent.namedItem(QStringLiteral("media:thumbnail")).toElement().attribute(QStringLiteral("url"));
    if (community.isEmpty())
      community = getCommunity(nodeContent.namedItem(QStringLiteral("media:community")));
  }
  // Compare original lengths before escaping text or inserting line breaks.
  // Atom content takes precedence even when the summary is longer.
  if (!newsItem.content.isEmpty() &&
      (preferContentOverSummary || newsItem.content.length() >= newsItem.description.length())) {
    newsItem.description = plainMediaDescription ? fromPlainText(newsItem.content) : newsItem.content;
  }
  newsItem.content.clear();
  if (!imgUrl.isEmpty()) {
    newsItem.description = QLatin1String("<p class=\"description\">") + newsItem.description +
        QLatin1String("</p><img src=\"") + imgUrl.toHtmlEscaped() + QLatin1String("\" alt=\"image\"/>");
  }
  if (!community.isEmpty())
    newsItem.description += community;
}

void ParseObject::parseEnclosure(const QDomNode &itemNode, ParsedNewsItem &newsItem)
{
  const QDomElement enclosureElem = itemNode.namedItem(QStringLiteral("enclosure")).toElement();
  newsItem.eUrl = enclosureElem.attribute(QStringLiteral("url"));
  newsItem.eType = enclosureElem.attribute(QStringLiteral("type"));
  newsItem.eLength = enclosureElem.attribute(QStringLiteral("length"));
}

bool ParseObject::isDuplicateArticle(const ParsedNewsItem &newsItem) const
{
  if (newsItem.isAtom) {
    if (!newsItem.id.isEmpty()) {
      if (duplicateNewsMode_)
        return guidIndex_.contains(newsItem.id);
      if (!newsItem.updated.isEmpty())
        return hasCommonArticle(guidIndex_, newsItem.id, publishedIndex_, newsItem.updated);
      if (!newsItem.title.isEmpty())
        return hasCommonArticle(guidIndex_, newsItem.id, titleIndex_, newsItem.title);
      return false;
    }
    if (!newsItem.updated.isEmpty())
      return publishedIndex_.contains(newsItem.updated);
    if (!newsItem.title.isEmpty())
      return titleIndex_.contains(newsItem.title);
    return false;
  }

  if (!newsItem.id.isEmpty() || !newsItem.link.isEmpty()) {
    const auto &identityIndex = !newsItem.id.isEmpty() ? guidIndex_ : linkIndex_;
    const QString &identity = !newsItem.id.isEmpty() ? newsItem.id : newsItem.link;
    if (!newsItem.updated.isEmpty()) {
      if (duplicateNewsMode_
              ? identityIndex.contains(identity)
              : hasCommonArticle(identityIndex, identity, publishedIndex_, newsItem.updated)) {
        return true;
      }
      return hasCommonArticle(publishedIndex_, newsItem.updated, titleIndex_, newsItem.title);
    }
    if (!newsItem.title.isEmpty())
      return hasCommonArticle(identityIndex, identity, titleIndex_, newsItem.title);
    return false;
  }
  if (!newsItem.updated.isEmpty()) {
    // Without a GUID or link, duplicate removal needs a date and title from
    // the same stored article, not merely any article already in the feed.
    return hasCommonArticle(publishedIndex_, newsItem.updated, titleIndex_, newsItem.title);
  }
  if (!newsItem.title.isEmpty())
    return titleIndex_.contains(newsItem.title);
  return false;
}

void ParseObject::insertParsedNews(const ParsedNewsItem &newsItem)
{
  if (NewsRetention::expired(newsItem.updated, retentionCutoff_)) return;

  qDebug() << (newsItem.isAtom ? "atomId:" : "guid:     ") << newsItem.id;
  if (!newsItem.isAtom)
    qDebug() << "link_href:" << LogFile::urlForLog(QUrl(newsItem.link));
  qDebug() << "title:"     << newsItem.title;
  qDebug() << "published:" << newsItem.updated;

  if (isDuplicateArticle(newsItem)) return;

  const QDateTime published = FeedDate::storedDate(newsItem.updated);
  if (!addSingleNewsAnyDate_ && (avoidedOldSingleNews_ || avoidOldNews_)) {
    const QDate cutoff = avoidedOldSingleNews_ ? avoidedOldSingleNewsDate_ : avoidedOldNewsDate_;
    if (FeedDate::publishedBefore(published, cutoff)) return;
  }

  QSqlQuery q(db_);
  q.setForwardOnly(true);

  bool read = false;
  if (markIdenticalNewsRead_) {
    if (!checkQuery(q.prepare(QStringLiteral(
            "SELECT id FROM news WHERE title LIKE :title ESCAPE '!' AND feedId!=:id")), q)) return;
    q.bindValue(QStringLiteral(":id"), parseFeedId_);
    q.bindValue(QStringLiteral(":title"), literalTitlePattern(newsItem.title));
    if (!checkQuery(q.exec(), q)) return;
    if (q.first()) read = true;
    if (!checkQuery(!q.lastError().isValid(), q)) return;
    q.finish();
  }

  if (!checkQuery(q.prepare(QStringLiteral(
          "INSERT INTO news("
          "feedId, description, content, guid, title, author_name, "
          "author_uri, author_email, published, received, "
          "link_href, link_alternate, category, comments, "
          "enclosure_url, enclosure_type, enclosure_length, new, read) "
          "VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")), q)) return;
  q.addBindValue(parseFeedId_);
  q.addBindValue(newsItem.description);
  q.addBindValue(newsItem.content);
  q.addBindValue(newsItem.id);
  q.addBindValue(newsItem.title);
  q.addBindValue(newsItem.author);
  q.addBindValue(newsItem.authorUri);
  q.addBindValue(newsItem.authorEmail);
  QString updated = newsItem.updated;
  if (updated.isEmpty())
    updated = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
  q.addBindValue(updated);
  q.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
  q.addBindValue(newsItem.link);
  q.addBindValue(newsItem.linkAlternate);
  q.addBindValue(newsItem.category);
  q.addBindValue(newsItem.comments);
  q.addBindValue(newsItem.eUrl);
  q.addBindValue(newsItem.eType);
  q.addBindValue(newsItem.eLength);
  q.addBindValue(read ? 0 : 1);
  q.addBindValue(read ? 2 : 0);
  if (!checkQuery(q.exec(), q)) return;
  bool idOk = false;
  const QVariant lastInsertId = q.lastInsertId();
  const qint64 insertedId = lastInsertId.toLongLong(&idOk);
  q.finish();
  if (!idOk || insertedId <= 0 ||
      (insertedCount_ > 0 && insertedId <= lastInsertedId_)) {
    qWarning() << "Unexpected inserted article ID sequence for feed" << parseFeedId_
               << "id=" << lastInsertId
               << "lastInsertedId=" << lastInsertedId_
               << "insertedCount=" << insertedCount_;
    if (!sqlError_.isValid()) {
      sqlError_ = QSqlError(
          QString(),
          tr("Unexpected inserted article ID sequence while updating feed."),
          QSqlError::StatementError);
    }
    return;
  }
  if (insertedCount_ == 0)
    firstInsertedId_ = insertedId;
  lastInsertedId_ = insertedId;
  ++insertedCount_;

  if (published.isValid() && lastBuildDate_ < published)
    lastBuildDate_ = published;
  feedChanged_ = true;
}

QString ParseObject::toPlainText(const QString &text)
{
  return QTextDocumentFragment::fromHtml(text).toPlainText().simplified();
}

QString ParseObject::fromPlainText(QString text)
{
  text = text.toHtmlEscaped();
  text = text.replace("\r\n", "<br>");
  text = text.replace("\n", "<br>");
  return text;
}

QString ParseObject::getCommunity(const QDomNode &nodeContent)
{
  QString community;
  if (!nodeContent.isNull()) {
    QString count = nodeContent.namedItem("media:starRating").toElement().attribute("count");
    QString average = nodeContent.namedItem("media:starRating").toElement().attribute("average");
    QString min = nodeContent.namedItem("media:starRating").toElement().attribute("min");
    QString max = nodeContent.namedItem("media:starRating").toElement().attribute("max");
    QString views = nodeContent.namedItem("media:statistics").toElement().attribute("views");
    if (!count.isEmpty())
      community = QString("Count: %1, average: %2, min: %3, max: %4<br>").
          arg(count.toHtmlEscaped(), average.toHtmlEscaped(), min.toHtmlEscaped(), max.toHtmlEscaped());
    if (!views.isEmpty())
      community += QString("Views: %1").arg(views.toHtmlEscaped());
    if (!community.isEmpty())
      community = "<p><i>" + community + "</i></p>";
  }
  return community;
}

/** @brief Date/time string parsing
 *----------------------------------------------------------------------------*/
QString ParseObject::parseDate(const QString &dateString, const QString &urlString)
{
  const QString result = FeedDate::normalize(dateString);
  if (!result.isEmpty() || dateString.isEmpty()) return result;

  qWarning().noquote() << "parseDate: unable to parse date" << dateString
                       << "for feed" << LogFile::urlForLog(QUrl(urlString));
  return QString();
}

/** @brief Apply user filters
 * @param feedId - Feed Id
 * @param filterId - Id of particular filter
 *---------------------------------------------------------------------------*/
void ParseObject::runUserFilter(int feedId, int filterId)
{
  auto databaseAccess = Database::backgroundAccess();
  sqlError_ = QSqlError();
  UpdateEffects effects;
  QString error;
  if (!DbTransaction::run(db_, "Apply article filter", [&](QSqlQuery &) {
    applyUserFilter(feedId, filterId, effects);
    if (!sqlError_.isValid()) return true;
    error = sqlError_.text();
    return false;
  }, &error)) return;

  publishEffects(effects);
  emit signalUserFilterApplied(feedId);
}

void ParseObject::applyUserFilter(int feedId, int filterId, UpdateEffects &effects,
                                 qint64 firstNewsId, qint64 lastNewsId)
{
  const bool hasRange = (firstNewsId != -1 || lastNewsId != -1);
  if (hasRange && (firstNewsId <= 0 || lastNewsId < firstNewsId)) {
    qWarning() << "Invalid article ID range for filter:" << firstNewsId << lastNewsId;
    if (!sqlError_.isValid()) {
      sqlError_ = QSqlError(
          QString(),
          tr("Invalid article ID range while filtering feed."),
          QSqlError::StatementError);
    }
    return;
  }

  QSqlQuery q(db_);
  bool isAllFilters = true;

  if (filterId != -1) {
    isAllFilters = false;
    if (!checkQuery(q.exec(QString("SELECT enable, type FROM filters WHERE id='%1' AND (feeds='*' OR feeds LIKE '%,%2,%')").
           arg(filterId).arg(feedId)), q)) return;
  } else {
    if (!checkQuery(q.exec(QString("SELECT enable, type, id FROM filters WHERE (feeds='*' OR feeds LIKE '%,%1,%') ORDER BY num").
           arg(feedId)), q)) return;
  }

  bool loadedLabels = false;
  QSet<int> existingLabelIds;

  while (q.next()) {
    if ((q.value(0).toInt() == 0) && isAllFilters) continue;

    if (isAllFilters)
      filterId = q.value(2).toInt();
    const int filterType = filterIndex(q.value(1).toString());
    if (filterType < 0 || filterType > 2) {
      qWarning() << "Skipping article filter" << filterId << "with invalid match mode";
      continue;
    }

    QString qStr("UPDATE news SET");
    QString qStr1;
    QString whereStr;
    QList<int> idLabelsList;
    QStringList soundList;
    QStringList colorList;
    FilterEffects filterEffects;

    QSqlQuery q1(db_);
    if (!checkQuery(q1.exec(QString("SELECT action, params FROM filterActions "
                    "WHERE idFilter=='%1'").arg(filterId)), q1)) return;
    while (q1.next()) {
      switch (q1.value(0).toInt()) {
      case 0: // action -> Mark news as read
        if (!qStr1.isNull()) qStr1.append(",");
        qStr1.append(" new=0, read=2");
        break;
      case 1: // action -> Add star
        if (!qStr1.isNull()) qStr1.append(",");
        qStr1.append(" starred=1");
        break;
      case 2: // action -> Delete
        if (!qStr1.isNull()) qStr1.append(",");
        qStr1.append(" new=0, read=2, deleted=1, ");
        qStr1.append(QString("deleteDate='%1'").
                     arg(QDateTime::currentDateTime().toString(Qt::ISODate)));
        break;
      case 3: { // action -> Add Label
        const int idLabel = q1.value(1).toInt();
        if (!loadedLabels) {
          QSqlQuery qLabels(db_);
          if (!checkQuery(qLabels.exec(QStringLiteral("SELECT id FROM labels")), qLabels))
            return;
          while (qLabels.next())
            existingLabelIds.insert(qLabels.value(0).toInt());
          if (!checkQuery(!qLabels.lastError().isValid(), qLabels))
            return;
          loadedLabels = true;
        }
        if (idLabel > 0 && existingLabelIds.contains(idLabel))
          idLabelsList.append(idLabel);
        break;
      }
      case 4: // action -> Play Sound
        soundList.append(q1.value(1).toString());
        break;
      case 5: // action -> Show News in Notifier
        colorList.append(q1.value(1).toString());
        break;
      }
    }

    if (!checkQuery(!q1.lastError().isValid(), q1)) return;

    if (qStr1.isEmpty())
      qStr.clear();
    else
      qStr.append(qStr1);

    whereStr = QString(" WHERE feedId='%1' AND deleted=0").arg(feedId);
    if (hasRange) {
      whereStr.append(QStringLiteral(" AND id BETWEEN %1 AND %2")
                          .arg(firstNewsId)
                          .arg(lastNewsId));
    }

    if (filterType != 0) {
      if (!checkQuery(q1.exec(QString("SELECT field, condition, content FROM filterConditions "
                      "WHERE idFilter=='%1'").arg(filterId)), q1)) return;

      QStringList predicates;
      while (q1.next()) {
        const int field = filterIndex(q1.value(0).toString());
        const int cond = filterIndex(q1.value(1).toString());
        const QString predicate = conditionPredicate(field, cond, q1.value(2).toString());
        // Dropping a condition could broaden a destructive filter.
        if (predicate.isEmpty()) {
          predicates.clear();
          break;
        }
        predicates.append(predicate);
      }
      if (!checkQuery(!q1.lastError().isValid(), q1)) return;
      if (predicates.isEmpty()) {
        qWarning() << "Skipping article filter" << filterId << "with missing or invalid conditions";
        continue;
      }
      const QString joiner = filterType == 1 ? QStringLiteral(" AND ") : QStringLiteral(" OR ");
      whereStr.append(" AND (").append(predicates.join(joiner)).append(")");
    }

    if (!checkQuery(q1.exec(QString("SELECT id, label FROM news").append(whereStr)), q1)) return;
    {
      QSqlQuery q2(db_);
      if (!idLabelsList.isEmpty()) {
        if (!checkQuery(q2.prepare(QStringLiteral("UPDATE news SET label=? WHERE id=?")), q2))
          return;
      }

      QStringList matchedIds;
      bool isPlaySound = false;

      while (q1.next()) {
        const int newsId = q1.value(0).toInt();
        if (!qStr.isEmpty()) {
          matchedIds.append(QString::number(newsId));
        }

        if (!idLabelsList.isEmpty()) {
          const QString origLabelsStr = q1.value(1).toString();
          QString idLabelsStr = origLabelsStr;
          for (int idLabel : std::as_const(idLabelsList)) {
            if (idLabelsStr.contains(QString(",%1,").arg(idLabel))) continue;
            if (idLabelsStr.isEmpty()) idLabelsStr.append(",");
            idLabelsStr.append(QString("%1,").arg(idLabel));
          }
          if (idLabelsStr != origLabelsStr) {
            q2.bindValue(0, idLabelsStr);
            q2.bindValue(1, newsId);
            if (!checkQuery(q2.exec(), q2)) return;
          }
        }

        if (!colorList.isEmpty()) {
          filterEffects.colors.append(qMakePair(newsId, colorList.at(0)));
        }

        isPlaySound = true;
      }

      if (!checkQuery(!q1.lastError().isValid(), q1)) return;

      if (!qStr.isEmpty() && !matchedIds.isEmpty()) {
        qStr1 = qStr % QStringLiteral(" WHERE id IN (") % matchedIds.join(QLatin1Char(',')) % QLatin1Char(')');
        if (!checkQuery(q2.exec(qStr1), q2)) return;
      }

      if (isPlaySound && !soundList.isEmpty()) {
        filterEffects.sound = soundList.at(0);
        filterEffects.playSound = true;
      }
    }
    effects.filters.append(filterEffects);
  }
  checkQuery(!q.lastError().isValid(), q);
}

/** @brief Update feed counts and all its parent categories
 *
 *  Update fields: unread news number,
 *  new news number, categories last update date/time
 * @param feedId - Feed Id
 * @param feedUrl - Feed URL
 * @param updated - Time feed updated
 *----------------------------------------------------------------------------*/
int ParseObject::recountFeedCounts(int feedId, const QString &feedUrl,
                                   const QString &updated, const QString &lastBuildDate,
                                   UpdateEffects &effects)
{
  QSqlQuery q(db_);
  q.setForwardOnly(true);
  QString qStr;
  QString htmlUrl;
  QString title;

  int feedParId = 0;
  if (!checkQuery(q.exec(QString("SELECT parentId, htmlUrl, title FROM feeds WHERE id=='%1'").arg(feedId)), q)) return 0;
  if (q.first()) {
    feedParId = q.value(0).toInt();
    htmlUrl = q.value(1).toString();
    title = q.value(2).toString();
  }
  if (!checkQuery(!q.lastError().isValid(), q)) return 0;

  FeedCountStruct counts;
  int undeleteCount = 0;
  int unreadCount = 0;
  int newNewsCount = 0;

  // Calculate all three counters in one scan of this feed's live articles.
  q.finish();
  QSqlError queryError;
  if (!FeedCounters::countFeedArticles(db_, feedId, undeleteCount, unreadCount, newNewsCount, &queryError)) {
    if (!sqlError_.isValid()) {
      sqlError_ = queryError.isValid()
          ? queryError
          : QSqlError(QString(), tr("Database query failed."), QSqlError::StatementError);
    }
    return 0;
  }

  int unreadCountOld = 0;
  int newCountOld = 0;
  int undeleteCountOld = 0;
  qStr = QString("SELECT unread, newCount, undeleteCount FROM feeds WHERE id=='%1'").
      arg(feedId);
  if (!checkQuery(q.exec(qStr), q)) return 0;
  if (q.first()) {
    unreadCountOld = q.value(0).toInt();
    newCountOld = q.value(1).toInt();
    undeleteCountOld = q.value(2).toInt();
  }
  if (!checkQuery(!q.lastError().isValid(), q)) return 0;

  if ((unreadCount == unreadCountOld) && (newNewsCount == newCountOld) &&
      (undeleteCount == undeleteCountOld)) {
    counts.feedId = feedId;
    counts.unreadCount = unreadCount;
    counts.newCount = newNewsCount;
    counts.undeleteCount = undeleteCount;
    counts.updated = updated;
    counts.lastBuildDate = lastBuildDate;

    effects.counts.append(counts);
    return 0;
  }

  // Set number unread, new and all(undelete) news for feed
  qStr = QString("UPDATE feeds SET unread='%1', newCount='%2', undeleteCount='%3' "
                 "WHERE id=='%4'").
      arg(unreadCount).arg(newNewsCount).arg(undeleteCount).arg(feedId);
  if (!checkQuery(q.exec(qStr), q)) return 0;

  counts.feedId = feedId;
  counts.unreadCount = unreadCount;
  counts.newCount = newNewsCount;
  counts.undeleteCount = undeleteCount;
  counts.updated = updated;
  counts.lastBuildDate = lastBuildDate;
  counts.htmlUrl = htmlUrl;
  counts.xmlUrl = feedUrl;
  counts.title = title;

  effects.counts.append(counts);

  // Recount counters for all feed parents
  if (feedParId > 0) {
    q.finish();
    QList<FeedCounters::FolderCounts> parentCounts;
    if (!FeedCounters::rollupParents(db_, {feedParId}, true, false, &parentCounts, &queryError)) {
      if (!sqlError_.isValid()) {
        sqlError_ = queryError.isValid()
            ? queryError
            : QSqlError(QString(), tr("Database query failed."), QSqlError::StatementError);
      }
      return 0;
    }
    for (const auto &folder : std::as_const(parentCounts)) {
      FeedCountStruct parentCount;
      parentCount.feedId = folder.feedId;
      parentCount.unreadCount = folder.unreadCount;
      parentCount.newCount = folder.newCount;
      parentCount.undeleteCount = folder.undeleteCount;
      parentCount.updated = folder.updated;
      effects.counts.append(parentCount);
    }
  }

  return (newNewsCount - newCountOld);
}

// Preserve the first SQL error so callers can roll back the complete operation.
bool ParseObject::checkQuery(bool success, const QSqlQuery &query)
{
  if (!success && !sqlError_.isValid()) {
    sqlError_ = query.lastError();
    if (!sqlError_.isValid())
      sqlError_ = QSqlError(QString(), tr("Database query failed."), QSqlError::StatementError);
  }
  return success && !sqlError_.isValid();
}

void ParseObject::publishEffects(const UpdateEffects &effects)
{
  for (const auto &filter : effects.filters) {
    for (const auto &color : filter.colors)
      emit signalAddColorList(color.first, color.second);
    if (filter.playSound) emit signalPlaySound(filter.sound);
  }
  for (const auto &counts : effects.counts)
    emit feedCountsUpdate(counts);
}
