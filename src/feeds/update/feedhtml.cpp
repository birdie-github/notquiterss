// SPDX-License-Identifier: GPL-3.0-or-later
#include "feedhtml.h"

#include <QRegularExpression>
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

struct VerificationPage {
  QString heading;
  QString widget;

  void inspect(const xmlNode *node)
  {
    static const QRegularExpression prompt(QStringLiteral(
        R"(^((?:automated |anti[- ]?)?bot (?:check|verification)(?: in progress)?|)"
        R"(browser verification|verify (?:that )?you(?: are|'re) (?:a )?human|checking your browser)[.!… ]*$)"));
    static const QRegularExpression control(QStringLiteral(
        R"(\b(?:[a-z]+-)?(?:captcha|recaptcha|hcaptcha|turnstile|challenge-form)\b)"));
    for (; node; node = node->next) {
      if (node->type != XML_ELEMENT_NODE) continue;
      const std::string_view tag(reinterpret_cast<const char *>(node->name));
      if (tag == "script" || tag == "style" || tag == "template") continue;
      if (tag == "title" || tag == "h1") {
        QString text;
        appendText(node->children, text);
        text = text.simplified().toLower();
        const auto match = prompt.match(text);
        if (match.hasMatch() && (heading.isEmpty() || tag == "h1"))
          heading = match.captured(1);
        continue;
      }
      if (widget.isEmpty() && (tag == "div" || tag == "form" || tag == "iframe")) {
        for (const char *name : {"id", "class"}) {
          xmlChar *value = xmlGetProp(node, BAD_CAST name);
          if (!value) continue;
          widget = control.match(QString::fromUtf8(reinterpret_cast<const char *>(value)).toLower()).captured();
          xmlFree(value);
          if (!widget.isEmpty()) break;
        }
      }
      inspect(node->children);
    }
  }
};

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

bool FeedHtml::isWebPage(const QString &html)
{
  // Inspect only the prolog, never HTML embedded in an article.
  static const QRegularExpression page(QStringLiteral(
      R"(^\s*(?:(?:<\?.*?\?>|<!--.*?-->)\s*)*+<(?:!DOCTYPE\s+html|html|head|body)(?=[\s>/]))"),
      QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
  return page.match(html.left(16 * 1024)).hasMatch();
}

QString FeedHtml::verificationKey(const QString &html)
{
  // Only inspect a bounded HTML document, never article markup inside XML.
  static const QRegularExpression document(
      QStringLiteral(R"(^\s*(?:<!doctype\s+html[^>]*>\s*)?<html(?:\s|>))"),
      QRegularExpression::CaseInsensitiveOption);
  if (!document.match(html).hasMatch()) return {};
  const QString prefix = html.left(64 * 1024);
  static const QRegularExpression marker(QStringLiteral("captcha|turnstile|challenge-form"),
                                         QRegularExpression::CaseInsensitiveOption);
  if (!marker.match(prefix).hasMatch()) return {};
  const QByteArray bytes = prefix.toUtf8();
  std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
      htmlReadMemory(bytes.constData(), int(bytes.size()), nullptr, "UTF-8",
                     HTML_PARSE_NONET | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING |
                     HTML_PARSE_RECOVER), xmlFreeDoc);
  if (!doc) return {};
  VerificationPage page;
  page.inspect(xmlDocGetRootElement(doc.get()));
  if (page.heading.isEmpty() || page.widget.isEmpty()) return {};
  return page.heading + QLatin1Char('/') + page.widget;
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
