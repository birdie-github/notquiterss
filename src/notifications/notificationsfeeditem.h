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
#ifndef NOTIFICATIONSFEEDITEM_H
#define NOTIFICATIONSFEEDITEM_H

#include <QtWidgets>
#include "widgets/appicon.h"

class FeedItem : public QWidget
{
  Q_OBJECT
public:
  FeedItem(int width, QWidget * parent = nullptr);
  ~FeedItem();

  void setIcon(const QIcon &icon);
  void setTitle(const QString &text, int cntNews);
  void setFontTitle(const QFont &font);
  void setColorText(const QColor &color);

private:
  AppIcon::Label *iconLabel_;
  QLabel *titleLabel_;

};

#endif // NOTIFICATIONSFEEDITEM_H
