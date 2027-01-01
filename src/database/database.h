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
#ifndef DATABASE_H
#define DATABASE_H

#include <QtCore>
#include <QtSql>
#include <mutex>

class Database
{
  Q_DECLARE_TR_FUNCTIONS(Database)
public:
  // Coordinate background SQL with UI operations that can be retried. The UI
  // must never wait here: keep its cached view and retry after returning to Qt.
  using AccessLock = std::unique_lock<std::recursive_mutex>;
  static AccessLock tryAccess();
  static AccessLock backgroundAccess();

  static int version();
  static bool initialization(QString &error, bool migrated);
  static void shutdown();
  static bool createdNewDatabase();
  static bool databaseUnchanged();
  // Compare only within this live observer's lifetime, under database access.
  // A negative value means change detection is unavailable.
  static qint64 dataVersion();
  // Create a new connection in the calling thread. The caller owns its removal.
  static QSqlDatabase connection(const QString &connectionName);
  // Copy the live database to disk, or load it at startup. An alternate save
  // path allows recovery without discarding the live in-memory database.
  static bool sqliteDBMemFile(QSqlDatabase &db, QString &error, bool save = true,
                             const QString &fileName = QString());

  static bool prepareDatabase(const QString &path, QString &message, bool migrated = false);

private:
  static bool setPragma(QSqlDatabase &db, QString *error = nullptr);
  static bool createDatabase(QSqlDatabase &db, QString &error);
  static bool createTables(QSqlDatabase &db, QString &error);
  static bool maintainIndexes(QSqlDatabase &db, QString &error);
  static bool upgradeDatabase(QSqlDatabase &db, QString &error);
  static bool createLabels(QSqlDatabase &db, QString &error);
  static bool createDefaultFeeds(QSqlDatabase &db, QString &error);
  static bool addMissingFeedColumns(QSqlQuery &q);
};

#endif // DATABASE_H
