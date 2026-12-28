// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QScopeGuard>
#include "network/feedurl.h"
#include "network/networkpolicy.h"
#include "feeds/opml/opmlinput.h"
#include "network/credentialscope.h"

class FeedUrlTest : public QObject
{
  Q_OBJECT
private slots:
  void credentialProtectionSpaces()
  {
    const QUrl url("https://example.org/feed");
    const QString key = CredentialScope::server(url, "private");
    QCOMPARE(key, CredentialScope::server(QUrl("https://EXAMPLE.org:443/other"), "private"));
    QVERIFY(key != CredentialScope::server(QUrl("http://example.org/feed"), "private"));
    QVERIFY(key != CredentialScope::server(QUrl("https://example.org:8443/feed"), "private"));
    QVERIFY(key != CredentialScope::server(url, "other"));
    QVERIFY(key != CredentialScope::server(url, "private#suffix"));
    QVERIFY(key != CredentialScope::server(url, "private%23suffix"));
    QVERIFY(key != QStringLiteral("example.org"));

    QNetworkProxy proxy(QNetworkProxy::HttpProxy, "example.org", 443);
    const QString proxyKey = CredentialScope::proxy(proxy, "private");
    QVERIFY(proxyKey != key);
    proxy.setPort(8443);
    QVERIFY(proxyKey != CredentialScope::proxy(proxy, "private"));
    proxy.setPort(443);
    proxy.setType(QNetworkProxy::Socks5Proxy);
    QVERIFY(proxyKey != CredentialScope::proxy(proxy, "private"));
    proxy.setType(QNetworkProxy::HttpProxy);
    QVERIFY(proxyKey != CredentialScope::proxy(proxy, "other"));
  }

  void explicitFeedCredentials()
  {
    const QUrl url("https://example.org/feed?account=one");
    const QString key = CredentialScope::feed(url);
    QCOMPARE(key, CredentialScope::feed(QUrl("https://example.org:443/feed?account=one#section")));
    QVERIFY(key != CredentialScope::feed(QUrl("http://example.org/feed?account=one")));
    QVERIFY(key != CredentialScope::feed(QUrl("https://example.org:8443/feed?account=one")));
    QVERIFY(key != CredentialScope::feed(QUrl("https://example.org/other?account=one")));
    QVERIFY(key != CredentialScope::feed(QUrl("https://example.org/feed?account=two")));
    QVERIFY(key != CredentialScope::server(url, QString()));
    QVERIFY(key != QStringLiteral("example.org"));
    QCOMPARE(CredentialScope::server(QUrl("https://[::1]/feed"), "r"),
             CredentialScope::server(QUrl("https://[::1]:443/other"), "r"));
  }

  void literalFeedCredentials()
  {
    const QString username = QStringLiteral("user%41:name");
    const QString password = QStringLiteral("p%2F:ss@100%#?");
    QUrl source("https://example.org/feed");
    source.setUserInfo(CredentialScope::encodedUserInfo(username, password), QUrl::StrictMode);
    const QUrl redirected = CredentialScope::redirectTarget(source, QUrl("#section"));
    for (const QUrl &url : {source, redirected}) {
      QCOMPARE(url.userName(QUrl::FullyDecoded), username);
      QCOMPARE(url.password(QUrl::FullyDecoded), password);
    }
  }

  void redirectCredentialScope()
  {
    const QUrl source("https://alice:secret@example.org/feed?account=one");
    QCOMPARE(CredentialScope::redirectTarget(source, QUrl("#section")).userInfo(), source.userInfo());
    for (const QUrl &target : {QUrl("/other"), QUrl("?account=two"),
                              QUrl("https://example.org:8443/feed?account=one"),
                              QUrl("https://other.org/feed"),
                              QUrl("https://mallory:injected@example.org/other")})
      QVERIFY(CredentialScope::redirectTarget(source, target).userInfo().isEmpty());
    QCOMPARE(CredentialScope::redirectTarget(source,
             QUrl("https://mallory:injected@example.org/feed?account=one")).userInfo(), source.userInfo());
  }

