// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FEEDXML_H
#define FEEDXML_H

#include <QByteArray>
#include <QDomDocument>
#include <QString>
#include <QUrl>
#include <QVector>

namespace FeedXml {
// Decode a downloaded feed using its BOM, XML declaration, or HTTP charset.
QString decode(const QByteArray &input, const QString &httpCharset);
// Used only after a syntax failure. OPML never enables HTML break repair.
QString repair(const QString &input, bool repairBreaks);
// Parse the complete input first. Only a complete RSS/Atom root may be recovered
// when trailing material makes the full document invalid.
bool parse(QDomDocument &doc, const QByteArray &input, QString &error, int &line, int &column);
bool parse(QDomDocument &doc, const QString &input, QString &error, int &line, int &column);
inline bool isFeed(const QDomDocument &doc)
{
  const QString root = doc.documentElement().tagName();
  return root == "rss" || root == "feed" || root == "rdf:RDF";
}
QString language(const QDomDocument &doc);
QDomElement rssChannel(const QDomDocument &doc);
QVector<QDomElement> articleElements(const QDomDocument &doc);

// Convert an Atom text construct into HTML for the existing rendering pipeline.
// Missing/unknown types are plain text; declared HTML/XHTML still need sanitizing.
QString atomText(const QDomElement &element);
QUrl xmlBase(const QUrl &parent, const QDomElement &element);
// Whether a link can identify an article across feeds.
bool isArticleLink(const QString &link, const QString &feedUrl, const QString &homepage);
QString resolveLink(const QUrl &base, const QString &value);
}

#endif // FEEDXML_H
