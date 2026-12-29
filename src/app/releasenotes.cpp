// SPDX-License-Identifier: GPL-3.0-or-later
#include "releasenotes.h"
#include "articles/rendering/articlecontent.h"

#include <QTextBlock>
#include <QTextCursor>
#include <QVector>

ReleaseNotes::ReleaseNotes(const QString &markdown, const QUrl &base, QObject *parent)
  : QTextDocument(parent)
{
  setUndoRedoEnabled(false);
#if QT_CONFIG(textmarkdownreader)
  setMarkdown(markdown, MarkdownFeatures(MarkdownDialectGitHub) | MarkdownNoHTML);

  // Work off-screen before the browser lays out any Markdown images.
  // Editing in reverse keeps the remaining fragment positions valid.
  QVector<QPair<int, int>> ranges;
  for (QTextBlock block = begin(); block.isValid(); block = block.next()) {
    for (auto it = block.begin(); !it.atEnd(); ++it) {
      const auto fragment = it.fragment();
      const auto format = fragment.charFormat();
      if (format.isImageFormat() || format.isAnchor())
        ranges.append(qMakePair(fragment.position(), fragment.length()));
    }
  }

  QTextCursor cursor(this);
  cursor.beginEditBlock();
  for (auto it = ranges.crbegin(); it != ranges.crend(); ++it) {
    cursor.setPosition(it->first);
    cursor.setPosition(it->first + it->second, QTextCursor::KeepAnchor);
    auto format = cursor.charFormat();
    if (format.isImageFormat()) {
      const QString alt = format.stringProperty(QTextFormat::ImageAltText);
      if (alt.isEmpty()) cursor.removeSelectedText();
      else cursor.insertText(alt, QTextCharFormat());
      continue;
    }

    const QUrl href(format.anchorHref());
    const QUrl target = base.resolved(href);
    if (href.isValid() && !href.isEmpty() && ArticleContent::isExternalLink(target)) {
      format.setAnchorHref(target.toString(QUrl::FullyEncoded));
    } else {
      format.setAnchor(false);
      format.clearProperty(QTextFormat::AnchorHref);
      format.clearForeground();
      format.setFontUnderline(false);
    }
    cursor.setCharFormat(format);
  }
  cursor.endEditBlock();
#else
  Q_UNUSED(base);
  setPlainText(markdown);
#endif
}
