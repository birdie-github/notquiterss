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
  QList<FeedCountStruct> updates;
  QString error;
  if (!DbTransaction::run(db_, "Recount feed articles", [&](QSqlQuery &) {
    return recountFeeds({feedId}, updates, error);
  }, &error)) return;
  publishCounts(updates, updateViewport);
}

bool FeedReadState::recountFeeds(QList<int> feedIds, QList<FeedCountStruct> &updates,
                                 QString &error)
{
  if (feedIds.isEmpty()) return true;
  QSqlQuery selectFeed(db_);
  selectFeed.setForwardOnly(true);
  QSqlQuery updateFeed(db_);
  const auto failed = [&error](const QSqlQuery &query) {
    error = query.lastError().text();
    return false;
  };
  if (!selectFeed.prepare(QStringLiteral(
          "SELECT parentId, unread, newCount, undeleteCount, xmlUrl FROM feeds WHERE id=?")))
    return failed(selectFeed);
  if (!updateFeed.prepare(QStringLiteral(
          "UPDATE feeds SET unread=?, newCount=?, undeleteCount=? WHERE id=?")))
    return failed(updateFeed);

  QSet<int> parents;
  for (int i = 0; i < feedIds.size(); ++i) {
    const int id = feedIds.at(i);
    selectFeed.bindValue(0, id);
    if (!selectFeed.exec()) return failed(selectFeed);
    if (!selectFeed.next()) {
      if (selectFeed.lastError().isValid()) return failed(selectFeed);
      selectFeed.finish();
      continue;
    }
    // Bulk callers supply distinct subscriptions. A single navigation
    // request may instead name a folder, so expand it to its leaves once.
    if (selectFeed.value(4).toString().isEmpty()) {
      selectFeed.finish();
      bool ok = false;
      QSqlError sqlError;
      const auto children = getIdFeedsInList(db_, id, &ok, &sqlError);
      if (!ok) {
        error = sqlError.text();
        return false;
      }
      feedIds.append(children);
      continue;
    }
    const int parent = selectFeed.value(0).toInt();
    const int unread = selectFeed.value(1).toInt();
    const int fresh = selectFeed.value(2).toInt();
    const int total = selectFeed.value(3).toInt();
    selectFeed.finish();

    FeedCountStruct counts{};
    counts.feedId = id;
    if (!FeedCounters::countFeedArticles(db_, id, counts.undeleteCount, counts.unreadCount,
                                         counts.newCount, nullptr, &error)) return false;
    if (counts.unreadCount == unread && counts.newCount == fresh && counts.undeleteCount == total)
      continue;

    updateFeed.bindValue(0, counts.unreadCount);
    updateFeed.bindValue(1, counts.newCount);
    updateFeed.bindValue(2, counts.undeleteCount);
    updateFeed.bindValue(3, id);
    if (!updateFeed.exec()) return failed(updateFeed);
    updateFeed.finish();
    updates.append(counts);
    if (parent > 0) parents.insert(parent);
  }

  QList<FeedCounters::FolderCounts> folders;
  if (!FeedCounters::rollupParents(db_, parents.values(), true, false, &folders, nullptr, &error))
    return false;
  for (const auto &folder : std::as_const(folders)) {
    FeedCountStruct counts{};
    counts.feedId = folder.feedId;
    counts.unreadCount = folder.unreadCount;
    counts.newCount = folder.newCount;
    counts.undeleteCount = folder.undeleteCount;
    counts.updated = folder.updated;
    updates.append(counts);
  }
  return true;
}

void FeedReadState::publishCounts(const QList<FeedCountStruct> &updates, bool updateViewport)
{
  if (updates.isEmpty()) return;
  for (const auto &counts : updates)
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
