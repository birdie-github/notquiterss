// SPDX-License-Identifier: GPL-3.0-or-later
#include "opmlinput.h"
#include "feeds/update/feedxml.h"
#include "network/feedurl.h"
#include "network/networkpolicy.h"
#include <QXmlStreamReader>
#include <QObject>

QString OpmlInput::prepare(const QByteArray &xmlData)
{
  const QString decoded = FeedXml::decode(xmlData, QString());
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
