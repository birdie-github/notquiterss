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
#include "backup/databasebackup.h"
#include "database/transaction.h"
#include "feeds/feeddeletion.h"
#include <QSet>
#include "database.h"
#include "widgets/appicon.h"
#include "databaseschema.h"

#include "common/common.h"
#include "app/mainapplication.h"
#include "mainwindow/mainwindow.h"
#include "preferences/settings.h"
#include "projectmetadata.h"
#include "sqlitedriver.h"

#include <sqlite3.h>
#include <memory>

namespace {
// Set once during startup, before any SQL workers exist, then read-only.
QString liveDatabaseName;
QString liveDatabaseOptions;
bool createdNewDb = false;
std::recursive_mutex databaseAccess;

// data_version only detects commits by OTHER connections. Keep one observer
// on the live database from startup through shutdown cleanup. Finalize each
// query promptly so the observer never holds a WAL snapshot between checks.
std::unique_ptr<sqlite3, decltype(&sqlite3_close)> databaseObserver(nullptr, sqlite3_close);
qint64 loadedVersion = -1; // Startup baseline for shutdown VACUUM.
qint64 savedVersion = -1;  // Last stable copy of the memory database at its normal path.
}

qint64 Database::dataVersion()
{
  sqlite3_stmt *statement = nullptr;
  if (!databaseObserver ||
      sqlite3_prepare_v2(databaseObserver.get(), "PRAGMA main.data_version", -1,
                         &statement, nullptr) != SQLITE_OK)
    return -1;
  const qint64 version = sqlite3_step(statement) == SQLITE_ROW
      ? sqlite3_column_int64(statement, 0) : -1;
  return sqlite3_finalize(statement) == SQLITE_OK ? version : -1;
}

Database::AccessLock Database::tryAccess()
{
  return AccessLock(databaseAccess, std::try_to_lock);
}

Database::AccessLock Database::backgroundAccess()
{
  AccessLock lock(databaseAccess, std::defer_lock);
  // FeedReadState is also used synchronously on the UI thread. Its caller
  // takes tryAccess() when the operation can be deferred; never block it here.
  if (QThread::currentThread() != QCoreApplication::instance()->thread())
    lock.lock();
  return lock;
}

