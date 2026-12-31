// SPDX-License-Identifier: GPL-3.0-or-later
#include "articles/rendering/articlecontent.h"
#include "sharing/shareservice.h"
#include "common/common.h"
#include <QtTest>
#include <QUrlQuery>

class ArticleContentTest : public QObject
{
  Q_OBJECT
private slots:
  void figureBlocks()
  {
    QSet<QUrl> images;
    const QString html = ArticleContent::sanitize(
        "Before<figure>Photo<figcaption>Caption</figcaption></figure>After",
        QUrl(), QString(), false, &images);
    QVERIFY(html.contains("<div>Photo<div>Caption</div></div>"));
  }

  void lazyImages()
  {
    const QUrl base("https://example.org/news/");
    QSet<QUrl> images;
    const QString html = ArticleContent::sanitize(
        "<img src='blank.gif' data-src=' photo.jpg '><img src='ok.png' data-src='file:///bad'>",
        base, QString(), true, &images);
    QVERIFY(!html.contains("blank.gif"));
    QVERIFY(!html.contains("file:"));
    const QSet<QUrl> expected = {base.resolved(QUrl("photo.jpg")), base.resolved(QUrl("ok.png"))};
    QCOMPARE(images, expected);

    images.clear();
    const QString disabled = ArticleContent::sanitize(
        "<img data-src='photo.jpg' alt='Photo'>", base, QString(), false, &images);
    QVERIFY(images.isEmpty());
    QVERIFY(disabled.contains("Photo"));
  }

  void externalLinks()
  {
    for (const char *link : {"https://example.org/?bcc=test", "mailto:a@example.org",
                             "mailto:a@example.org?CC=b@example.org&subject=Hello%20there",
                             "mailto:?body=Line%201%0D%0ALine%202"})
      QVERIFY2(ArticleContent::isExternalLink(QUrl(link)), link);

    for (const char *link : {"mailto://example.org/path", "mailto:a@example.org#fragment",
                             "mailto:a@example.org?attach=test", "mailto:?Bcc=test",
                             "mailto:?%62cc=test", "mailto:?subject=A&Subject=B",
                             "mailto:?subject=x%0Aheader", "mailto:?cc=x%0Dy",
                             "mailto:a%00b", "mailto:?body=x%00y", "mailto:?body=x;other=y",
                             "mailto:x%3Fother=y", "file:///example", "https://user@example.org/"})
      QVERIFY2(!ArticleContent::isExternalLink(QUrl(link)), link);
  }

  void inlineColorsFollowReaderTheme()
  {
    QSet<QUrl> images;
    const QString html = ArticleContent::sanitize(
        "<span style=\"color:#000; font-weight:bold; background-color:#fff\">Text</span>",
        QUrl(), QString(), false, &images);
    QVERIFY(html.contains("Text"));
    QVERIFY(html.contains("font-weight:bold"));
    QVERIFY(!html.contains("color:", Qt::CaseInsensitive));
  }

  void suggestedFilenames()
  {
    const QString controls = QStringLiteral("\u061c\u200e\u200f\u202a\u202b\u202c\u202d\u202e"
                                            "\u2066\u2067\u2068\u2069");
    QCOMPARE(Common::cleanSuggestedFilename("report_" + controls + "fdp.exe"),
             QString("report_fdp.exe"));
    const QUrl image("https://example.org/photo%E2%80%AEname.png");
    QCOMPARE(Common::cleanSuggestedFilename(QFileInfo(image.fileName()).completeBaseName()),
             QString("photoname"));
    const QString rtl = QStringLiteral("שלום فارسی\u200cعربي.txt");
    QCOMPARE(Common::cleanSuggestedFilename(rtl), rtl);
    QVERIFY(Common::cleanSuggestedFilename(controls + " ... ").isEmpty());
    QVERIFY(Common::isReservedDeviceName(Common::cleanSuggestedFilename("C" + controls + "ON.txt")));
    QCOMPARE(Common::cleanSuggestedFilename(" ../a\\b:c? ."), QString("_a_b_c_"));
  }

  void emailSharing()
  {
    const QUrl mail = ShareServiceLoader::createUrl("mailto:?subject={title}&body={url}",
        "A & B", "https://example.org/?a=1&b=2");
    QVERIFY(ArticleContent::isExternalLink(mail));
    QCOMPARE(QUrlQuery(mail).queryItemValue("body", QUrl::FullyDecoded),
             QString("https://example.org/?a=1&b=2"));
    QVERIFY(ShareServiceLoader::createUrl("mailto:?bcc={title}", "test", "").isEmpty());
  }
};
QTEST_GUILESS_MAIN(ArticleContentTest)
#include "test_articlecontent.moc"
