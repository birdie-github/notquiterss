#include "articles/cleanup/newsretention.h"

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QtTest>

using namespace NewsRetention;

class TestNewsRetention : public QObject
{
  Q_OBJECT

private slots:
  void publicationAge()
  {
    const auto now = QDateTime::fromString("2026-04-01T12:00:00Z", Qt::ISODate);
    Policy policy;
    policy.newsCleanUpOn = false;
    const auto limit = now.addDays(-policy.maxDayCleanUp);
    QVERIFY(expired("2026-03-02T11:59:59", limit));
    QVERIFY(!expired("2026-03-02T12:00:00", limit));

    int removed = 0;
    const QString oldReceipt = QStringLiteral("2025-01-01T00:00:00");
    QVERIFY(evaluateArticle(policy, 1, removed, oldReceipt, "2026-03-31T12:00:00", now)
            == Disposition::Keep);
    for (const QString &date : {QString(), QStringLiteral("invalid"),
                                QStringLiteral("2025-01-01T00:00:00Z")}) {
      QVERIFY(!expired(date, limit));
      QVERIFY(evaluateArticle(policy, 1, removed, oldReceipt, date, now) == Disposition::Remove);
    }
  }

  void publicationScope()
  {
    auto db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(":memory:");
    QVERIFY(db.open());
    QSqlQuery q(db);
    QVERIFY(q.exec("CREATE TABLE news(id INTEGER PRIMARY KEY, feedId, deleted, "
                   "published, read, starred, label)"));
    QVERIFY(q.exec("INSERT INTO news VALUES "
                   "(1,1,0,'',1,0,''),(2,1,1,'',1,0,''),(3,1,2,'',0,0,''),"
                   "(4,1,0,'',0,0,''),(5,1,0,'',1,1,''),(6,1,0,'',1,0,',1,'),"
                   "(7,2,0,'',1,0,'')"));
    for (bool shutdown : {false, true}) {
      QVERIFY(q.prepare(publicationCandidatesSql(eligibilitySql(Policy{}), shutdown)));
      q.addBindValue(1);
      QVERIFY(q.exec());
      QSet<int> ids;
      while (q.next()) ids.insert(q.value(0).toInt());
      const QSet<int> expected = shutdown ? QSet<int>{1, 2, 3} : QSet<int>{1};
      QCOMPARE(ids, expected);
    }
  }
};

QTEST_GUILESS_MAIN(TestNewsRetention)
#include "test_newsretention.moc"
