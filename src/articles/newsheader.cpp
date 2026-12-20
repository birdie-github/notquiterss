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
#include "newsheader.h"
#include <QScopedValueRollback>
#include "widgets/appicon.h"

#include "app/mainapplication.h"

NewsHeader::NewsHeader(NewsModel *model, QWidget *parent)
  : QHeaderView(Qt::Horizontal, parent)
  , model_(model)
  , move_(false)
{
  setObjectName("newsHeader");
  setContextMenuPolicy(Qt::CustomContextMenu);
  setSectionsMovable(true);
  setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
  setMinimumSectionSize(22);
  setStretchLastSection(false);

  viewMenu_ = new QMenu(this);
  columnVisibleActGroup_ = new QActionGroup(this);
  columnVisibleActGroup_->setExclusive(false);
  connect(columnVisibleActGroup_, &QActionGroup::triggered, this, &NewsHeader::slotColumnVisible);

  buttonColumnView_ = new QPushButton(this);
  buttonColumnView_->setIcon(AppIcon::icon(":/icons/article-column-chooser"));
  buttonColumnView_->setObjectName("buttonColumnView");
  buttonColumnView_->setFlat(true);
  buttonColumnView_->setCursor(Qt::ArrowCursor);
  buttonColumnView_->setFocusPolicy(Qt::NoFocus);
  buttonColumnView_->setMaximumWidth(30);
  connect(buttonColumnView_, &QAbstractButton::clicked, this, &NewsHeader::slotButtonColumnView);

  QHBoxLayout *buttonLayout = new QHBoxLayout();
  buttonLayout->setContentsMargins(0, 0, 0, 0);
  buttonLayout->addWidget(buttonColumnView_, 0, Qt::AlignRight|Qt::AlignVCenter);
  setLayout(buttonLayout);

  connect(this, &QHeaderView::sectionMoved, this, &NewsHeader::slotSectionMoved);

  connect(this, &QHeaderView::sectionResized, this, [this] {
    if (handlingDrag_) layoutEdited_ = true;
  });

  this->installEventFilter(this);
}

void NewsHeader::init()
{
  if (count() == 0) return;

  for (int i = 0; i < count(); ++i)
    hideSection(i);

  showSection(model_->fieldIndex("feedId"));
  showSection(model_->fieldIndex("title"));
  showSection(model_->fieldIndex("published"));
  showSection(model_->fieldIndex("author_name"));
  showSection(model_->fieldIndex("read"));
  showSection(model_->fieldIndex("starred"));
  showSection(model_->fieldIndex("category"));

  for (int i = 0; i < count(); i++) {
    model_->setHeaderData(i, Qt::Horizontal,
                          model_->headerData(i, Qt::Horizontal, Qt::DisplayRole),
                          Qt::EditRole);
  }
  applyIconHeaders();

  moveSection(visualIndex(model_->fieldIndex("starred")), 0);
  moveSection(visualIndex(model_->fieldIndex("read")), 1);
  moveSection(visualIndex(model_->fieldIndex("feedId")), 2);
  moveSection(visualIndex(model_->fieldIndex("title")), 3);
  moveSection(visualIndex(model_->fieldIndex("author_name")), 4);
  resizeSection(model_->fieldIndex("author_name"), 100);
  moveSection(visualIndex(model_->fieldIndex("category")), 5);
  resizeSection(model_->fieldIndex("title"), 200);

  resizeSection(model_->fieldIndex("starred"), 22);
  resizeSection(model_->fieldIndex("feedId"), 22);
  resizeSection(model_->fieldIndex("read"), 22);
  setSectionResizeMode(model_->fieldIndex("starred"), QHeaderView::Fixed);
  setSectionResizeMode(model_->fieldIndex("feedId"), QHeaderView::Fixed);
  setSectionResizeMode(model_->fieldIndex("read"), QHeaderView::Fixed);

  move_ = true;
}

