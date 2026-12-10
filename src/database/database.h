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

class Database : public QObject
{
  Q_OBJECT
public:
  // Coordinate background SQL with UI operations that can be retried. The UI
  // must never wait here: keep its cached view and retry after returning to Qt.
  using AccessLock = std::unique_lock<std::recursive_mutex>;
  static AccessLock tryAccess();
  static AccessLock backgroundAccess();

  static int version();
  static bool initialization();
  static void shutdown();
  static bool createdNewDatabase();
  // Create a new connection in the calling thread. The caller owns its removal.
  static QSqlDatabase connection(const QString &connectionName);
  // Copy the live database to disk, or load it at startup. An alternate save
  // path allows recovery without discarding the live in-memory database.
  static bool sqliteDBMemFile(QSqlDatabase &db, QString &error, bool save = true,
                             const QString &fileName = QString());
  static bool setVacuum(QString &error);

private:
  static bool setPragma(QSqlDatabase &db, QString *error = nullptr);
  static bool createDatabase(QSqlDatabase &db, QString &error);
  static bool createTables(QSqlDatabase &db, QString &error);
  static bool ensureIndexes(QSqlDatabase &db, QString &error);
  static bool prepareDatabase();
  static bool upgradeDatabase(QSqlDatabase &db, QString &error);
  static bool createLabels(QSqlDatabase &db, QString &error);
  static bool createDefaultFeeds(QSqlDatabase &db, QString &error);
  static bool addMissingFeedColumns(QSqlQuery &q);

  static QStringList tablesList() {
    QStringList tables;
    tables << "feeds" << "news" << "feeds_ex"
           << "news_ex" << "filters" << "filterConditions"
           << "filterActions" << "filters_ex" << "labels"
           << "passwords" << "info";
    return tables;
  }

};

#endif // DATABASE_H
