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
#include "databasestatistics.h"

#include <QDebug>
#include <QHash>
#include <algorithm>
#include <memory>
#include <utility>
#include <sqlite3.h>

DatabaseStatistics::DatabaseStatistics(const QString &databaseName, bool inMemory, QObject *parent)
  : QThread(parent), databaseName_(databaseName), inMemory_(inMemory)
{
}

DatabaseStatistics::~DatabaseStatistics()
{
  requestInterruption();
  wait();
}

void DatabaseStatistics::run()
{
  // Use the same shared memdb URI as the application when running in RAM.
  // A separate read-only handle needs no writer pragmas or Qt SQL registration.
  sqlite3 *raw = nullptr;
  const int flags = SQLITE_OPEN_READONLY | SQLITE_OPEN_PRIVATECACHE |
                    (inMemory_ ? SQLITE_OPEN_URI : 0);
  const int rc = sqlite3_open_v2(databaseName_.toUtf8().constData(), &raw, flags, nullptr);
  std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
  if (rc != SQLITE_OK) {
    qWarning() << "Cannot open database for statistics:" << sqlite3_errstr(rc);
    return;
  }
  sqlite3_busy_timeout(raw, 250);
  const auto scan = [this, raw](const char *sql, auto visit) {
    sqlite3_stmt *statement = nullptr;
    int result = sqlite3_prepare_v2(raw, sql, -1, &statement, nullptr);
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(statement, sqlite3_finalize);
    if (result == SQLITE_OK) {
      while (!isInterruptionRequested() && (result = sqlite3_step(statement)) == SQLITE_ROW)
        visit(statement);
    }
    if (isInterruptionRequested()) return false;
    if (result == SQLITE_DONE) return true;
    qWarning() << "Cannot read database statistics:" << sqlite3_errmsg(raw);
    return false;
  };

  // Keep the feed names, page counts and articles in one snapshot.
  if (!scan("BEGIN", [](sqlite3_stmt *) {})) return;
  if (!scan("SELECT page_count * page_size, freelist_count * page_size "
            "FROM pragma_page_count, pragma_page_size, pragma_freelist_count",
            [this](sqlite3_stmt *row) {
    databaseBytes = sqlite3_column_int64(row, 0);
    reusableBytes = sqlite3_column_int64(row, 1);
  })) return;

  QHash<qint64, Feed> feeds;
  if (!scan("SELECT id, text FROM feeds WHERE xmlUrl <> ''", [&feeds](sqlite3_stmt *row) {
    const qint64 id = sqlite3_column_int64(row, 0);
    Feed &feed = feeds[id];
    feed.id = id;
    feed.name = QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(row, 1)));
  })) return;
  subscriptions = feeds.size();

  // Measure variable-length payload without copying bodies into QStrings or
  // sorting them in a temporary SQL table. Include deleted rows still on disk.
  Feed unknown;
  unknown.unknown = true;
  if (!scan("SELECT feedId, news.* FROM news", [&](sqlite3_stmt *row) {
    auto it = feeds.find(sqlite3_column_int64(row, 0));
    Feed &feed = it == feeds.end() || sqlite3_column_type(row, 0) == SQLITE_NULL
        ? unknown : it.value();
    qint64 bytes = 0;
    for (int i = 1; i < sqlite3_column_count(row); ++i) {
      const int type = sqlite3_column_type(row, i);
      if (type == SQLITE_TEXT || type == SQLITE_BLOB)
        bytes += sqlite3_column_bytes(row, i);
    }
    ++feed.articles;
    feed.bytes += bytes;
    ++articles;
    articleBytes += bytes;
  })) return;
  db.reset(); // Release the read transaction before ranking the feeds.

  for (const Feed &feed : std::as_const(feeds))
    if (feed.articles) largest.append(feed);
  if (unknown.articles) largest.append(unknown);
  const int limit = qMin(5, int(largest.size()));
  std::partial_sort(largest.begin(), largest.begin() + limit, largest.end(),
                    [](const Feed &a, const Feed &b) {
    return a.bytes != b.bytes ? a.bytes > b.bytes : a.id < b.id;
  });
  largest = largest.mid(0, limit);
  complete = true;
}