void NewsHeader::applyIconHeaders()
{
  model_->setHeaderData(model_->fieldIndex("feedId"), Qt::Horizontal, "", Qt::DisplayRole);
  model_->setHeaderData(model_->fieldIndex("read"), Qt::Horizontal, "", Qt::DisplayRole);
  model_->setHeaderData(model_->fieldIndex("read"), Qt::Horizontal,
                        AppIcon::icon(":/icons/article-read-status-column"), Qt::DecorationRole);
  model_->setHeaderData(model_->fieldIndex("starred"), Qt::Horizontal, "", Qt::DisplayRole);
  model_->setHeaderData(model_->fieldIndex("starred"), Qt::Horizontal,
                        AppIcon::icon(":/icons/article-starred-column"), Qt::DecorationRole);
}

bool NewsHeader::isIconColumn(int logicalIdx) const
{
  return (logicalIdx == model_->fieldIndex("read")) ||
         (logicalIdx == model_->fieldIndex("starred")) ||
         (logicalIdx == model_->fieldIndex("feedId"));
}

int NewsHeader::totalSectionWidth() const
{
  int width = 0;
  for (int i = 0; i < count(); ++i)
    width += sectionSize(i);
  return width;
}

void NewsHeader::createMenu()
{
  static constexpr const char *kMenuFields[] = {
    "feedId", "title", "published", "received", "author_name",
    "category", "read", "starred", "label", "rights", "link_href"
  };

  QListIterator<QAction *> iter(columnVisibleActGroup_->actions());
  while (iter.hasNext()) {
    QAction *action = iter.next();
    delete action;
  }

  for (int i = 0; i < count(); i++) {
    int lIdx = logicalIndex(i);
    bool isMenuCol = false;
    for (const char *field : kMenuFields) {
      if (lIdx == model_->fieldIndex(field)) {
        isMenuCol = true;
        break;
      }
    }
    if (isMenuCol) {
      QAction *action = columnVisibleActGroup_->addAction(
            model_->headerData(lIdx, Qt::Horizontal, Qt::EditRole).toString());
      action->setData(lIdx);
      action->setCheckable(true);
      action->setChecked(!isSectionHidden(lIdx));
    }
  }

  viewMenu_->addActions(columnVisibleActGroup_->actions());
}

bool NewsHeader::eventFilter(QObject *obj, QEvent *event)
{
  Q_UNUSED(obj)

  if (event->type() == QEvent::Resize) {
    if ((count() == 0) || !isVisible()) return false;

    if (buttonColumnView_->height() != height())
      buttonColumnView_->setFixedHeight(height());

    QResizeEvent *resizeEvent = static_cast<QResizeEvent*>(event);
    adjustAllColumnsWidths(resizeEvent->size().width());

    event->ignore();
    return true;
  } else if ((event->type() == QEvent::HoverMove) ||
             (event->type() == QEvent::HoverEnter)) {
    QHoverEvent *hoverEvent = static_cast<QHoverEvent*>(event);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QPoint hoverPos = hoverEvent->position().toPoint();
#else
    const QPoint hoverPos = hoverEvent->pos();
#endif
    if (hoverPos.x() >= width() - buttonColumnView_->width()) {
      if ((event->type() == QEvent::HoverMove) && !(QApplication::mouseButtons() & Qt::LeftButton)) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 3, 0)
        QHoverEvent leaveEvent(QEvent::HoverLeave, hoverEvent->oldPos(),
                              mapToGlobal(hoverEvent->oldPos()), hoverPos);
#else
        QHoverEvent leaveEvent(QEvent::HoverLeave, hoverEvent->oldPos(), hoverPos);
#endif
        QApplication::sendEvent(this, &leaveEvent);
      }
      return true;
    } else {
      return false;
    }
  } else {
    return false;
  }
}

