// SPDX-License-Identifier: GPL-3.0-or-later
#include "feeds/feeddiscovery.h"
#include "feeds/update/requestfeed.h"
#include "network/networkpolicy.h"
#include "network/credentialscope.h"
#include <QLabel>
#include <QMessageBox>
#include <QAbstractButton>
#include <QTreeWidget>
#include <QtTest>

class DiscoveryTest : public QObject
{
  Q_OBJECT
  const QUrl page{"https://example.org/"};
  static constexpr int scan = RequestFeed::FirstProbe;

  static bool shows(FeedDiscovery &dialog, const QString &text)
  {
    for (auto *label : dialog.findChildren<QLabel *>())
      if (label->text().contains(text)) return true;
    return false;
  }

private slots:
  void wwwRedirects()
  {
    const QUrl www("https://www.example.org:443/rss/");
    QVERIFY(NetworkPolicy::isHttpsWwwAlias(page, www));
    QVERIFY(NetworkPolicy::isHttpsWwwAlias(www, page));
    QVERIFY(NetworkPolicy::isHttpsWwwAlias(QUrl("https://example.org:8443/"),
                                          QUrl("https://www.example.org:8443/rss")));
    QVERIFY(!NetworkPolicy::isHttpsWwwAlias(page, QUrl("https://www.example.org:8443/")));
    QVERIFY(!NetworkPolicy::isHttpsWwwAlias(page, QUrl("http://www.example.org:443/")));
    QVERIFY(!NetworkPolicy::isHttpsWwwAlias(page, QUrl("https://news.example.org/")));
    QVERIFY(!NetworkPolicy::isHttpsWwwAlias(page, QUrl("https://www.example.org.evil.test/")));
    QVERIFY(!NetworkPolicy::isHttpsWwwAlias(www, QUrl("https://www.www.example.org/")));

    QNetworkRequest request(CredentialScope::redirectTarget(
        QUrl("https://user:secret@example.org/"), QUrl("https://other:secret@www.example.org/rss")));
    NetworkPolicy::suppressRedirectCredentials(request);
    QVERIFY(request.url().userInfo().isEmpty());
    QVERIFY(request.attribute(NetworkPolicy::SuppressServerAuthentication).toBool());
    for (auto attr : {QNetworkRequest::AuthenticationReuseAttribute,
                      QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::CookieSaveControlAttribute})
      QCOMPARE(request.attribute(attr).toInt(), int(QNetworkRequest::Manual));
  }

