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
#include <QWidget>
#include <QPixmap>
#include <QPixmapCache>
#include <QStyleOptionViewItem>

// A QSS item background hides label brushes and can paint twice on Qt 6.
// Let Qt composite over the stripe. A slight blue cast keeps the result
// distinct from the adjacent gray row even on Dark and OLED.
static void tintBackground(QStyleOptionViewItem &option)
{
  QBrush &brush = option.backgroundBrush;
  if (brush.style() == Qt::NoBrush) {
    brush = option.palette.color(QPalette::Base).lightness() < 128
        ? QColor(128, 192, 255, 20) : QColor(0, 64, 128, 20);
  } else if (brush.style() == Qt::SolidPattern && brush.isOpaque()) {
    // Shift a label 1/16 toward white or black without replacing its hue.
    const QColor color = brush.color();
    const int target = color.lightness() < 128 ? 255 : 0;
    const auto tint = [target](int channel) { return (15 * channel + target + 8) / 16; };
    brush = QColor(tint(color.red()), tint(color.green()), tint(color.blue()));
  }
}

DelegateWithoutFocus::DelegateWithoutFocus(QObject *parent)
  :QStyledItemDelegate(parent)
{
}

void DelegateWithoutFocus::initStyleOption(QStyleOptionViewItem *option,
                                            const QModelIndex &index) const
{
  option->state &= ~QStyle::State_HasFocus;
  if (!(option->state & QStyle::State_Selected)) {
    QStyledItemDelegate::initStyleOption(option, index);
    if (tintHoveredRows_ && (option->state & QStyle::State_MouseOver)
        && (option->state & QStyle::State_Enabled))
      tintBackground(*option);
    return;
  }

  // Some styles use Text even for selected cells, or paint a model brush
  // over the row selection. Keep semantic colors for unselected cells only.
  const QPalette palette = option->palette;
  QStyledItemDelegate::initStyleOption(option, index);
  option->palette = palette;
  option->backgroundBrush = Qt::NoBrush;
}

void FeedTreeDelegate::initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const
{
  const QSize target = option->decorationSize;
  DelegateWithoutFocus::initStyleOption(option, index);
  if (option->icon.isNull() || target.isEmpty())
    return;

  // Qt uses the native size of pixmap decorations and won't enlarge a
  // small raster icon. Keep the same slot for favicons, labels and SVGs.
  option->decorationSize = target;
  const qreal dpr = option->widget ? option->widget->devicePixelRatioF() : 1.0;
  const QSize pixels = target * dpr;
  // Scalable engines have no fixed sizes. Let the style paint those directly.
  const auto sizes = option->icon.availableSizes();
  if (sizes.size() != 1) return;
  const QSize native = sizes.first();
  if (native.width() < pixels.width() && native.height() < pixels.height()) {
    const QPixmap source = option->icon.pixmap(native);
    if (!source.isNull()) {
      // The delegate can receive a new QIcon wrapper for the same source pixmap.
      const QString key = QStringLiteral("NotQuiteRSS/tree/%1/%2x%3/%4")
          .arg(source.cacheKey()).arg(pixels.width()).arg(pixels.height()).arg(dpr, 0, 'g', 17);
      QPixmap scaled;
      if (!QPixmapCache::find(key, &scaled)) {
        scaled = source.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (scaled.isNull()) return;
        scaled.setDevicePixelRatio(dpr);
        QPixmapCache::insert(key, scaled);
      }
      option->icon = QIcon(scaled);
    }
  }
}