const QString kCreateFeedsTableQuery(
    "CREATE TABLE feeds("
    "id integer primary key, "
    "text varchar, "             // Feed text (replaces title at the moment)
    "title varchar, "            // Feed title
    "description varchar, "      // Feed description
    "xmlUrl varchar, "           // URL-link of the feed
    "htmlUrl varchar, "          // URL-link site, that contains the feed
    "language varchar, "         // Feed language
    "copyrights varchar, "       // Feed copyrights
    "author_name varchar, "      // Feed author: name
    "author_email varchar, "     //              e-mail
    "author_uri varchar, "       //              personal web page
    "webMaster varchar, "        // e-mail of feed's technical support
    "pubdate varchar, "          // Feed publication timestamp
    "lastBuildDate varchar, "    // Timestamp of last modification of the feed
    "category varchar, "         // Categories of content of the feed
    "contributor varchar, "      // Feed contributors (tab separated)
    "generator varchar, "        // Application has used to generate the feed
    "docs varchar, "             // URL-link to document describing RSS-standart
    "cloud_domain varchar, "     // Web-service providing rssCloud interface
    "cloud_port varchar, "       //   .
    "cloud_path varchar, "       //   .
    "cloud_procedure varchar, "  //   .
    "cloud_protocal varchar, "   //   .
    "ttl integer, "              // Time in minutes the feed can be cached
    "skipHours varchar, "        // Tip for aggregators, not to update the feed (specify hours of the day that can be skipped)
    "skipDays varchar, "         // Tip for aggregators, not to update the feed (specify day of the week that can be skipped)
    "image blob, "               // gif, jpeg, png picture, that can be associated with the feed
    "unread integer, "           // number of unread news
    "newCount integer, "         // number of new news
    "currentNews integer, "      // current displayed news
    "label varchar, "            // user purpose label(s)
    "undeleteCount integer, "    // number of all news (not marked deleted)
    "tags varchar, "             // user purpose tags
    // --- Categories ---
    "hasChildren integer default 0, "  // Children presence. Default - none
    "parentId integer default 0, "     // parent id of the feed. Default - tree root
    "rowToParent integer, "            // sequence number relative to parent
    // --- General ---
    "updateIntervalEnable int, "    // auto update enable flag
    "updateInterval int, "          // auto update interval
    "updateIntervalType varchar, "  // auto update interval type(minutes, hours,...)
    "updateOnStartup int, "         // update the feed on application startup
    "displayOnStartup int, "        // show the feed in separate tab in application startup
    // --- Reading ---
    "markReadAfterSecondsEnable int, "    // Enable "Read" timer
    "markReadAfterSeconds int, "          // Number of seconds that must elapse to mark news "Read"
    "markReadInNewspaper int, "           // mark Read when Newspaper layout
    "markDisplayedOnSwitchingFeed int, "  // mark Read on switching to another feed
    "markDisplayedOnClosingTab int, "     // mark Read on tab closing
    "markDisplayedOnMinimize int, "       // mark Read on minimizing to tray
    // --- Display ---
    "layout text, "      // news display layout
    "filter text, "      // news display filter
    "groupBy int, "      // column number to sort by
    "displayNews int, "  // 0 - display content from news; 1 - download content from link
    "displayEmbeddedImages integer default 1, "  // display images embedded in news
    "loadTypes text, "                           // type of content to load ("images" or "images sounds" - images only or images and sound)
    "openLinkOnEmptyContent int, "               // load link, if content is empty
    // --- Columns ---
    "columns text, "  // columns list and order of the news displayed in list
    "sort text, "     // column name to sort by
    "sortType int, "  // sort type (ascend, descend)
    // --- Clean Up ---
    "maximumToKeep int, "           // maximum number of news to keep
    "maximumToKeepEnable int, "     // enable limitation
    "maximumAgeOfNews int, "        // maximum store time of the news
    "maximumAgoOfNewEnable int, "   // enable limitation
    "deleteReadNews int, "          // delete read news
    "neverDeleteUnreadNews int, "   // don't delete unread news
    "neverDeleteStarredNews int, "  // don't delete starred news
    "neverDeleteLabeledNews int, "  // don't delete labeled news
    // --- Status ---
    "status text, "                 // last update result
    "created text, "                // feed creation timestamp
    "updated text, "                // last update timestamp
    "lastDisplayed text, "           // last display timestamp
    "f_Expanded integer default 1, "  // expand folder flag
    "flags text, "                    // more flags (example "focused", "hidden")
    "authentication integer default 0, "    // enable authentication, set on feed creation
    "duplicateNewsMode integer default 0, " // news duplicates process mode
    "addSingleNewsAnyDateOn integer default 1, " // enable adding news with any date into the database
    "avoidedOldSingleNewsDateOn integer default 0, " // avoid adding news before this date into the database
    "avoidedOldSingleNewsDate varchar, " // date to avoid
    "typeFeed integer default 0, "          // reserved for future purposes
    "showNotification integer default 0, "  //
    "disableUpdate integer default 0, "     // disable update feed
    "javaScriptEnable integer default 1, "  //
    // version 16
    "layoutDirection integer default 0, "    // 0 - ltr; 1 - rtl
    // Version 17
    "SingleClickAction integer default 0, " // ENewsClickAction
    "DoubleClickAction integer default 0, " // ENewsClickAction
    "MiddleClickAction integer default 0, " // ENewsClickAction
    "preloadImages integer default -1 "     // -1: global, 0..10: pages
    ")");

const QString kCreateNewsTableQuery(
    "CREATE TABLE news("
    "id integer primary key, "
    "feedId integer, "                     // feed id from feed table
    "guid varchar, "                       // news unique number
    "guidislink varchar default 'true', "  // flag shows that news unique number is URL-link to news
    "description varchar, "                // brief description
    "content varchar, "                    // full content (atom)
    "title varchar, "                      // title
    "published varchar, "                  // publish timestamp
    "modified varchar, "                   // modification timestamp
    "received varchar, "                   // receive news timestamp (set on receive)
    "author_name varchar, "                // author name
    "author_uri varchar, "                 // author web page (atom)
    "author_email varchar, "               // author e-mail (atom)
    "category varchar, "                   // category. May be several item tabs separated
    "label varchar, "                      // label (user purpose label(s))
    "new integer default 1, "              // Flag "new". Set on receive, reset on application close
    "read integer default 0, "             // Flag "read". Set after news has been focused
    "starred integer default 0, "          // Flag "sticky". Set by user
    "deleted integer default 0, "          // Flag "deleted". News is marked deleted by remains in DB,
                                           //   for purpose not to display after next update.
                                           //   News are deleted by cleanup process only
    "attachment varchar, "                 // Links to attachments (tabs separated)
    "comments varchar, "                   // News comments page URL-link
    "enclosure_length, "                   // Media-object, associated to news:
    "enclosure_type, "                     //   length, type,
    "enclosure_url, "                      //   URL-address
    "source varchar, "                     // source, incese of republication (atom: <link via>)
    "link_href varchar, "                  // URL-link to news (atom: <link self>)
    "link_enclosure varchar, "             // URL-link to huge amoun of data,
                                           //   that can't be received in the news
    "link_related varchar, "               // URL-link for related data of the news (atom)
    "link_alternate varchar, "             // URL-link to alternative news representation
    "contributor varchar, "                // contributors (tabs separated)
    "rights varchar, "                     // copyrights
    "deleteDate varchar, "                 // news delete timestamp
    "feedParentId integer default 0 "      // parent feed id from feed table
    ")");