  void confirmationPorts()
  {
    const QByteArray html =
        "<html><a href='https://other.test:443/rss'>RSS</a>"
        "<a href='https://other.test:8443/rss'>RSS</a></html>";
    FeedDiscovery dialog(html, {}, page, page, scan, {}, false, nullptr);
    QString question;
    QTimer timer;
    connect(&timer, &QTimer::timeout, &dialog, [&] {
      if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
        question = box->text();
        box->button(QMessageBox::No)->click();
      }
    });
    timer.start(10);
    QSignalSpy requests(&dialog, &FeedDiscovery::requestUrl);
    dialog.show();
    QTRY_COMPARE(requests.size(), 1);
    QVERIFY(question.contains("https://other.test\n"));
    QVERIFY(!question.contains(":443"));
    QVERIFY(question.contains("https://other.test:8443"));
    QCOMPARE(requests.first().at(1).toString(), QString("https://example.org/rss"));
  }

  void publicXmlAfterChallenges()
  {
    FeedDiscovery dialog({}, {}, page, page, scan, {}, true, nullptr);
    QSignalSpy requests(&dialog, &FeedDiscovery::requestUrl);
    dialog.show();
    const QStringList paths = {"/rss", "/feed", "/feeds", "/atom", "/rss.xml", "/feed.xml",
                               "/atom.xml", "/index.xml", "/rss/", "/feed/"};
    for (const QString &path : paths) {
      QTRY_COMPARE(requests.size(), 1);
      const QString url = requests.takeFirst().at(1).toString();
      QCOMPARE(url, page.resolved(QUrl(path)).toString());
      if (path == "/feed.xml")
        dialog.received(0, scan, url, {}, "<rss><channel><title>News</title></channel></rss>",
                        {}, {}, QUrl(url), "application/rss+xml", {});
      else
        dialog.received(RequestFeed::BrowserVerification, scan, url, {}, {}, {}, {}, {}, {}, "bot/captcha");
    }
    QVERIFY(shows(dialog, "Some pages require browser verification"));
    auto *tree = dialog.findChild<QTreeWidget *>();
    QCOMPARE(tree->topLevelItemCount(), 1);
    QCOMPARE(tree->topLevelItem(0)->text(1), QString("https://example.org/feed.xml"));
  }

  void publicDirectory()
  {
    FeedDiscovery dialog({}, {}, page, page, scan, {}, true, nullptr);
    QSignalSpy requests(&dialog, &FeedDiscovery::requestUrl);
    dialog.show();
    QTRY_COMPARE(requests.size(), 1);
    const QString directory = requests.takeFirst().at(1).toString();
    QCOMPARE(directory, QString("https://example.org/rss"));
    const QByteArray html =
        "<html><head><link rel='alternate' type='application/rss+xml' href='https://other.org/feed'>"
        "<link rel='alternate' type='application/rss+xml' href='/news' title='Site News'>"
        "</head><body><a href='/untrusted-rss'>RSS</a></body></html>";
    dialog.received(0, scan, directory, {}, html, {}, {}, QUrl(directory), "text/html", {});
    QTRY_COMPARE(requests.size(), 1);
    const QString news = requests.takeFirst().at(1).toString();
    QCOMPARE(news, QString("https://example.org/news"));
    dialog.received(0, scan, news, {}, "<rss><channel><title>Site</title></channel></rss>",
                    {}, {}, QUrl(news), "application/rss+xml", {});
    for (int i = 0; i < 9; ++i) {
      QTRY_COMPARE(requests.size(), 1);
      const QString url = requests.takeFirst().at(1).toString();
      QVERIFY(url.startsWith("https://example.org/"));
      QVERIFY(!url.contains("untrusted"));
      dialog.received(RequestFeed::BrowserVerification, scan, url, {}, {}, {}, {}, {}, {}, "bot/captcha");
    }
    QVERIFY(shows(dialog, "Some pages require browser verification"));
    auto *tree = dialog.findChild<QTreeWidget *>();
    QCOMPARE(tree->topLevelItemCount(), 1);
    QCOMPARE(tree->topLevelItem(0)->text(0), QString("Site News"));
    tree->topLevelItem(0)->setCheckState(0, Qt::Checked);
    QCOMPARE(dialog.selection(), QStringList{news});
  }

  void iconDirectory()
  {
    FeedDiscovery dialog("<a href='/info/about_rss.html'><img src='rss.gif'></a>",
                         {}, page, page, scan, {}, false, nullptr);
    QSignalSpy requests(&dialog, &FeedDiscovery::requestUrl);
    dialog.show();
    QTRY_COMPARE(requests.size(), 1);
    const QString directory = requests.takeFirst().at(1).toString();
    QCOMPARE(directory, QString("https://example.org/info/about_rss.html"));

    // ASCII.jp links to eight feeds via icons without text or alt attributes.
    QByteArray html = "<a href='https://other.test/rss.xml'>RSS</a>"
                      "<a href='/help?file=/rss.xml'><img alt='RSS'></a>"
                      "<a href='/guide.html'>RSS</a>";
    const QStringList paths = {"/rss.xml", "/biz/rss.xml", "/tech/rss.xml", "/web/rss.xml",
                               "/digital/rss.xml", "/mac/rss.xml", "/hobby/rss.xml", "/pc/rss.xml"};
    for (const auto &path : paths)
      html += "<a href='" + path.toUtf8() + "'><img src='/img/ico_feed24.gif'></a>";
    html += "<a href='/extra/feed/'>RSS</a>";
    dialog.received(0, scan, directory, {}, html, {}, {}, QUrl(directory), "text/html", {});
    for (const auto &path : paths) {
      QTRY_COMPARE(requests.size(), 1);
      const QString url = requests.takeFirst().at(1).toString();
      QCOMPARE(url, page.resolved(QUrl(path)).toString());
      dialog.received(0, scan, url, {}, "<rss><channel><title>News</title></channel></rss>",
                      {}, {}, QUrl(url), "application/rss+xml", {});
    }
    QCOMPARE(dialog.findChild<QTreeWidget *>()->topLevelItemCount(), 8);
    QTRY_COMPARE(requests.size(), 1);
    QCOMPARE(requests.first().at(1).toString(), QString("https://example.org/rss"));
  }

  void directoryAnchorsRequireFeeds()
  {
    FeedDiscovery dialog("<a href='/rss.html'>RSS</a>", {}, page, page, scan, {}, false, nullptr);
    QSignalSpy requests(&dialog, &FeedDiscovery::requestUrl);
    dialog.show();
    QTRY_COMPARE(requests.size(), 1);
    const QString directory = requests.takeFirst().at(1).toString();
    dialog.received(0, scan, directory, {}, "<a href='news.atom#top'>RSS</a><a href='news.atom'>Atom</a>",
                    {}, {}, QUrl(directory), "text/html", {});
    QTRY_COMPARE(requests.size(), 1);
    const QString candidate = requests.takeFirst().at(1).toString();
    QCOMPARE(candidate, QString("https://example.org/news.atom"));
    dialog.received(0, scan, candidate, {}, "<a href='/nested/rss.xml'>RSS</a>",
                    {}, {}, QUrl(candidate), "text/html", {});
    QTRY_COMPARE(requests.size(), 1);
    QCOMPARE(requests.first().at(1).toString(), QString("https://example.org/rss"));
    QCOMPARE(dialog.findChild<QTreeWidget *>()->topLevelItemCount(), 0);
  }

  void ordinaryHtmlAndRateLimit()
  {
    const QByteArray html = "<html><title>Not found</title></html>";
    FeedDiscovery dialog(html, {}, page, page, scan, {}, false, nullptr);
    QSignalSpy requests(&dialog, &FeedDiscovery::requestUrl);
    dialog.show();
    for (int i = 0; i < 10; ++i) {
      QTRY_COMPARE(requests.size(), 1);
      const QString url = requests.takeFirst().at(1).toString();
      dialog.received(0, scan, url, {}, html, {}, {}, QUrl(url), "text/html", {});
    }
    QTRY_COMPARE(requests.size(), 1);
    const QString url = requests.takeFirst().at(1).toString();
    QCOMPARE(url, QString("https://example.org/feeds/"));
    dialog.received(RequestFeed::RateLimited, scan, url, {}, {}, {}, {}, {}, {}, {});
    QVERIFY(shows(dialog, "limiting requests"));
  }
};

QTEST_MAIN(DiscoveryTest)
#include "test_feeddiscovery.moc"
