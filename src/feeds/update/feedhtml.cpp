// SPDX-License-Identifier: GPL-3.0-or-later
#include "feedhtml.h"

#include <libxml/HTMLparser.h>
#include <memory>
#include <string_view>

namespace {
// Feed workers need text only. Qt's rich text importer consults the
// application palette for links, even when the formatting is discarded.
void appendText(const xmlNode *node, QString &out)
{
  for (; node; node = node->next) {
    if (node->type == XML_TEXT_NODE || node->type == XML_CDATA_SECTION_NODE) {
      out += QString::fromUtf8(reinterpret_cast<const char *>(node->content));
      continue;
    }
    if (node->type != XML_ELEMENT_NODE) continue;
    const std::string_view tag(reinterpret_cast<const char *>(node->name));
    if (tag == "head" || tag == "title" || tag == "script" || tag == "style" ||
        tag == "template") continue;

    // Separate blocks and table cells without splitting inline words.
    const bool block = tag == "br" || tag == "hr" || tag == "p" || tag == "div" ||
        tag == "li" || tag == "td" || tag == "th" || tag == "pre" || tag == "blockquote" ||
        tag == "section" || tag == "article" || tag == "header" || tag == "footer" ||
        tag == "dt" || tag == "dd" || (tag.size() == 2 && tag >= "h1" && tag <= "h6");
    if (block) out += QLatin1Char(' ');
    appendText(node->children, out);
    if (block) out += QLatin1Char(' ');
  }
}

QString fragmentText(const QString &html)
{
  const QByteArray bytes = "<body>" + html.toUtf8() + "</body>";
  std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
      htmlReadMemory(bytes.constData(), int(bytes.size()), nullptr, "UTF-8",
                     HTML_PARSE_NONET | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING |
                     HTML_PARSE_RECOVER), xmlFreeDoc);
  if (!doc) return html;
  QString result;
  appendText(xmlDocGetRootElement(doc.get()), result);
  return result;
}
}

QString FeedHtml::plainText(const QString &html)
{
  if (!html.contains(QLatin1Char('<')) && !html.contains(QLatin1Char('&')))
    return html.simplified();
  return fragmentText(html).simplified();
}

QString FeedHtml::decodeHref(QString href)
{
  // An attribute value can contain literal angle brackets. Decode entities
  // once without interpreting markup or collapsing internal whitespace.
  if (!href.contains(QLatin1Char('&'))) return href.trimmed();
  return fragmentText(href.replace(QLatin1Char('<'), QStringLiteral("&lt;"))).trimmed();
}
