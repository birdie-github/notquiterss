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
#include "mainwindow.h"
#include "widgets/appicon.h"
#include "common/common.h"

#include "database/database.h"
#include "articles/feedreadstate.h"
#include "articles/rendering/articlecontent.h"
#include "downloads/downloadmanager.h"
#include "feeds/feedsproxymodel.h"
#include "articles/findtext.h"
#include "app/mainapplication.h"
#include "preferences/settings.h"
#include "statusbarcontroller.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSqlError>
#include <QTextCodec>
#include <utility>

namespace {
QString newsFilterCondition(const QAction *action)
{
  if (!action) return {};
  static const struct {
    const char *actionName;
    const char *sql;
  } kNewsFilters[] = {
    {"filterNewsAll_",        "deleted = 0"},
    {"filterNewsNew_",        "new = 1 AND deleted = 0"},
    {"filterNewsUnread_",     "read < 2 AND deleted = 0"},
    {"filterNewsStar_",       "starred = 1 AND deleted = 0"},
    {"filterNewsNotStarred_", "starred = 0 AND deleted = 0"},
    {"filterNewsUnreadStar_", "(read < 2 OR starred = 1) AND deleted = 0"},
    {"filterNewsLastDay_",    "(published >= datetime('now', '-1 day')) AND deleted = 0"},
    {"filterNewsLastWeek_",   "(published >= datetime('now', '-7 day')) AND deleted = 0"},
  };
  const QString name = action->objectName();
  for (const auto &entry : kNewsFilters) {
    if (name == QLatin1String(entry.actionName)) {
      return QLatin1String(entry.sql);
    }
  }
  return {};
}
} // namespace

// ---------------------------------------------------------------------------
void MainWindow::createNewsTab(int index)
{
  currentNewsTab = static_cast<NewsTabWidget *>(stackedWidget_->widget(index));
  currentNewsTab->setSettings();
  currentNewsTab->retranslateStrings();
  currentNewsTab->setBrowserPosition();

  newsModel_ = currentNewsTab->newsModel_;
  newsView_ = currentNewsTab->newsView_;
}

/** @brief Process updating news list
 *---------------------------------------------------------------------------*/
void MainWindow::slotUpdateNews(int refresh)
{
  if (mainApp->isClosing() || !currentNewsTab ||
      currentNewsTab->type_ >= NewsTabWidget::TabTypeDownloads) return;
  auto databaseAccess = Database::tryAccess();
  if (!databaseAccess.owns_lock()) {
    const QPointer<NewsTabWidget> tab(currentNewsTab);
    const int feedId = tab->feedId_;
    const auto type = tab->type_;
    const int labelId = type == NewsTabWidget::TabTypeLabel ? tab->labelId_ : -1;
    deferDatabaseUi(DeferredDatabaseUi::NewsRefresh, [this, tab, feedId, type, labelId, refresh] {
      // A permanent tab can have been reused for a different feed/category.
      if (tab && tab == currentNewsTab && tab->feedId_ == feedId && tab->type_ == type &&
          (type != NewsTabWidget::TabTypeLabel || tab->labelId_ == labelId))
        slotUpdateNews(refresh);
    });
    return;
  }
  deferredDatabaseUi_.erase(DeferredDatabaseUi::NewsRefresh);

  int newsId = newsModel_->index(
        newsView_->currentIndex().row(), newsModel_->fieldIndex("id")).data(Qt::EditRole).toInt();

  newsModel_->select();

  if (newsModel_->rowCount() != 0) {
    while (newsModel_->canFetchMore())
      newsModel_->fetchMore();
  }

  currentNewsTab->loadNewspaper(refresh);

  QModelIndex index = newsModel_->index(0, newsModel_->fieldIndex("id"));
  QModelIndexList indexList = newsModel_->match(index, Qt::EditRole, newsId);
  if (indexList.count()) {
    int newsRow = indexList.first().row();
    newsView_->setCurrentIndex(newsModel_->index(newsRow, newsModel_->fieldIndex("title")));
  } else {
    currentNewsTab->currentNewsIdOld = newsId;
    currentNewsTab->hideArticleContent();
  }
}

// ----------------------------------------------------------------------------
bool MainWindow::openArticleUrl(const QUrl &url)
{
  // Preserve eligibility across a batch even if the first link takes focus.
  const bool returnFocus = AppSettings::returnFocusAfterLink.get() &&
      (isActiveWindow() || returnFocusAfterLinkTimer_.isActive()) &&
      isVisible() && !isMinimized() && !mainApp->isClosing() &&
      url.scheme() != QLatin1String("mailto");
  returnFocusAfterLinkTimer_.stop();
  const bool opened = mainApp->openExternalUrl(url);
  if (opened && returnFocus && isVisible() && !isMinimized() &&
      !mainApp->isClosing())
    returnFocusAfterLinkTimer_.start();
  return opened;
}

/** @brief Set filter for news list
 *---------------------------------------------------------------------------*/
void MainWindow::setNewsFilter(QAction* pAct, bool clicked)
{
  if (!currentNewsTab || currentNewsTab->type_ != NewsTabWidget::TabTypeFeed) return;
  ++newsFilterRequest_;
  if (!clicked) {
    applyNewsFilter(pAct, false);
    return;
  }

  // Queue behind pending read=1 writes from article selection.
  const int feedId = currentNewsTab->feedId_;
  emit prepareNewsFilter(feedId, feedsModel_->isFolder(feedsModel_->indexById(feedId)),
                         newsFilterRequest_);
}

void MainWindow::finishNewsFilter(int feedId, quint64 request)
{
  if (mainApp->isClosing() || request != newsFilterRequest_ || !currentNewsTab ||
      currentNewsTab->type_ != NewsTabWidget::TabTypeFeed || currentNewsTab->feedId_ != feedId)
    return;

  auto databaseAccess = Database::tryAccess();
  if (!databaseAccess.owns_lock()) {
    deferDatabaseUi(DeferredDatabaseUi::NewsFilter, [this, feedId, request] {
      finishNewsFilter(feedId, request);
    });
    return;
  }
  if (auto *action = newsFilterGroup_->checkedAction())
    applyNewsFilter(action, true);
}

