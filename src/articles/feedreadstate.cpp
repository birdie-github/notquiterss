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
#include "feedreadstate.h"
#include "database/transaction.h"
#include <utility>
#include "database/database.h"
#include "feeds/feedcounters.h"
#include "mainwindow/mainwindow.h"
#include <QQueue>
#include <mutex>
#include <QSet>
#include <QSqlDriver>
#include <QStringList>
#include <QThread>

namespace {
// Both parsers share one live database. Only protect the cutoffs here, never
// wait for SQL or call application code with this mutex held.
std::mutex pendingMutex;
QQueue<qint64> pendingCutoffs;

QString buildInPredicate(const QString &column, const QList<int> &ids, int excludeId = -1)
{
  QStringList literals;
  literals.reserve(ids.size());
  for (int id : ids) {
    if (id == excludeId) continue;
    literals.append(QString::number(id));
  }
  if (literals.isEmpty())
    return column + QStringLiteral("=-1");
  return column + QStringLiteral(" IN (") + literals.join(QLatin1Char(',')) + QLatin1Char(')');
}
} // namespace

FeedReadState::FeedReadState(QObject *parent)
  : QObject(parent)
{
}

void FeedReadState::setDatabase(const QSqlDatabase &database)
{
  Q_ASSERT(QThread::currentThread() == thread());
  Q_ASSERT(database.driver()->thread() == thread());
  db_ = database;
}

void FeedReadState::slotRecountCategoryCounts()
{
  auto databaseAccess = Database::backgroundAccess();
  CategoryCounts counts;
  QSqlQuery q(db_);
  q.setForwardOnly(true);
  if (q.exec("SELECT deleted, starred, read, label FROM news WHERE deleted < 2")) {
    while (q.next()) {
      if (q.value(0).toInt() == 1) {
        ++counts.deleted;
        continue;
      }
      if (q.value(0).toInt() != 0) continue;
      const bool unread = q.value(2).toInt() == 0;
      if (q.value(1).toInt() == 1) {
        ++counts.starred;
        if (unread) ++counts.unreadStarred;
      }
      const QStringList labels = q.value(3).toString().split(',', Qt::SkipEmptyParts);
      for (const QString &label : labels) {
        const int id = label.toInt();
        ++counts.labels[id];
        if (unread) ++counts.unreadLabels[id];
      }
    }
    counts.valid = !q.lastError().isValid();
  }
  if (!counts.valid) qWarning() << "Category recount failed:" << q.lastError();
  // Only the small summary crosses to the UI, not one record per article.
  emit signalRecountCategoryCounts(counts);
}