const QString kCreateFiltersTable(
    "CREATE TABLE filters("
    "id integer primary key, "
    "name varchar, "              // filter name
    "type integer, "              // filter type (and, or, for all)
    "feeds varchar, "             // feed list, that are using the filter
    "enable integer default 1, "  // 1 - filter used; 0 - filter not used
    "num integer "                // Sequence number. Used to sort filters
    ")");

const QString kCreateFilterConditionsTable(
    "CREATE TABLE filterConditions("
    "id integer primary key, "
    "idFilter int, "            // filter Id
    "field varchar, "           // field to filter by
    "condition varchar, "       // condition has applied to filed
    "content varchar "          // field content that is used by filter
    ")");

const QString kCreateFilterActionsTable(
    "CREATE TABLE filterActions("
    "id integer primary key, "
    "idFilter int, "            // filter Id
    "action varchar, "          // action that has appled for filter
    "params varchar "           // action parameters
    ")");

const QString kCreateLabelsTable(
    "CREATE TABLE labels("
    "id integer primary key, "
    "name varchar, "            // label name
    "image blob, "              // label image
    "color_text varchar, "      // news text color displayed in news list
    "color_bg varchar, "        // news background color displayed in news list
    "num integer, "             // sequence number to sort with
    "currentNews integer "      // current displayed news
    ")");

const QString kCreatePasswordsTable(
    "CREATE TABLE passwords("
    "id integer primary key, "
    "server varchar, "          // server
    "username varchar, "        // username
    "password varchar "         // password
    ")");

// Version 17 columns are already part of kCreateFeedsTableQuery.
int Database::version()
{
  return DatabaseSchema::version;
}

bool Database::createdNewDatabase()
{
  return createdNewDb;
}

bool Database::initialization(QString &error, bool migrated)
{
  if (mainApp->storeDBMemory()) {
    if (!sqlite3_vfs_find("memdb")) {
      qCritical() << "The linked SQLite library does not provide the memdb VFS.";
      error = tr("This SQLite build cannot share an in-memory database. "
                 "Install SQLite 3.36.0 or newer with memdb support.");
      return false;
    }
    // A leading slash shares this RAM store across private-cache connections.
    // The unique name cannot collide with another instance or create a file.
    liveDatabaseName = QStringLiteral("file:/") + ProjectMetadata::executable() + QLatin1Char('-')
        + QUuid::createUuid().toString(QUuid::WithoutBraces)
        + "?vfs=memdb";
    // Reserve the writer at transaction entry, before taking read locks. This
    // avoids two RAM connections deadlocking while upgrading read transactions.
    liveDatabaseOptions = "QSQLITE_OPEN_URI;QSQLITE_IMMEDIATE_TRANSACTIONS";
  } else {
    liveDatabaseName = mainApp->dbFileName();
    // Reserve the writer upfront in WAL mode too: upgrading a deferred read
    // snapshot after another connection commits fails immediately with SQLITE_BUSY.
    liveDatabaseOptions = "QSQLITE_IMMEDIATE_TRANSACTIONS";
  }
  if (!prepareDatabase(mainApp->dbFileName(), error, migrated)) return false;
  if (!createdNewDb) Settings().setValue("VersionDB", version());

  SQLiteDriver *driver = new SQLiteDriver();
  QSqlDatabase db = QSqlDatabase::addDatabase(driver);
  db.setDatabaseName(liveDatabaseName);
  db.setConnectOptions(liveDatabaseOptions);
  if (db.open()) {
    if (!setPragma(db, &error)) {
      db.close();
      return false;
    }

    if (mainApp->storeDBMemory() && !sqliteDBMemFile(db, error, false)) {
      error = tr("Cannot load the database into memory.\n%1").arg(error);
      db.close();
      return false;
    }

    // Establish the baseline after schema preparation and any memory copy.
    sqlite3 *observer = nullptr;
    int flags = SQLITE_OPEN_READONLY | SQLITE_OPEN_PRIVATECACHE;
    if (mainApp->storeDBMemory()) flags |= SQLITE_OPEN_URI;
    const int rc = sqlite3_open_v2(liveDatabaseName.toUtf8().constData(), &observer, flags, nullptr);
    databaseObserver.reset(observer);
    loadedVersion = -1;
    if (rc == SQLITE_OK &&
        sqlite3_exec(observer, "SELECT id FROM feeds LIMIT 0", nullptr, nullptr, nullptr) == SQLITE_OK)
      loadedVersion = dataVersion();
    savedVersion = mainApp->storeDBMemory() ? loadedVersion : -1;
    if (loadedVersion < 0) {
      databaseObserver.reset();
      qWarning() << "Cannot monitor database changes; assuming the database has changed";
    }
    return true;
  }
  qCritical() << "Cannot open live database:" << db.lastError();
  error = db.lastError().text();
  return false;
}

