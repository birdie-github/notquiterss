// SPDX-License-Identifier: GPL-3.0-or-later
#include "feeds/update/feedxml.h"
#include "feeds/update/feedhtml.h"
#include <QtTest>

class FeedXmlTest : public QObject
{
  Q_OBJECT
private slots:
  void contentLanguage()
  {
    QDomDocument doc;
    QString error;
    int line, column;
    const auto check = [&](const QString &xml, const QString &expected) {
      QVERIFY(FeedXml::parse(doc, xml, error, line, column));
      QCOMPARE(FeedXml::language(doc), expected);
    };
    check("<feed xml:lang='ja-JP'><entry xml:lang='en'/></feed>", "ja-JP");
    check("<rss><channel><language> zh-CN </language></channel></rss>", "zh-CN");
    check("<rss><channel><dc:language>de</dc:language></channel></rss>", "de");
    check("<rss xml:lang='fr'><channel/></rss>", "fr");
    check("<feed><entry xml:lang='en'/></feed>", "");
  }

  void webPageResponses()
  {
    QVERIFY(FeedHtml::isWebPage(" <?xml version='1.0'?>\n<!-- a -->\n<!DOCTYPE HTML>"));
    QVERIFY(FeedHtml::isWebPage("<HtMl lang='en'><title>Moved"));
    QVERIFY(FeedHtml::isWebPage("<head>"));
    QVERIFY(FeedHtml::isWebPage("<body>"));
    QVERIFY(!FeedHtml::isWebPage("<rss><description><html>"));
    QVERIFY(!FeedHtml::isWebPage("<header>"));
    QVERIFY(!FeedHtml::isWebPage("<!-- <html> --> <feed>"));
  }

  void workerHtml()
  {
    QCOMPARE(FeedHtml::plainText("  plain   text  "), QString("plain text"));
    QCOMPARE(FeedHtml::plainText("<p>in<b>line</b><br>two</p><p>three</p>"),
             QString("inline two three"));
    QCOMPARE(FeedHtml::plainText("<style>hidden</style><a href='x'>A&nbsp;&amp; B</a>"
                                 "<script>hidden</script>"), QString("A & B"));
    QCOMPARE(FeedHtml::plainText("&lt;b&gt; &#x41; &#66;"), QString("<b> A B"));
    QCOMPARE(FeedHtml::decodeHref(" /a  b<x>?a=1&amp;b=2&#38;c=&amp;copy; "),
             QString("/a  b<x>?a=1&b=2&c=&copy;"));
  }

  void browserVerification()
  {
    const QString page = "<html><title>Site</title><h1>Automated BOT check in progress</h1>"
                         "<div id='drag-captcha'></div><script>token='%1'</script></html>";
    const QString key = FeedHtml::verificationKey(page.arg("abc"));
    QVERIFY(!key.isEmpty());
    QCOMPARE(FeedHtml::verificationKey(page.arg("xyz")), key);
    QVERIFY(!FeedHtml::verificationKey("<html><title>Verify you are human</title>"
                                      "<form id='challenge-form'></form></html>").isEmpty());
    QVERIFY(FeedHtml::verificationKey("<html><title>Bot verification</title></html>").isEmpty());
    QVERIFY(FeedHtml::verificationKey("<html><h1>News</h1><div class='g-recaptcha'></div></html>").isEmpty());
    QVERIFY(FeedHtml::verificationKey("<html><script>var s='<h1>Bot check</h1>';</script>"
                                     "<div id='captcha'></div></html>").isEmpty());
    QVERIFY(FeedHtml::verificationKey("<rss><description>" + page + "</description></rss>").isEmpty());
  }

