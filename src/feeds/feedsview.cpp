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
#include "feedsview.h"

#include "app/mainapplication.h"
#include "feedsmodel.h"
#include "feedstatusdelegate.h"

#include <QSignalBlocker>

#include <cmath>
#include <utility>

namespace {
double relativeLuminance(const QColor &color)
{
  const auto linear = [](double channel) {
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
         0.0722 * linear(color.blueF());
}
}

void FeedsView::navigateUp()
{
  QModelIndex indexBefore = currentIndex();
  QModelIndex indexAfter;

  // Jump to bottom in case of the most top index
  if (!indexBefore.isValid())
    indexAfter = model()->index(model()->rowCount()-1, columnIndex("text"));
  else
    indexAfter = indexAbove(indexBefore);

  // There is no "upper" index
  if (!indexAfter.isValid()) return;

  setCurrentIndex(indexAfter);
  emit navigationActivated(indexAfter);
}


void FeedsView::navigateDown()
{
  QModelIndex indexBefore = currentIndex();
  QModelIndex indexAfter;

  // Jump to top in case of the most bottom index
  if (!indexBefore.isValid())
    indexAfter = model()->index(0, columnIndex("text"));
  else
    indexAfter = indexBelow(indexBefore);

  // There is no "downer" index
  if (!indexAfter.isValid()) return;

  setCurrentIndex(indexAfter);
  emit navigationActivated(indexAfter);
}


void FeedsView::navigatePrevious()
{
  QModelIndex indexBefore = currentIndex();
  if (!indexBefore.isValid())
    indexBefore = model()->index(model()->rowCount()-1, columnIndex("text"));

  QModelIndex indexAfter = indexPrevious(indexBefore);

  // There is no "upper" index
  if (!indexAfter.isValid()) return;
  clearSelection();

  setCurrentIndex(indexAfter);
  emit navigationActivated(indexAfter);
}


void FeedsView::navigateNext()
{
  QModelIndex indexBefore = currentIndex();
  if (!indexBefore.isValid())
    indexBefore = model()->index(0, columnIndex("text"));

  QModelIndex indexAfter = indexNext(indexBefore);

  // There is no "downer" index
  if (!indexAfter.isValid()) return;
  clearSelection();

  setCurrentIndex(indexAfter);
  emit navigationActivated(indexAfter);
}


void FeedsView::navigateHome()
{
  QModelIndex index = model()->index(0, columnIndex("text"));
  setCurrentIndex(index);
  emit navigationActivated(index);
}


void FeedsView::navigateVisibleRows(CursorAction action)
{
  const QModelIndex target = QTreeView::moveCursor(action, Qt::NoModifier);
  if (!target.isValid()) return;

  const QModelIndex index = target.siblingAtColumn(columnIndex("text"));
  setCurrentIndex(index);
  emit navigationActivated(index);
}

void FeedsView::navigateEnd()
{
  navigateVisibleRows(MoveEnd);
}

void FeedsView::navigatePageUp()
{
  navigateVisibleRows(MovePageUp);
}

void FeedsView::navigatePageDown()
{
  navigateVisibleRows(MovePageDown);
}

// ----------------------------------------------------------------------------
FeedsView::FeedsView(QWidget * parent)
  : QTreeView(parent)
  , selectIdEn_(true)
  , autocollapseFolder_(false)
  , sourceModel_(0)
  , dragPos_(QPoint())
  , dragStartPos_(QPoint())
  , dragScrollMode_(QAbstractItemView::ScrollPerItem)
  , expandedOldId_(-1)
{
  setObjectName("feedsView_");
  setFrameStyle(QFrame::NoFrame);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setEditTriggers(QAbstractItemView::NoEditTriggers);

  setSelectionBehavior(QAbstractItemView::SelectRows);
  setSelectionMode(QAbstractItemView::ExtendedSelection);
  setUniformRowHeights(true);

  header()->setStretchLastSection(false);
  header()->setVisible(false);

  FeedStatusDelegate *itemDelegate = new FeedStatusDelegate(this);
  setItemDelegate(itemDelegate);

  setContextMenuPolicy(Qt::CustomContextMenu);

  setDragDropMode(QAbstractItemView::InternalMove);
  setDragEnabled(true);
  setAcceptDrops(true);
  setDropIndicatorShown(true);

  connect(&dragAutoScrollTimer_, &QTimer::timeout,
          this, &FeedsView::dragAutoScroll);
  connect(this, &QTreeView::expanded, this, &FeedsView::slotExpanded);
  connect(this, &QTreeView::collapsed, this, &FeedsView::slotCollapsed);
}

void FeedsView::setSourceModel(FeedsModel *sourceModel)
{
  sourceModel_ = sourceModel;
  expandedIds_ = sourceModel_->folderIds(true);
}

void FeedsView::refresh()
{
  const auto previousFolders = sourceModel_->folderIds(false);
  sourceModel_->refresh();
  static_cast<FeedsProxyModel *>(model())->reset();

  // Folder writes are queued. Keep the live state of surviving folders,
  // including those hidden by the proxy, and read defaults only for new ones.
  const auto folders = sourceModel_->folderIds(false);
  expandedIds_.intersect(folders);
  if (!folders.contains(expandedOldId_)) expandedOldId_ = -1;
  for (int id : folders) {
    if (previousFolders.contains(id)) continue;
    if (sourceModel_->dataField(sourceModel_->indexById(id), "f_Expanded").toInt() == 1)
      expandedIds_.insert(id);
  }
  restoreExpanded();
}

void FeedsView::setColumnHidden(const QString& column, bool hide)
{
  QTreeView::setColumnHidden(columnIndex(column),hide);
}

int FeedsView::columnIndex(const QString& fieldName) const
{
  return sourceModel_->indexColumnOf(fieldName);
}

bool FeedsView::isFolder(const QModelIndex &index) const
{
  if (!index.isValid())
    return false;
  return sourceModel_->isFolder(static_cast<FeedsProxyModel *>(model())->mapToSource(index));
}

void FeedsView::restoreExpanded()
{
  // Restoring a filtered or refreshed tree is not a user expansion.
  const QSignalBlocker blocker(this);
  for (int id : std::as_const(expandedIds_)) {
    const QModelIndex index = static_cast<FeedsProxyModel *>(model())->mapFromSource(id);
    if (index.isValid() && !isExpanded(index))
      setExpanded(index, true);
  }
}

/** @brief Process item expanding
 *----------------------------------------------------------------------------*/
void FeedsView::slotExpanded(const QModelIndex &index)
{
  const QModelIndex source = static_cast<FeedsProxyModel *>(model())->mapToSource(index);
  if (!source.isValid() || !sourceModel_->isFolder(source)) return;
  const int feedId = sourceModel_->idByIndex(source);
  if (!expandedIds_.contains(feedId)) {
    expandedIds_.insert(feedId);
    mainApp->sqlQueryExec(QString("UPDATE feeds SET f_Expanded=1 WHERE id=='%1'").arg(feedId));
  }

  if (!autocollapseFolder_ || (feedId == expandedOldId_))
    return;

  QModelIndex indexCollapsed = static_cast<FeedsProxyModel *>(model())->mapFromSource(expandedOldId_);
  expandedOldId_ = feedId;

  if (index.parent() != indexCollapsed)
    collapse(indexCollapsed);

  int value = index.row();
  QModelIndex parent = index.parent();
  if (parent.isValid()) value = value + 1;
  while (parent.isValid()) {
    value = value + parent.row();
    parent = parent.parent();
  }
  verticalScrollBar()->setValue(value);
}

/** @brief Process item collapsing
 *----------------------------------------------------------------------------*/
void FeedsView::slotCollapsed(const QModelIndex &index)
{
  const QModelIndex source = static_cast<FeedsProxyModel *>(model())->mapToSource(index);
  if (!source.isValid() || !sourceModel_->isFolder(source)) return;
  const int feedId = sourceModel_->idByIndex(source);
  if (expandedIds_.remove(feedId))
    mainApp->sqlQueryExec(QString("UPDATE feeds SET f_Expanded=0 WHERE id=='%1'").arg(feedId));
}

void FeedsView::expandAll()
{
  // Include folders hidden by the proxy. Qt can also emit expanded for leaves.
  const QSignalBlocker blocker(this);
  expandedOldId_ = -1;
  expandedIds_ = sourceModel_->folderIds(false);
  QTreeView::expandAll();
  mainApp->sqlQueryExec(QStringLiteral(
      "UPDATE feeds SET f_Expanded=1 WHERE (xmlUrl='' OR xmlUrl IS NULL) AND f_Expanded IS NOT 1"));
}

void FeedsView::collapseAll()
{
  const QSignalBlocker blocker(this);
  expandedOldId_ = -1;
  expandedIds_.clear();
  QTreeView::collapseAll();
  mainApp->sqlQueryExec(QStringLiteral(
      "UPDATE feeds SET f_Expanded=0 WHERE (xmlUrl='' OR xmlUrl IS NULL) AND f_Expanded IS NOT 0"));
}

/** @brief Find index of next unread (by meaning) feed
 * @details Find unread feed with condition.
 * @param indexCur Index to start search from
 * @param nextCondition Find condition:
 *  2 - find previous,
 *  1 - find next,
 *  0 - find next. If fails, find previous (default)
 * @return finded index or QModelIndex()
 *---------------------------------------------------------------------------*/
QModelIndex FeedsView::indexNextUnread(const QModelIndex &indexCur, int nextCondition)
{
  if (nextCondition != 2) {
    // find next
    QModelIndex index = indexNext(indexCur);
    while (index.isValid()) {
      int feedUnreadCount = sourceModel_->dataField(static_cast<FeedsProxyModel *>(model())->mapToSource(index), "unread").toInt();
      if (0 < feedUnreadCount)
        return index;  // ok

      index = indexNext(index);
    }
  }

  if (nextCondition != 1) {
    // find previous
    QModelIndex index = indexPrevious(indexCur);
    while (index.isValid()) {
      int feedUnreadCount = sourceModel_->dataField(static_cast<FeedsProxyModel *>(model())->mapToSource(index), "unread").toInt();
      if (0 < feedUnreadCount)
        return index;  // ok

      index = indexPrevious(index);
    }
  }

  // find next. If fails, find previous (default)
  return QModelIndex();
}

// ----------------------------------------------------------------------------
QModelIndex FeedsView::lastFeedInFolder(const QModelIndex &indexFolder)
{
  if (!indexFolder.isValid()) return QModelIndex();
  QModelIndex index = QModelIndex();

  for (int i = model()->rowCount(indexFolder)-1; i >= 0; --i) {
    index = model()->index(i, columnIndex("text"), indexFolder);
    if (isFolder(index))
      index = lastFeedInFolder(index);
    if (index.isValid())
      break;
  }

  return index;
}

/** @brief Find index of previous feed
 * @param indexCur Index to start search from
 * @param isParent Start search from parent excluding him
 * @return finded index or QModelIndex()
 *---------------------------------------------------------------------------*/
QModelIndex FeedsView::indexPrevious(const QModelIndex &indexCur, bool isParent)
{
  QModelIndex index = QModelIndex();
  if (isFolder(indexCur) && !isParent) {
    index = lastFeedInFolder(indexCur);
    if (index.isValid())
      return index;
  }

  // As in indexNext(), an invalid starting index means the tree boundary.
  const int end = indexCur.isValid() ? indexCur.row() : model()->rowCount();
  for (int i = end - 1; i >= 0; --i) {
    index = model()->index(i, columnIndex("text"), indexCur.parent());
    if (isFolder(index))
      index = lastFeedInFolder(index);
    if (index.isValid())
      return index;
  }

  index = indexCur.parent();
  if (index.isValid())
    return indexPrevious(index, true);

  return QModelIndex();
}

// ----------------------------------------------------------------------------
QModelIndex FeedsView::firstFeedInFolder(const QModelIndex &indexFolder)
{
  if (!indexFolder.isValid()) return QModelIndex();
  QModelIndex index = QModelIndex();

  for (int i = 0; i < model()->rowCount(indexFolder); i++) {
    index = model()->index(i, columnIndex("text"), indexFolder);
    if (isFolder(index))
      index = firstFeedInFolder(index);
    if (index.isValid())
      break;
  }

  return index;
}

/** @brief Find index of next feed
 * @param indexCur Index to start search from
 * @param isParent Start search from parent excluding him
 * @return finded index or QModelIndex()
 ******************************************************************************/
QModelIndex FeedsView::indexNext(const QModelIndex &indexCur, bool isParent)
{
  QModelIndex index = QModelIndex();
  if (isFolder(indexCur) && !isParent) {
    index = firstFeedInFolder(indexCur);
    if (index.isValid())
      return index;
  }

  int rowCount = model()->rowCount(indexCur.parent());

  for (int i = indexCur.row()+1; i < rowCount; i++) {
    index = model()->index(i, columnIndex("text"), indexCur.parent());
    if (isFolder(index))
      index = firstFeedInFolder(index);
    if (index.isValid())
      return index;
  }

  index = indexCur.parent();
  if (index.isValid())
    return indexNext(index, true);

  return QModelIndex();
}

// ----------------------------------------------------------------------------
QModelIndex FeedsView::lastFolderInFolder(const QModelIndex &indexFolder)
{
  if (indexFolder.isValid()) {
    for (int i = model()->rowCount(indexFolder)-1; i >= 0; --i) {
      QModelIndex index = model()->index(i, columnIndex("text"), indexFolder);
      if (isFolder(index)) {
        return index;
      }
    }
  } else {
    for (int i = model()->rowCount(indexFolder)-1; i >= 0; --i) {
      QModelIndex index = model()->index(i, columnIndex("text"));
      if (isFolder(index))
        return index;
    }
  }

  return QModelIndex();
}

// -----------------------------------------------------------------------------
QModelIndex FeedsView::indexPreviousFolder(const QModelIndex &indexCur)
{
  QModelIndex index = QModelIndex();

  for (int i = indexCur.row()-1; i >= 0; --i) {
    index = model()->index(i, columnIndex("text"), indexCur.parent());
    if (isFolder(index))
      return index;
  }

  index = indexCur.parent();
  if (index.isValid())
    return index;

  return QModelIndex();
}

// -----------------------------------------------------------------------------
QModelIndex FeedsView::firstFolderInFolder(const QModelIndex &indexFolder)
{
  if (indexFolder.isValid()) {
    for (int i = 0; i < model()->rowCount(indexFolder); i++) {
      QModelIndex index = model()->index(i, columnIndex("text"), indexFolder);
      if (isFolder(index)) {
        return index;
      }
    }
  } else {
    for (int i = 0; i < model()->rowCount(indexFolder); i++) {
      QModelIndex index = model()->index(i, columnIndex("text"));
      if (isFolder(index))
        return index;
    }
  }

  return QModelIndex();
}

// -----------------------------------------------------------------------------
QModelIndex FeedsView::indexNextFolder(const QModelIndex &indexCur, bool isParent)
{
  QModelIndex index = QModelIndex();
  if ((isFolder(indexCur) && !isParent)) {
    index = firstFolderInFolder(indexCur);
    if (index.isValid()) {
      return index;
    }
  }

  int rowCount = model()->rowCount(indexCur.parent());
  for (int i = indexCur.row()+1; i < rowCount; i++) {
    index = model()->index(i, columnIndex("text"), indexCur.parent());
    if (isFolder(index))
      return index;
  }

  index = indexCur.parent();
  if (index.isValid()) {
    return indexNextFolder(index, true);
  }

  return QModelIndex();
}

/** @brief Own process mouse press event
 * @details Remember pressed index to selectedIndex_,
 *    process middle mouse button clicks,
 *    ignore right mouse button clicks,
 *    call standart handler for left mouse button clicks
 * @param event Event data structure
 * @sa selectedIndex_
 *---------------------------------------------------------------------------*/
void FeedsView::mousePressEvent(QMouseEvent *event)
{
  QModelIndex index = indexAt(event->pos());
  QRect rectText = visualRect(index);

  if (event->buttons() & Qt::RightButton) {
    if (event->pos().x() >= rectText.x()) {
      index = static_cast<FeedsProxyModel *>(model())->mapToSource(index);
      selectId_ = sourceModel_->idByIndex(index);
    }
    return;
  }

  if (!index.isValid()) return;
  if (!(event->pos().x() >= rectText.x())) {
    QTreeView::mousePressEvent(event);
    return;
  }

  if (event->button() == Qt::LeftButton) indexClicked_ = index;
  index = static_cast<FeedsProxyModel *>(model())->mapToSource(index);
  selectId_ = sourceModel_->idByIndex(index);

  if ((event->buttons() & Qt::MiddleButton)) {
    emit signalMiddleClicked();
  } else if (event->buttons() & Qt::LeftButton) {
    dragStartPos_ = event->pos();
    QTreeView::mousePressEvent(event);
  }
}

// ----------------------------------------------------------------------------
void FeedsView::mouseReleaseEvent(QMouseEvent *event)
{
  dragStartPos_ = QPoint();
  QTreeView::mouseReleaseEvent(event);
}

// ----------------------------------------------------------------------------
/*virtual*/ void FeedsView::mouseMoveEvent(QMouseEvent *event)
{
  if (dragStartPos_.isNull()) return;

  if ((event->pos() - dragStartPos_).manhattanLength() < qApp->startDragDistance())
    return;

  event->accept();

  dragPos_ = event->pos();

  QMimeData *mimeData = new QMimeData;
//  mimeData->setText("MovingItem");

  QDrag *drag = new QDrag(this);
  drag->setMimeData(mimeData);
  drag->setHotSpot(event->pos() + QPoint(10,10));

  drag->exec();
}

// ----------------------------------------------------------------------------
/*virtual*/ void FeedsView::mouseDoubleClickEvent(QMouseEvent *event)
{
  QModelIndex index = indexAt(event->pos());
  QRect rectText = visualRect(index);

  if (!index.isValid()) return;
  if (!(event->pos().x() >= rectText.x()) ||
      (isFolder(index))) {
    QTreeView::mouseDoubleClickEvent(event);
    return;
  }

  if (event->button() != Qt::LeftButton) return;
  if (indexClicked_ == index) {
    const QModelIndex source = static_cast<FeedsProxyModel *>(model())->mapToSource(index);
    emit signalDoubleClicked(sourceModel_->idByIndex(source));
  } else
    mousePressEvent(event);
}

// ----------------------------------------------------------------------------
/*virtual*/ void FeedsView::keyPressEvent(QKeyEvent *event)
{
  if (event->key() == Qt::Key_Up)         emit pressKeyUp();
  else if (event->key() == Qt::Key_Down)  emit pressKeyDown();
  else if (event->key() == Qt::Key_Home)  emit pressKeyHome();
  else if (event->key() == Qt::Key_End)   emit pressKeyEnd();
  else if (event->key() == Qt::Key_PageUp)   emit pressKeyPageUp();
  else if (event->key() == Qt::Key_PageDown) emit pressKeyPageDown();
}

// ----------------------------------------------------------------------------
/*virtual*/ void FeedsView::currentChanged(const QModelIndex &current,
                                           const QModelIndex &previous)
{
  if (selectIdEn_) {
    QModelIndex index = static_cast<FeedsProxyModel *>(model())->mapToSource(current);
    selectId_ = sourceModel_->idByIndex(index);
  }
  selectIdEn_ = true;

  QTreeView::currentChanged(current, previous);
}

// ----------------------------------------------------------------------------
void FeedsView::dragEnterEvent(QDragEnterEvent *event)
{
  if (event->source() != this) {
    event->ignore();
    return;
  }
  dragAutoScrollTimer_.stop();
  dragScrollMode_ = verticalScrollMode();
  if (dragScrollMode_ != QAbstractItemView::ScrollPerPixel)
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  event->accept();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  dragPos_ = event->position().toPoint();
#else
  dragPos_ = event->pos();
#endif
  viewport()->update();
}

// ----------------------------------------------------------------------------
void FeedsView::dragLeaveEvent(QDragLeaveEvent *event)
{
  dragAutoScrollTimer_.stop();
  if (verticalScrollMode() != dragScrollMode_)
    setVerticalScrollMode(dragScrollMode_);
  event->accept();
  dragPos_ = QPoint();
  viewport()->update();
}

// ----------------------------------------------------------------------------
void FeedsView::dragMoveEvent(QDragMoveEvent *event)
{
  if (dragPos_.isNull()) {
    event->ignore();
    viewport()->update();
    return;
  }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  dragPos_ = event->position().toPoint();
#else
  dragPos_ = event->pos();
#endif
  QModelIndex dragIndex = indexAt(dragPos_);

  event->setAccepted(canDropAt(dragIndex));

  viewport()->update();

  if (shouldAutoScroll(dragPos_)) {
    if (!dragAutoScrollTimer_.isActive())
      dragAutoScrollTimer_.start(16);
  } else {
    dragAutoScrollTimer_.stop();
  }
}

// ----------------------------------------------------------------------------
bool FeedsView::shouldAutoScroll(const QPoint &pos) const
{
  if (!hasAutoScroll())
    return false;

  const QRect area = viewport()->rect();
  return (pos.y() - area.top() < autoScrollMargin())
      || (area.bottom() - pos.y() < autoScrollMargin());
}

// ----------------------------------------------------------------------------
void FeedsView::dragAutoScroll()
{
  if (!shouldAutoScroll(dragPos_)) {
    dragAutoScrollTimer_.stop();
    return;
  }

  QScrollBar *scrollBar = verticalScrollBar();
  const int oldValue = scrollBar->value();
  const QRect area = viewport()->rect();
  const int margin = qMax(1, autoScrollMargin());
  int direction = 0;
  int depth = 0;

  if (dragPos_.y() - area.top() < margin) {
    direction = -1;
    depth = margin - (dragPos_.y() - area.top());
  } else if (area.bottom() - dragPos_.y() < margin) {
    direction = 1;
    depth = margin - (area.bottom() - dragPos_.y());
  }

  // Keep motion gentle at the inner edge and accelerate only as the cursor
  // moves deeper into (or beyond) the autoscroll margin.  With a 16 ms
  // timer this yields roughly 60--240 pixels/second.
  depth = qBound(0, depth, margin);
  const int step = 1 + (3 * depth) / margin;
  scrollBar->setValue(oldValue + direction * step);

  if (scrollBar->value() == oldValue) {
    dragAutoScrollTimer_.stop();
    return;
  }

  viewport()->update();
}

// ----------------------------------------------------------------------------
void FeedsView::dropEvent(QDropEvent *event)
{
  dragAutoScrollTimer_.stop();
  if (verticalScrollMode() != dragScrollMode_)
    setVerticalScrollMode(dragScrollMode_);
  dragPos_ = QPoint();
  viewport()->update();

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QPoint pos = event->position().toPoint();
#else
  const QPoint pos = event->pos();
#endif
  const QModelIndex target = indexAt(pos);
  if (event->source() != this || !canDropAt(target)) {
    event->ignore();
    return;
  }

  FeedMove::Position position = FeedMove::Position::Into;
  if (target.isValid()) {
    const QRect rect = visualRect(target);
    if (qAbs(rect.top() - pos.y()) < 3)
      position = FeedMove::Position::Before;
    else if (qAbs(rect.bottom() - pos.y()) < 3)
      position = FeedMove::Position::After;
    else if (!isFolder(target))
      position = target.row() + 1 == model()->rowCount(target.parent())
          ? FeedMove::Position::After : FeedMove::Position::Before;
  }
  event->setDropAction(Qt::MoveAction);
  event->accept();
  emit signalDropped(static_cast<FeedsProxyModel *>(model())->mapToSource(target), position);
}

// ----------------------------------------------------------------------------
void FeedsView::paintEvent(QPaintEvent *event)
{
  QTreeView::paintEvent(event);

  if (dragPos_.isNull()) return;

  QModelIndex dragIndex = indexAt(dragPos_);

  if (!dragIndex.isValid() || !canDropAt(dragIndex)) return;

  QModelIndex indexText = model()->index(dragIndex.row(),
                                         columnIndex("text"),
                                         dragIndex.parent());

  QRect rectText = visualRect(indexText);
  rectText.setRight(viewport()->width()-2);
  const QBrush brush = qApp->palette().brush(QPalette::Highlight);
  const bool nearTop = qAbs(rectText.top() - dragPos_.y()) < 3;
  const bool nearBottom = qAbs(rectText.bottom() - dragPos_.y()) < 3;
  if (!nearTop && !nearBottom && !isFolder(dragIndex))
    return;

  QPainter painter(viewport());
  if (nearTop || nearBottom) {
    const int y = nearTop ? rectText.top() : rectText.bottom();
    const int left = rectText.left() - 2;
    const int right = rectText.right();
    const QLine lines[] = {{left, y, right, y},
                           {left, y - 2, left, y + 2},
                           {right, y - 2, right, y + 2}};

    const QColor background = palette().color(QPalette::Base);
    const double backgroundLight = relativeLuminance(background) + 0.05;
    const double lineLight = relativeLuminance(brush.color()) + 0.05;
    const double darker = qMin(backgroundLight, lineLight);
    const double lighter = qMax(backgroundLight, lineLight);
    QBrush lineBrush = brush;
    if (lighter / darker < 2.0) {
      // Pick a solid color that stands out against the tree and its highlight.
      const double blackContrast = darker / 0.05;
      const double whiteContrast = 1.05 / lighter;
      lineBrush = QBrush(blackContrast >= whiteContrast ? Qt::black : Qt::white);
    }
    painter.setPen(QPen(lineBrush, 2));
    painter.drawLines(lines, 3);
  } else {
    painter.setPen(QPen(brush, 1, Qt::DashLine));
    painter.setOpacity(0.5);
    painter.drawRect(rectText);

    painter.setPen(QPen());
    painter.setBrush(brush);
    painter.setOpacity(0.1);
    painter.drawRect(rectText);
  }
}

// ----------------------------------------------------------------------------
QPersistentModelIndex FeedsView::selectIndex()
{
  return sourceModel_->indexById(selectId_);
}

// ----------------------------------------------------------------------------
bool FeedsView::canDropAt(QModelIndex index) const
{
  // The current row alone does not describe a multi-selection.
  while (index.isValid()) {
    if (selectionModel()->isRowSelected(index.row(), index.parent())) return false;
    index = index.parent();
  }
  return true;
}
