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
#include "articlecontent.h"
#include "articleimagepolicy.h"
#include "projectmetadata.h"

#include <libxml/HTMLparser.h>
#include <iterator>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QUrlQuery>

namespace ArticleLinks {
namespace {
const QString &scheme()
{
  static const QString value = ProjectMetadata::executable();
  return value;
}

const QString &anchorScheme()
{
  static const QString value = scheme() + QStringLiteral("-anchor");
  return value;
}

constexpr const char *hosts[] = {
  "read.action.ui", "star.action.ui", "labels.menu.ui",
  "share.menu.ui", "open.browser.ui", "delete.action.ui"
};
}

QString href(Action action, int id)
{
  return scheme() + QStringLiteral("://") + QLatin1String(hosts[static_cast<int>(action)])
      + QLatin1Char('#') + QString::number(id);
}

bool isAction(const QUrl &url)
{
  return url.scheme() == scheme();
}

bool parseAction(const QUrl &url, Action &action, int &id)
{
  if (!isAction(url) || !url.isValid()) return false;
  bool ok = false;
  id = url.fragment().toInt(&ok);
  if (!ok || id <= 0) return false;
  const QString host = url.host();
  for (size_t i = 0; i < std::size(hosts); ++i) {
    if (host != QLatin1String(hosts[i])) continue;
    action = static_cast<Action>(i);
    return url == QUrl(href(action, id));
  }
  return false;
}

QString anchor(const QString &name)
{
  return anchorScheme() + QLatin1Char(':') + name;
}

bool isAnchor(const QUrl &url)
{
  return url.scheme() == anchorScheme();
}

const QString &iconClass()
{
  static const QString value = scheme() + QStringLiteral("-img");
  return value;
}
}