  void crossFeedArticleLinks()
  {
    const QString feed = "https://example.org/feed";
    const QString home = "https://example.org";
    QVERIFY(!FeedXml::isArticleLink({}, feed, home));
    QVERIFY(!FeedXml::isArticleLink("/relative", feed, home));
    QVERIFY(!FeedXml::isArticleLink(feed, feed, home));
    QVERIFY(!FeedXml::isArticleLink(home + "/#top", feed, home));
    QVERIFY(!FeedXml::isArticleLink(feed + "/", feed, home));
    QVERIFY(!FeedXml::isArticleLink("https://example.org:443/", feed, home));
    QVERIFY(FeedXml::isArticleLink(home + "/?story=5", feed, home));
    QVERIFY(FeedXml::isArticleLink(home + "/story", feed, home));
  }

  void feedLinks()
  {
    const QUrl base("https://intranet:8443/news/feed.xml");
    QCOMPARE(FeedXml::resolveLink(base, " article/1 "), QString("https://intranet:8443/news/article/1"));
    QCOMPARE(FeedXml::resolveLink(base, "../post"), QString("https://intranet:8443/post"));
    QCOMPARE(FeedXml::resolveLink(base, "/post"), QString("https://intranet:8443/post"));
    QCOMPARE(FeedXml::resolveLink(base, "//cdn/post"), QString("https://cdn/post"));
    QVERIFY(FeedXml::resolveLink(base, "  ").isEmpty());

    QDomDocument doc;
    QString error;
    int line, column;
    const QByteArray input("<feed xml:base='../site/'><entry xml:base='posts/'>"
                           "<link xml:base='en/' href='1?a=1&amp;copy;=2'/></entry></feed>");
    QVERIFY2(FeedXml::parse(doc, input, error, line, column), qPrintable(error));
    const auto feed = doc.documentElement();
    const auto entry = feed.firstChildElement("entry");
    const auto link = entry.firstChildElement("link");
    const QUrl entryBase = FeedXml::xmlBase(FeedXml::xmlBase(base, feed), entry);
    QCOMPARE(FeedXml::resolveLink(FeedXml::xmlBase(entryBase, link), link.attribute("href")),
             QString("https://intranet:8443/site/posts/en/1?a=1&copy;=2"));
  }

  void atomText_data()
  {
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QString>("expected");
    QTest::newRow("default text") << QByteArray("<content>Use &lt;b&gt;bold&lt;/b&gt; literally.</content>")
        << QString("Use &lt;b&gt;bold&lt;/b&gt; literally.");
    QTest::newRow("explicit text") << QByteArray("<content type='text'>&lt;img src='https://example.org/x.png'/&gt;</content>")
        << QString("&lt;img src='https://example.org/x.png'/&gt;");
    QTest::newRow("plain summary") << QByteArray("<summary>&lt;a href='https://example.org/'&gt;literal&lt;/a&gt;</summary>")
        << QString("&lt;a href='https://example.org/'&gt;literal&lt;/a&gt;");
    QTest::newRow("title") << QByteArray("<title type='text'>Literal &lt;b&gt;title&lt;/b&gt;</title>")
        << QString("Literal &lt;b&gt;title&lt;/b&gt;");
    QTest::newRow("plain MIME") << QByteArray("<content type='text/plain'>&lt;b&gt;text&lt;/b&gt;</content>")
        << QString("&lt;b&gt;text&lt;/b&gt;");
    QTest::newRow("unknown type") << QByteArray("<content type='unknown'>&lt;b&gt;text&lt;/b&gt;</content>")
        << QString("&lt;b&gt;text&lt;/b&gt;");
    QTest::newRow("escape once") << QByteArray("<content>&amp;lt;b&amp;gt; &amp; text</content>")
        << QString("&amp;lt;b&amp;gt; &amp; text");
    QTest::newRow("line breaks") << QByteArray("<content><![CDATA[one\r\ntwo\rthree\nfour]]></content>")
        << QString("one<br/>two<br/>three<br/>four");
    QTest::newRow("HTML") << QByteArray("<content type='html'>&lt;b&gt;bold&lt;/b&gt;</content>")
        << QString("<b>bold</b>");
    QTest::newRow("HTML summary") << QByteArray("<summary type='html'><![CDATA[<img src='https://example.org/x.png'/>]]></summary>")
        << QString("<img src='https://example.org/x.png'/>");
    QTest::newRow("HTML MIME") << QByteArray("<content type='text/html; charset=UTF-8'>&lt;b&gt;bold&lt;/b&gt;</content>")
        << QString("<b>bold</b>");
    QTest::newRow("empty") << QByteArray("<content/>") << QString();
  }
  void atomText()
  {
    QFETCH(QByteArray, input);
    QFETCH(QString, expected);
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY2(FeedXml::parse(doc, input, error, line, column), qPrintable(error));
    QCOMPARE(FeedXml::atomText(doc.documentElement()), expected);
  }