  void normalization_data()
  {
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("expected");
    QTest::newRow("bare") << "example.org/rss" << "https://example.org/rss";
    QTest::newRow("wrapper") << "feed://example.org/rss" << "https://example.org/rss";
    QTest::newRow("wrapped-http") << "feed:http://example.org/rss" << "http://example.org/rss";
    QTest::newRow("wrapped-https") << "FEED:https://example.org/rss" << "https://example.org/rss";
    QTest::newRow("query-not-scheme") << "feed:http://example.org/rss?next=https://other.org" << "http://example.org/rss?next=https://other.org";
    QTest::newRow("port") << "localhost:8080/rss" << "https://localhost:8080/rss";
    QTest::newRow("relative-scheme") << "//example.org/rss" << "https://example.org/rss";
    QTest::newRow("local") << "file:///tmp/feed.xml" << "file:///tmp/feed.xml";
    QTest::newRow("explicit-http") << "http://example.org/rss" << "http://example.org/rss";
  }
  void normalization()
  {
    QFETCH(QString, input);
    QFETCH(QString, expected);
    const QUrl result = FeedUrl::normalize(input);
    QCOMPARE(result, QUrl(expected));
    QVERIFY(NetworkPolicy::isRequestUrl(result));
  }
  void upgradeAndIdentity()
  {
    QCOMPARE(FeedUrl::identity(FeedUrl::normalize("https://Example.COM/Rss?User=Me")),
             FeedUrl::identity(FeedUrl::normalize("https://example.com/Rss?User=Me")));
    QCOMPARE(FeedUrl::upgrade(QUrl("http://example.org:80/rss?a=%2F&b=2")),
             QUrl("https://example.org/rss?a=%2F&b=2"));
    QCOMPARE(FeedUrl::upgrade(QUrl("http://example.org:8080/rss")).port(), 8080);
    QCOMPARE(FeedUrl::identity(QUrl("http://example.org:80/rss")),
             FeedUrl::identity(QUrl("https://example.org:443/rss")));
    QVERIFY(FeedUrl::identity(QUrl("https://example.org/A")) !=
            FeedUrl::identity(QUrl("https://example.org/a")));
    QVERIFY(FeedUrl::identity(QUrl("https://example.org/rss?user=one")) !=
            FeedUrl::identity(QUrl("https://example.org/rss?user=two")));
    QVERIFY(!NetworkPolicy::isRequestUrl(FeedUrl::normalize("https://")));
    QVERIFY(!NetworkPolicy::isRequestUrl(FeedUrl::normalize("")));
    QVERIFY(!NetworkPolicy::isRequestUrl(FeedUrl::normalize("ftp://example.org/rss")));
  }
  void opmlEncoding()
  {
    const QByteArray bytes = "<?xml version='1.0' encoding='windows-1251'?>"
        "<opml><body><![CDATA[A & B<br>]]><outline text='\xCF\xF0\xE8\xEC\xE5\xF0 & Co'/>"
        "</body></opml>";
    const QString data = OpmlInput::prepare(bytes);
    QCOMPARE(OpmlInput::prepare(" \t\r\n" + bytes), data);
    const QString spaced = OpmlInput::prepare("  \n<?xml version='1.0'?><opml><body/></opml>");
    QCOMPARE(spaced, QStringLiteral("<?xml version='1.0'?><opml><body/></opml>"));
    QVERIFY(data.contains(QString::fromUtf8("Пример &amp; Co")));
    QVERIFY(data.contains("<![CDATA[A & B<br>]]>"));
    int count = 0;
    QString error;
    QVERIFY2(OpmlInput::inspect(data, count, error), qPrintable(error));

    const QString valid = QString::fromUtf8("<opml><!-- & --><body>Пример</body></opml>");
    QByteArray utf16("\xff\xfe", 2);
    for (QChar ch : valid) {
      utf16.append(char(ch.unicode() & 255));
      utf16.append(char(ch.unicode() >> 8));
    }
    QCOMPARE(OpmlInput::prepare(utf16), valid);
  }

  void nestedOpmlFeeds()
  {
    const QString connection = QStringLiteral("opml-import-test");
    const auto cleanup = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
    auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
    db.setDatabaseName(":memory:");
    QVERIFY2(db.open(), qPrintable(db.lastError().text()));
    QSqlQuery q(db);
    QVERIFY(q.exec("CREATE TABLE feeds(id INTEGER PRIMARY KEY, text, title, description, "
                   "xmlUrl, htmlUrl, created, f_Expanded, parentId, rowToParent)"));
    QVERIFY(q.exec("INSERT INTO feeds(text, xmlUrl, parentId, rowToParent) "
                   "VALUES('Existing','https://example.org/old',0,0)"));

    const QString data = QStringLiteral(
        "<opml><body>"
        "<outline text='A' xmlUrl='https://example.org/a'>"
          "<outline text='B' xmlUrl='https://example.org/b'/>"
          "<outline text='Folder'>"
            "<outline xmlUrl='http://example.org/old'>"
              "<outline title='C' xmlUrl='http://example.org/c'/>"
            "</outline>"
            "<outline xmlUrl='https://example.org/a'>"
              "<outline text='D' xmlUrl='https://example.org/d'/>"
            "</outline>"
            "<outline text='E' xmlUrl='https://example.org/e'/>"
          "</outline>"
        "</outline>"
        "<outline text='F' xmlUrl='https://example.org/f'/>"
        "</body></opml>");
    int httpCount = 0;
    QString error;
    QVERIFY2(OpmlInput::inspect(data, httpCount, error), qPrintable(error));
    OpmlInput::ImportResult result;
    QVERIFY(db.transaction());
    QVERIFY2(OpmlInput::insertOutlines(q, data, true, result, error),
             qPrintable(error + q.lastError().text()));
    QVERIFY(db.commit());
    QCOMPARE(result.folders, 1);
    QCOMPARE(result.duplicates, 2);
    QCOMPARE(result.feeds.size(), 6);
    QCOMPARE(result.feeds.at(2).url, QString("https://example.org/c"));
    QVERIFY(q.exec("SELECT id FROM feeds WHERE xmlUrl='https://example.org/c'"));
    QVERIFY(q.next());
    QCOMPARE(result.feeds.at(2).id, q.value(0).toInt());
    q.finish();

    // Include every row so a child hidden under any feed fails the comparison.
    QVERIFY(q.exec("SELECT f.text, coalesce(p.text, 'root'), f.rowToParent FROM feeds f "
                   "LEFT JOIN feeds p ON p.id=f.parentId ORDER BY f.parentId, f.rowToParent"));
    QStringList rows;
    while (q.next())
      rows << QString("%1/%2:%3").arg(q.value(1).toString(), q.value(0).toString(),
                                      q.value(2).toString());
    QCOMPARE(rows, QStringList({"root/Existing:0", "root/A:1", "root/B:2", "root/Folder:3",
                                "root/F:4", "Folder/C:0", "Folder/D:1", "Folder/E:2"}));
  }