void FeedReadState::slotRecountFeedCounts(int feedId, bool updateViewport)
{
  if (shutdownPrepared_) return;
  auto databaseAccess = Database::backgroundAccess();
  QList<FeedCountStruct> pendingUpdates;
  QString error;
  if (!DbTransaction::run(db_, "Recount feed articles", [&](QSqlQuery &q) {
    QList<int> rollupStarts;
    QSqlError sqlError;
    bool ok = true;
    q.setForwardOnly(true);

    int feedParId = 0;
    bool isFolder = false;
    int unreadCountOld = 0;
    int newCountOld = 0;
    int undeleteCountOld = 0;
    if (!q.prepare(QStringLiteral(
            "SELECT parentId, xmlUrl, unread, newCount, undeleteCount FROM feeds WHERE id=?"))) {
      ok = false;
      sqlError = q.lastError();
    } else {
      q.addBindValue(feedId);
      if (!q.exec()) {
        ok = false;
        sqlError = q.lastError();
      } else if (q.next()) {
        feedParId = q.value(0).toInt();
        isFolder = q.value(1).toString().isEmpty();
        unreadCountOld = q.value(2).toInt();
        newCountOld = q.value(3).toInt();
        undeleteCountOld = q.value(4).toInt();
      } else if (q.lastError().isValid()) {
        ok = false;
        sqlError = q.lastError();
      }
    }
    q.finish();

    int undeleteCount = 0;
    int unreadCount = 0;
    int newCount = 0;

    if (ok && !isFolder) {
      if (!FeedCounters::countFeedArticles(db_, feedId, undeleteCount, unreadCount, newCount, &sqlError)) {
        ok = false;
      } else if ((unreadCount != unreadCountOld) || (newCount != newCountOld) ||
                 (undeleteCount != undeleteCountOld)) {
        if (!q.prepare(QStringLiteral("UPDATE feeds SET unread=?, newCount=?, undeleteCount=? WHERE id=?"))) {
          ok = false;
          sqlError = q.lastError();
        } else {
          q.addBindValue(unreadCount);
          q.addBindValue(newCount);
          q.addBindValue(undeleteCount);
          q.addBindValue(feedId);
          if (!q.exec()) {
            ok = false;
            sqlError = q.lastError();
          } else {
            FeedCountStruct counts;
            counts.feedId = feedId;
            counts.unreadCount = unreadCount;
            counts.newCount = newCount;
            counts.undeleteCount = undeleteCount;
            pendingUpdates.append(counts);
            if (feedParId > 0) rollupStarts.append(feedParId);
          }
        }
        q.finish();
      }
    } else if (ok) {
      bool listOk = true;
      const QList<int> idList = getIdFeedsInList(db_, feedId, &listOk, &sqlError);
      if (!listOk) {
        ok = false;
      } else if (!idList.isEmpty()) {
        QSqlQuery selectFeed(db_);
        selectFeed.setForwardOnly(true);
        QSqlQuery updateFeed(db_);
        updateFeed.setForwardOnly(true);
        if (!selectFeed.prepare(QStringLiteral(
                "SELECT parentId, unread, newCount, undeleteCount FROM feeds WHERE id=?"))) {
          ok = false;
          sqlError = selectFeed.lastError();
        } else if (!updateFeed.prepare(QStringLiteral(
                       "UPDATE feeds SET unread=?, newCount=?, undeleteCount=? WHERE id=?"))) {
          ok = false;
          sqlError = updateFeed.lastError();
        } else {
          for (int id : idList) {
            int parId = 0;
            int childUnreadOld = 0;
            int childNewOld = 0;
            int childUndeleteOld = 0;
            selectFeed.addBindValue(id);
            if (!selectFeed.exec()) {
              ok = false;
              sqlError = selectFeed.lastError();
              break;
            }
            if (selectFeed.next()) {
              parId = selectFeed.value(0).toInt();
              childUnreadOld = selectFeed.value(1).toInt();
              childNewOld = selectFeed.value(2).toInt();
              childUndeleteOld = selectFeed.value(3).toInt();
            } else if (selectFeed.lastError().isValid()) {
              ok = false;
              sqlError = selectFeed.lastError();
              break;
            }
            selectFeed.finish();

            if (!FeedCounters::countFeedArticles(db_, id, undeleteCount, unreadCount, newCount, &sqlError)) {
              ok = false;
              break;
            }

            if ((unreadCount == childUnreadOld) && (newCount == childNewOld) &&
                (undeleteCount == childUndeleteOld)) {
              continue;
            }

            updateFeed.addBindValue(unreadCount);
            updateFeed.addBindValue(newCount);
            updateFeed.addBindValue(undeleteCount);
            updateFeed.addBindValue(id);
            if (!updateFeed.exec()) {
              ok = false;
              sqlError = updateFeed.lastError();
              break;
            }
            updateFeed.finish();

            if (parId > 0 && !rollupStarts.contains(parId)) {
              rollupStarts.append(parId);
            }

            FeedCountStruct counts;
            counts.feedId = id;
            counts.unreadCount = unreadCount;
            counts.newCount = newCount;
            counts.undeleteCount = undeleteCount;
            pendingUpdates.append(counts);
          }
        }
      }
    }
    if (ok && !pendingUpdates.isEmpty()) {
      QList<FeedCounters::FolderCounts> parentCounts;
      if (!FeedCounters::rollupParents(db_, rollupStarts, true, false, &parentCounts, &sqlError)) {
        ok = false;
      } else {
        for (const auto &folder : std::as_const(parentCounts)) {
          FeedCountStruct counts;
          counts.feedId = folder.feedId;
          counts.unreadCount = folder.unreadCount;
          counts.newCount = folder.newCount;
          counts.undeleteCount = folder.undeleteCount;
          counts.updated = folder.updated;
          pendingUpdates.append(counts);
        }
      }
    }
    if (!ok) error = sqlError.text();
    return ok;
  }, &error)) return;

  if (pendingUpdates.isEmpty()) return;

  for (const auto &counts : std::as_const(pendingUpdates))
    emit feedCountsUpdate(counts);

  if (updateViewport) emit signalFeedsViewportUpdate();
}