  void atomXhtml_data()
  {
    QTest::addColumn<QString>("name");
    QTest::newRow("content") << QString("content");
    QTest::newRow("summary") << QString("summary");
  }
  void atomXhtml()
  {
    QFETCH(QString, name);
    const QString input = "<" + name + " type='xhtml'><div xmlns='http://www.w3.org/1999/xhtml'>"
        "<p>Words <b>bold</b></p><img src='https://example.org/x.png'/></div></" + name + ">";
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY2(FeedXml::parse(doc, input, error, line, column), qPrintable(error));
    const QString markup = FeedXml::atomText(doc.documentElement());
    QVERIFY(markup.contains("<b>bold</b>"));
    QVERIFY(markup.contains("<img"));
    QVERIFY(!markup.contains("<" + name));
    QVERIFY(!markup.contains("&lt;img"));
  }

  void atomEmptyContentUsesSummary()
  {
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY(FeedXml::parse(doc, QByteArray("<entry><content/><summary>fallback &lt;b&gt;text&lt;/b&gt;</summary></entry>"),
                           error, line, column));
    const auto entry = doc.documentElement();
    const QString content = FeedXml::atomText(entry.namedItem("content").toElement());
    const QString summary = FeedXml::atomText(entry.namedItem("summary").toElement());
    QVERIFY(content.isEmpty());
    QCOMPARE(summary, QString("fallback &lt;b&gt;text&lt;/b&gt;"));
    QVERIFY(FeedXml::atomText(QDomElement()).isEmpty());
  }

  void validDocumentIsNotTruncated()
  {
    const QByteArray input = "<rss><channel><item><description><![CDATA["
                             "Closing examples: </rss> </feed> </rdf:RDF>."
                             "]]></description></item>"
                             "<!-- An example </rss> in a comment -->"
                             "<item><title>Second article</title></item></channel></rss>"
                             "<!-- A valid trailing comment -->";
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY2(FeedXml::parse(doc, input, error, line, column), qPrintable(error));
    QCOMPARE(doc.elementsByTagName("item").count(), 2);
    QCOMPARE(doc.elementsByTagName("description").at(0).toElement().text(),
             QString("Closing examples: </rss> </feed> </rdf:RDF>."));
    // A successful full parse must retain legal material after the root too.
    QVERIFY(doc.lastChild().isComment());
    QCOMPARE(doc.lastChild().nodeValue(), QString(" A valid trailing comment "));
  }