bool Database::setPragma(QSqlDatabase &db, QString *error)
{
  Settings settings;
  QSqlQuery q(db);
  q.setForwardOnly(true);
  q.exec("PRAGMA encoding = \"UTF-8\"");
  q.exec("PRAGMA page_size = 4096");
  q.exec("PRAGMA cache_size = 16384");

  const bool inMemory = mainApp->storeDBMemory();
  const bool isDiskConnection = !inMemory || !db.databaseName().contains("vfs=memdb");
  if (isDiskConnection) {
    // Switch back to DELETE in memory mode so memdb never inherits a WAL
    // header (0x02,0x02) from feeds.db via sqlite3_backup.
    const QString targetMode = inMemory ? QStringLiteral("DELETE") : QStringLiteral("WAL");
    if (!q.exec(QStringLiteral("PRAGMA journal_mode = %1").arg(targetMode))) {
      const QString detail = q.lastError().text();
      qWarning() << "Failed to set SQLite journal_mode to" << targetMode << ":" << detail;
      if (inMemory) {
        if (error) {
          *error = tr("Cannot switch the database from WAL mode before loading it into memory:\n%1")
                       .arg(detail);
        }
        q.finish();
        return false;
      }
    } else {
      const QString actual = q.next() ? q.value(0).toString() : QString();
      if (actual.compare(targetMode, Qt::CaseInsensitive) != 0) {
        qWarning() << "SQLite journal_mode remained" << actual
                   << "instead of" << targetMode;
        if (inMemory) {
          if (error) {
            *error = tr("Cannot switch the database from WAL mode before loading it into memory "
                        "(journal_mode remained %1).").arg(actual.isEmpty() ? tr("unknown") : actual);
          }
          q.finish();
          return false;
        }
      }
    }
  }

  const QString defaultSync = inMemory ? QStringLiteral("FULL") : QStringLiteral("NORMAL");
  const QString sync = settings.value("synchronousDB", defaultSync).toString();
  q.exec(QString("PRAGMA synchronous = %1").arg(sync));
  q.finish();
  return true;
}

bool Database::databaseUnchanged()
{
  return loadedVersion >= 0 && dataVersion() == loadedVersion;
}

void Database::shutdown()
{
  databaseObserver.reset();
  loadedVersion = -1;
  savedVersion = -1;
  if (!QSqlDatabase::contains()) return;
  {
    QSqlDatabase db = QSqlDatabase::database(QSqlDatabase::defaultConnection, false);
    if (db.isOpen()) db.close();
  }
  QSqlDatabase::removeDatabase(QSqlDatabase::defaultConnection);
}

