// SPDX-License-Identifier: GPL-3.0-or-later
#include "feeds/feeddiscovery.h"
#include "feeds/update/requestfeed.h"
#include <QLabel>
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
