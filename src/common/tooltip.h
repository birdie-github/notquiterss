// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef NOTQUITERSS_TOOLTIP_H
#define NOTQUITERSS_TOOLTIP_H

#include <QStringList>
#include <QTextBoundaryFinder>

namespace ToolTip {
constexpr int limit = 80;

// Wrap translated plain text at Unicode line breaks. Preserve explicit lines
// and split long URLs only between complete graphemes.
inline QString wrap(const QString &text)
{
  if (text.size() <= limit) return text;

  QStringList result;
  const auto lines = text.split(QLatin1Char('\n'));
  for (const QString &line : lines) {
    if (line.size() <= limit) {
      result.append(line);
      continue;
    }
    QTextBoundaryFinder breaks(QTextBoundaryFinder::Line, line);
    QTextBoundaryFinder chars(QTextBoundaryFinder::Grapheme, line);
    int start = 0;
    auto nextBreak = breaks.toNextBoundary();
    while (line.size() - start > limit) {
      const int end = start + limit;
      // Scan forward once, even for very long unbroken tokens.
      int cut = start;
      while (nextBreak >= 0 && nextBreak <= end) {
        cut = int(nextBreak);
        nextBreak = breaks.toNextBoundary();
      }
      if (cut <= start) {
        chars.setPosition(end);
        cut = chars.isAtBoundary() ? end : chars.toPreviousBoundary();
        if (cut <= start) {
          chars.setPosition(start);
          cut = chars.toNextBoundary();
          if (cut <= start) break;
        }
      }
      result.append(line.mid(start, cut - start));
      start = cut;
      // A full-width word can leave its separator on the next line.
      while (start < line.size() && line.at(start) == QLatin1Char(' ')) {
        chars.setPosition(start + 1);
        if (!chars.isAtBoundary()) break;
        ++start;
      }
    }
    if (start < line.size()) result.append(line.mid(start));
  }
  return result.join(QLatin1Char('\n'));
}

inline QString wrapAsHtml(const QString &text)
{
  if (text.isEmpty()) return {};
  // Keep wrap()'s line breaks without Qt wrapping rich tooltips a second time.
  return QStringLiteral("<qt style=\"white-space: nowrap\">") +
      wrap(text).toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")) +
      QStringLiteral("</qt>");
}
} // namespace ToolTip
#endif