bool Database::prepareDatabase(const QString &path, QString &message, bool migrated)
{
  createdNewDb = false;
  bool prepared = false;
  QString error;
  {
    QSqlDatabase db = QSqlDatabase::addDatabase(new SQLiteDriver(), "initialization");
    const bool existing = QFileInfo::exists(path);
    db.setDatabaseName(path);
    if (!db.open()) {
      error = db.lastError().text();
    } else {
      bool hasSchema = false;
      bool schemaCheckOk = true;
      if (existing) {
        QSqlQuery q(db);
        q.setForwardOnly(true);
        if (!q.exec(QStringLiteral(
                "SELECT "
                "COALESCE(SUM(CASE WHEN name NOT GLOB 'sqlite_*' THEN 1 ELSE 0 END), 0), "
                "COALESCE(SUM(CASE WHEN type='table' AND name IN ('feeds', 'news', 'info') THEN 1 ELSE 0 END), 0) "
                "FROM sqlite_master")) ||
            !q.next()) {
          error = q.lastError().text();
          schemaCheckOk = false;
        } else {
          const int userObjects = q.value(0).toInt();
          const int coreTables = q.value(1).toInt();
          if (userObjects == 0) {
            hasSchema = false;
          } else if (coreTables == 3) {
            hasSchema = true;
          } else {
            error = tr("The existing database file has an unrecognized schema and will not be modified.");
            schemaCheckOk = false;
          }
        }
        q.finish();
        if (hasSchema) {
          if (!q.exec(QLatin1String(DatabaseSchema::versionQuery)) || !q.next()) {
            error = q.lastError().text();
            schemaCheckOk = false;
          } else {
            schemaCheckOk = DatabaseSchema::supported(q.value(0).toLongLong(), error);
          }
        }
      }

      if (schemaCheckOk && setPragma(db, &error)) {
        if (!hasSchema) {
          qWarning() << "Creating database";
          prepared = createDatabase(db, error);
          if (prepared) createdNewDb = true;
        } else if (migrated) {
          prepared = true;
        } else {
          qWarning() << "Preparation database";
          prepared = upgradeDatabase(db, error);
          if (prepared) prepared = maintainIndexes(db, error);
        }
      }
      db.close();
    }
  }
  QSqlDatabase::removeDatabase("initialization");
  if (prepared) return true;

  message = error.isEmpty() ? tr("Cannot prepare the database.")
                            : tr("Cannot prepare the database.\n%1").arg(error);
  qCritical().noquote() << message;
  return false;
}

bool Database::upgradeDatabase(QSqlDatabase &db, QString &error)
{
  QSqlQuery readQuery(db);
  const auto readInfo = [&](const QString &name, QVariant &value) {
    if (!readQuery.prepare("SELECT value FROM info WHERE name=?")) return false;
    readQuery.addBindValue(name);
    if (!readQuery.exec()) return false;
    if (readQuery.next()) value = readQuery.value(0);
    if (readQuery.lastError().isValid()) return false;
    readQuery.finish();
    return true;
  };

  QVariant schemaVersion;
  QVariant appVersion;
  if (!readInfo(QStringLiteral("version"), schemaVersion) ||
      !readInfo(QStringLiteral("appVersion"), appVersion)) {
    error = readQuery.lastError().text();
    return false;
  }

  const QString currentAppVersion = QCoreApplication::applicationVersion();
  const bool appVersionChanged = appVersion.toString() != currentAppVersion;
  if (appVersionChanged)
    DatabaseBackup::report(DatabaseBackup::create(db, DatabaseBackup::Trigger::Upgrade), false);

  return DbTransaction::run(db, "Upgrade database", [&](QSqlQuery &q) {
    const auto writeInfo = [&](const QString &name, const QVariant &value, bool exists) {
      if (!q.prepare(exists ? "UPDATE info SET value=? WHERE name=?"
                            : "INSERT INTO info(value, name) VALUES (?, ?)")) return false;
      q.addBindValue(value);
      q.addBindValue(name);
      return q.exec();
    };

    // Repair scopes left by older versions before adding any subscriptions.
    return addMissingFeedColumns(q) &&
           FeedDeletion::pruneFilterScopes(q) &&
           (!appVersionChanged || writeInfo(QStringLiteral("appVersion"), currentAppVersion,
                                            appVersion.isValid())) &&
           (schemaVersion.toInt() >= version() ||
            writeInfo(QStringLiteral("version"), version(), schemaVersion.isValid()));
  }, &error);
}

bool Database::createDatabase(QSqlDatabase &db, QString &error)
{
  return DbTransaction::run(db, "Create database", [&](QSqlQuery &q) {
    if (!createTables(db, error) || !createLabels(db, error) || !createDefaultFeeds(db, error))
      return false;

    if (!q.prepare("INSERT INTO info(name, value) VALUES (?, ?)")) return false;
    auto writeInfo = [&](const QString &name, const QVariant &value) {
      q.bindValue(0, name);
      q.bindValue(1, value);
      return q.exec();
    };
    return writeInfo(QStringLiteral("version"), version()) &&
           writeInfo(QStringLiteral("appVersion"), QCoreApplication::applicationVersion());
  }, &error);
}

