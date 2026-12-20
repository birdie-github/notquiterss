// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef NOTQUITERSS_TOOLTIP_H
#define NOTQUITERSS_TOOLTIP_H

#include <QStringList>
#include <QTextBoundaryFinder>

namespace ToolTip {
// Wrap translated plain text at Unicode line breaks. Preserve explicit lines
// and split long URLs only between complete graphemes.
inline QString wrap(const QString &text)
{
  constexpr int limit = 80;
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
    }
    if (start < line.size()) result.append(line.mid(start));
  }
  return result.join(QLatin1Char('\n'));
}
} // namespace ToolTip
#endif
