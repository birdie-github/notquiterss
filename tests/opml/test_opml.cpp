// SPDX-License-Identifier: GPL-3.0-or-later
#include <QtTest>
#include <QBuffer>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QXmlStreamReader>
#include "feeds/feedsmodel.h"
#include "feeds/opml/opmlexporter.h"

class OpmlTest : public QObject
{
  Q_OBJECT
private slots:
  void exportMetadata()
  {
    auto db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName(":memory:");
    QVERIFY(db.open());
    QSqlQuery q(db);
    QVERIFY(q.exec("CREATE TABLE feeds(id INTEGER PRIMARY KEY, parentId, rowToParent, text, "
                   "title, description, xmlUrl, htmlUrl, updated, status, image, language)"));
    QVERIFY(q.exec("CREATE TABLE feeds_ex(feedId, name, value)"));
    QVERIFY(q.exec("INSERT INTO feeds_ex VALUES(2,'languageOverride','ja')"));
    QVERIFY(q.exec("INSERT INTO feeds(id,parentId,rowToParent,text) VALUES(1,0,0,'Folder')"));
    QVERIFY(q.prepare("INSERT INTO feeds(id,parentId,rowToParent,text,title,description,xmlUrl,htmlUrl) "
                      "VALUES(2,1,0,?,?,?,?,'https://example.org/')"));
    const QString url = QStringLiteral("https://example.org/Rss?a=1&b=2");
    const QString title = QStringLiteral("Publisher & <Company>");
    const QString description = QStringLiteral("First\tline\nSecond \U0001F600");
    q.addBindValue(QStringLiteral("My") + QChar(1) + QStringLiteral("Feed"));
    q.addBindValue(title);
    q.addBindValue(description + QChar(0xffff));
    q.addBindValue(url);
    QVERIFY(q.exec());

    FeedsModel model;
    LanguageFonts::Rules rules;
    const auto installed = LanguageFonts::families();
    QVERIFY(!installed.isEmpty());
    rules["ja"][LanguageFonts::List] = QFont(*installed.cbegin(), 11);
    model.setLanguageRules(rules);
    QCOMPARE(model.languageOverride(2), QString("ja"));
    QVERIFY(model.articleFonts(2));
    model.setLanguageOverrides({2}, {});
    QVERIFY(!model.articleFonts(2));
    const auto language = model.indexSibling(model.indexById(2), "language");
    for (const auto &invalid : {"English", "en-us, en", "   "}) {
      model.setData(language, QString::fromLatin1(invalid));
      QVERIFY(model.subscriptionLanguages().isEmpty());
    }
    model.setData(language, "ja-JP");
    QCOMPARE(model.subscriptionLanguages(), QSet<QString>{"ja-jp"});
    QVERIFY(model.articleFonts(2));
    model.setLanguageOverrides({2}, "default");
    QVERIFY(model.subscriptionLanguages().isEmpty());
    QVERIFY(!model.articleFonts(2));
    model.refresh();
    QVERIFY(model.articleFonts(2));
    QBuffer output;
    QVERIFY(output.open(QIODevice::WriteOnly));
    QString error;
    QVERIFY2(OpmlExporter::write(output, model, &error), qPrintable(error));
    QXmlStreamReader xml(output.data());
    int outlines = 0;
    QString modified;
    while (!xml.atEnd()) {
      xml.readNext();
      if (!xml.isStartElement()) continue;
      if (xml.name() == QLatin1String("dateModified")) {
        modified = xml.readElementText();
        continue;
      }
      if (xml.name() != QLatin1String("outline")) continue;
      const auto attributes = xml.attributes();
      if (++outlines == 1) {
        QCOMPARE(attributes.value("text").toString(), QStringLiteral("Folder"));
        QVERIFY(!attributes.hasAttribute("xmlUrl"));
      } else {
        QCOMPARE(attributes.value("text").toString(), QStringLiteral("My\uFFFDFeed"));
        QCOMPARE(attributes.value("title").toString(), title);
        QCOMPARE(attributes.value("description").toString(), description + QChar(0xfffd));
        QCOMPARE(attributes.value("xmlUrl").toString(), url);
      }
    }
    QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
    QCOMPARE(outlines, 2);
    QVERIFY(QDateTime::fromString(modified, Qt::RFC2822Date).isValid());
    QVERIFY(modified.endsWith("+0000"));
  }
};
QTEST_MAIN(OpmlTest)
#include "test_opml.moc"