void MainWindow::applyNewsFilter(QAction *pAct, bool clicked)
{
  QModelIndex index = newsView_->currentIndex();
  int feedId = currentNewsTab->feedId_;
  int newsId = newsModel_->index(
        index.row(), newsModel_->fieldIndex("id")).data(Qt::EditRole).toInt();

  currentNewsTab->feedFilterStr_ = buildFeedNewsFilter(feedId, pAct);

  // ... add filter from "search"
  QString filterStr = currentNewsTab->feedFilterStr_;
  currentNewsTab->appendSearchFilter(filterStr);

  newsModel_->setFilter(filterStr);
  while (newsModel_->canFetchMore())
    newsModel_->fetchMore();

  currentNewsTab->loadNewspaper();

  // Set icon right before user click
  if (pAct->objectName() == "filterNewsAll_") newsFilter_->setIcon(AppIcon::icon(":/icons/filter-inactive"));
  else newsFilter_->setIcon(AppIcon::icon(":/icons/filter-active"));

  // Set focus on previous displayed feed, if user click has been
  if (clicked) {
    QModelIndex index = newsModel_->index(0, newsModel_->fieldIndex("id"));
    QModelIndexList indexList = newsModel_->match(index, Qt::EditRole, newsId);
    if (indexList.count()) {
      int newsRow = indexList.first().row();
      newsView_->setCurrentIndex(newsModel_->index(newsRow, newsModel_->fieldIndex("title")));
    } else {
      currentNewsTab->currentNewsIdOld = newsId;
      currentNewsTab->hideArticleContent();
    }
  }

  // Store filter to enable it as "last used filter"
  if (pAct->objectName() != mainNewsFilter_)
    newsFilterAction_ = pAct;
}

/** @brief Mark feed Read while clicking on unfocused one
 *---------------------------------------------------------------------------*/
void MainWindow::setFeedRead(int type, int feedId, FeedReedType feedReadType,
                             NewsTabWidget *widgetTab, int idException)
{
  if ((type >= NewsTabWidget::TabTypeDownloads) || (type == NewsTabWidget::TabTypeDel))
    return;

  if ((type == NewsTabWidget::TabTypeFeed) && (feedReadType != FeedReadSwitchingTab)) {
    if (feedId <= -1) return;

    QList<int> idNewsList;
    const bool markAllRead =
        ((feedReadType == FeedReadSwitchingFeed) && markReadSwitchingFeed_) ||
        ((feedReadType == FeedReadClosingTab) && markReadClosingTab_) ||
        ((feedReadType == FeedReadPlaceToTray) && markReadMinimize_);
    const int articleToMarkRead = markNewsReadOn_ && markPrevNewsRead_
        ? lastFeedArticle_.value(feedId) : 0;
    emit signalSetFeedRead(feedReadType, feedId, idException, idNewsList,
                           markAllRead, articleToMarkRead);
  } else if (widgetTab) {
    int cnt = widgetTab->newsModel_->rowCount();
    if (cnt == 0) return;

    QList<int> idNewsList;
    for (int i = cnt-1; i >= 0; --i) {
      int newsId = widgetTab->newsModel_->index(i, widgetTab->newsModel_->fieldIndex("id")).data().toInt();
      idNewsList.append(newsId);
    }
    for (int i = 0; i < stackedWidget_->count(); i++) {
      NewsTabWidget *widget = static_cast<NewsTabWidget *>(stackedWidget_->widget(i));
      if ((widget->type_ < NewsTabWidget::TabTypeDownloads) &&
          !((feedReadType == FeedReadSwitchingFeed) && (i == TAB_WIDGET_PERMANENT))) {
        int row = widget->newsView_->currentIndex().row();
        int newsId = widget->newsModel_->index(row, widget->newsModel_->fieldIndex("id")).data().toInt();
        idNewsList.removeOne(newsId);
      }
    }
    emit signalSetFeedRead(FeedReadSwitchingTab, feedId, idException, idNewsList);
  }
}

/** @brief Refresh news view (After mark all feeds or one feed read)
 *---------------------------------------------------------------------------*/
void MainWindow::slotRefreshNewsView(int nextUnread)
{
  if (mainApp->isClosing() || !currentNewsTab || !currentNewsTab->supportsArticles()) return;
  deferredDatabaseUi_.erase(DeferredDatabaseUi::RefreshNewsView);
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    const QPointer<NewsTabWidget> tab(currentNewsTab);
    const int feedId = tab->feedId_;
    const auto type = tab->type_;
    const int label = type == NewsTabWidget::TabTypeLabel ? tab->labelId_ : -1;
    deferDatabaseUi(DeferredDatabaseUi::RefreshNewsView, [this, tab, feedId, type, label, nextUnread] {
      if (tab && tab == currentNewsTab && tab->feedId_ == feedId && tab->type_ == type &&
          (type != NewsTabWidget::TabTypeLabel || tab->labelId_ == label))
        slotRefreshNewsView(nextUnread);
    });
    return;
  }
  if (nextUnread == 1) {
    feedsView_->clearSelection();
    QModelIndex indexNextUnread =
        feedsView_->indexNextUnread(feedsView_->currentIndex());
    feedsView_->setCurrentIndex(indexNextUnread);
    slotFeedClicked(indexNextUnread);
  } else if ((tabBar_->currentIndex() == TAB_WIDGET_PERMANENT) && (nextUnread == -1)) {
    QModelIndex index = feedsProxyModel_->index(-1, "text");
    feedsView_->setCurrentIndex(index);
    slotFeedClicked(index);
  } else {
    int currentRow = newsView_->currentIndex().row();

    newsModel_->select();

    while (newsModel_->canFetchMore())
      newsModel_->fetchMore();

    currentNewsTab->loadNewspaper(NewsTabWidget::RefreshWithPos);

    newsView_->setCurrentIndex(newsModel_->index(currentRow, newsModel_->fieldIndex("title")));
  }
}

// ----------------------------------------------------------------------------
void MainWindow::slotNewsFilter()
{
  if (newsFilterGroup_->checkedAction()->objectName() == mainNewsFilter_) {
    if (newsFilterAction_ != nullptr) {
      newsFilterAction_->setChecked(true);
      setNewsFilter(newsFilterAction_);
    } else {
      popupToolbarMenu(newsFilter_, newsFilterMenu_);
    }
  } else {
    const auto filterActions = newsFilterGroup_->actions();
    for (QAction *action : filterActions) {
      if (action->objectName() == mainNewsFilter_) {
        action->setChecked(true);
        setNewsFilter(action);
        break;
      }
    }
  }
}

/** @brief Open feed in a new tab
 *---------------------------------------------------------------------------*/