namespace {
QString text(const xmlChar *s) { return s ? QString::fromUtf8(reinterpret_cast<const char *>(s)) : QString(); }
QString attr(xmlNode *node, const char *name) {
  xmlChar *value = xmlGetProp(node, BAD_CAST name);
  QString result = text(value);
  xmlFree(value);
  return result;
}
QString attribute(const QString &name, const QString &value) {
  return " " + name + "=\"" + value.toHtmlEscaped() + "\"";
}
bool dataImage(const QUrl &url) {
  const QString value = url.toString();
  if (value.size() > ArticleImagePolicy::MaxInlineUrlLength) return false;
  static const QRegularExpression image("^data:image/([a-z0-9]+);base64,[A-Za-z0-9+/=\\s]+$", QRegularExpression::CaseInsensitiveOption);
  const auto match = image.match(value);
  return match.hasMatch() && ArticleImagePolicy::allowsFormat(match.captured(1).toLatin1().toLower());
}
QString safeStyle(const QString &style) {
  static const QSet<QString> properties = {"font-weight", "font-style",
    "text-decoration", "text-align", "vertical-align", "white-space", "direction"};
  static const QRegularExpression value("^[a-zA-Z0-9# .,%()-]+$");
  QString result;
  for (const QString &entry : style.split(';')) {
    const int colon = entry.indexOf(':');
    const QString name = entry.left(colon).trimmed().toLower();
    const QString v = entry.mid(colon + 1).trimmed();
    if (colon > 0 && properties.contains(name) && value.match(v).hasMatch() &&
        !v.contains("url", Qt::CaseInsensitive) && !v.contains("expression", Qt::CaseInsensitive))
      result += name + ":" + v + ";";
  }
  return result;
}
struct Writer {
  QUrl base;
  QString prefix;
  bool imagesEnabled;
  QSet<QUrl> *images;
  int nodes;
  Writer(const QUrl &b, const QString &p, bool enabled, QSet<QUrl> *allowed)
    : base(b), prefix(p), imagesEnabled(enabled), images(allowed), nodes(0) {}
  QString render(xmlNode *node, int depth = 0) {
    if (depth > 128) return QString();
    QString out;
    static const QSet<QString> drop = {"head", "script", "style", "iframe", "frame", "frameset",
      "object", "embed", "applet", "svg", "math", "input", "button", "textarea", "select", "link", "meta", "base"};
    static const QSet<QString> allowed = {"p", "div", "span", "br", "hr", "a", "img", "b", "strong",
      "i", "em", "u", "s", "del", "small", "sub", "sup", "blockquote", "pre", "code", "tt",
      "h1", "h2", "h3", "h4", "h5", "h6", "ul", "ol", "li", "dl", "dt", "dd", "table",
      "thead", "tbody", "tfoot", "tr", "td", "th", "caption", "center"};
    for (; node; node = node->next) {
      if (++nodes > 50000) break;
      if (node->type == XML_TEXT_NODE || node->type == XML_CDATA_SECTION_NODE) {
        out += text(node->content).toHtmlEscaped();
        continue;
      }
      if (node->type != XML_ELEMENT_NODE) continue;
      QString tag = text(node->name).toLower();
      if (tag == "iframe" || tag == "object" || tag == "embed" || tag == "audio" || tag == "video") {
        QString source = attr(node, tag == "object" ? "data" : "src");
        if (source.isEmpty()) {
          for (xmlNode *child = node->children; child; child = child->next) {
            if (child->type == XML_ELEMENT_NODE && text(child->name).toLower() == "source") {
              source = attr(child, "src");
              if (!source.isEmpty()) break;
            }
          }
        }
        const QUrl link = base.resolved(QUrl(source));
        if (!source.isEmpty() && ArticleContent::isExternalLink(link)) {
          QString label;
          if (tag == "iframe") label = attr(node, "title").trimmed();
          if (label.isEmpty())
            label = QCoreApplication::translate("ArticleContent", "Open embedded media externally");
          out += "<p><a" + attribute("href", link.toString()) + ">" +
            label.toHtmlEscaped() + "</a></p>";
        }
        continue;
      }
      if (drop.contains(tag)) continue;
      // Qt rich text needs explicit blocks for figures and their captions.
      if (tag == "figure" || tag == "figcaption") tag = "div";
      if (!allowed.contains(tag)) {
        out += render(node->children, depth + 1);
        continue;
      }
      QString attributes;
      if (tag == "a") {
        const QString href = attr(node, "href").trimmed();
        if (href.startsWith('#')) attributes += attribute("href", ArticleLinks::anchor(prefix + href.mid(1)));
        else {
          const QUrl url = base.resolved(QUrl(href));
          if (!href.isEmpty() && ArticleContent::isExternalLink(url)) attributes += attribute("href", url.toString());
        }
        const QString name = attr(node, "name");
        if (!name.isEmpty()) attributes += attribute("name", prefix + name);
      }
      const QString id = attr(node, "id");
      if (!id.isEmpty()) out += "<a" + attribute("name", prefix + id) + ">&#8203;</a>";
      if (tag == "img") {
        QString src = attr(node, "src").trimmed();
        // Lazy loaders often leave a placeholder in src.
        const QString lazy = attr(node, "data-src").trimmed();
        if (src.isEmpty() || (!lazy.isEmpty() && ArticleContent::isRemoteImage(base.resolved(QUrl(lazy)))))
          src = lazy;
        const QUrl url = base.resolved(QUrl(src));
        if (!imagesEnabled || src.isEmpty() || !(ArticleContent::isRemoteImage(url) || dataImage(url))) {
          out += attr(node, "alt").toHtmlEscaped();
          continue;
        }
        attributes += attribute("src", url.toString());
        attributes += attribute("style", "max-width:100%;height:auto;");
        images->insert(url);
      }
      for (const char *key : {"title", "alt", "dir", "align", "width", "height", "colspan", "rowspan", "border", "cellpadding", "cellspacing"}) {
        const QString value = attr(node, key);
        const QString name = QString::fromLatin1(key);
        if (tag == "img" && (name == "width" || name == "height")) {
          bool valid = false;
          const uint size = value.toUInt(&valid);
          // Rich text does not implement percentage image dimensions. Let the
          // viewer fit those images to the pane using their actual dimensions.
          if (!valid || size == 0 || size > 32768) continue;
        }
        if (!value.isEmpty()) attributes += attribute(name, value);
      }
      const QString style = safeStyle(attr(node, "style"));
      if (tag != "img" && !style.isEmpty()) attributes += attribute("style", style);
      out += "<" + tag + attributes + ">";
      if (tag != "img" && tag != "br" && tag != "hr") out += render(node->children, depth + 1) + "</" + tag + ">";
    }
    return out;
  }
};
}

