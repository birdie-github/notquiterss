// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>
#include <QSqlQuery>
#include <QSqlError>
#include "feeds/feeddeletion.h"
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <memory>
#include <sqlite3.h>
#include "database/pendingdatabase.h"
#include "database/databaseschema.h"

namespace {
using Handle = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
bool create(const QString &path, int id, int version = 0, bool withFilters = true)
{
  sqlite3 *raw = nullptr;
  const int rc = sqlite3_open(path.toUtf8().constData(), &raw);
  Handle db(raw, sqlite3_close);
  QByteArray sql = "CREATE TABLE feeds(id); CREATE TABLE news(id); "
                         "CREATE TABLE info(name,value); INSERT INTO feeds VALUES(" +
                         QByteArray::number(id) + ");";
  if (withFilters) sql += "CREATE TABLE filters(id INTEGER PRIMARY KEY, feeds TEXT);";
  if (version)
    sql += "INSERT INTO info VALUES('version','" + QByteArray::number(version) + "');";
  return rc == SQLITE_OK && sqlite3_exec(db.get(), sql.constData(), nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool prepare(const QString &path, QString &error)
{
  const QString name = QStringLiteral("restore-test");
  bool ok = false;
  {
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    db.setDatabaseName(path);
    if (db.open()) {
      QSqlQuery q(db);
      // Leave a committed staging change even when the production migration fails.
      ok = q.exec("CREATE TABLE restore_test_marker(id)") && FeedDeletion::pruneFilterScopes(q);
      if (!ok) error = q.lastError().text();
    } else {
      error = db.lastError().text();
    }
  }
  QSqlDatabase::removeDatabase(name);
  return ok;
}

int value(const QString &path)
{
  sqlite3 *raw = nullptr;
  const int rc = sqlite3_open_v2(path.toUtf8().constData(), &raw, SQLITE_OPEN_READONLY, nullptr);
  Handle db(raw, sqlite3_close);
  if (rc != SQLITE_OK) return -1;
  sqlite3_stmt *statement = nullptr;
  const int prepared = sqlite3_prepare_v2(db.get(), "SELECT id FROM feeds", -1, &statement, nullptr);
  std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(statement, sqlite3_finalize);
  return prepared == SQLITE_OK && sqlite3_step(query.get()) == SQLITE_ROW
      ? sqlite3_column_int(query.get(), 0) : -1;
}
}

class PendingDatabaseTest : public QObject
{
  Q_OBJECT
private slots:
  void noReplacement()
  {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    QString error;
    QVERIFY(PendingDatabase::install(path, error, prepare));
    QVERIFY(error.isEmpty());
    QVERIFY(!QFileInfo::exists(path));
  }

  void successfulReplacement_data()
  {
    QTest::addColumn<bool>("existing");
    QTest::newRow("existing database") << true;
    QTest::newRow("missing database") << false;
  }
  void successfulReplacement()
  {
    QFETCH(bool, existing);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    if (existing) QVERIFY(create(path, 1));
    QVERIFY(create(path + ".bak", 2));
    QString error;
    QVERIFY2(PendingDatabase::install(path, error, prepare), qPrintable(error));
    QCOMPARE(value(path), 2);
    sqlite3 *raw = nullptr;
    QCOMPARE(sqlite3_open_v2(path.toUtf8().constData(), &raw, SQLITE_OPEN_READONLY, nullptr), SQLITE_OK);
    Handle restored(raw, sqlite3_close);
    QCOMPARE(sqlite3_exec(raw, "SELECT id FROM restore_test_marker", nullptr, nullptr, nullptr), SQLITE_OK);
    QVERIFY(!QFileInfo::exists(path + ".bak"));
  }

  void missingFiltersPreservesBothFiles()
  {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    const QString candidate = path + ".bak";
    QVERIFY(create(path, 1, DatabaseSchema::version));
    QVERIFY(create(candidate, 2, DatabaseSchema::version, false));
    const auto contents = [](const QString &name) {
      QFile file(name);
      return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const auto original = contents(path);
    const auto replacement = contents(candidate);
    QVERIFY(!original.isEmpty() && !replacement.isEmpty());
    QString error;
    QVERIFY(!PendingDatabase::install(path, error, prepare));
    QVERIFY2(error.contains("filters"), qPrintable(error));
    QCOMPARE(contents(path), original);
    QCOMPARE(contents(candidate), replacement);
  }

  void newerSchema_data()
  {
    QTest::addColumn<bool>("newerSource");
    QTest::newRow("newer pending file") << true;
    QTest::newRow("newer destination") << false;
  }

  void newerSchema()
  {
    QFETCH(bool, newerSource);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    const int current = DatabaseSchema::version;
    QVERIFY(create(path, 1, newerSource ? current : current + 1));
    QVERIFY(create(path + ".bak", 2, newerSource ? current + 1 : current));
    QString error;
    QVERIFY(!PendingDatabase::install(path, error, prepare));
    QVERIFY(error.contains(QString::number(current + 1)));
    QCOMPARE(value(path), 1);
    QCOMPARE(value(path + ".bak"), 2);
  }

  void invalidReplacement_data()
  {
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("corrupt") << QByteArray("not a database");
    QTest::newRow("empty") << QByteArray();
  }
  void invalidReplacement()
  {
    QFETCH(QByteArray, bytes);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    QVERIFY(create(path, 1));
    QFile pending(path + ".bak");
    QVERIFY(pending.open(QIODevice::WriteOnly));
    QCOMPARE(pending.write(bytes), qint64(bytes.size()));
    pending.close();
    QString error;
    QVERIFY(!PendingDatabase::install(path, error, prepare));
    QVERIFY(!error.isEmpty());
    QCOMPARE(value(path), 1);
    QVERIFY(pending.exists());
  }

  void unrelatedSqliteFile()
  {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    QVERIFY(create(path, 1));
    sqlite3 *raw = nullptr;
    QCOMPARE(sqlite3_open((path + ".bak").toUtf8().constData(), &raw), SQLITE_OK);
    Handle pending(raw, sqlite3_close);
    QCOMPARE(sqlite3_exec(pending.get(), "CREATE TABLE unrelated(id)", nullptr, nullptr, nullptr), SQLITE_OK);
    pending.reset();
    QString error;
    QVERIFY(!PendingDatabase::install(path, error, prepare));
    QCOMPARE(value(path), 1);
    QVERIFY(QFileInfo::exists(path + ".bak"));
  }

  void lockedTarget()
  {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    QVERIFY(create(path, 1));
    QVERIFY(create(path + ".bak", 2));
    sqlite3 *raw = nullptr;
    QCOMPARE(sqlite3_open(path.toUtf8().constData(), &raw), SQLITE_OK);
    Handle lock(raw, sqlite3_close);
    QCOMPARE(sqlite3_exec(lock.get(), "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr), SQLITE_OK);
    QString error;
    QVERIFY(!PendingDatabase::install(path, error, prepare));
    QVERIFY(!error.isEmpty());
    lock.reset();
    QCOMPARE(value(path), 1);
    QCOMPARE(value(path + ".bak"), 2);
  }

  void pendingWal()
  {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("feeds.db");
    QVERIFY(create(path, 1));
    QVERIFY(create(path + ".bak", 2));
    sqlite3 *raw = nullptr;
    QCOMPARE(sqlite3_open((path + ".bak").toUtf8().constData(), &raw), SQLITE_OK);
    Handle pending(raw, sqlite3_close);
    QCOMPARE(sqlite3_exec(pending.get(), "PRAGMA journal_mode=WAL; INSERT INTO feeds VALUES(3)",
                         nullptr, nullptr, nullptr), SQLITE_OK);
    QVERIFY(QFileInfo(path + ".bak-wal").size() > 0);
    QString error;
    QVERIFY(!PendingDatabase::install(path, error, prepare));
    QVERIFY(!error.isEmpty());
    QCOMPARE(value(path), 1);
    QVERIFY(QFileInfo::exists(path + ".bak"));
  }

  void symlinkTarget()
  {
#ifdef Q_OS_UNIX
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString real = dir.filePath("real.db");
    const QString path = dir.filePath("feeds.db");
    QVERIFY(create(real, 1));
    QVERIFY(QFile::link(real, path));
    QVERIFY(create(path + ".bak", 2));
    QString error;
    QVERIFY2(PendingDatabase::install(path, error, prepare), qPrintable(error));
    QVERIFY(QFileInfo(path).isSymLink());
    QCOMPARE(value(real), 2);
#else
    QSKIP("Unix database symlink test");
#endif
  }
};
QTEST_GUILESS_MAIN(PendingDatabaseTest)
#include "test_pendingdatabase.moc"