/*virtual*/ void NewsHeader::mousePressEvent(QMouseEvent *event)
{
  QPoint nPos = event->pos();
  nPos.setX(nPos.x() + 5);
  idxCol_ = visualIndex(logicalIndexAt(nPos));
  posX_ = event->pos().x();
  QHeaderView::mousePressEvent(event);
}

/*virtual*/ void NewsHeader::mouseMoveEvent(QMouseEvent *event)
{
  QScopedValueRollback<bool> drag(handlingDrag_, event->buttons().testFlag(Qt::LeftButton));
  bool sizeMin = false;
  if (idxCol_ >= 0 && idxCol_ < count() &&
      (event->buttons() & Qt::LeftButton) && cursor().shape() == Qt::SplitHCursor) {
    int oldWidth = width();
    int newWidth = totalSectionWidth();
    if (posX_ > event->pos().x()) sizeMin =  true;
    if (!sizeMin) {
      if (event->pos().x() < oldWidth) {
        for (int i = count()-1; i >= 0; i--) {
          int lIdx = logicalIndex(i);
          if (!isSectionHidden(lIdx) && !isIconColumn(lIdx)) {
            int sectionWidth = sectionSize(lIdx) + oldWidth - newWidth;
            if (sectionWidth > 40 && i >= idxCol_) {
              resizeSection(lIdx, sectionWidth);
              sizeMin = true;
              break;
            }
          }
        }
      }
      int tWidth = 0;
      for (int i = idxCol_; i < count(); i++) {
        if (!isSectionHidden(logicalIndex(i))) {
          tWidth += 40;
        }
      }
      if (event->pos().x()+tWidth > oldWidth) {
        sizeMin = false;
      }
    } else {
      int stopColFix = 0;
      for (int i = count()-1; i >= 0; i--) {
        int lIdx = logicalIndex(i);
        if (!isSectionHidden(lIdx) && !isIconColumn(lIdx)) {
          stopColFix = i;
          break;
        }
      }

      int sectionWidth = sectionSize(logicalIndex(stopColFix)) + oldWidth - newWidth;
      if (sectionWidth > 40 &&
          (!isIconColumn(logicalIndex(idxCol_)) || idxCol_ < stopColFix)) {
        resizeSection(logicalIndex(stopColFix), sectionWidth);
      } else {
        sizeMin = false;
      }
    }
    if (!sizeMin) {
      if (posX_ > event->pos().x()) posX_ = event->pos().x();
      event->ignore();
      return;
    }
  }
  if (posX_ > event->pos().x()) posX_ = event->pos().x();

  QHeaderView::mouseMoveEvent(event);
}

/*virtual*/ void NewsHeader::mouseDoubleClickEvent(QMouseEvent*)
{
}

void NewsHeader::adjustAllColumnsWidths(int newWidth)
{
  const int sections = count();
  if (!sections) return;
  const int title = model_->fieldIndex("title");
  if (title < 0 || title >= sections) return;
  const int titleIndex = visualIndex(title);
  if (titleIndex < 0 || titleIndex >= sections) return;
  if (idxColSize_ < 0 || idxColSize_ >= sections) idxColSize_ = sections - 1;

  bool minSize = false;
  int size = 0;
  QVector<int> widthCol(sections, 0);
  int tWidth = totalSectionWidth();
  if (tWidth > newWidth) {
    minSize = true;
    size = tWidth - newWidth;
    int titleSectionSize = sectionSize(title);
    if ((titleSectionSize - size) >= 40) {
      widthCol[titleIndex] = size;
      size = 0;
    } else {
      widthCol[titleIndex] = titleSectionSize - 40;
      size = size + 40 - titleSectionSize;
    }
  } else {
    size = newWidth - tWidth;
    widthCol[titleIndex] = size;
    size = 0;
  }
  int countCol = 0;
  bool sizeOne = false;
  while (size) {
    int lIdx = logicalIndex(idxColSize_);
    if (!isSectionHidden(lIdx)) {
      if (!isIconColumn(lIdx) && (title != lIdx)) {
        if (((sectionSize(lIdx) >= 40) && !minSize) ||
            ((sectionSize(lIdx) - widthCol[idxColSize_] > 40) && minSize)) {
          widthCol[idxColSize_]++;
          size--;
          sizeOne = true;
        }
      }
    }
    if (idxColSize_ == 0) idxColSize_ = sections-1;
    else idxColSize_--;

    if (++countCol == sections) {
      if (!sizeOne) break;
      sizeOne = false;
      countCol = 0;
    }
  }

  for (int i = sections-1; i >= 0; i--) {
    int lIdx = logicalIndex(i);
    if ((!isSectionHidden(lIdx) && (sectionSize(lIdx) >= 40)) ||
        (title == lIdx)) {
      if (!minSize) {
        resizeSection(lIdx, sectionSize(lIdx) + widthCol[i]);
      } else {
        resizeSection(lIdx, sectionSize(lIdx) - widthCol[i]);
      }
    }
  }
}

