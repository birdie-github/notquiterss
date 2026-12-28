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
#include "app/mainapplication.h"
#include "articles/cleanup/newsretention.h"
#include "preferences/settings.h"
#include "platform/soundplayer.h"
#include <QDebug>
#include <utility>

#if defined(Q_OS_WIN)
#include <windows.h>
#endif

void MainWindow::NewNewsData::add(int feedId, int count)
{
  const int index = idFeedList_.indexOf(feedId);
  if (index < 0) {
    idFeedList_.append(feedId);
    cntNewsList_.append(count);
  } else {
    cntNewsList_[index] += count;
  }
}

void MainWindow::queueNotification(int feedId, int newCount)
{
  if (mainApp->isClosing()) return;
  if (newCount > 0) {
    const bool selected = !onlySelectedFeeds_ || idFeedsNotifyList_.contains(feedId);
    if (selected) recentNews.add(feedId, newCount);

    if (!showNotifyOn_ && soundNewNews_)
      soundOnlyPending_ = true;
    else if (showNotifyOn_ && selected && !(showNotifyInactiveApp_ && isActiveWindow()))
      newNews.add(feedId, newCount);
  }

  // The last feed may be unchanged or time out. Standalone wizard additions
  // have no worker cycle and can notify immediately.
  if (!feedUpdateActive_ && (soundOnlyPending_ || !newNews.idFeedList_.isEmpty()))
    QTimer::singleShot(0, this, [this] { showNotification(); });
}

void MainWindow::showNotification(bool bShowRecentNews)
{
  if (mainApp->isClosing()) return;
  if (!bShowRecentNews) {
    // A new refresh may have started before queued delivery or popup dismissal.
    if (feedUpdateActive_) return;
    const bool soundOnly = std::exchange(soundOnlyPending_, false);
    if (!showNotifyOn_) {
      newNews = {};
      if (soundOnly && soundNewNews_) slotPlaySound(soundNotifyPath_);
      return;
    }
  }

  // Keep the entire batch (including its sound) until the visible popup closes.
  if (notificationWidget) return;
  const NewNewsData curNews = bShowRecentNews ? recentNews : std::exchange(newNews, NewNewsData{});
  if (curNews.idFeedList_.isEmpty()) return;
  if (!showNotifyOn_ || (showNotifyInactiveApp_ && isActiveWindow())) return;

#if defined(Q_OS_WIN)
  if (fullscreenModeNotify_) {
    const HWND foreground = GetForegroundWindow();
    const HWND desktop = GetDesktopWindow();
    RECT bounds, screen;
    if (foreground && foreground != desktop && foreground != GetShellWindow() &&
        GetWindowRect(desktop, &screen) && GetWindowRect(foreground, &bounds) &&
        EqualRect(&screen, &bounds))
      return;
  }
#endif

  timerTrayOpenNotify.stop();

  auto widget = std::make_unique<NotificationWidget>(curNews.idFeedList_, curNews.cntNewsList_,
                                                    idColorList_, colorList_, this);
  if (widget->idNewsList().isEmpty()) return;

  notificationWidget = std::move(widget);
  auto *popup = notificationWidget.get();
  connect(popup, &NotificationWidget::signalShow, this, [this] { showWindows(); });
  connect(popup, &NotificationWidget::signalClose, this, &MainWindow::dismissNotification);
  connect(popup, &NotificationWidget::signalOpenNews, this, &MainWindow::slotOpenNew);
  connect(popup, &NotificationWidget::signalMarkRead,
          this, &MainWindow::slotMarkReadNewsInNotification);
  connect(popup, &NotificationWidget::signalMarkAllRead,
          this, &MainWindow::slotMarkAllReadNewsInNotification);

  popup->show();
  if (!mainApp->isClosing() && !bShowRecentNews && soundNewNews_)
    soundPlayer_->play(mainApp->absolutePath(soundNotifyPath_), SoundPlayer::Mode::Interrupt);
}

void MainWindow::dismissNotification()
{
  if (!notificationWidget) return;
  // closeEvent also stops the timer and blocks direct article actions.
  notificationWidget->disconnect(this);
  notificationWidget->close();
  // Keep ownership through shutdown even if deferred deletes stop running.
  if (mainApp->isClosing()) return;

  notificationWidget.release()->deleteLater();
  if (!newNews.idFeedList_.isEmpty())
    QTimer::singleShot(0, this, [this] { showNotification(); });
}

void MainWindow::slotAddColorList(int id, const QString &color)
{
  if (mainApp->isClosing()) return;
  if (idColorList_.indexOf(id) == -1)
  {
    idColorList_.append(id);
    colorList_.append(color);
  }
}

/** @brief Show news on click in notification window
 *---------------------------------------------------------------------------*/
