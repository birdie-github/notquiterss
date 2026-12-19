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
#include "delegatewithoutfocus.h"
#include <QPixmap>
#include <QPixmapCache>
#include <QStyleOptionViewItem>

DelegateWithoutFocus::DelegateWithoutFocus(QObject *parent)
  :QStyledItemDelegate(parent)
{
}

void DelegateWithoutFocus::paint(QPainter *painter,
                                 const QStyleOptionViewItem &option,
                                 const QModelIndex &index) const
{
  QStyleOptionViewItem opt = option;
  opt.state &= ~QStyle::State_HasFocus;
  QStyledItemDelegate::paint(painter,opt,index);
}

void FeedTreeDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const
{
  const QSize target = option->decorationSize;
  QStyledItemDelegate::initStyleOption(option, index);
  if (option->icon.isNull() || target.isEmpty())
    return;

  // Qt uses the native size of pixmap decorations and won't enlarge a
  // small raster icon. Keep the same slot for favicons, labels and SVGs.
  option->decorationSize = target;
  const QSize actual = option->icon.actualSize(target);
  if (actual.width() < target.width() && actual.height() < target.height()) {
    const QPixmap source = option->icon.pixmap(target);
    if (!source.isNull()) {
      // The delegate can receive a new QIcon wrapper for the same source pixmap.
      const qreal dpr = source.devicePixelRatio();
      const QSize pixels = target * dpr;
      const QString key = QStringLiteral("NotQuiteRSS/tree/%1/%2x%3/%4")
          .arg(source.cacheKey()).arg(pixels.width()).arg(pixels.height()).arg(dpr, 0, 'g', 17);
      QPixmap scaled;
      if (!QPixmapCache::find(key, &scaled)) {
        scaled = source.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (scaled.isNull()) return;
        QPixmapCache::insert(key, scaled);
      }
      option->icon = QIcon(scaled);
    }
  }
}
