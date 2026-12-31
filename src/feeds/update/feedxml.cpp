// SPDX-License-Identifier: GPL-3.0-or-later
#include "feedxml.h"

#include <QCoreApplication>
#include <QDebug>
#include <QRegularExpression>
#include <QTextCodec>
#include <QTextStream>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace {
constexpr int MaxDepth = 128;
constexpr int MaxElements = 250000;

bool parseComplete(QDomDocument &doc, const QString &input, QString &error, int &line, int &column,
                   bool &limitExceeded)
{
  // Check before allocating even a partial DOM. Its destruction can recurse.
  QXmlStreamReader reader(input);
  reader.setNamespaceProcessing(false);
  int depth = 0, elements = 0;
  while (!reader.atEnd()) {
    reader.readNext();
    if (reader.isStartElement()) {
      if (++depth > MaxDepth || ++elements > MaxElements) {
        limitExceeded = true;
        reader.raiseError(depth > MaxDepth
            ? QCoreApplication::translate("FeedXml", "XML nesting exceeds %1 levels.").arg(MaxDepth)
            : QCoreApplication::translate("FeedXml", "XML contains more than %1 elements.").arg(MaxElements));
      }
    } else if (reader.isEndElement()) {
      --depth;
    }
  }
  if (reader.hasError()) {
    error = reader.errorString();
    line = int(reader.lineNumber());
    column = int(reader.columnNumber());
    return false;
  }

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
  const auto result = doc.setContent(input, QDomDocument::ParseOption::Default);
  if (!result) {
    error = result.errorMessage;
    line = int(result.errorLine);
    column = int(result.errorColumn);
    return false;
  }
#else
  if (!doc.setContent(input, false, &error, &line, &column)) return false;
#endif
  error.clear();
  line = column = 0;
  return true;
}

bool parseFeed(QDomDocument &doc, const QString &input, QString &error, int &line, int &column,
               bool &limitExceeded)
{
  if (parseComplete(doc, input, error, line, column, limitExceeded)) return true;
  if (limitExceeded) return false;

  QXmlStreamReader reader(input);
  // Match the existing DOM mode, including qualified RSS extension names.
  reader.setNamespaceProcessing(false);
  QString prefix;
  QXmlStreamWriter writer(&prefix);
  int depth = 0;
  while (!reader.atEnd()) {
    reader.readNext();
    if (reader.hasError()) return false;
    // Re-serialize tokens instead of using byte offsets into encoded input.
    // CDATA, comments and multibyte encodings retain their XML meaning.
    if (reader.isStartElement()) {
      if (depth == 0) {
        const QString root = reader.qualifiedName().toString();
        if (root != QLatin1String("rss") && root != QLatin1String("feed") &&
            root != QLatin1String("rdf:RDF")) return false;
      }
      ++depth;
      writer.writeStartElement(reader.qualifiedName().toString());
      for (const auto &attribute : reader.attributes())
        writer.writeAttribute(attribute.qualifiedName().toString(), attribute.value().toString());
    } else {
      writer.writeCurrentToken(reader);
    }
    if (reader.isEndElement() && --depth == 0) {
      if (writer.hasError()) return false;
      return parseComplete(doc, prefix, error, line, column, limitExceeded);
    }
  }
  // Preserve the original XML error if there was no complete, valid feed root.
  return false;
}
}