bool Database::createTables(QSqlDatabase &db, QString &error)
{
  static const char *const tables[] = {
    "CREATE TABLE feeds_ex(id integer primary key, "
    "feedId integer, "
    "name varchar, "
    "value varchar)",
    "CREATE TABLE news_ex(id integer primary key, "
    "feedId integer, "
    "newsId integer, "
    "name varchar, "
    "value varchar)",
    "CREATE TABLE filters_ex(id integer primary key, "
    "idFilter integer, "
    "name text, "
    "value text)",
    "CREATE TABLE info(id integer primary key, name varchar, value varchar)"
  };

  QSqlQuery q(db);
  auto execSql = [&](const QString &sql) {
    if (q.exec(sql)) return true;
    error = q.lastError().text();
    q.finish();
    return false;
  };

  if (!execSql(kCreateFeedsTableQuery) ||
      !execSql(kCreateNewsTableQuery) ||
      !execSql(kCreateFiltersTable) ||
      !execSql(kCreateFilterConditionsTable) ||
      !execSql(kCreateFilterActionsTable) ||
      !execSql(kCreateLabelsTable) ||
      !execSql(kCreatePasswordsTable)) {
    return false;
  }

  for (const char *sql : tables) {
    if (!execSql(QLatin1String(sql))) return false;
  }
  q.finish();

  return maintainIndexes(db, error);
}

bool Database::maintainIndexes(QSqlDatabase &db, QString &error)
{
  QSqlQuery q(db);
  const char *const statements[] = {
    "CREATE INDEX IF NOT EXISTS idx_news_feed_state ON news(feedId, deleted, read, new)",
    // Free the old index pages before building the replacement. Read and
    // trash state belong in the lookup, so changing either leaves this index alone.
    "DROP INDEX IF EXISTS idx_news_read_link",
    "CREATE INDEX IF NOT EXISTS idx_news_link ON news(link_href, feedId) WHERE link_href<>''",
    // Retire both encodings of the former title-based duplicate index.
    "DROP INDEX IF EXISTS idx_news_title_nocase",
    "DROP INDEX IF EXISTS idx_news_title_nocase_v2",
    "CREATE INDEX IF NOT EXISTS idx_news_category_state ON news(deleted, starred, read)",
    "CREATE INDEX IF NOT EXISTS idx_feeds_parent_row ON feeds(parentId, rowToParent)",
    "CREATE INDEX IF NOT EXISTS idx_feeds_ex_feed_name ON feeds_ex(feedId, name)",
    "CREATE INDEX IF NOT EXISTS idx_news_ex_feed ON news_ex(feedId)",
    "CREATE INDEX IF NOT EXISTS idx_news_ex_news ON news_ex(newsId)",
    "CREATE INDEX IF NOT EXISTS idx_feeds_xmlurl ON feeds(xmlUrl)",
    "CREATE INDEX IF NOT EXISTS idx_filter_conditions_filter ON filterConditions(idFilter)",
    "CREATE INDEX IF NOT EXISTS idx_filter_actions_filter ON filterActions(idFilter)",
    // The leading column of idx_news_feed_state covers lookups by feed.
    "DROP INDEX IF EXISTS feedId"
  };
  for (const char *sql : statements) {
    if (!q.exec(QLatin1String(sql))) {
      error = q.lastError().text();
      qWarning() << "Index maintenance failed:" << sql << error;
      q.finish();
      return false;
    }
  }
  return true;
}

bool Database::createLabels(QSqlDatabase &db, QString &error)
{
  QSqlQuery q(db);
  for (int i = 0; i < 6; i++) {
    if (!q.prepare("INSERT INTO labels(name, image) VALUES (:name, :image)")) {
      error = q.lastError().text();
      return false;
    }
    q.bindValue(":name", MainWindow::nameLabels().at(i));
    const QString path = AppIcon::labelPath(i);
    const QByteArray artwork = Common::readAllFileByteContents(path);
    if (artwork.isEmpty()) {
      error = QStringLiteral("Could not prepare default label icon %1").arg(path);
      return false;
    }
    q.bindValue(":image", artwork);
    if (!q.exec()) {
      error = q.lastError().text();
      q.finish();
      return false;
    }

    int labelId = q.lastInsertId().toInt();
    q.finish();
    if (!q.prepare("UPDATE labels SET num=? WHERE id=?")) {
      error = q.lastError().text();
      return false;
    }
    q.addBindValue(labelId);
    q.addBindValue(labelId);
    if (!q.exec()) {
      error = q.lastError().text();
      q.finish();
      return false;
    }
    q.finish();
  }
  return true;
}