void NewsHeader::slotButtonColumnView()
{
  viewMenu_->setFocus();
  viewMenu_->show();
  QPoint pPoint;
  pPoint.setX(mapToGlobal(QPoint(0,0)).x() + width() - viewMenu_->width() - 1);
  pPoint.setY(mapToGlobal(QPoint(0,0)).y() + height() + 1);
  viewMenu_->popup(pPoint);
}

void NewsHeader::slotColumnVisible(QAction *action)
{
  int columnShowCount = 0;
  for (int i = 0; i < count(); i++) {
    if (!isSectionHidden(i)) columnShowCount++;
  }
  if ((columnShowCount  == 1) && !action->isChecked()) {
    action->setChecked(true);
    return;
  }

  layoutEdited_ = true;
  int idx = action->data().toInt();
  setSectionHidden(idx, !isSectionHidden(idx));
  if (!isSectionHidden(idx)) {
    resizeSection(idx, isIconColumn(idx) ? 22 : 60);
  }
  adjustAllColumnsWidths(size().width()+1);
}

void NewsHeader::slotSectionMoved(int lIdx, int oldVIdx, int newVIdx)
{
  Q_UNUSED(oldVIdx)

  if (!move_) return;
  layoutEdited_ = true;

  if (isIconColumn(lIdx)) {
    for (int i = count()-1; i >= 0; i--) {
      if (!isSectionHidden(logicalIndex(i))) {
        if (i == newVIdx) {
          resizeSection(lIdx, 45);
          break;
        } else {
          resizeSection(lIdx, 22);
          break;
        }
      }
    }
    adjustAllColumnsWidths(size().width()+1);
  }
  createMenu();
}

void NewsHeader::retranslateStrings()
{
  if (count() == 0) return;

  model_->setHeaderData(model_->fieldIndex("feedId"), Qt::Horizontal, tr("Feed Icon"));
  model_->setHeaderData(model_->fieldIndex("title"), Qt::Horizontal, tr("Title"));
  model_->setHeaderData(model_->fieldIndex("published"), Qt::Horizontal, tr("Published"));
  model_->setHeaderData(model_->fieldIndex("received"), Qt::Horizontal, tr("Received"));
  model_->setHeaderData(model_->fieldIndex("author_name"), Qt::Horizontal, tr("Author"));
  model_->setHeaderData(model_->fieldIndex("category"), Qt::Horizontal, tr("Category"));
  model_->setHeaderData(model_->fieldIndex("read"), Qt::Horizontal, tr("Read"));
  model_->setHeaderData(model_->fieldIndex("starred"), Qt::Horizontal, tr("Star"));
  model_->setHeaderData(model_->fieldIndex("label"), Qt::Horizontal, tr("Label"));
  model_->setHeaderData(model_->fieldIndex("rights"), Qt::Horizontal, tr("Feed Title"));
  model_->setHeaderData(model_->fieldIndex("link_href"), Qt::Horizontal, tr("Link"));

  createMenu();

  applyIconHeaders();
}