QString FeedReadState::getIdFeedsString(const QSqlDatabase &db, int idFolder, int idException)
{
  return buildInPredicate(QStringLiteral("feedId"), getIdFeedsInList(db, idFolder), idException);
}

QString FeedReadState::getIdFeedsString(int idFolder, QString &detail, int idException)
{
  bool ok;
  QSqlError error;
  const auto ids = getIdFeedsInList(db_, idFolder, &ok, &error);
  if (!ok) {
    detail = error.text();
    return {};
  }
  return buildInPredicate(QStringLiteral("feedId"), ids, idException);
}

QList<int> FeedReadState::getIdFeedsInList(const QSqlDatabase &db, int idFolder,
                                           bool *ok, QSqlError *sqlError)
{
  if (ok) *ok = true;
  if (sqlError) *sqlError = QSqlError();

  QList<int> idList;
  if (idFolder <= 0) return idList;

  QSqlQuery q(db);
  q.setForwardOnly(true);
  if (!q.prepare(QStringLiteral("SELECT id, xmlUrl FROM feeds WHERE parentId=?"))) {
    if (ok) *ok = false;
    if (sqlError) *sqlError = q.lastError();
    return idList;
  }

  auto fail = [&]() {
    if (ok) *ok = false;
    if (sqlError) *sqlError = q.lastError();
    q.finish();
    return QList<int>{};
  };

  QQueue<int> parentIds;
  QSet<int> visited;
  parentIds.enqueue(idFolder);
  visited.insert(idFolder);
  while (!parentIds.empty()) {
    const int parentId = parentIds.dequeue();
    q.addBindValue(parentId);
    if (!q.exec())
      return fail();
    while (q.next()) {
      const int feedId = q.value(0).toInt();
      if (!q.value(1).toString().isEmpty()) {
        idList << feedId;
      } else if (!visited.contains(feedId)) {
        visited.insert(feedId);
        parentIds.enqueue(feedId);
      }
    }
    if (q.lastError().isValid())
      return fail();
    q.finish();
  }
  return idList;
}

void FeedReadState::articlesInserted(qint64 firstId)
{
  std::lock_guard<std::mutex> guard(pendingMutex);
  for (auto &limit : pendingCutoffs)
    if (!limit || firstId < limit) limit = firstId;
}

void FeedReadState::setFeedRead(FeedReadState *worker, int readType, int feedId, int idException,
                                const QList<int> &ids, bool markAllRead, int articleToMarkRead)
{
  auto access = Database::tryAccess();
  {
    std::lock_guard<std::mutex> guard(pendingMutex);
    // Do not let a later synchronous write overtake an earlier queued one.
    if (!access.owns_lock() || !pendingCutoffs.isEmpty()) {
      pendingCutoffs.enqueue(0);
      // Post one value-only request per operation to the same worker as quitApp.
      // The tab can disappear immediately and shutdown stays behind these writes.
      QMetaObject::invokeMethod(worker, [=] {
        auto workerAccess = Database::backgroundAccess();
        qint64 beforeId;
        {
          std::lock_guard<std::mutex> lock(pendingMutex);
          beforeId = pendingCutoffs.dequeue();
        }
        worker->applyRead(readType, feedId, idException, ids, markAllRead, articleToMarkRead, beforeId);
      }, Qt::QueuedConnection);
      return;
    }
  }
  applyRead(readType, feedId, idException, ids, markAllRead, articleToMarkRead, 0);
}

