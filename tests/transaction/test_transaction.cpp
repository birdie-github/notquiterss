// SPDX-License-Identifier: GPL-3.0-or-later
#include "database/transaction.h"
#include <QtTest>

class TransactionTest : public QObject
{
  Q_OBJECT
  QSqlDatabase db;

private slots:
  void init() {
    db = QSqlDatabase::addDatabase("QSQLITE", "transaction-test");
    db.setDatabaseName(":memory:");
    QVERIFY(db.open());
    QSqlQuery q(db);
    QVERIFY(q.exec("PRAGMA foreign_keys=ON"));
    QVERIFY(q.exec("CREATE TABLE parent(id INTEGER PRIMARY KEY)"));
    QVERIFY(q.exec("CREATE TABLE child(id INTEGER REFERENCES parent(id) DEFERRABLE INITIALLY DEFERRED)"));
  }
  void cleanup() {
    db.close();
    db = QSqlDatabase();
    QSqlDatabase::removeDatabase("transaction-test");
  }
  void closedConnectionHasDiagnostic() {
    db.close();
    QString error;
    QVERIFY(!DbTransaction::run(db, "closed", [](QSqlQuery &) { return true; }, &error));
    QVERIFY(!error.trimmed().isEmpty());
  }
  void innerFailurePreservesDetailAndRollsBack() {
    QString error;
    QVERIFY(!DbTransaction::run(db, "inner failure", [&](QSqlQuery &outer) {
      if (!outer.exec("INSERT INTO parent VALUES(1)")) return false;
      QSqlQuery inner(db);
      if (inner.exec("INSERT INTO missing_table VALUES(1)")) return true;
      error = inner.lastError().text();
      return false;
    }, &error));
    QVERIFY(error.contains("missing_table"));
    QSqlQuery q(db);
    QVERIFY(q.exec("INSERT INTO parent VALUES(1)"));
  }
  void failedBeginPreservesOuterTransaction() {
    QVERIFY(db.transaction());
    QSqlQuery q(db);
    QVERIFY(q.exec("INSERT INTO parent VALUES(1)"));
    bool called = false;
    QVERIFY(!DbTransaction::run(db, "nested", [&](QSqlQuery &) { called = true; return true; }));
    QVERIFY(!called);
    QVERIFY(db.commit());
    QVERIFY(q.exec("SELECT id FROM parent"));
    QVERIFY(q.next());
  }
  void statementFailureAndRetry() {
    QString error;
    QVERIFY(!DbTransaction::run(db, "duplicate", [](QSqlQuery &q) {
      return q.exec("INSERT INTO parent VALUES(1)") && q.exec("INSERT INTO parent VALUES(1)");
    }, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(DbTransaction::run(db, "retry", [](QSqlQuery &q) {
      return q.exec("INSERT INTO parent VALUES(1)");
    }, &error));
    QVERIFY(error.isEmpty());
    QSqlQuery q(db);
    QVERIFY(q.exec("SELECT id FROM parent"));
    QVERIFY(q.next());
  }
  void failedCommitRollsBack() {
    bool inserted = false;
    QString error;
    QVERIFY(!DbTransaction::run(db, "deferred constraint", [&](QSqlQuery &q) {
      inserted = q.exec("INSERT INTO child VALUES(42)");
      return inserted;
    }, &error));
    QVERIFY(inserted);
    QVERIFY(!error.isEmpty());
    QVERIFY(db.transaction());
    QSqlQuery q(db);
    QVERIFY(q.exec("SELECT count(*) FROM child"));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0);
    q.finish();
    QVERIFY(db.rollback());
  }
};

QTEST_GUILESS_MAIN(TransactionTest)
#include "test_transaction.moc"