  void trailingGarbage_data()
  {
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QString>("root");
    QTest::newRow("RSS CDATA") << QByteArray(
        "<rss><channel><item><description><![CDATA[Example </rss>]]></description></item>"
        "<item><title>Second</title></item></channel></rss>server garbage") << QString("rss");
    QTest::newRow("Atom comment") << QByteArray(
        "<feed xmlns='http://www.w3.org/2005/Atom'><!-- example </feed> -->"
        "<entry><title>One</title></entry><entry><title>Two</title></entry></feed><html>footer</html>")
        << QString("feed");
    QTest::newRow("RDF prefixes") << QByteArray(
        "<rdf:RDF xmlns:rdf='http://www.w3.org/1999/02/22-rdf-syntax-ns#' "
        "xmlns:dc='http://purl.org/dc/elements/1.1/'>"
        "<item rdf:about='https://example.org/'><dc:creator>Author</dc:creator></item>"
        "</rdf:RDF>junk") << QString("rdf:RDF");
    QTest::newRow("spaced closing tag") << QByteArray("<rss><channel/></rss >junk") << QString("rss");
    QTest::newRow("self closing root") << QByteArray("<feed/>junk") << QString("feed");
  }
  void trailingGarbage()
  {
    QFETCH(QByteArray, input);
    QFETCH(QString, root);
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY2(FeedXml::parse(doc, input, error, line, column), qPrintable(error));
    QCOMPARE(doc.documentElement().tagName(), root);
    QVERIFY(error.isEmpty());
    if (root == "rss" && input.contains("CDATA")) {
      QCOMPARE(doc.elementsByTagName("item").count(), 2);
      QCOMPARE(doc.elementsByTagName("description").at(0).toElement().text(), QString("Example </rss>"));
    } else if (root == "feed" && input.contains("entry")) {
      QCOMPARE(doc.elementsByTagName("entry").count(), 2);
      QCOMPARE(doc.documentElement().attribute("xmlns"), QString("http://www.w3.org/2005/Atom"));
    } else if (root == "rdf:RDF") {
      QCOMPARE(doc.elementsByTagName("dc:creator").at(0).toElement().text(), QString("Author"));
      QCOMPARE(doc.elementsByTagName("item").at(0).toElement().attribute("rdf:about"),
               QString("https://example.org/"));
    }
  }

  void encodingAndDecodedInput()
  {
    const QString xml = QString::fromUtf8("<?xml version='1.0' encoding='UTF-16'?>"
                                         "<feed><entry><title>Пример 😀</title></entry></feed>junk");
    QByteArray utf16("\xff\xfe", 2);
    for (QChar character : xml) {
      utf16.append(char(character.unicode() & 255));
      utf16.append(char(character.unicode() >> 8));
    }
    QDomDocument bytesDoc, textDoc;
    QString error;
    int line = 0, column = 0;
    QVERIFY2(FeedXml::parse(bytesDoc, utf16, error, line, column), qPrintable(error));
    QVERIFY2(FeedXml::parse(textDoc, FeedXml::decode(utf16, QString()), error, line, column),
             qPrintable(error));
    const QString expected = QString::fromUtf8("Пример 😀");
    QCOMPARE(bytesDoc.elementsByTagName("title").at(0).toElement().text(), expected);
    QCOMPARE(textDoc.elementsByTagName("title").at(0).toElement().text(), expected);
  }

  void downloadedFeedEncoding_data()
  {
    QTest::addColumn<QByteArray>("declaration");
    QTest::addColumn<QString>("httpCharset");
    QTest::newRow("charset only") << QByteArray() << QString("windows-1251");
    QTest::newRow("XML declaration takes precedence")
        << QByteArray("<?xml version='1.0' encoding='windows-1251'?>") << QString("UTF-8");
  }

  void downloadedFeedEncoding()
  {
    QFETCH(QByteArray, declaration);
    QFETCH(QString, httpCharset);
    const QByteArray xml = declaration + "<rss><channel><title>"
        "\xCF\xF0\xE8\xEC\xE5\xF0" "</title></channel></rss>";
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY2(FeedXml::parse(doc, FeedXml::decode(xml, httpCharset), error, line, column), qPrintable(error));
    QVERIFY(FeedXml::isFeed(doc));
    QCOMPARE(doc.elementsByTagName("title").at(0).toElement().text(), QString::fromUtf8("Пример"));
  }

