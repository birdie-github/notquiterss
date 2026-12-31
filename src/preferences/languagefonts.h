// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "fontstyle.h"
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QSet>
#include <QRegularExpression>
#include <array>
#include <optional>

namespace LanguageFonts {
enum Role { List, Title, Text, Count };
using Rule = std::array<std::optional<QFont>, Count>;
using Rules = QMap<QString, Rule>;

// An explicit font remains meaningful even if it matches today's default
// or is unavailable on this machine.
inline bool hasFonts(const Rule &rule)
{
  return rule != Rule{};
}

inline QString normalize(QString tag)
{
  // Publisher metadata can contain prose or markup instead of a language tag.
  if (tag.size() > 128) return {};
  tag = tag.trimmed().replace('_', '-').toLower();
  static const QRegularExpression pattern(QStringLiteral("^[a-z]{2,3}(-[a-z0-9]{1,8})*$"));
  return pattern.match(tag).hasMatch() ? tag : QString();
}

// Qt 5 and 6 both include the expanded language-script-region tag, but
// uiLanguages() does not have the same order across releases.
inline QString scriptTag(const QLocale &locale)
{
  for (const auto &name : locale.uiLanguages()) {
    if (name.section('-', 1, 1).size() == 4)
      return name.section('-', 0, 1).toLower();
  }
  return {};
}

// Prefer an exact rule, then a script rule, then the language alone.
inline QString match(const Rules &rules, QString language)
{
  QString tag = normalize(language);
  while (!tag.isEmpty()) {
    if (rules.contains(tag)) return tag;
    const int dash = tag.lastIndexOf('-');
    if (dash < 0) break;
    if (dash == tag.indexOf('-') && tag.size() - dash <= 4) {
      const auto script = scriptTag(QLocale(tag));
      if (!script.isEmpty() && rules.contains(script)) return script;
    }
    tag.truncate(dash);
  }
  return {};
}

inline QSet<QString> families()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const auto names = QFontDatabase::families();
#else
  const auto names = QFontDatabase().families();
#endif
  QSet<QString> result;
  for (const auto &name : names) result.insert(name.section(" [", 0, 0).toLower());
  return result;
}

inline bool available(const QSet<QString> &installed, const QFont &font)
{
  return installed.contains(font.family().section(" [", 0, 0).toLower());
}

inline QMap<QString, QString> suggestions(const QJsonObject &catalog, const Rules &existing,
                                           const QSet<QString> &installed)
{
  QMap<QString, QString> result;
  for (const auto &tag : catalog.keys()) {
    if (existing.contains(tag)) continue;
    const auto choices = catalog.value(tag).toObject().value("families").toArray();
    for (const auto &choice : choices) {
      if (installed.contains(choice.toString().toLower())) {
        result.insert(tag, choice.toString());
        break;
      }
    }
  }
  return result;
}

// Scope the stylesheet to the trusted template before inserting publisher HTML.
// One selector per feed also covers tables nested in an article's body.
inline void styleArticle(QString &article, QString &css, int id, const Rule &rule)
{
  for (int role : {Title, Text}) {
    if (!rule[role]) continue;
    const auto &font = *rule[role];
    const QString table = role == Title ? "titleTable" : "newsTable";
    const QString selector = QStringLiteral("table.%1[data-feed='%2']").arg(table).arg(id);
    QString family = font.family();
    family.replace('\\', "\\\\").replace('"', "\\\"").replace('<', "\\3c ");
    const QString style = QStringLiteral("font-family:\"%1\"; font-size:%2pt; %3")
        .arg(family, QString::number(font.pointSizeF()), FontStyle::css(font));
    if (role == Title) {
      css += QStringLiteral("\n%1 .title, %1 .title a { %2 }\n%1 .title a.unread { font-weight:bold; }")
          .arg(selector, style);
    } else {
      css += QStringLiteral("\n%1 td { %2 }").arg(selector, style);
    }
    article.replace(QStringLiteral("class=\"%1\"").arg(table),
                    QStringLiteral("class=\"%1\" data-feed=\"%2\"").arg(table).arg(id));
  }
}

// Retain unavailable families in portable profiles. Ignore them only when
// resolving a font for display on the current machine.
inline QByteArray encode(const Rules &rules)
{
  QJsonObject result;
  for (auto it = rules.cbegin(); it != rules.cend(); ++it) {
    if (!hasFonts(it.value())) continue;
    QJsonArray row;
    for (const auto &font : it.value()) {
      if (!font) row.append(QJsonValue::Null);
      else row.append(QJsonArray{font->family(), font->pointSizeF(),
                                 QJsonArray::fromStringList(FontStyle::attributes(*font))});
    }
    result.insert(it.key(), row);
  }
  return QJsonDocument(result).toJson(QJsonDocument::Compact);
}

inline Rules decode(const QByteArray &data)
{
  Rules rules;
  const auto object = QJsonDocument::fromJson(data).object();
  for (auto it = object.begin(); it != object.end(); ++it) {
    const auto row = it.value().toArray();
    if (row.size() != Count || it.key().isEmpty()) continue;
    Rule rule;
    for (int i = 0; i < Count; ++i) {
      const auto face = row.at(i).toArray();
      if (face.size() != 3 || face.at(0).toString().isEmpty() || face.at(1).toDouble() <= 0) continue;
      QFont font(face.at(0).toString());
      font.setPointSizeF(face.at(1).toDouble());
      FontStyle::apply(font, face.at(2).toVariant().toStringList());
      rule[i] = font;
    }
    const auto tag = normalize(it.key());
    if (!tag.isEmpty() && hasFonts(rule)) rules.insert(tag, rule);
  }
  return rules;
}
}