void MainWindow::slotOpenNew(int feedId, int newsId)
{
  openingFeedAction_ = 0;
  openArticleOnFeedSelection_ = true;

  QModelIndex feedIndex = feedsModel_->indexById(feedId);
  feedsView_->setCurrentIndex(feedsProxyModel_->mapFromSource(feedIndex));

  if (stackedWidget_->count() && currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads) {
    currentNewsTab->newsHeader_->captureColumnLayout(currentNewsTab);
  }

  // Search open tab containing this feed
  int indexTab = -1;
  for (int i = 0; i < stackedWidget_->count(); i++) {
    NewsTabWidget *widget = static_cast<NewsTabWidget *>(stackedWidget_->widget(i));
    if (widget->feedId_ == feedId) {
      indexTab = i;
      break;
    }
  }

  if (indexTab == -1) {
    if (tabBar_->currentIndex() != TAB_WIDGET_PERMANENT) {
      setFeedRead(currentNewsTab->type_, currentNewsTab->feedId_, FeedReadSwitchingTab, currentNewsTab);

      updateCurrentTab_ = false;
      tabBar_->setCurrentIndex(TAB_WIDGET_PERMANENT);
      updateCurrentTab_ = true;

      currentNewsTab = static_cast<NewsTabWidget *>(stackedWidget_->widget(TAB_WIDGET_PERMANENT));
      newsModel_ = currentNewsTab->newsModel_;
      newsView_ = currentNewsTab->newsView_;
    } else {
      if (stackedWidget_->count() && currentNewsTab->type_ != NewsTabWidget::TabTypeFeed) {
        setFeedRead(currentNewsTab->type_, currentNewsTab->feedId_, FeedReadSwitchingFeed, currentNewsTab);
      } else {
        // Mark previous feed Read while switching to another feed
        setFeedRead(NewsTabWidget::TabTypeFeed, feedIdOld_, FeedReadSwitchingFeed, 0, feedId);
      }

      categoriesTree_->setCurrentIndex(QModelIndex());
    }
  } else {
    tabBar_->setCurrentIndex(indexTab);
  }
  lastFeedArticle_.insert(feedId, newsId);
  slotFeedSelected(feedIndex);
  feedsView_->repaint();
  feedIdOld_ = feedId;

  openingFeedAction_ = AppSettings::openingFeedAction.get();
  openArticleOnFeedSelection_ = AppSettings::openArticleOnFeedSelection.get();
  showWindows();
  newsView_->setFocus();
}

void MainWindow::slotMarkReadNewsInNotification(int feedId, int newsId, int read)
{
  QSqlQuery q;
  bool showNews = false;
  if (currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads) {
    int cnt = newsModel_->rowCount();
    for (int i = 0; i < cnt; ++i) {
      if (newsId == newsModel_->index(i, newsModel_->fieldIndex("id")).data().toInt()) {
        if (read == 1) {
          if (newsModel_->index(i, newsModel_->fieldIndex("new")).data(Qt::EditRole).toInt() == 1) {
            newsModel_->setData(
                  newsModel_->index(i, newsModel_->fieldIndex("new")),
                  0);
            q.exec(QString("UPDATE news SET new=0 WHERE id=='%1'").arg(newsId));
          }
          if (newsModel_->index(i, newsModel_->fieldIndex("read")).data(Qt::EditRole).toInt() == 0) {
            newsModel_->setData(
                  newsModel_->index(i, newsModel_->fieldIndex("read")),
                  1);
            q.exec(QString("UPDATE news SET read=1 WHERE id=='%1'").arg(newsId));
          }
        } else {
          if (newsModel_->index(i, newsModel_->fieldIndex("read")).data(Qt::EditRole).toInt() != 0) {
            newsModel_->setData(
                  newsModel_->index(i, newsModel_->fieldIndex("read")),
                  0);
            q.exec(QString("UPDATE news SET read=0 WHERE id=='%1'").arg(newsId));
          }
        }

        newsView_->viewport()->update();
        showNews = true;
        break;
      }
    }
  }

  if (!showNews) {
    q.exec(QString("UPDATE news SET new=0, read='%1' WHERE id=='%2'").
           arg(read).arg(newsId));
  }

  slotUpdateStatus(feedId);
  recountCategoryCounts();
}

