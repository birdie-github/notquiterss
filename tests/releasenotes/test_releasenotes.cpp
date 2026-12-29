// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/releasenotes.h"
#include <QTextBlock>
#include <QtTest>

class ReleaseNotesTest : public QObject
{
  Q_OBJECT
private slots:
  void render()
  {
    const QUrl base("https://github.com/example/reader/blob/v1.0.0/CHANGELOG.md");
    const QString markdown = QStringLiteral(
        "### Changes\n\n* **Read** [more](README.md#privacy)\n"
        "* [Guide](docs/guide.md) and [site](https://example.org/)\n\n"
        "[local](file:///tmp/file) [private](https://user@example.org/)\n\n"
        "![caption](https://example.org/a.png) ![](file:///tmp/photo.png)\n\n"
        "<img src=\"file:///tmp/embedded.png\">");
    ReleaseNotes notes(markdown, base, nullptr);
#if QT_CONFIG(textmarkdownreader)
    QCOMPARE(notes.begin().blockFormat().headingLevel(), 3);
    QVERIFY(notes.toPlainText().contains("caption"));
    QVERIFY(!notes.toPlainText().contains("**Read**"));
    QStringList links;
    for (auto block = notes.begin(); block.isValid(); block = block.next()) {
      for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto format = it.fragment().charFormat();
        QVERIFY(!format.isImageFormat());
        if (format.isAnchor()) links.append(format.anchorHref());
      }
    }
    const QStringList expected = {
      "https://github.com/example/reader/blob/v1.0.0/README.md#privacy",
      "https://github.com/example/reader/blob/v1.0.0/docs/guide.md",
      "https://example.org/"
    };
    QCOMPARE(links, expected);
#else
    QCOMPARE(notes.toPlainText(), markdown);
#endif
  }
};
QTEST_MAIN(ReleaseNotesTest)
#include "test_releasenotes.moc"