void NewsHeader::setColumns(const QModelIndex &indexFeed)
{
  if (count() == 0) return;

  move_ = false;
  MainWindow *mainWindow = mainApp->mainWindow();
  auto &layout = mainWindow->articleLayout_;

  const QByteArray state = layout.headerState;
  if (layout.columns.isEmpty()) {
    layout.headerState = saveState();
    layout.savedHeaderState = layout.headerState;
    layout.columns = columnsList();
    layout.sortBy = model_->fieldIndex("published");
    layout.sortOrder = Qt::DescendingOrder;
  } else if (state != saveState()) {
    if (!restoreState(state))
      layout.savedHeaderState = saveState();
  }

  int sortBy = 0;
  int sortType = 0;
  QString indexColumnsStr = mainWindow->feedsModel_->dataField(indexFeed, "columns").toString();
  if (!indexColumnsStr.isEmpty()) {
    sortBy = mainWindow->feedsModel_->dataField(indexFeed, "sort").toInt();
    sortType = mainWindow->feedsModel_->dataField(indexFeed, "sortType").toInt();
  } else {
    indexColumnsStr = layout.columns;
    sortBy = layout.sortBy.value_or(model_->fieldIndex("published"));
    sortType = layout.sortOrder;
  }

  const QStringList indexColumnsList = indexColumnsStr.split(",", Qt::SkipEmptyParts);
  if (!indexColumnsList.isEmpty()) {
    for (int i = 0; i < count(); ++i) {
      const int lIdx = logicalIndex(i);
      setSectionHidden(lIdx, !indexColumnsList.contains(QString::number(lIdx)));
    }
    for (int i = 0; i < indexColumnsList.count(); ++i) {
      moveSection(visualIndex(indexColumnsList.at(i).toInt()), i);
    }
  }

  if ((sortBy != sortIndicatorSection()) || (sortType != sortIndicatorOrder()))
    setSortIndicator(sortBy, Qt::SortOrder(sortType));

  createMenu();

  moveSection(visualIndex(model_->fieldIndex("id")), 0);

  if (((state != saveState()) || (totalSectionWidth() != size().width())) && isVisible())
    adjustAllColumnsWidths(size().width()+1);

  move_ = true;
}

QString NewsHeader::columnsList()
{
  QString indexColumnsStr;
  int columnShowCount = 0;
  for (int i = 0; i < count(); ++i) {
    if (!isSectionHidden(logicalIndex(i))) {
      columnShowCount++;
      indexColumnsStr.append(",");
      indexColumnsStr.append(QString::number(logicalIndex(i)));
    }
  }
  indexColumnsStr.append(",");

  if (columnShowCount > columnVisibleActGroup_->actions().count())
    indexColumnsStr.clear();

  return indexColumnsStr;
}

void NewsHeader::captureColumnLayout(NewsTabWidget *newsTabWidget)
{
  if (newsTabWidget->type_ == NewsTabWidget::TabTypeDel) return;

  int feedId = newsTabWidget->feedId_;
  MainWindow *mainWindow = mainApp->mainWindow();
  QModelIndex indexOld = mainWindow->feedsModel_->indexById(feedId);

  auto &layout = mainWindow->articleLayout_;
  layout.headerState = saveState();
  if (layoutEdited_ || layout.savedHeaderState.isEmpty()) {
    layout.savedHeaderState = layout.headerState;
    layoutEdited_ = false;
  }
  if (mainWindow->feedsModel_->dataField(indexOld, "columns").toString().isEmpty()) {
    layout.columns = columnsList();
    layout.sortBy = sortIndicatorSection();
    layout.sortOrder = sortIndicatorOrder();
  }
}