  void repairOnlyMalformedMarkup()
  {
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    const QString literal = QStringLiteral("<![CDATA[A & B<br>]]>");
    const QString valid = "<rss>" + literal + "<br>paired</br></rss>";
    QVERIFY(FeedXml::parse(doc, valid, error, line, column));
    QCOMPARE(doc.documentElement().text(), QString("A & B<br>paired"));

    const QString padded = "  <?xml version='1.0'?>" + valid;
    QVERIFY2(FeedXml::parse(doc, padded, error, line, column), qPrintable(error));
    QCOMPARE(doc.documentElement().text(), QString("A & B<br>paired"));

    const QString broken = "<rss><!-- & <br> --><?test & <br>?>" + literal +
        "<title>R&D &amp; &#65;<br>end</title></rss>";
    QVERIFY2(FeedXml::parse(doc, broken, error, line, column), qPrintable(error));
    QCOMPARE(doc.documentElement().text(), QString("A & B<br>R&D & Aend"));
    QCOMPARE(doc.elementsByTagName("br").count(), 1);
    QVERIFY(doc.toString().contains("<!-- & <br> -->"));
    QVERIFY(doc.toString().contains("<?test & <br>?>"));
  }

  void directArticles_data()
  {
    QTest::addColumn<QByteArray>("xml");
    QTest::newRow("Atom") << QByteArray(
        "<feed><entry id='1'><content><entry/></content></entry><entry id='2'/></feed>");
    QTest::newRow("RSS") << QByteArray(
        "<rss><channel><item id='1'><description><item/></description></item>"
        "<item id='2'/></channel><item/></rss>");
    QTest::newRow("prefixed RSS") << QByteArray(
        "<rss><rss:channel><rss:item id='1'/><item id='2'/></rss:channel></rss>");
    QTest::newRow("RDF") << QByteArray(
        "<rdf:RDF><channel><item/></channel><item id='1'/><rss:item id='2'/></rdf:RDF>");
  }

  void directArticles()
  {
    QFETCH(QByteArray, xml);
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY2(FeedXml::parse(doc, xml, error, line, column), qPrintable(error));
    const auto articles = FeedXml::articleElements(doc);
    QCOMPARE(articles.size(), 2);
    QCOMPARE(articles.at(0).attribute("id"), QString("1"));
    QCOMPARE(articles.at(1).attribute("id"), QString("2"));
  }

  void structuralLimits()
  {
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    const auto nested = [](int levels) {
      return QStringLiteral("<x>").repeated(levels) + QStringLiteral("</x>").repeated(levels);
    };
    const QString boundary = "<feed>" + nested(127) + "</feed>";
    QVERIFY2(FeedXml::parse(doc, boundary, error, line, column), qPrintable(error));
    QVERIFY2(FeedXml::parse(doc, boundary + "junk", error, line, column), qPrintable(error));
    const QString deep = nested(128) + "</feed>";
    for (const QString &input : QStringList{"<feed>" + deep, "<feed>" + deep + "junk",
                                           "<feed>R&D " + deep, "<feed><br>" + deep}) {
      QVERIFY(!FeedXml::parse(doc, input, error, line, column));
      QVERIFY2(error.contains("128"), qPrintable(error));
      QVERIFY(line > 0);
    }
    const QString wide = "<rss>" + QStringLiteral("<x/>").repeated(250000) + "</rss>";
    QVERIFY(!FeedXml::parse(doc, wide, error, line, column));
    QVERIFY2(error.contains("250000"), qPrintable(error));
  }

  void malformedRootIsNotRecovered_data()
  {
    QTest::addColumn<QByteArray>("input");
    QTest::newRow("mismatched") << QByteArray("<rss><channel></rss>junk");
    QTest::newRow("unfinished CDATA") << QByteArray("<rss><![CDATA[</rss>junk");
    QTest::newRow("unfinished comment") << QByteArray("<feed><!-- </feed>junk");
    QTest::newRow("unfinished root") << QByteArray("<rss><channel/>");
    QTest::newRow("other root") << QByteArray("<html><rss/></html>junk");
  }
  void malformedRootIsNotRecovered()
  {
    QFETCH(QByteArray, input);
    QDomDocument doc;
    QString error;
    int line = 0, column = 0;
    QVERIFY(!FeedXml::parse(doc, input, error, line, column));
    QVERIFY(!error.isEmpty());
    QVERIFY(line > 0);
  }
};
QTEST_GUILESS_MAIN(FeedXmlTest)
#include "test_feedxml.moc"