bool Database::createDefaultFeeds(QSqlDatabase &db, QString &error)
{
  const auto feeds = ProjectMetadata::defaultFeeds();
  if (feeds.isEmpty()) return true;

  QSqlQuery q(db);
  if (!q.prepare("INSERT INTO feeds(text, title, xmlUrl, htmlUrl, created, parentId, rowToParent) "
                 "VALUES(?, ?, ?, ?, ?, ?, ?)")) {
    error = q.lastError().text();
    qWarning() << "Cannot prepare default feed insertion:" << error;
    return false;
  }
  const QString created = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
  int row = 0;
  for (const auto &feed : feeds) {
    q.bindValue(0, feed.title);
    q.bindValue(1, feed.title);
    q.bindValue(2, feed.feedUrl);
    q.bindValue(3, feed.websiteUrl);
    q.bindValue(4, created);
    q.bindValue(5, 0);
    q.bindValue(6, row++);
    if (!q.exec()) {
      error = q.lastError().text();
      qWarning() << "Cannot insert default feed:" << error;
      q.finish();
      return false;
    }
  }
  q.finish();
  return true;
}

bool Database::addMissingFeedColumns(QSqlQuery &q)
{
  if (!q.exec("PRAGMA table_info(feeds)")) return false;
  QSet<QString> columns;
  while (q.next())
    columns.insert(q.value(1).toString().toLower());
  if (q.lastError().isValid()) return false;
  q.finish();

  // Earlier builds could record the new version after an ALTER TABLE failed.
  // Check the actual schema even when the recorded version is current.
  static const struct {
    const char *name;
    const char *definition;
  } additions[] = {
    {"addSingleNewsAnyDateOn", "integer default 1"},
    {"avoidedOldSingleNewsDateOn", "integer default 0"},
    {"avoidedOldSingleNewsDate", "varchar"},
    {"preloadImages", "integer default -1"},
    {"showNotification", "integer default 0"},
    {"disableUpdate", "integer default 0"},
    {"javaScriptEnable", "integer default 1"},
    {"layoutDirection", "integer default 0"},
    {"SingleClickAction", "integer default 0"},
    {"DoubleClickAction", "integer default 0"},
    {"MiddleClickAction", "integer default 0"}
  };
  for (const auto &column : additions) {
    if (columns.contains(QString::fromLatin1(column.name).toLower())) continue;
    if (!q.exec(QStringLiteral("ALTER TABLE feeds ADD COLUMN %1 %2")
                  .arg(QLatin1String(column.name), QLatin1String(column.definition)))) return false;
  }
  return true;
}

QSqlDatabase Database::connection(const QString &connectionName)
{
  Q_ASSERT(!connectionName.isEmpty());
  Q_ASSERT(!QSqlDatabase::contains(connectionName));
  Q_ASSERT(!liveDatabaseName.isEmpty());
  QSqlDatabase db = QSqlDatabase::addDatabase(new SQLiteDriver(), connectionName);
  db.setDatabaseName(liveDatabaseName);
  db.setConnectOptions(liveDatabaseOptions);
  if (db.open()) setPragma(db);
  else qCritical() << "Cannot open SQL worker connection:" << db.lastError();
  return db;
}