  void repeatedOpmlFolders()
  {
    const QString connection = QStringLiteral("opml-folder-test");
    const auto cleanup = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
    auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
    db.setDatabaseName(":memory:");
    QVERIFY2(db.open(), qPrintable(db.lastError().text()));
    QSqlQuery q(db);
    QVERIFY(q.exec("CREATE TABLE feeds(id INTEGER PRIMARY KEY, text, title, description, "
                   "xmlUrl, htmlUrl, created, f_Expanded, parentId, rowToParent)"));
    // IDs deliberately disagree with sibling order. Manual folders may use NULL.
    QVERIFY(q.exec("INSERT INTO feeds(id,text,xmlUrl,parentId,rowToParent) VALUES "
                   "(10,'News','',0,1),(20,'News',NULL,0,0),(21,'Local','',20,0),"
                   "(22,'Old','https://example.org/old',0,2)"));
    const QString data = QStringLiteral(
        "<opml><body>"
        "<outline text='News'><outline text='Local'>"
          "<outline xmlUrl='https://EXAMPLE.org/old'/><outline xmlUrl='https://example.org/a'/>"
        "</outline></outline>"
        "<outline title='News'><outline text='Local'><outline xmlUrl='https://example.org/b'/>"
        "</outline></outline>"
        "<outline text='News'/><outline text='news'/>"
        "</body></opml>");
    QString error;
    for (int pass = 0; pass < 2; ++pass) {
      OpmlInput::ImportResult result;
      QVERIFY(db.transaction());
      QVERIFY2(OpmlInput::insertOutlines(q, data, true, result, error),
               qPrintable(error + q.lastError().text()));
      QVERIFY(db.commit());
      QCOMPARE(result.folders, pass ? 0 : 3);
      QCOMPARE(result.duplicates, pass ? 3 : 1);
      QCOMPARE(result.feeds.size(), pass ? 0 : 2);
      QVERIFY(q.exec("SELECT f.parentId, p.parentId FROM feeds f LEFT JOIN feeds p "
                     "ON p.id=f.parentId WHERE f.xmlUrl!='' ORDER BY f.xmlUrl"));
      QVERIFY(q.next());
      QCOMPARE(q.value(0).toInt(), 21);
      QVERIFY(q.next());
      QCOMPARE(q.value(1).toInt(), 10);
      QVERIFY(q.next());
      QCOMPARE(q.value(0).toInt(), 0); // The pre-existing subscription stays at root.
      QVERIFY(!q.next());
      q.finish();
      QVERIFY(q.exec("SELECT text FROM feeds WHERE parentId=0 ORDER BY rowToParent"));
      QStringList names;
      while (q.next()) names << q.value(0).toString();
      QCOMPARE(names, QStringList({"News", "News", "Old", "News", "news"}));
      q.finish();
    }
  }

  void opmlPreflight()
  {
    int count = -1;
    QString error;
    const QString data = OpmlInput::prepare(
        "<opml><body><outline text='Folder'><outline xmlUrl='feed:http://example.org/rss?a=1&b=2'/>"
        "<outline xmlUrl='https://example.net/rss'/><outline xmlUrl='feed://example.com/rss'/>"
        "</outline></body></opml>");
    QVERIFY(OpmlInput::inspect(data, count, error));
    QCOMPARE(count, 1);
    QVERIFY(!OpmlInput::inspect("<opml><body><outline", count, error));
    QVERIFY(!OpmlInput::inspect("<rss/>", count, error));
    QVERIFY(!OpmlInput::inspect("<opml><outline xmlUrl='javascript:alert(1)'/></opml>", count, error));
  }
};
QTEST_GUILESS_MAIN(FeedUrlTest)
#include "test_feedurl.moc"
