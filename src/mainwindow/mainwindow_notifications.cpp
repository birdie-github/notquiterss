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
#include "database/database.h"
#include <QScopedValueRollback>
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
  if ((bShowRecentNews ? recentNews : newNews).idFeedList_.isEmpty()) return;
  const auto operation = bShowRecentNews ? DeferredDatabaseUi::RecentNotification
                                         : DeferredDatabaseUi::Notification;
  deferredDatabaseUi_.erase(operation);
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    // Leave the pending batch intact until the popup can read its articles.
    deferDatabaseUi(operation, [this, bShowRecentNews] { showNotification(bShowRecentNews); });
    return;
  }
  const NewNewsData curNews = bShowRecentNews ? recentNews : std::exchange(newNews, NewNewsData{});
  if (!showNotifyOn_ || (showNotifyInactiveApp_ && isActiveWindow())) return;

#if defined(Q_OS_WIN)
  if (fullscreenModeNotify_) {
    const HWND foreground = GetForegroundWindow();
    if (foreground && foreground != GetDesktopWindow() && foreground != GetShellWindow()) {
      // GetDesktopWindow describes only the primary monitor. Compare the
      // foreground window with its own full monitor, including the taskbar.
      const HMONITOR monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTONULL);
      MONITORINFO info{};
      info.cbSize = sizeof(info);
      RECT bounds;
      if (monitor && GetMonitorInfoW(monitor, &info) &&
          GetWindowRect(foreground, &bounds) && EqualRect(&info.rcMonitor, &bounds))
        return;
    }
  }
#endif

  timerTrayOpenNotify.stop();

  auto widget = std::make_unique<NotificationWidget>(curNews.idFeedList_, curNews.cntNewsList_,
                                                    idColorList_, colorList_, this);
  access.unlock();
  if (widget->idNewsList().isEmpty()) return;

  notificationWidget = std::move(widget);
  auto *popup = notificationWidget.get();
  connect(popup, &NotificationWidget::signalShow, this, [this] { showWindows(); });
  connect(popup, &NotificationWidget::signalClose, this, &MainWindow::dismissNotification);
  connect(popup, &NotificationWidget::signalOpenNews, this, &MainWindow::slotOpenNew);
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
  if (mainApp->isClosing()) return;
  deferredDatabaseUi_.erase(DeferredDatabaseUi::FeedSelection);
  deferredDatabaseUi_.erase(DeferredDatabaseUi::TabSelection);
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    // Retry navigation and article selection together, using stable IDs.
    deferDatabaseUi(DeferredDatabaseUi::FeedSelection, [this, feedId, newsId] {
      slotOpenNew(feedId, newsId);
    });
    return;
  }

  const QModelIndex feedIndex = feedsModel_->indexById(feedId);
  if (!feedIndex.isValid()) return;
  feedsView_->setCurrentIndex(feedsProxyModel_->mapFromSource(feedIndex));
  if (feedSearchSelection_) feedSearchSelection_ = feedId;

  // Switching to an existing tab refreshes its model. The active feed
  // needs an explicit refresh to include the newly arrived article.
  if (currentNewsTab && currentNewsTab->type_ == NewsTabWidget::TabTypeFeed &&
      currentNewsTab->feedId_ == feedId)
    slotUpdateNews(NewsTabWidget::RefreshWithPos);
  lastFeedArticle_.insert(feedId, newsId);
  {
    QScopedValueRollback<bool> openArticle(openArticleOnFeedSelection_, true);
    openFeedById(feedId, 0);
  }
  access.unlock();
  showWindows();
  if (currentNewsTab && currentNewsTab->type_ == NewsTabWidget::TabTypeFeed &&
      currentNewsTab->feedId_ == feedId)
    currentNewsTab->newsView_->setFocus();
}

bool MainWindow::markReadInNotification(int feedId, int newsId, int read)
{
  if (mainApp->isClosing()) return false;
  auto access = Database::tryAccess();
  if (!access.owns_lock()) return false;

  QSqlQuery q(db_);
  const QString sql = read
      ? NewsModel::markReadSql() + QStringLiteral(" WHERE id=%1 AND deleted=0 AND (read=0 OR new=1)")
      : QStringLiteral("UPDATE news SET new=0, read=0 WHERE id=%1 AND deleted=0 AND (read!=0 OR new=1)");
  if (!q.exec(sql.arg(newsId))) {
    qWarning() << "Cannot update notification article" << newsId << q.lastError();
    return false;
  }
  // The popup may still be open after another view performed the action.
  const bool databaseChanged = q.numRowsAffected() > 0;
  if (!databaseChanged) {
    if (!q.exec(QStringLiteral("SELECT 1 FROM news WHERE id=%1 AND deleted=0").arg(newsId)) ||
        !q.next()) return false;
    q.finish();
  }

  if (currentNewsTab && currentNewsTab->supportsArticles()) {
    const int idCol = newsModel_->fieldIndex("id");
    for (int i = 0; i < newsModel_->rowCount(); ++i) {
      if (newsModel_->index(i, idCol).data().toInt() != newsId) continue;
      if (!newsModel_->applyReadState(i, read != 0)) break;
      if (newsLayout_ == 1 && !currentNewsTab->articleView_->updateArticleReadState(newsId, false, read != 0))
        currentNewsTab->loadNewspaper(NewsTabWidget::RefreshWithPos);
      newsView_->viewport()->update();
      break;
    }
  }
  if (databaseChanged) {
    slotUpdateStatus(feedId);
    recountCategoryCounts();
  }
  return true;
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
  if (mainApp->isClosing()) return NotificationDeleteResult::Failed;
  auto access = Database::tryAccess();
  if (!access.owns_lock()) return NotificationDeleteResult::Failed;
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

  if (currentNewsTab && currentNewsTab->supportsArticles()) {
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
  if (mainApp->isClosing()) return;
  if (NotificationWidget *notificationWidget = qobject_cast<NotificationWidget*>(sender())) {
    QList<int> idFeedList = notificationWidget->idFeedList();
    QList<int> idNewsList = notificationWidget->idNewsList();
    const QSet<int> idNewsSet(idNewsList.begin(), idNewsList.end());

    if (currentNewsTab && currentNewsTab->supportsArticles() && !idNewsSet.isEmpty()) {
      const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
      const int deletedCol = newsModel_->fieldIndex(QStringLiteral("deleted"));
      bool reload = false;
      for (int i = 0; i < newsModel_->rowCount(); ++i) {
        const int newsId = newsModel_->index(i, idCol).data().toInt();
        if (!idNewsSet.contains(newsId) || newsModel_->index(i, deletedCol).data(Qt::EditRole).toInt() ||
            !newsModel_->applyReadState(i, true)) continue;
        if (newsLayout_ == 1 && !reload)
          reload = !currentNewsTab->articleView_->updateArticleReadState(newsId, false, true);
      }
      if (reload) currentNewsTab->loadNewspaper(NewsTabWidget::RefreshWithPos);
      newsView_->viewport()->update();
    }

    if (!idNewsList.isEmpty()) {
      QStringList idStrs;
      idStrs.reserve(idNewsList.size());
      for (int newsId : std::as_const(idNewsList)) {
        idStrs.append(QString::number(newsId));
      }
      mainApp->sqlQueryExec(NewsModel::markReadSql() +
                            QStringLiteral(" WHERE id IN (%1) AND deleted=0 AND (read=0 OR new=1)")
                                .arg(idStrs.join(QLatin1Char(','))));
    }

    for (int feedId : std::as_const(idFeedList)) {
      slotUpdateStatus(feedId);
    }
    recountCategoryCounts();
  }
}