QUrl ArticleContent::resolveArticleUrl(const QUrl &feed, const QUrl &home, const QString &link)
{
  const QUrl base = home.isEmpty() ? feed : feed.resolved(home);
  const QUrl result = base.resolved(QUrl(link.trimmed()));
  return isExternalLink(result) ? result : QUrl();
}

bool ArticleContent::isExternalLink(const QUrl &url)
{
  if (!url.isValid() || !url.userInfo().isEmpty()) return false;
  if (url.scheme() == "http" || url.scheme() == "https") return !url.host().isEmpty();
  if (url.scheme() != "mailto" || !url.authority().isEmpty() || url.hasFragment()) return false;

  // Mail handlers may interpret extra fields as commands or local attachments.
  // Split before decoding so escaped delimiters in shared URLs remain data.
  static const QRegularExpression unsafeAddress(QStringLiteral(R"([/?#&;\\\p{Cc}\p{Zl}\p{Zp}])"));
  static const QRegularExpression controls(QStringLiteral(R"([\p{Cc}\p{Zl}\p{Zp}])"));
  static const QRegularExpression bodyControls(QStringLiteral(R"([\x00-\x09\x0b\x0c\x0e-\x1f\x7f-\x9f])"));
  const QString address = url.path(QUrl::FullyDecoded);
  if (address.contains(unsafeAddress) || url.query(QUrl::FullyEncoded).contains(';')) return false;

  QSet<QString> seen;
  const auto fields = QUrlQuery(url).queryItems(QUrl::FullyDecoded);
  for (const auto &field : fields) {
    const QString key = field.first.toLower();
    if (seen.contains(key)) return false;
    seen.insert(key);
    if (key == "subject") {
      if (field.second.contains(controls)) return false;
    } else if (key == "body") {
      if (field.second.contains(bodyControls)) return false;
    } else if (key == "cc") {
      if (field.second.contains(unsafeAddress)) return false;
    } else {
      return false;
    }
  }
  // The built-in sharing template supplies subject and body without a recipient.
  return !address.isEmpty() || !fields.isEmpty();
}

bool ArticleContent::isInlineImage(const QUrl &url) { return dataImage(url); }
QSizeF ArticleContent::fitImage(const QSizeF &declared, const QSize &actual)
{
  // Thin rules and spacers are often stretched intentionally.
  constexpr int thin = 8;
  if (declared.width() < thin || declared.height() < thin ||
      actual.width() < thin || actual.height() < thin)
    return declared;
  return QSizeF(actual).scaled(declared, Qt::KeepAspectRatio);
}

bool ArticleContent::isRemoteImage(const QUrl &url) {
  return isExternalLink(url) && (url.scheme() == "http" || url.scheme() == "https");
}
QString ArticleContent::sanitize(const QString &html, const QUrl &baseUrl, const QString &anchorPrefix,
                                bool loadImages, QSet<QUrl> *images) {
  const QByteArray bytes = html.toUtf8();
  if (bytes.size() > 4 * 1024 * 1024) return QStringLiteral("<p>Article is too large to display. Open the original article externally.</p>");
  // NONET, no DTD loading/entity substitution, and libxml's normal parser limits.
  htmlDocPtr doc = htmlReadMemory(bytes.constData(), bytes.size(), nullptr, "UTF-8",
    HTML_PARSE_NONET | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING | HTML_PARSE_RECOVER);
  if (!doc) return html.toHtmlEscaped();
  Writer writer(baseUrl, anchorPrefix, loadImages, images);
  const QString result = writer.render(xmlDocGetRootElement(doc));
  xmlFreeDoc(doc);
  return result;
}
