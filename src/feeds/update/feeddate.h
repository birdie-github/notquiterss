// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FEEDDATE_H
#define FEEDDATE_H

#include <QDateTime>
#include <QString>
#include <QLocale>

namespace FeedDate {
enum class Display { Date, Time, Both };
// An empty pattern follows the operating system, independently for each part.
inline QString display(const QDateTime &value, Display parts, const QString &datePattern,
                       const QString &timePattern, const QLocale &locale = QLocale::system())
{
  if (!value.isValid()) return {};
  QString result;
  if (parts != Display::Time)
    result = datePattern.isEmpty() ? locale.toString(value.date(), QLocale::ShortFormat)
                                   : locale.toString(value, datePattern);
  if (parts == Display::Both) result += QLatin1Char(' ');
  if (parts != Display::Date)
    result += timePattern.isEmpty() ? locale.toString(value.time(), QLocale::ShortFormat)
                                    : locale.toString(value, timePattern);
  return result;
}

// Publisher dates are stored as UTC seconds, deliberately without a suffix.
QString normalize(const QString &input);
QString stored(const QDateTime &date);
// Stored UTC timestamps lack a suffix. Preserve explicit offsets when present.
QDateTime storedDate(QString value);
// An undated item cannot be classified as older than a local calendar date.
inline bool publishedBefore(const QDateTime &published, const QDate &cutoff)
{
  return published.isValid() && cutoff.isValid() && published.toLocalTime().date() < cutoff;
}
// Also accepts legacy synthetic publication dates with a suffix. Missing or
// invalid publication dates use the receipt timestamp for display only.
QDateTime articleLocalTime(const QString &published, const QString &received);
}

#endif // FEEDDATE_H