QString FeedXml::decode(const QByteArray &input, const QString &httpCharset)
{
  if (QTextCodec *codec = QTextCodec::codecForUtfText(input, nullptr))
    return codec->toUnicode(input);

  static const QRegularExpression xmlEncodingRx(
      QStringLiteral(R"(^\s*<\?xml\b[^>]*?\bencoding\s*=\s*(["'])([^"']+)\1)"),
      QRegularExpression::CaseInsensitiveOption);
  const QString prolog = QString::fromLatin1(input.constData(), int(qMin<qint64>(input.size(), 512)));
  const auto match = xmlEncodingRx.match(prolog);
  if (match.hasMatch()) {
    const QString encoding = match.captured(2).trimmed();
    if (QTextCodec *codec = QTextCodec::codecForName(encoding.toUtf8()))
      return codec->toUnicode(input);
    qWarning() << "Unsupported feed XML encoding:" << encoding;
    if (encoding.compare(QLatin1String("us-ascii"), Qt::CaseInsensitive) == 0) {
      return QString::fromUtf8(input);
    }
  }

  const QString charset = httpCharset.trimmed();
  if (!charset.isEmpty()) {
    if (QTextCodec *codec = QTextCodec::codecForName(charset.toUtf8()))
      return codec->toUnicode(input);
    qWarning() << "Unsupported feed HTTP charset:" << charset;
  }

  if (QTextCodec *utf8 = QTextCodec::codecForName("UTF-8")) {
    QTextCodec::ConverterState state;
    const QString candidate = utf8->toUnicode(input.constData(), input.size(), &state);
    if (state.invalidChars == 0 && state.remainingChars == 0)
      return candidate;
  }
  return QString::fromLocal8Bit(input);
}

QString FeedXml::repair(const QString &input, bool repairBreaks)
{
  // Consume opaque XML sections as whole tokens. Decline to edit DTDs
  // (including internal subsets) or unterminated markup.
  static const QRegularExpression tokens(
      QStringLiteral(R"(<!\[CDATA\[.*?\]\]>|<!--.*?-->|<\?.*?\?>)"
                     R"(|(?<unsupported><!|<\?)|(?<open><br>)|(?<close></br\s*>))"
                     R"(|(?<bare>&(?!#(?:[0-9]+|x[0-9a-fA-F]+);|[\w:.-]+;)))"),
      QRegularExpression::DotMatchesEverythingOption | QRegularExpression::UseUnicodePropertiesOption);
  auto matches = tokens.globalMatch(input);
  QString result;
  qsizetype copied = 0;
  while (matches.hasNext()) {
    const auto match = matches.next();
    const auto pos = match.capturedStart();
    if (match.capturedStart(QStringLiteral("unsupported")) >= 0) return input;
    const bool amp = match.capturedStart(QStringLiteral("bare")) >= 0;
    if (!amp) {
      if (!repairBreaks) continue;
      // A paired XML element must not become a self-closing HTML break.
      if (match.capturedStart(QStringLiteral("close")) >= 0) return input;
      if (match.capturedStart(QStringLiteral("open")) < 0) continue;
    }
    if (!copied) result.reserve(input.size());
    result.append(input.constData() + copied, pos - copied);
    result += amp ? QStringLiteral("&amp;") : QStringLiteral("<br/>");
    copied = match.capturedEnd();
  }
  if (!copied) return input;
  result.append(input.constData() + copied, input.size() - copied);
  return result;
}

bool FeedXml::parse(QDomDocument &doc, const QByteArray &input, QString &error, int &line, int &column)
{
  return parse(doc, decode(input, QString()), error, line, column);
}

bool FeedXml::parse(QDomDocument &doc, const QString &input, QString &error, int &line, int &column)
{
  bool limitExceeded = false;
  if (parseFeed(doc, input, error, line, column, limitExceeded)) return true;
  if (limitExceeded) return false;

  // Preserve the original diagnostic if neither limited repair succeeds.
  auto retry = [&](const QString &candidate) {
    QDomDocument recovered;
    QString detail;
    int row = 0, col = 0;
    if (!parseFeed(recovered, candidate, detail, row, col, limitExceeded)) {
      if (limitExceeded) {
        error = detail;
        line = row;
        column = col;
      }
      return false;
    }
    doc = recovered;
    error.clear();
    line = column = 0;
    return true;
  };
  // Some publishers put whitespace before the XML declaration. Trim
  // decoded characters only, never the bytes of a multibyte encoding.
  const QString escaped = repair(input.trimmed(), false);
  if (escaped != input && retry(escaped)) return true;
  if (limitExceeded || !escaped.contains(QLatin1String("<br>"))) return false;
  const QString fixed = repair(escaped, true);
  return fixed != escaped && retry(fixed);
}