void MainWindow::slotOpenFeedNewTab()
{
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    showMessageStatusBar(tr("The database is busy. Please try again shortly."), 5000);
    return;
  }
  if (stackedWidget_->count() && currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads) {
    setFeedRead(currentNewsTab->type_, currentNewsTab->feedId_, FeedReadSwitchingTab, currentNewsTab);
    currentNewsTab->newsHeader_->captureColumnLayout(currentNewsTab);
    articleLayout_.splitterState = currentNewsTab->newsTabWidgetSplitter_->saveState();
  }

  QModelIndexList indexList = selectedFeedIndexes();
  QModelIndex index = indexList.takeFirst();
  feedsView_->selectIdEn_ = false;
  feedsView_->setCurrentIndex(index);
  showFeed(feedsProxyModel_->mapToSource(index), true, openingFeedAction_);

  for (const QModelIndex &indexProxy : std::as_const(indexList)) {
    QModelIndex index = feedsProxyModel_->mapToSource(indexProxy);
    creatFeedTab(feedsModel_->dataField(index, "id").toInt(),
                 feedsModel_->dataField(index, "parentId").toInt());
  }
}

void MainWindow::slotOpenCategoryNewTab()
{
  slotCategoriesClicked(categoriesTree_->currentItem(), 0, true);
}

/** @brief Close tab with \a index
 *---------------------------------------------------------------------------*/
void MainWindow::slotCloseTab(int index)
{
  if (index > 0 && index < stackedWidget_->count()) {
    NewsTabWidget *widget = static_cast<NewsTabWidget *>(stackedWidget_->widget(index));

    setFeedRead(widget->type_, widget->feedId_, FeedReadClosingTab, widget);

    // Detach before removing the tab. Its deferred destruction must not
    // take the manager back from a newly opened Downloads tab.
    if (widget->type_ == NewsTabWidget::TabTypeDownloads) {
      downloadManager_->hide();
      downloadManager_->setParent(this);
    }
    stackedWidget_->removeWidget(widget);
    tabBar_->removeTab(index);
    // A deferred switch may have left the closing page active even though
    // removing its tab did not change the bar's selected index.
    if (currentNewsTab == widget)
      slotTabCurrentChanged(tabBar_->currentIndex());
    widget->disconnectObjects();
    widget->newsTitleLabel_->deleteLater();
    widget->deleteLater();
  }
}

/** @brief Switch to tab with index \a index
 *---------------------------------------------------------------------------*/
void MainWindow::slotTabCurrentChanged(int index)
{
  if (mainApp->isClosing() || index < 0 || index >= stackedWidget_->count() ||
      index != tabBar_->currentIndex()) return;
  auto *widget = static_cast<NewsTabWidget *>(stackedWidget_->widget(index));
  const bool currentTabAlive = stackedWidget_->indexOf(currentNewsTab) >= 0;
  // New and repurposed pages are already prepared by their caller. Removing
  // a background tab can also renumber the same page without leaving it.
  const bool switching = widget != currentNewsTab;
  auto databaseAccess = Database::tryAccess();
  // Closing a tab must replace currentNewsTab before deleteLater destroys it.
  // Only an ordinary switch between live tabs can safely be deferred.
  if (switching && !databaseAccess.owns_lock() && currentTabAlive) {
    const QPointer<QWidget> tab(stackedWidget_->widget(index));
    deferDatabaseUi(DeferredDatabaseUi::TabSelection, [this, tab] {
      if (tab && stackedWidget_->widget(tabBar_->currentIndex()) == tab)
        slotTabCurrentChanged(stackedWidget_->indexOf(tab));
    });
    return;
  }
  deferredDatabaseUi_.erase(DeferredDatabaseUi::TabSelection);

  if (index == TAB_WIDGET_PERMANENT) {
    feedsWidgetVisibleAct_->setChecked(showFeedsTabPermanent_);
    slotVisibledFeedsWidget();
  } else {
    if (hideFeedsOpenTab_) {
      feedsWidgetVisibleAct_->setChecked(false);
      slotVisibledFeedsWidget();
    }
  }

  stackedWidget_->setCurrentIndex(index);

  if (!switching) {
    widget->updateActionStates();
    return;
  }
  if (widget->type_ == NewsTabWidget::TabTypeFeed || !widget->supportsArticles())
    categoriesTree_->setCurrentIndex(QModelIndex());
  if (widget->type_ != NewsTabWidget::TabTypeFeed) {
    feedsView_->setCurrentIndex(QModelIndex());
    feedProperties_->setEnabled(false);
  }
  if (feedSearchSelection_)
    feedSearchSelection_ = widget->type_ == NewsTabWidget::TabTypeFeed ? widget->feedId_ : 0;

  if (currentTabAlive && currentNewsTab->supportsArticles()) {
    setFeedRead(currentNewsTab->type_, currentNewsTab->feedId_, FeedReadSwitchingTab, currentNewsTab);

    currentNewsTab->newsHeader_->captureColumnLayout(currentNewsTab);
    articleLayout_.splitterState = currentNewsTab->newsTabWidgetSplitter_->saveState();
  }

  if (widget->type_ == NewsTabWidget::TabTypeFeed) {
    currentNewsTab = widget;
    currentNewsTab->setSettings(false);
    currentNewsTab->retranslateStrings();
    currentNewsTab->setBrowserPosition();

    newsModel_ = currentNewsTab->newsModel_;
    newsView_ = currentNewsTab->newsView_;

    QModelIndex feedIndex = feedsProxyModel_->mapFromSource(feedsModel_->indexById(widget->feedId_));
    feedsView_->setCurrentIndex(feedIndex);
    feedProperties_->setEnabled(feedIndex.isValid());

    setFeedsFilter(false);

    slotUpdateNews(NewsTabWidget::RefreshWithPos);
    if (widget->feedId_ && widget->isVisible())
      newsView_->setFocus();
    else
      feedsView_->setFocus();

    statusBarController_->setCountsVisible(widget->feedId_, widget->feedId_);
  } else if (widget->type_ == NewsTabWidget::TabTypeDownloads) {
    statusBarController_->setCountsVisible(false, false);
    downloadManager_->show();
    currentNewsTab = widget;
    currentNewsTab->retranslateStrings();
  } else {
    QList<QTreeWidgetItem *> treeItems;
    if (widget->type_ == NewsTabWidget::TabTypeLabel) {
      treeItems = categoriesTree_->findItems(QString::number(widget->labelId_),
                                             Qt::MatchFixedString|Qt::MatchRecursive,
                                             2);
    } else {
      treeItems = categoriesTree_->findItems(QString::number(widget->type_),
                                             Qt::MatchFixedString,
                                             1);
    }
    // A removed label must not prevent switching away from a closing tab.
    categoriesTree_->setCurrentItem(treeItems.value(0));

    currentNewsTab = widget;
    currentNewsTab->setSettings(false);
    currentNewsTab->retranslateStrings();
    currentNewsTab->setBrowserPosition();

    newsModel_ = currentNewsTab->newsModel_;
    newsView_ = currentNewsTab->newsView_;

    slotUpdateNews(NewsTabWidget::RefreshWithPos);
    newsView_->setFocus();

    const auto *category = categoriesTree_->currentItem();
    const int unreadCount = category ? widget->getUnreadCount(category->text(4)) : 0;
    int allCount = widget->newsModel_->rowCount();
    setStatusCounts(unreadCount, allCount);

    statusBarController_->setCountsVisible(widget->type_ != NewsTabWidget::TabTypeDel, true);
  }

  setTextTitle(widget->tabTitle(), widget);
  currentNewsTab->updateActionStates();
}