bool MainWindow::isNewsDeleteProtected(int newsId) const
{
  if (!notDeleteStarred_ && !notDeleteLabeled_) return false;

  if (currentNewsTab && currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads && newsModel_) {
    const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
    const int starredCol = newsModel_->fieldIndex(QStringLiteral("starred"));
    const int labelCol = newsModel_->fieldIndex(QStringLiteral("label"));
    for (int i = 0; i < newsModel_->rowCount(); ++i) {
      if (newsId == newsModel_->index(i, idCol).data(Qt::EditRole).toInt()) {
        if (NewsRetention::isDeleteProtected(
                notDeleteStarred_, notDeleteLabeled_,
                newsModel_->index(i, starredCol).data(Qt::EditRole).toInt(),
                newsModel_->index(i, labelCol).data(Qt::EditRole).toString())) {
          return true;
        }
        break;
      }
    }
  }

  QSqlQuery q(db_);
  if (!q.prepare(QStringLiteral("SELECT starred, label FROM news WHERE id=?"))) {
    qWarning() << "Could not prepare delete protection check for article" << newsId << q.lastError();
    return true;
  }
  q.addBindValue(newsId);
  if (!q.exec()) {
    qWarning() << "Could not check delete protection for article" << newsId << q.lastError();
    return true;
  }
  if (!q.next()) return true;
  return NewsRetention::isDeleteProtected(
      notDeleteStarred_, notDeleteLabeled_,
      q.value(0).toInt(), q.value(1).toString());
}

MainWindow::NotificationDeleteResult MainWindow::deleteNewsInNotification(int feedId, int newsId)
{
  if (isNewsDeleteProtected(newsId))
    return NotificationDeleteResult::Protected;

  const QString deleteDate = QDateTime::currentDateTime().toString(Qt::ISODate);
  QString sql = QStringLiteral(
      "UPDATE news SET new=0, read=2, deleted=1, deleteDate=? WHERE id=? AND deleted==0");
  const QString protectionSql =
      NewsRetention::unprotectedSql(notDeleteStarred_, notDeleteLabeled_);
  if (!protectionSql.isEmpty())
    sql.append(QStringLiteral(" AND ") + protectionSql);

  QSqlQuery q(db_);
  if (!q.prepare(sql)) {
    qWarning() << "Could not prepare notification delete for article" << newsId << q.lastError();
    return NotificationDeleteResult::Failed;
  }
  q.addBindValue(deleteDate);
  q.addBindValue(newsId);
  if (!q.exec()) {
    qWarning() << "Could not delete article" << newsId << "from notification:" << q.lastError();
    return NotificationDeleteResult::Failed;
  }
  const int affectedRows = q.numRowsAffected();
  q.finish();
  if (affectedRows <= 0) {
    return isNewsDeleteProtected(newsId)
        ? NotificationDeleteResult::Protected
        : NotificationDeleteResult::Failed;
  }

  if (currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads) {
    const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
    for (int i = 0; i < newsModel_->rowCount(); ++i) {
      if (newsId == newsModel_->index(i, idCol).data().toInt()) {
        newsModel_->revertAll();
        newsModel_->select();

        while (newsModel_->canFetchMore())
          newsModel_->fetchMore();

        currentNewsTab->loadNewspaper(NewsTabWidget::RefreshWithPos);

        const int targetRow = qMin(i, newsModel_->rowCount() - 1);
        const QModelIndex curIndex =
            newsModel_->index(targetRow, newsModel_->fieldIndex(QStringLiteral("title")));
        newsView_->setCurrentIndex(curIndex);
        currentNewsTab->slotNewsViewSelected(curIndex);
        break;
      }
    }
  }

  slotUpdateStatus(feedId);
  recountCategoryCounts();
  return NotificationDeleteResult::Deleted;
}

void MainWindow::slotMarkAllReadNewsInNotification()
{
  if (NotificationWidget *notificationWidget = qobject_cast<NotificationWidget*>(sender())) {
    QList<int> idFeedList = notificationWidget->idFeedList();
    QList<int> idNewsList = notificationWidget->idNewsList();
    const QSet<int> idNewsSet(idNewsList.begin(), idNewsList.end());

    if (currentNewsTab->type_ < NewsTabWidget::TabTypeDownloads && !idNewsSet.isEmpty()) {
      const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
      const int newCol = newsModel_->fieldIndex(QStringLiteral("new"));
      const int readCol = newsModel_->fieldIndex(QStringLiteral("read"));
      for (int i = 0; i < newsModel_->rowCount(); ++i) {
        if (idNewsSet.contains(newsModel_->index(i, idCol).data().toInt())) {
          newsModel_->setData(newsModel_->index(i, newCol), 0);
          newsModel_->setData(newsModel_->index(i, readCol), 1);
        }
      }
      newsView_->viewport()->update();
    }

    if (!idNewsList.isEmpty()) {
      QStringList idStrs;
      idStrs.reserve(idNewsList.size());
      for (int newsId : std::as_const(idNewsList)) {
        idStrs.append(QString::number(newsId));
      }
      mainApp->sqlQueryExec(QStringLiteral("UPDATE news SET new=0, read=1 WHERE id IN (%1)")
                            .arg(idStrs.join(QLatin1Char(','))));
    }

    for (int feedId : std::as_const(idFeedList)) {
      slotUpdateStatus(feedId);
    }
    recountCategoryCounts();
  }
}