QDomElement FeedXml::rssChannel(const QDomDocument &doc)
{
  const QDomElement root = doc.documentElement();
  const QDomElement channel = root.firstChildElement("channel");
  return channel.isNull() ? root.firstChildElement("rss:channel") : channel;
}

QString FeedXml::language(const QDomDocument &doc)
{
  const auto root = doc.documentElement();
  const bool atom = root.tagName() == "feed";
  const auto source = atom ? root : rssChannel(doc);
  QString tag;
  if (atom) tag = root.attribute("xml:lang").trimmed();
  if (tag.isEmpty()) tag = source.firstChildElement("language").text().trimmed();
  if (tag.isEmpty()) tag = source.firstChildElement("dc:language").text().trimmed();
  if (tag.isEmpty()) tag = source.attribute("xml:lang", root.attribute("xml:lang")).trimmed();
  return tag;
}

QVector<QDomElement> FeedXml::articleElements(const QDomDocument &doc)
{
  const QDomElement root = doc.documentElement();
  const bool atom = root.tagName() == "feed";
  // RDF items are siblings of the channel. Never descend into article bodies.
  const QDomElement parent = root.tagName() == "rss" ? rssChannel(doc) : root;
  QVector<QDomElement> articles;
  for (auto child = parent.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
    const QString tag = child.tagName();
    if (atom ? tag == "entry" : (tag == "item" || tag == "rss:item"))
      articles.append(child);
  }
  return articles;
}

QString FeedXml::atomText(const QDomElement &element)
{
  if (element.isNull()) return QString();
  const QString type = element.attribute(QStringLiteral("type"), QStringLiteral("text"))
                           .section(QLatin1Char(';'), 0, 0).trimmed().toLower();
  if (type == QLatin1String("html") || type == QLatin1String("text/html"))
    return element.text();
  if (type == QLatin1String("xhtml") || type == QLatin1String("application/xhtml+xml")) {
    QString markup;
    QTextStream output(&markup);
    for (QDomNode child = element.firstChild(); !child.isNull(); child = child.nextSibling())
      child.save(output, 0);
    output.flush();
    return markup;
  }
  // XML decoding has already happened. Escape once before the HTML stage so
  // literal tags/entities cannot become formatting, links or image requests.
  QString text = element.text().toHtmlEscaped();
  text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  text.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
  return text;
}

QUrl FeedXml::xmlBase(const QUrl &parent, const QDomElement &element)
{
  const QString value = element.attribute("xml:base").trimmed();
  if (value.isEmpty()) return parent;
  const QUrl base = parent.resolved(QUrl(value));
  return base.isValid() ? base.adjusted(QUrl::RemoveUserInfo) : parent;
}

bool FeedXml::isArticleLink(const QString &link, const QString &feedUrl, const QString &homepage)
{
  if (link.isEmpty()) return false;
  // Normalize only for rejecting feed-level links. Qt preserves a lone
  // root slash even with StripTrailingSlash.
  const auto endpoint = [](const QString &value) {
    QUrl url = QUrl(value).adjusted(QUrl::RemoveUserInfo | QUrl::RemoveFragment | QUrl::StripTrailingSlash);
    if (url.path() == "/") url.setPath(QString());
    if (url.port() == (url.scheme() == "https" ? 443 : 80)) url.setPort(-1);
    return url;
  };
  const QUrl url = endpoint(link);
  return url.isValid() && !url.host().isEmpty() &&
      (url.scheme() == "https" || url.scheme() == "http") &&
      url != endpoint(feedUrl) && url != endpoint(homepage);
}

QString FeedXml::resolveLink(const QUrl &base, const QString &value)
{
  // DOM text and attributes are already XML-decoded. Keep missing article
  // links empty because the stored link also serves as a duplicate key.
  const QString link = value.trimmed();
  if (link.isEmpty()) return {};
  const QUrl url(link);
  return url.isRelative() ? base.resolved(url).toString() : url.toString();
}