/** @brief Process tab moving
 *----------------------------------------------------------------------------*/
void MainWindow::slotTabMoved(int fromIndex, int toIndex)
{
  stackedWidget_->insertWidget(toIndex, stackedWidget_->widget(fromIndex));
}

void MainWindow::updateSavePageActionText()
{
  savePageAsAct_->setText(newsLayout_ == 0 ? tr("Save Article As...") : tr("Save Page As..."));
}

void MainWindow::setNewsLayout(QAction *action)
{
  newsLayout_ = action->data().toInt();
  updateSavePageActionText();
  switch (newsLayout_) {
  case 1:
    layoutToggle_->setIcon(AppIcon::icon(":/icons/layout-newspaper"));
    break;
  default:
    layoutToggle_->setIcon(AppIcon::icon(":/icons/layout-classic"));
  }
  currentNewsTab->setNewsLayout();
}

void MainWindow::setNewsLayout()
{
  if ((newsLayout_ + 1) >= layoutGroup_->actions().count())
    layoutGroup_->actions().at(0)->setChecked(true);
  else
    layoutGroup_->actions().at(newsLayout_ + 1)->setChecked(true);
  setNewsLayout(layoutGroup_->checkedAction());
}

/** @brief Set browser position
 *---------------------------------------------------------------------------*/
void MainWindow::setBrowserPosition(QAction *action)
{
  browserPosition_ = action->data().toInt();
  currentNewsTab->setBrowserPosition();
}

// ----------------------------------------------------------------------------
QString MainWindow::buildFeedNewsFilter(int feedId, const QAction *filterAction) const
{
  QString filter;
  if (feedsModel_->isFolder(feedsModel_->indexById(feedId))) {
    filter = QStringLiteral("(%1) AND ").arg(FeedReadState::getIdFeedsString(db_, feedId));
  } else {
    filter = QStringLiteral("feedId=%1 AND ").arg(feedId);
  }
  filter.append(newsFilterCondition(filterAction));
  return filter;
}

