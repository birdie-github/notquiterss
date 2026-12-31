// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QFont>
#include <QFontInfo>
#include <QMetaEnum>
#include <QStringList>

namespace FontStyle {
inline QString description(const QFont &font)
{
  const auto face = font.styleName().isEmpty() ? QFontInfo(font).styleName() : font.styleName();
  return QStringLiteral("%1 %2, %3").arg(font.family(), face).arg(font.pointSizeF());
}

inline QFont preview(QFont font)
{
  font.setPointSizeF(qBound(qreal(9), font.pointSizeF(), qreal(18)));
  return font;
}

// Qt 5 and 6 assign different numbers to the same weight. Store standard
// weights by name and keep the actual face name (e.g. "Semilight") as well.
inline QStringList attributes(const QFont &font)
{
  const char *weight = QMetaEnum::fromType<QFont::Weight>().valueToKey(font.weight());
  return {weight ? QString::fromLatin1(weight) : QString::number(font.weight()),
          QString::number(font.style()), font.styleName(),
          QString::number(font.underline()), QString::number(font.strikeOut())};
}

inline void apply(QFont &font, const QStringList &values)
{
  if (values.size() != 5) return;
  bool ok = false;
  int weight = QMetaEnum::fromType<QFont::Weight>().keyToValue(values[0].toLatin1().constData(), &ok);
  if (!ok) weight = values[0].toInt(&ok);
  if (!ok || weight < QFont::Thin || weight > QFont::Black) return;
  const int style = values[1].toInt(&ok);
  if (!ok || style < QFont::StyleNormal || style > QFont::StyleOblique) return;
  font.setWeight(static_cast<QFont::Weight>(weight));
  font.setStyle(static_cast<QFont::Style>(style));
  font.setStyleName(values[2]);
  font.setUnderline(values[3] == "1");
  font.setStrikeOut(values[4] == "1");
}

inline bool matches(const QFont &a, const QFont &b)
{
  return a.family() == b.family() && a.pointSizeF() == b.pointSizeF() &&
         attributes(a) == attributes(b);
}

// QTextDocument in Qt 5 divides numeric CSS weights by eight.
inline QString css(const QFont &font)
{
  int weight = font.weight();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  weight *= 8;
#endif
  QStringList decoration;
  if (font.underline()) decoration << QStringLiteral("underline");
  if (font.strikeOut()) decoration << QStringLiteral("line-through");
  return QStringLiteral("font-weight:%1; font-style:%2; text-decoration:%3;")
      .arg(weight)
      .arg(font.italic() ? QStringLiteral("italic") : QStringLiteral("normal"),
           decoration.isEmpty() ? QStringLiteral("none") : decoration.join(' '));
}

inline QFont unread(QFont font)
{
  // An explicit face name takes precedence over a weight change.
  if (font.weight() < QFont::Bold) {
    font.setStyleName(QString());
    font.setBold(true);
  }
  return font;
}
}
