/* ============================================================
* QuiteRSS is an open-source cross-platform RSS/Atom news feeds reader
* © 2011-2020 QuiteRSS Project
* © 2026 Artem S. Tashkinov <aros@gmx.com> and ChatGPT
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <https://www.gnu.org/licenses/>.
* ============================================================ */
#ifndef ARTICLECONTENT_H
#define ARTICLECONTENT_H

#include <QString>
#include <QSizeF>
#include <QUrl>
#include <QSet>

namespace ArticleLinks {
enum class Action { Read, Star, Labels, Share, Open, Delete };
QString href(Action action, int id);
bool isAction(const QUrl &url);
bool parseAction(const QUrl &url, Action &action, int &id);
QString anchor(const QString &name);
bool isAnchor(const QUrl &url);
const QString &iconClass();
}

namespace ArticleContent {
QSizeF fitImage(const QSizeF &declared, const QSize &actual);
QUrl resolveArticleUrl(const QUrl &feed, const QUrl &home, const QString &link);
bool isExternalLink(const QUrl &url);
bool isRemoteImage(const QUrl &url);
bool isInlineImage(const QUrl &url);
QString sanitize(const QString &html, const QUrl &baseUrl, const QString &anchorPrefix,
                 bool loadImages, QSet<QUrl> *images);
}
#endif