void MainWindow::selectArticleOnOpen(NewsTabWidget *tab, int openingAction)
{
  if (!tab) return;
  NewsModel *model = tab->newsModel_;
  NewsView *view = tab->newsView_;

  int newsRow = -1;
  if (openingAction == 0) {
    int currentNewsId = 0;
    if (tab->type_ == NewsTabWidget::TabTypeFeed)
      currentNewsId = lastFeedArticle_.value(tab->feedId_);
    else if (tab->type_ == NewsTabWidget::TabTypeLabel)
      currentNewsId = lastLabelArticle_.value(tab->labelId_);
    if (currentNewsId > 0) {
      const QModelIndex index = model->index(0, model->fieldIndex(QStringLiteral("id")));
      const QModelIndexList indexList = model->match(index, Qt::EditRole, currentNewsId);
      if (!indexList.isEmpty()) newsRow = indexList.first().row();
    }
  } else if (openingAction == 1) {
    newsRow = 0;
  } else if (openingAction == 3 || openingAction == OpenFirstUnread || openingAction == OpenLastUnread) {
    const bool forward = openingAction == OpenFirstUnread ||
        (openingAction == 3 && view->header()->sortIndicatorOrder() != Qt::DescendingOrder);
    newsRow = tab->findUnreadNews(forward, forward ? 0 : model->rowCount() - 1, -1);
  }

  const int titleCol = model->fieldIndex(QStringLiteral("title"));
  const QModelIndex title = model->index(newsRow, titleCol);
  const bool unreadNavigation = openingAction == OpenFirstUnread || openingAction == OpenLastUnread;
  if (unreadNavigation && title.isValid()) {
    view->selectionModel()->setCurrentIndex(
        title, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    view->scrollTo(title, QAbstractItemView::EnsureVisible);
  } else {
    view->setCurrentIndex(title);
  }
  if (newsRow == -1) view->verticalScrollBar()->setValue(newsRow);

  if (unreadNavigation || (openingAction != 2 && openArticleOnFeedSelection_)) {
    tab->slotNewsViewSelected(title);
  } else {
    tab->slotNewsViewSelected(model->index(-1, titleCol));
  }
  if (tab->type_ == NewsTabWidget::TabTypeFeed && !unreadNavigation &&
      (openingAction == 2 || !openArticleOnFeedSelection_)) {
    const int id = model->index(newsRow, model->fieldIndex("id")).data(Qt::EditRole).toInt();
    if (id > 0) lastFeedArticle_.insert(tab->feedId_, id);
    else lastFeedArticle_.remove(tab->feedId_);
  }
}

void MainWindow::creatFeedTab(int feedId, int feedParId)
{
  QSqlQuery q;
  q.exec(QString("SELECT text, image, xmlUrl FROM feeds WHERE id=='%1'").arg(feedId));

  if (q.next()) {
    NewsTabWidget *widget = new NewsTabWidget(this, NewsTabWidget::TabTypeFeed, feedId, feedParId);
    addTab(widget);
    widget->setSettings();
    widget->retranslateStrings();
    widget->setBrowserPosition();

    widget->newsIconTitle_->setIcon(
        q.value(2).toString().isEmpty() ? AppIcon::icon(":/icons/folder")
        : AppIcon::feed(defaultIconFeeds_ ? QByteArray() : QByteArray::fromBase64(q.value(1).toByteArray())));
    widget->setTextTab(q.value(0).toString());

    widget->feedFilterStr_ = buildFeedNewsFilter(feedId, newsFilterGroup_->checkedAction());
    widget->newsModel_->setFilter(widget->feedFilterStr_);

    if (widget->newsModel_->rowCount() != 0) {
      while (widget->newsModel_->canFetchMore())
        widget->newsModel_->fetchMore();
    }

    widget->loadNewspaper();

    selectArticleOnOpen(widget, openingFeedAction_);
  }
}

/** @brief Open news using Enter key
 *---------------------------------------------------------------------------*/
void MainWindow::slotOpenSelectedArticle()
{
  if (!newsView_->hasFocus()) return;
  currentNewsTab->slotNewsViewSelected(newsView_->currentIndex());
}
// ----------------------------------------------------------------------------
void MainWindow::slotNewsUpPressed()
{
  currentNewsTab->slotNewsUpPressed();
}
// ----------------------------------------------------------------------------
void MainWindow::slotNewsDownPressed()
{
  currentNewsTab->slotNewsDownPressed();
}
// ----------------------------------------------------------------------------
void MainWindow::slotNewsPageUpPressed()
{
  currentNewsTab->slotNewsPageUpPressed();
}
// ----------------------------------------------------------------------------
void MainWindow::slotNewsPageDownPressed()
{
  currentNewsTab->slotNewsPageDownPressed();
}
// ----------------------------------------------------------------------------
void MainWindow::markNewsRead()
{
  currentNewsTab->markNewsRead();
}
// ----------------------------------------------------------------------------
void MainWindow::markAllNewsRead()
{
  currentNewsTab->markAllNewsRead();
}
// ----------------------------------------------------------------------------
void MainWindow::markNewsStar()
{
  currentNewsTab->markNewsStar();
}
// ----------------------------------------------------------------------------
void MainWindow::deleteNews()
{
  currentNewsTab->deleteNews();
}
// ----------------------------------------------------------------------------
void MainWindow::deleteAllNewsList()
{
  currentNewsTab->deleteAllNewsList();
}
// ----------------------------------------------------------------------------
void MainWindow::restoreNews()
{
  currentNewsTab->restoreNews();
}
// ----------------------------------------------------------------------------
void MainWindow::openInExternalBrowserNews()
{
  currentNewsTab->openInExternalBrowserNews();
}

/** @brief Copy news URL-link
 *----------------------------------------------------------------------------*/
void MainWindow::slotCopyLinkNews()
{
  currentNewsTab->slotCopyLinkNews();
}

void MainWindow::updateNewsActionStates(bool hasSelection, bool hasNews,
                                        bool hasArticle)
{
  const bool supportsArticles = currentNewsTab && currentNewsTab->supportsArticles();
  switchFocusAct_->setEnabled(supportsArticles);
  switchFocusPrevAct_->setEnabled(supportsArticles);
  newsKeyUpAct_->setEnabled(supportsArticles);
  newsKeyDownAct_->setEnabled(supportsArticles);
  newsKeyPageUpAct_->setEnabled(supportsArticles);
  newsKeyPageDownAct_->setEnabled(supportsArticles);
  restoreLastNewsAct_->setEnabled(supportsArticles);

  openDescriptionNewsAct_->setEnabled(hasSelection);
  openInExternalBrowserAct_->setEnabled(hasSelection);
  markNewsRead_->setEnabled(hasSelection);
  markStarAct_->setEnabled(hasSelection);
  newsLabelAction_->setEnabled(hasSelection);
  newsLabelMenuAction_->setEnabled(hasSelection);
  shareMenuAct_->setEnabled(hasSelection);
  deleteNewsAct_->setEnabled(hasSelection);
  restoreNewsAct_->setEnabled(hasSelection);
  copyLinkAct_->setEnabled(hasSelection);

  for (QAction *action : newsLabelGroup_->actions())
    action->setEnabled(hasSelection);
  for (QAction *action : shareGroup_->actions())
    action->setEnabled(hasSelection);

  markAllNewsRead_->setEnabled(hasNews);
  deleteAllNewsAct_->setEnabled(hasNews);

  autoLoadImagesToggle_->setEnabled(hasArticle);
  browserZoomMenu_->setEnabled(hasArticle);
  for (QAction *action : browserZoomGroup_->actions())
    action->setEnabled(hasArticle);
  printAct_->setEnabled(hasArticle);
  printPreviewAct_->setEnabled(hasArticle);
  savePageAsAct_->setEnabled(hasArticle);
  articlePageUpAct_->setEnabled(hasArticle);
  articlePageDownAct_->setEnabled(hasArticle);
}

void MainWindow::slotShowLabelsMenu()
{
  currentNewsTab->showLabelsMenu();
}
// ----------------------------------------------------------------------------
void MainWindow::slotArticlePageUp()
{
  QKeyEvent keyEvent(QEvent::KeyPress, Qt::Key_PageUp, Qt::NoModifier);
  QApplication::sendEvent(currentNewsTab->articleView_, &keyEvent);
}

void MainWindow::slotArticlePageDown()
{
  QKeyEvent keyEvent(QEvent::KeyPress, Qt::Key_PageDown, Qt::NoModifier);
  QApplication::sendEvent(currentNewsTab->articleView_, &keyEvent);
}
// ----------------------------------------------------------------------------
void MainWindow::setCurrentTab(int index)
{
  // Qt emits no signal if the bar already points at a deferred selection.
  if (tabBar_->currentIndex() != index)
    tabBar_->setCurrentIndex(index);
  else if (stackedWidget_->currentIndex() != index || stackedWidget_->widget(index) != currentNewsTab)
    slotTabCurrentChanged(index);
}

void MainWindow::reusePermanentTab()
{
  auto *page = static_cast<NewsTabWidget *>(stackedWidget_->widget(TAB_WIDGET_PERMANENT));
  if (currentNewsTab != page) {
    setFeedRead(currentNewsTab->type_, currentNewsTab->feedId_, FeedReadSwitchingTab, currentNewsTab);
    currentNewsTab = page;
    newsModel_ = page->newsModel_;
    newsView_ = page->newsView_;
  }
  setCurrentTab(TAB_WIDGET_PERMANENT);
}

/** @brief Set focus to search field (CTRL+F)
 *---------------------------------------------------------------------------*/
void MainWindow::findText()
{
  if (currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads) {
    if (!currentNewsTab->findText_->hasFocus()) {
      currentNewsTab->findText_->setFocus();
    } else {
      // After a model reset, explicitly keep an empty current index so Qt
      // won't make the first article current when the view regains focus.
      if (!newsView_->currentIndex().isValid() && !newsView_->selectionModel()->hasSelection())
        newsView_->setCurrentIndex(QModelIndex());
      newsView_->setFocus();
    }
  }
}

/** @brief Zooming in browser
 *---------------------------------------------------------------------------*/
void MainWindow::browserZoom(QAction *action)
{
  if (currentNewsTab->type_ == NewsTabWidget::TabTypeDownloads) return;

  if (action->objectName() == "zoomInAct") {
    if (currentNewsTab->articleView_->zoomFactor() < 5.0)
      currentNewsTab->articleView_->setZoomFactor(currentNewsTab->articleView_->zoomFactor()+0.1);
  } else if (action->objectName() == "zoomOutAct") {
    if (currentNewsTab->articleView_->zoomFactor() > 0.3)
      currentNewsTab->articleView_->setZoomFactor(currentNewsTab->articleView_->zoomFactor()-0.1);
  } else {
    currentNewsTab->articleView_->setZoomFactor(1);
  }
}

/** @brief Print browser page
 *---------------------------------------------------------------------------*/
void MainWindow::slotPrint()
{
  if (currentNewsTab->type_ == NewsTabWidget::TabTypeDownloads) return;
  QPrinter printer;
  printer.setDocName(tr("Article"));
  QPrintDialog dialog(&printer, this);
  if (dialog.exec() != QDialog::Accepted || mainApp->isClosing()) return;
  currentNewsTab->articleView_->print(&printer);
}

/** @brief Call print preview dialog
 *---------------------------------------------------------------------------*/
void MainWindow::slotPrintPreview()
{
  if (currentNewsTab->type_ == NewsTabWidget::TabTypeDownloads) return;
  QPrinter printer;
  printer.setDocName(tr("Article"));
  QPrintPreviewDialog dialog(&printer, this);
  dialog.setWindowFlags(dialog.windowFlags() | Qt::WindowMaximizeButtonHint);
  dialog.resize(650, 800);
  connect(&dialog, &QPrintPreviewDialog::paintRequested, currentNewsTab->articleView_, &ArticleView::print);
  dialog.exec();
}

/** @brief Set specified label for news
 *---------------------------------------------------------------------------*/
void MainWindow::setLabelNews(QAction *action)
{
  if (currentNewsTab->type_ >= NewsTabWidget::TabTypeDownloads) return;

  newsLabelAction_->setIcon(action->icon());
  newsLabelAction_->setToolTip(action->text());
  newsLabelAction_->setData(action->data());

  currentNewsTab->setLabelNews(action->data().toInt());
}

/** @brief Set last chosen label for news
 *---------------------------------------------------------------------------*/
void MainWindow::setDefaultLabelNews()
{
  if (currentNewsTab->type_ >= NewsTabWidget::TabTypeDownloads) return;

  currentNewsTab->setLabelNews(newsLabelAction_->data().toInt());
}

/** @brief Get Label that belong to current news
 *---------------------------------------------------------------------------*/
void MainWindow::getLabelNews()
{
  for (int i = 0; i < newsLabelGroup_->actions().count(); i++) {
    newsLabelGroup_->actions().at(i)->setChecked(false);
  }

  if (currentNewsTab->type_ >= NewsTabWidget::TabTypeDownloads) return;

  QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(
        newsModel_->fieldIndex("label"));
  if (!indexes.count()) return;

  if (indexes.count() == 1) {
    QModelIndex index = indexes.at(0);
    QStringList strLabelIdList = index.data(Qt::EditRole).toString().split(",", Qt::SkipEmptyParts);
    for (const QString &strLabelId : std::as_const(strLabelIdList)) {
      for (int i = 0; i < newsLabelGroup_->actions().count(); i++) {
        if (newsLabelGroup_->actions().at(i)->data().toString() == strLabelId)
          newsLabelGroup_->actions().at(i)->setChecked(true);
      }
    }
  } else {
    for (int i = 0; i < newsLabelGroup_->actions().count(); i++) {
      bool check = false;
      QString strLabelId = newsLabelGroup_->actions().at(i)->data().toString();
      for (int y = indexes.count()-1; y >= 0; --y) {
        QModelIndex index = indexes.at(y);
        QString strIdLabels = index.data(Qt::EditRole).toString();
        if (!strIdLabels.contains(QString(",%1,").arg(strLabelId))) {
          check = false;
          break;
        }
        check = true;
      }
      newsLabelGroup_->actions().at(i)->setChecked(check);
    }
  }
}

/** @brief Add tab widget to tabs stack widget
 *---------------------------------------------------------------------------*/
int MainWindow::addTab(NewsTabWidget *widget)
{
  int indexTab;
  if (openNewTabNextToActive_) {
    if (stackedWidget_->count()) tabBar_->insertTab(tabBar_->currentIndex()+1, "");
    indexTab = stackedWidget_->insertWidget(stackedWidget_->currentIndex()+1, widget);
  }
  else {
    if (stackedWidget_->count()) tabBar_->addTab("");
    indexTab = stackedWidget_->addWidget(widget);
  }
  tabBar_->setTabButton(indexTab,
                        QTabBar::LeftSide,
                        widget->newsTitleLabel_);

  return indexTab;
}

// ----------------------------------------------------------------------------
void MainWindow::reduceNewsList()
{
  currentNewsTab->reduceNewsList();
}
// ----------------------------------------------------------------------------
void MainWindow::increaseNewsList()
{
  currentNewsTab->increaseNewsList();
}

/** @brief Save browser current page to file
 *---------------------------------------------------------------------------*/
void MainWindow::slotSavePageAs()
{
  if (!currentNewsTab || currentNewsTab->type_ == NewsTabWidget::TabTypeDownloads) return;

  QString fileName;
  if (newsLayout_ == 0) {
    int row = currentNewsTab->newsView_->currentIndex().row();
    fileName = currentNewsTab->newsModel_->dataField(row, "title").toString();
  } else {
    if (currentNewsTab->type_ == NewsTabWidget::TabTypeFeed) {
      QModelIndex feedIndex = feedsView_->currentIndex();
      feedIndex = feedsProxyModel_->mapToSource(feedIndex);
      fileName = feedsModel_->dataField(feedIndex, "text").toString();
    } else if (auto *category = categoriesTree_->currentItem()) {
      fileName = category->text(0);
    }
  }
  const QString title = fileName.trimmed();
  fileName = Common::cleanSuggestedFilename(title);
  if (fileName.isEmpty()) fileName = tr("Article");
#ifdef Q_OS_WIN
  if (Common::isReservedDeviceName(fileName)) fileName.prepend(QLatin1Char('_'));
#endif

  const QString htmlFilter = tr("HTML Files (*.%1)").arg(QStringLiteral("html"));
  const QString textFilter = tr("Text files (*.%1)").arg(QStringLiteral("txt"));
  QString selectedFilter = htmlFilter;
  const QString caption = newsLayout_ == 0 ? tr("Save Article As...") : tr("Save Page As...");
  fileName = QFileDialog::getSaveFileName(this, caption, QDir::home().filePath(fileName),
                                          htmlFilter + QStringLiteral(";;") + textFilter,
                                          &selectedFilter, QFileDialog::DontConfirmOverwrite);
  if (mainApp->isClosing() || fileName.isEmpty()) return;

  // Native dialogs differ in whether they append the selected suffix.
  // Preserve dots in titles such as "Linux 7.3".
  const bool plainText = selectedFilter == textFilter;
  const QString suffix = QFileInfo(fileName).suffix().toLower();
  const bool htmlSuffix = suffix == QLatin1String("html") || suffix == QLatin1String("htm");
  if (plainText ? suffix != QLatin1String("txt") : !htmlSuffix) {
    if (htmlSuffix || suffix == QLatin1String("txt"))
      fileName.chop(suffix.size() + 1);
    fileName += plainText ? QStringLiteral(".txt") : QStringLiteral(".html");
  }

  // Only the final destination is relevant for overwrite confirmation.
  if (QFileInfo::exists(fileName) &&
      QMessageBox::question(this, caption,
                            tr("%1 already exists.\nDo you want to replace it?")
                                .arg(QDir::toNativeSeparators(fileName)),
                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    return;

  if (mainApp->isClosing()) return;

  QByteArray payload;
  if (plainText) {
    payload = currentNewsTab->articleView_->toPlainText().toUtf8();
  } else {
    QString html = currentNewsTab->articleView_->exportHtml();
    QRegularExpression reg("news_descriptions",
        QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    html = html.replace(reg, title.toHtmlEscaped());
    reg.setPattern(QStringLiteral("<img class=\"%1\"[^>]+>")
                       .arg(QRegularExpression::escape(ArticleLinks::iconClass())));
    html = html.remove(reg);
    QTextCodec *codec = QTextCodec::codecForHtml(html.toUtf8(),
                                                 QTextCodec::codecForName("UTF-8"));
    payload = codec ? codec->fromUnicode(html) : html.toUtf8();
  }

  auto failSave = [&](const QString &statusText, const QString &detail) {
    qWarning() << "Save As failed:" << fileName << detail;
    statusBar()->showMessage(statusText, 3000);
    QMessageBox::warning(this, caption,
                         tr("Could not save %1:\n%2").arg(fileName, detail));
  };

  QSaveFile file(fileName);
  if (!file.open(QIODevice::WriteOnly)) {
    failSave(tr("Save As: could not open file"), file.errorString());
    return;
  }
  if (file.write(payload) != payload.size()) {
    const QString detail = file.errorString();
    file.cancelWriting();
    failSave(tr("Save As failed"), detail);
    return;
  }
  if (!file.commit()) {
    failSave(tr("Save As failed"), file.errorString());
  }
}

/** @brief Restore last deleted news
 *---------------------------------------------------------------------------*/
void MainWindow::restoreLastNews()
{
  if (!currentNewsTab || !currentNewsTab->supportsArticles()) return;

  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    showMessageStatusBar(tr("The database is busy. Please try again shortly."), 5000);
    return;
  }
  const auto reportError = [this, &access](const QString &message, const QString &detail) {
    access.unlock();
    qWarning() << message << detail;
    QMessageBox::warning(this, tr("Restore Last Deleted Article"),
                         detail.isEmpty() ? message : message + QLatin1Char('\n') + detail);
  };
  QSqlQuery q(db_);
  if (!q.exec("SELECT id, feedId, deleteDate FROM news WHERE deleted=1 AND deleteDate!='' "
              "ORDER BY deleteDate DESC LIMIT 1") || !q.next()) {
    if (q.lastError().isValid())
      reportError(tr("Could not find the last deleted article."), q.lastError().text());
    return;
  }
  const int newsId = q.value(0).toInt();
  const int feedId = q.value(1).toInt();
  const QVariant deleteDate = q.value(2);
  q.finish();

  const QModelIndex curIndex = newsView_->currentIndex();
  const int newsIdCur = newsModel_->index(curIndex.row(), newsModel_->fieldIndex("id")).data().toInt();

  if (!q.prepare("UPDATE news SET deleted=0, deleteDate='' "
                 "WHERE id=? AND deleted=1 AND deleteDate=?")) {
    reportError(tr("Could not restore the article."), q.lastError().text());
    return;
  }
  q.addBindValue(newsId);
  q.addBindValue(deleteDate);
  if (!q.exec() || q.numRowsAffected() != 1) {
    reportError(tr("Could not restore the article."), q.lastError().text());
    return;
  }

  if (!newsModel_->select()) {
    const QString detail = newsModel_->lastError().text();
    slotUpdateStatus(feedId);
    recountCategoryCounts();
    reportError(tr("The article was restored, but the article list could not be refreshed."), detail);
    return;
  }
  currentNewsTab->loadNewspaper(NewsTabWidget::RefreshWithPos);

  QModelIndex index = newsModel_->index(0, newsModel_->fieldIndex("id"));
  QModelIndexList indexList = newsModel_->match(index, Qt::EditRole, newsIdCur);
  if (indexList.count()) {
    int newsRow = indexList.first().row();
    newsView_->setCurrentIndex(newsModel_->index(newsRow, newsModel_->fieldIndex("title")));
  }
  slotUpdateStatus(feedId);
  recountCategoryCounts();
}

void MainWindow::nextUnreadNews()
{
  navigateUnread(true);
}

void MainWindow::prevUnreadNews()
{
  navigateUnread(false);
}

void MainWindow::navigateUnread(bool next)
{
  if (!currentNewsTab || currentNewsTab->type_ >= NewsTabWidget::TabTypeDownloads ||
      mainApp->isClosing()) return;

  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    const QPointer<NewsTabWidget> tab(currentNewsTab);
    const int feedId = tab->feedId_;
    const auto type = tab->type_;
    const int label = tab->labelId_;
    deferDatabaseUi(DeferredDatabaseUi::UnreadNavigation, [this, tab, feedId, type, label, next] {
      if (tab && tab == currentNewsTab && tab->feedId_ == feedId &&
          tab->type_ == type && tab->labelId_ == label)
        navigateUnread(next);
    });
    return;
  }
  deferredDatabaseUi_.erase(DeferredDatabaseUi::UnreadNavigation);

  currentNewsTab->applyPendingArticleSearch();
  const int current = newsView_->currentIndex().row();
  const int edge = next ? 0 : newsModel_->rowCount() - 1;
  const int start = current < 0 ? edge : current + (next ? 1 : -1);
  int row = currentNewsTab->findUnreadNews(next, start, -1);

  // Folders, categories and article searches already represent a result set.
  const auto searching = [](NewsTabWidget *tab) {
    return !tab->findText_->text().isEmpty() &&
        tab->findText_->findGroup_->checkedAction()->objectName() != QLatin1String("findInBrowserAct");
  };
  if (row < 0 && currentNewsTab->type_ == NewsTabWidget::TabTypeFeed && !searching(currentNewsTab)) {
    const QModelIndex source = feedsModel_->indexById(currentNewsTab->feedId_);
    const QModelIndex origin = feedsProxyModel_->mapFromSource(source);
    if (origin.isValid() && !feedsModel_->isFolder(source)) {
      QModelIndex candidate = origin;
      bool wrapped = false;
      for (;;) {
        candidate = feedsView_->indexNextUnread(candidate, next ? 1 : 2);
        if (!candidate.isValid()) {
          if (wrapped) break;
          wrapped = true;
          continue;
        }
        const int id = feedsModel_->idByIndex(feedsProxyModel_->mapToSource(candidate));
        if (id == currentNewsTab->feedId_) break;

        // Unread counters include articles hidden by list filters. Check the
        // destination before switching, which can mark the old feed read.
        NewsTabWidget *existing = nullptr;
        for (int i = 0; i < stackedWidget_->count(); ++i) {
          auto *tab = static_cast<NewsTabWidget *>(stackedWidget_->widget(i));
          if (tab->type_ == NewsTabWidget::TabTypeFeed && tab->feedId_ == id) {
            existing = tab;
            break;
          }
        }
        auto *target = existing ? existing :
            static_cast<NewsTabWidget *>(stackedWidget_->widget(TAB_WIDGET_PERMANENT));
        if (searching(target)) continue;
        const QString filter = existing ? existing->newsModel_->filter() :
            buildFeedNewsFilter(id, newsFilterGroup_->checkedAction());
        QSqlQuery query(db_);
        if (!query.exec(QStringLiteral("SELECT 1 FROM news WHERE read=0 AND (%1) LIMIT 1").arg(filter)) ||
            (!query.next() && query.lastError().isValid())) {
          qWarning() << "Unread navigation failed:" << query.lastError();
          return;
        }
        if (!query.isValid()) continue;
        query.finish();

        // openFeed rejects multi-selection. Ignore any shortcut modifiers.
        feedsView_->selectionModel()->setCurrentIndex(
            candidate, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        feedsView_->scrollTo(candidate, QAbstractItemView::EnsureVisible);
        openFeed(candidate, next ? OpenFirstUnread : OpenLastUnread);
        return;
      }
    }
  }

  // Only revisit the other side of the current list after the tree wraps.
  if (row < 0 && current >= 0)
    row = currentNewsTab->findUnreadNews(next, edge, current);
  if (row < 0) return;

  const QModelIndex index = newsModel_->index(row, newsModel_->fieldIndex(QStringLiteral("title")));
  newsView_->selectionModel()->setCurrentIndex(
      index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  newsView_->scrollTo(index, QAbstractItemView::EnsureVisible);
  currentNewsTab->slotNewsViewSelected(index);
}

/** @brief Process news sharing
 *---------------------------------------------------------------------------*/
void MainWindow::slotShareNews(QAction *action)
{
  if (action->property("missingShareConfiguration").toBool()) {
    QMessageBox::information(this, tr("Article sharing"), shareConfigurationMessage_);
    return;
  }
  currentNewsTab->slotShareNews(action);
}
// ----------------------------------------------------------------------------
void MainWindow::showMenuShareNews()
{
  popupToolbarMenu(shareMenuAct_, shareMenu_,
                   currentNewsTab && currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads);
}

// ----------------------------------------------------------------------------
void MainWindow::showNewsMenu()
{
  if (currentNewsTab)
    newsSortByMenu_->setEnabled(currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads);
}
// ----------------------------------------------------------------------------
void MainWindow::showNewsSortByMenu()
{
  if (currentNewsTab->type_ >= NewsTabWidget::TabTypeDownloads) return;

  QListIterator<QAction *> iter(newsSortByColumnGroup_->actions());
  while (iter.hasNext()) {
    QAction *nextAction = iter.next();
    delete nextAction;
  }

  int section = currentNewsTab->newsHeader_->sortIndicatorSection();
  iter = currentNewsTab->newsHeader_->viewMenu_->actions();
  while (iter.hasNext()) {
    QAction *nextAction = iter.next();
    QAction *newsSortByColumnAct = new QAction(this);
    newsSortByColumnAct->setCheckable(true);
    newsSortByColumnAct->setText(nextAction->text());
    newsSortByColumnAct->setData(nextAction->data());
    if (nextAction->data().toInt() == section) {
      newsSortByColumnAct->setChecked(true);
    }
    newsSortByColumnGroup_->addAction(newsSortByColumnAct);
  }
  newsSortByMenu_->insertActions(newsSortByMenu_->actions().at(0),
                                 newsSortByColumnGroup_->actions());

  if (currentNewsTab->newsHeader_->sortIndicatorOrder() == Qt::AscendingOrder) {
    newsSortOrderGroup_->actions().at(0)->setChecked(true);
  } else {
    newsSortOrderGroup_->actions().at(1)->setChecked(true);
  }
}
// ----------------------------------------------------------------------------
void MainWindow::setNewsSortByColumn()
{
  if (currentNewsTab->type_ >= NewsTabWidget::TabTypeDownloads) return;

  int lIdx = newsSortByColumnGroup_->checkedAction()->data().toInt();
  if (newsSortOrderGroup_->actions().at(0)->isChecked()) {
    currentNewsTab->newsHeader_->setSortIndicator(lIdx, Qt::AscendingOrder);
  } else {
    currentNewsTab->newsHeader_->setSortIndicator(lIdx, Qt::DescendingOrder);
  }
}