bool Database::sqliteDBMemFile(QSqlDatabase &db, QString &error, bool save,
                              const QString &fileName)
{
  error.clear();
  const QString path = fileName.isEmpty() ? mainApp->dbFileName() : fileName;
  auto fail = [&](const QString &detail) {
    error = tr("Database copy failed for %1:\n%2").arg(path, detail);
    qCritical().noquote() << error;
    return false;
  };

  QVariant value = db.isOpen() && db.driver() ? db.driver()->handle() : QVariant();
  if (!value.isValid() || qstrcmp(value.typeName(), "sqlite3*") != 0)
    return fail(tr("The live SQLite connection is unavailable."));
  sqlite3 *memory = *static_cast<sqlite3 **>(value.data());
  if (!memory)
    return fail(tr("The live SQLite connection is closed."));

  // Recovery exports neither depend on nor update the normal backing file.
  qint64 versionBefore = -1;
  if (save && fileName.isEmpty()) {
    versionBefore = dataVersion();
    if (versionBefore >= 0 && versionBefore == savedVersion && QFileInfo(path).isFile()) {
      qInfo() << "Skipping unchanged memory database save:" << path;
      return true;
    }
    // A failed attempt may recreate a missing file without populating it.
    savedVersion = -1;
  }

  sqlite3 *file = nullptr;
  // Loading must not create an empty database if the source has disappeared.
  const int flags = save ? SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE : SQLITE_OPEN_READONLY;
  const int openRc = sqlite3_open_v2(path.toUtf8().constData(), &file, flags, nullptr);
  if (openRc != SQLITE_OK) {
    const QString detail = QString::fromUtf8(file ? sqlite3_errmsg(file) : sqlite3_errstr(openRc));
    if (file) sqlite3_close(file);
    return fail(detail);
  }

  if (!save) {
    // Establish a read snapshot first and hold it through sqlite3_backup_finish()
    // so another connection cannot switch feeds.db to WAL after the mode check.
    if (sqlite3_exec(file, "BEGIN", nullptr, nullptr, nullptr) != SQLITE_OK) {
      const QString detail = QString::fromUtf8(sqlite3_errmsg(file));
      sqlite3_close(file);
      return fail(detail);
    }

    sqlite3_stmt *snapStmt = nullptr;
    const int snapPrepRc = sqlite3_prepare_v2(file, "SELECT 1 FROM sqlite_master LIMIT 1", -1, &snapStmt, nullptr);
    const int snapStepRc = (snapPrepRc == SQLITE_OK) ? sqlite3_step(snapStmt) : snapPrepRc;
    const QString snapErr = QString::fromUtf8(sqlite3_errmsg(file));
    if (snapStmt) sqlite3_finalize(snapStmt);
    if (snapStepRc != SQLITE_ROW && snapStepRc != SQLITE_DONE) {
      sqlite3_close(file);
      return fail(snapErr);
    }

    sqlite3_stmt *modeStmt = nullptr;
    const int prepRc = sqlite3_prepare_v2(file, "PRAGMA journal_mode", -1, &modeStmt, nullptr);
    const int stepRc = (prepRc == SQLITE_OK) ? sqlite3_step(modeStmt) : prepRc;
    const char *modeText = (stepRc == SQLITE_ROW)
        ? reinterpret_cast<const char *>(sqlite3_column_text(modeStmt, 0))
        : nullptr;
    const QString mode = QString::fromUtf8(modeText ? modeText : "");
    const QString modeErr = QString::fromUtf8(sqlite3_errmsg(file));
    if (modeStmt) sqlite3_finalize(modeStmt);
    if (stepRc != SQLITE_ROW || mode.compare(QLatin1String("wal"), Qt::CaseInsensitive) == 0) {
      sqlite3_close(file);
      return fail(stepRc != SQLITE_ROW
          ? modeErr
          : tr("The database is still in WAL mode and cannot be loaded into memory. "
               "Close any other program using it and try again."));
    }
  }

  sqlite3 *source = save ? memory : file;
  sqlite3 *target = save ? file : memory;
  sqlite3_backup *copy = sqlite3_backup_init(target, "main", source, "main");
  if (!copy) {
    const QString detail = QString::fromUtf8(sqlite3_errmsg(target));
    sqlite3_close(file);
    return fail(detail);
  }

  // Stop retrying locks after ten seconds, including SQLite's own busy waits.
  // Successful steps can continue past the deadline for a large database.
  QElapsedTimer timeout;
  timeout.start();
  int stepRc;
  do {
    stepRc = sqlite3_backup_step(copy, 10000);
    if (!mainApp->isNoDebugOutput()) {
      qDebug() << stepRc << "backup" << sqlite3_backup_pagecount(copy)
               << "remain" << sqlite3_backup_remaining(copy);
    }
    if (stepRc == SQLITE_BUSY || stepRc == SQLITE_LOCKED) {
      if (timeout.elapsed() >= 10000) break;
      sqlite3_sleep(100);
    }
  } while (stepRc == SQLITE_OK || stepRc == SQLITE_BUSY || stepRc == SQLITE_LOCKED);

  // Finish exactly once after every successful init, including incomplete
  // copies. SQLITE_OK from finish alone does not mean the copy completed.
  const int finishRc = sqlite3_backup_finish(copy);
  const QString detail = QString::fromUtf8(sqlite3_errmsg(target));
  if (!save) sqlite3_exec(file, "COMMIT", nullptr, nullptr, nullptr);
  const int closeRc = sqlite3_close(file);
  if (closeRc != SQLITE_OK) sqlite3_close_v2(file);
  if (stepRc != SQLITE_DONE || finishRc != SQLITE_OK || closeRc != SQLITE_OK) {
    return fail(tr("%1 (copy: %2, finish: %3, close: %4)")
                .arg(detail).arg(stepRc).arg(finishRc).arg(closeRc));
  }
  // A concurrent commit may have missed the snapshot. Only a stable version
  // proves the backing file includes all changes observed after the copy.
  if (versionBefore >= 0 && dataVersion() == versionBefore)
    savedVersion = versionBefore;
  qInfo() << "Database copy completed:" << path << (save ? "saved" : "loaded");
  return true;
}