void FeedReadState::applyRead(int readType, int feedId, int idException, const QList<int> &idNewsList,
                              bool markAllRead, int articleToMarkRead, qint64 beforeId)
{
  if (shutdownPrepared_) return;
  const QString limit = beforeId ? QStringLiteral(" AND id<%1").arg(beforeId) : QString();
  const auto failed = [this] { emit readFailed(tr("Could not save article read status."), 5000); };
  if (readType != FeedReadSwitchingTab) {
    QString error;
    if (!DbTransaction::run(db_, "Mark feed read", [&](QSqlQuery &q) {
      QString scope = getIdFeedsString(feedId, error, idException);
      if (scope.isEmpty()) return false;
      if (scope == "feedId=-1") scope = QStringLiteral("feedId=%1").arg(feedId);
      const QString condition = markAllRead ? QStringLiteral("read!=2") : QStringLiteral("read=1");
      if (!q.exec(QStringLiteral("UPDATE news SET read=2 WHERE (%1) AND %2").arg(scope, condition) + limit) ||
          !q.exec(QStringLiteral("UPDATE news SET new=0 WHERE (%1) AND new=1").arg(scope) + limit))
        return false;
      if (articleToMarkRead <= 0 || (beforeId && articleToMarkRead >= beforeId)) return true;
      if (!q.prepare(QStringLiteral("UPDATE news SET read=2 WHERE id=? AND read!=2"))) return false;
      q.addBindValue(articleToMarkRead);
      return q.exec();
    }, &error)) return failed();

    slotRecountFeedCounts(feedId);
    emit requestCategoryCounts();

    slotRefreshInfoTray();
  } else {
    if (!idNewsList.isEmpty()) {
      const QString idStr = buildInPredicate(QStringLiteral("id"), idNewsList) + limit;
      if (!DbTransaction::run(db_, "Mark tab articles read", [&](QSqlQuery &q) {
        return q.exec(QStringLiteral("UPDATE news SET read=2 WHERE (%1) AND read==1").arg(idStr)) &&
               q.exec(QStringLiteral("UPDATE news SET new=0 WHERE (%1) AND new==1").arg(idStr));
      })) return failed();
    }

    if (feedId > -1)
      slotRecountFeedCounts(feedId, false);
  }

  emit signalSetFeedsFilter();
}

GlobalFeedStats FeedReadState::queryGlobalStats(const QSqlDatabase &db)
{
  GlobalFeedStats stats;
  QSqlQuery q(db);
  q.setForwardOnly(true);
  if (q.exec(QStringLiteral(
          "SELECT count(*), "
          "COALESCE(sum(newCount), 0), "
          "COALESCE(sum(unread), 0), "
          "COALESCE(sum(undeleteCount), 0), "
          "COALESCE(sum(CASE WHEN COALESCE(disableUpdate, 0) = 0 "
          "AND updateIntervalEnable = 1 AND updateInterval > 0 THEN 1 ELSE 0 END), 0), "
          "COALESCE(sum(CASE WHEN COALESCE(disableUpdate, 0) = 0 "
          "AND (updateIntervalEnable IS NULL OR updateIntervalEnable = -1) THEN 1 ELSE 0 END), 0) "
          "FROM feeds WHERE xmlUrl!=''")) && q.next()) {
    stats.totalFeeds = q.value(0).toInt();
    stats.newCount = q.value(1).toInt();
    stats.unreadCount = q.value(2).toInt();
    stats.allCount = q.value(3).toInt();
    stats.customScheduledFeeds = q.value(4).toInt();
    stats.globalScheduledFeeds = q.value(5).toInt();
  }
  return stats;
}

void FeedReadState::slotRefreshInfoTray()
{
  auto databaseAccess = Database::backgroundAccess();
  emit signalRefreshInfoTray(queryGlobalStats(db_));
}
