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
#include "common/logfile.h"
#include "database/transaction.h"
#include "database/credentialstore.h"
#include "network/credentialscope.h"
#include "network/feedurl.h"
#include <utility>
#include "backup/databasebackup.h"
#include "feeds/opml/opmlinput.h"
#include "feeds/feedcounters.h"
#include "feeds/feedhealth.h"
#include <QTextCodec>
#include "updatefeeds.h"
#include "feeddate.h"
#include "feeds/addfeedwizard.h"

#include "app/mainapplication.h"
#include "database/database.h"
#include "preferences/settings.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QUuid>
#include <sqlite3.h>

#define UPDATE_INTERVAL 3000
#define UPDATE_INTERVAL_MIN 500

#include "articles/cleanup/newsretention.h"
#include <QJsonDocument>
#include <QJsonObject>

namespace {
using FeedHealth::updateIdentity;

QDateTime storedUpdateAttempt(const QString &stored, const QString &identity)
{
  const QJsonObject state = QJsonDocument::fromJson(stored.toUtf8()).object();
  if (state.isEmpty())
    return QDateTime::fromString(stored, Qt::ISODate); // Earlier scheduler metadata.
  if (state.value("identity").toString() == identity)
    return QDateTime::fromString(state.value("time").toString(), Qt::ISODate);
  return {};
}

QDateTime scheduleAttempt(const QString &stored, const QString &identity,
                          const QDateTime &lastSuccess)
{
  const QDateTime attempt = storedUpdateAttempt(stored, identity);
  // A legacy timestamp has no identity: a newer successful update wins.
  if (!attempt.isValid() || (lastSuccess > attempt && QDateTime::fromString(stored, Qt::ISODate).isValid()))
    return lastSuccess;
  return attempt;
}

int effectiveFeedInterval(const QVariant &modeValue, int amount, int unit,
                          bool globalEnabled, int globalIntervalSeconds)
{
  const int mode = modeValue.isNull() ? -1 : modeValue.toInt();
  if (mode == 1)
    return amount * (unit == -1 ? 1 : (unit == 0 ? 60 : 3600));
  return mode == -1 && globalEnabled ? globalIntervalSeconds : 0;
}

// Construct the connection only after this object and its SQL consumers have
// moved to the worker. Destroy consumers before removing their connection.
class UpdateSqlContext final : public QObject
{
public:
  ParseObject *parser = nullptr;
  UpdateObject *updater = nullptr;

  void initialize()
  {
    Q_ASSERT(QThread::currentThread() == thread());
    auto databaseAccess = Database::backgroundAccess();
    database_ = Database::connection(QUuid::createUuid().toString(QUuid::WithoutBraces));
    parser->setDatabase(database_);
    if (updater) updater->setDatabase(database_);
  }

  ~UpdateSqlContext() override
  {
    Q_ASSERT(QThread::currentThread() == thread());
    delete parser;
    delete updater;
    const QString name = database_.connectionName();
    database_.close();
    database_ = QSqlDatabase();
    if (!name.isEmpty()) QSqlDatabase::removeDatabase(name);
  }

private:
  QSqlDatabase database_;
};

void connectReadState(FeedReadState *state, MainWindow *window)
{
  QObject::connect(state, &FeedReadState::signalRecountCategoryCounts,
          window, &MainWindow::slotRecountCategoryCounts, Qt::QueuedConnection);
  QObject::connect(state, &FeedReadState::feedCountsUpdate, window, &MainWindow::slotFeedCountsUpdate);
  QObject::connect(state, &FeedReadState::signalFeedsViewportUpdate,
          window, &MainWindow::slotFeedsViewportUpdate);
  QObject::connect(state, &FeedReadState::signalRefreshInfoTray, window, &MainWindow::slotRefreshInfoTray);
  QObject::connect(state, &FeedReadState::signalSetFeedsFilter,
          window, &MainWindow::setFeedsFilter, Qt::QueuedConnection);
}
}

UpdateFeeds::UpdateFeeds(QObject *parent, bool addFeed)
  : QObject(parent)
  , updateObject_(nullptr)
  , requestFeed_(nullptr)
  , parseObject_(nullptr)
  , faviconObject_(nullptr)
  , updateFeedThread_(nullptr)
  , getFaviconThread_(nullptr)
  , addFeed_(addFeed)
  , saveMemoryDBTimer_(nullptr)
{
  getFeedThread_ = new QThread();
  getFeedThread_->setObjectName("getFeedThread_");
  updateFeedThread_ = new QThread();
  updateFeedThread_->setObjectName("updateFeedThread_");

  int timeoutRequest = AppSettings::timeoutRequest.get();
  int numberRequests = AppSettings::numberRequest.get();
  int numberRepeats = AppSettings::numberRepeats.get();

  requestFeed_ = new RequestFeed(timeoutRequest, numberRequests, numberRepeats);

  parseObject_ = new ParseObject();
  // Initialize on the GUI thread before moving either parser to its SQL worker.
  // Future updates deliver all related settings together in the parser's thread.
  MainWindow *window = mainApp->mainWindow();
  parseObject_->setArticleSettings(window->markIdenticalNewsRead_, window->avoidOldNews_,
                                   window->avoidedOldNewsDate_);
  connect(window, &MainWindow::articleSettingsChanged,
          parseObject_, &ParseObject::setArticleSettings, Qt::QueuedConnection);
  auto *sqlContext = new UpdateSqlContext();
  sqlContext->parser = parseObject_;
  parseObject_->setParent(sqlContext);

  if (addFeed_) {
    auto *wizard = qobject_cast<AddFeedWizard *>(parent);
    connect(wizard, &AddFeedWizard::signalRequestUrl, requestFeed_, &RequestFeed::requestUrl);
    connect(requestFeed_, &RequestFeed::getUrlDone, wizard, &AddFeedWizard::getUrlDone);

    connect(wizard, &AddFeedWizard::xmlReadyParse, parseObject_, &ParseObject::parseXml);
    connect(parseObject_, &ParseObject::signalFinishUpdate, wizard, &AddFeedWizard::slotUpdateFeed);
  } else {
    auto *feedWindow = qobject_cast<MainWindow *>(parent);
    getFaviconThread_ = new QThread();
    getFaviconThread_->setObjectName("getFaviconThread_");

    updateObject_ = new UpdateObject();
    sqlContext->updater = updateObject_;
    updateObject_->setParent(sqlContext);
    faviconObject_ = new FaviconObject();

    connect(updateObject_, &UpdateObject::signalRequestUrl,
            requestFeed_, &RequestFeed::requestTrackedUrl);
    connect(requestFeed_, &RequestFeed::requestStarted,
            updateObject_, &UpdateObject::recordUpdateAttempt);
    connect(requestFeed_, &RequestFeed::getUrlDone, updateObject_, &UpdateObject::getUrlDone);
    connect(requestFeed_, &RequestFeed::setStatusFeed, feedWindow, &MainWindow::setStatusFeed);
    connect(feedWindow, &MainWindow::signalStopUpdate, requestFeed_, &RequestFeed::stopRequest);

    connect(window, &MainWindow::signalGetScheduledFeeds,
            updateObject_, &UpdateObject::slotGetScheduledFeeds);
    connect(updateObject_, &UpdateObject::scheduledFeedsChecked,
            window, &MainWindow::slotScheduledFeedsChecked);
    connect(feedWindow, &MainWindow::signalGetAllFeedsStartup,
            updateObject_, &UpdateObject::slotGetAllFeedsStartup);
    connect(feedWindow, &MainWindow::signalGetAllFeeds, updateObject_, &UpdateObject::slotGetAllFeeds);
    connect(feedWindow, &MainWindow::signalGetFeed, updateObject_, &UpdateObject::slotGetFeed);
    connect(feedWindow, &MainWindow::signalImportFeeds, updateObject_, &UpdateObject::slotImportFeeds);
    connect(updateObject_, &UpdateObject::importFinished,
            window, &MainWindow::slotImportFinished);
    connect(updateObject_, &UpdateObject::showProgressBar, feedWindow, &MainWindow::showProgressBar);
    connect(updateObject_, &UpdateObject::updateCycleStarted,
            window, &MainWindow::startFeedUpdateCycle);
    connect(updateObject_, &UpdateObject::feedProgressQueued,
            mainApp->mainWindow(), &MainWindow::queueFeedProgress);
    connect(updateObject_, &UpdateObject::feedProgressStage,
            mainApp->mainWindow(), &MainWindow::setFeedProgressStage);
    connect(requestFeed_, &RequestFeed::feedProgressStage,
            mainApp->mainWindow(), &MainWindow::setFeedProgressStage);
    connect(updateObject_, &UpdateObject::feedProgressFinished,
            mainApp->mainWindow(), &MainWindow::finishFeedProgress);
    connect(updateObject_, &UpdateObject::signalMessageStatusBar,
            feedWindow, &MainWindow::showMessageStatusBar);
    connect(updateObject_, &UpdateObject::signalUpdateFeedsModel,
            feedWindow, [feedWindow] {
      feedWindow->feedsModelReload();
    }, Qt::BlockingQueuedConnection);

    connect(updateObject_, &UpdateObject::xmlReadyParse,
            parseObject_, &ParseObject::parseTrackedXml, Qt::QueuedConnection);
    connect(parseObject_, &ParseObject::signalFinishUpdate,
            updateObject_, &UpdateObject::finishUpdate);
    connect(updateObject_, &UpdateObject::feedUpdated, feedWindow, &MainWindow::slotUpdateFeed);
    connect(updateObject_, &UpdateObject::setStatusFeed, feedWindow,
            [feedWindow](int id, const QString &identity, const QString &status, const QString &updated) {
      auto *model = feedWindow->feedsModel_;
      const QModelIndex index = model->indexById(id);
      if (!index.isValid()) return;
      const QString current = updateIdentity(id, model->dataField(index, "xmlUrl").toString(),
                                             model->dataField(index, "created").toString());
      if (current != identity || status.isEmpty()) {
        model->setUpdating(id, false);
        return;
      }
      if (!updated.isEmpty())
        model->setData(model->indexSibling(index, "updated"), updated);
      feedWindow->setStatusFeed(id, status);
    });

    qRegisterMetaType<FeedCountStruct>("FeedCountStruct");
    connect(parseObject_, &ParseObject::feedCountsUpdate, feedWindow, &MainWindow::slotFeedCountsUpdate);

    connect(parseObject_, &ParseObject::signalPlaySound, feedWindow, &MainWindow::slotPlaySound);
    connect(parseObject_, &ParseObject::signalAddColorList, feedWindow, &MainWindow::slotAddColorList);

    connect(feedWindow, &MainWindow::signalNextUpdate, updateObject_, &UpdateObject::slotNextUpdateFeed);
    connect(updateObject_, &UpdateObject::signalUpdateModel, feedWindow, &MainWindow::feedsModelReload);
    connect(updateObject_, &UpdateObject::signalUpdateNews, feedWindow, &MainWindow::slotUpdateNews);

    connect(feedWindow, &MainWindow::signalRecountCategoryCounts,
            updateObject_, &UpdateObject::slotRecountCategoryCounts);
    qRegisterMetaType<QList<int> >("QList<int>");
    qRegisterMetaType<CategoryCounts>("CategoryCounts");
    qRegisterMetaType<GlobalFeedStats>("GlobalFeedStats");
    connectReadState(updateObject_, feedWindow);
    auto *navigationState = new FeedReadState(this);
    navigationState->setDatabase(QSqlDatabase::database());
    connectReadState(navigationState, feedWindow);
    connect(navigationState, &FeedReadState::requestCategoryCounts,
            mainApp->mainWindow(), &MainWindow::recountCategoryCounts);
    connect(feedWindow, &MainWindow::signalRecountFeedCounts,
            updateObject_, &UpdateObject::slotRecountFeedCounts);
    connect(feedWindow, &MainWindow::signalSetFeedRead,
            navigationState, &FeedReadState::slotSetFeedRead, Qt::DirectConnection);
    connect(feedWindow, &MainWindow::signalMarkFeedRead, updateObject_, &UpdateObject::slotMarkFeedRead);
    connect(feedWindow, &MainWindow::signalRefreshInfoTray,
            updateObject_, &UpdateObject::slotRefreshInfoTray);
    connect(feedWindow, &MainWindow::signalUpdateStatus, updateObject_, &UpdateObject::slotUpdateStatus);
    connect(feedWindow, &MainWindow::signalMarkAllFeedsRead,
            updateObject_, &UpdateObject::slotMarkAllFeedsRead);
    connect(feedWindow, &MainWindow::signalMarkReadCategory,
            updateObject_, &UpdateObject::slotMarkReadCategory);
    connect(feedWindow, &MainWindow::signalRefreshNewsView,
            updateObject_, &UpdateObject::signalMarkAllFeedsRead);
    connect(updateObject_, &UpdateObject::signalMarkAllFeedsRead,
            feedWindow, &MainWindow::slotRefreshNewsView);
    connect(feedWindow, &MainWindow::signalMarkAllFeedsOld,
            updateObject_, &UpdateObject::slotMarkAllFeedsOld);

    connect(feedWindow, &MainWindow::signalSetFeedsFilter,
            updateObject_, &UpdateObject::signalSetFeedsFilter);

    connect(feedWindow, &MainWindow::prepareNewsFilter, updateObject_, &UpdateObject::prepareNewsFilter);
    connect(updateObject_, &UpdateObject::newsFilterReady, feedWindow, &MainWindow::finishNewsFilter);
    connect(mainApp, &MainApplication::signalSqlQueryExec, updateObject_, &UpdateObject::slotSqlQueryExec);
    connect(mainApp, &MainApplication::signalRunUserFilter, parseObject_, &ParseObject::runUserFilter);
    connect(parseObject_, &ParseObject::signalUserFilterApplied,
            updateObject_, [updater = updateObject_](int feedId) {
      // Manual filtering is asynchronous. Recount and refresh only after commit,
      // on the SQL worker, using the same path as other article state changes.
      updater->slotUpdateStatus(feedId, true);
      updater->slotRecountCategoryCounts();
      emit updater->signalUpdateNews(NewsTabWidget::RefreshAll);
    });

    // faviconObject_
    connect(feedWindow, &MainWindow::faviconRequestUrl, faviconObject_, &FaviconObject::requestUrl);
    connect(faviconObject_, &FaviconObject::signalIconRecived,
            feedWindow, &MainWindow::slotIconFeedPreparing);
    connect(feedWindow, &MainWindow::signalIconFeedReady, updateObject_, &UpdateObject::slotIconSave);
    connect(updateObject_, &UpdateObject::signalIconUpdate, feedWindow, &MainWindow::slotIconFeedUpdate);

    connect(feedWindow, &MainWindow::signalQuitApp, updateObject_, &UpdateObject::quitApp);
    connect(this, &UpdateFeeds::signalSaveMemoryDatabase, updateObject_, &UpdateObject::saveMemoryDatabase);

    faviconObject_->moveToThread(getFaviconThread_);
    connect(getFaviconThread_, &QThread::finished, faviconObject_, &QObject::deleteLater);
  }

  requestFeed_->moveToThread(getFeedThread_);
  connect(getFeedThread_, &QThread::finished, requestFeed_, &QObject::deleteLater);
  sqlContext->moveToThread(updateFeedThread_);
  connect(updateFeedThread_, &QThread::started, sqlContext,
          [sqlContext] { sqlContext->initialize(); }, Qt::DirectConnection);
  connect(updateFeedThread_, &QThread::finished, sqlContext, &QObject::deleteLater);
}

void UpdateFeeds::start()
{
  if (!addFeed_) {
    getFaviconThread_->start(QThread::LowPriority);
    startSaveTimer();
  }
  getFeedThread_->start(QThread::LowPriority);
  updateFeedThread_->start(QThread::LowPriority);
}

UpdateFeeds::~UpdateFeeds()
{
  if (!addFeed_) {
    getFaviconThread_->requestInterruption();
    getFaviconThread_->exit();
    getFaviconThread_->wait();
    delete getFaviconThread_;
  }

  getFeedThread_->requestInterruption();
  getFeedThread_->exit();
  getFeedThread_->wait();
  delete getFeedThread_;

  updateFeedThread_->exit();
  updateFeedThread_->wait();
  delete updateFeedThread_;
}

void UpdateFeeds::disconnectObjects()
{
  if (saveMemoryDBTimer_) saveMemoryDBTimer_->stop();
  if (!addFeed_) {
    updateObject_->disconnect(updateObject_);
    updateObject_->disconnect(parseObject_);
    updateObject_->disconnect(requestFeed_);
    requestFeed_->disconnect(updateObject_);
    updateObject_->disconnect(parent());
    faviconObject_->disconnect(parent());
    faviconObject_->disconnectObjects();
  }

  requestFeed_->disconnect(parent());
  requestFeed_->disconnectObjects();
  parseObject_->disconnectObjects();
}

void UpdateFeeds::startSaveTimer()
{
  if (!mainApp->storeDBMemory()) return;

  if (!saveMemoryDBTimer_) {
    saveMemoryDBTimer_ = new QTimer(this);
    connect(saveMemoryDBTimer_, &QTimer::timeout, this, &UpdateFeeds::saveMemoryDatabase);
  }

  int saveInterval = AppSettings::saveDBMemFileInterval.get();
  saveMemoryDBTimer_->start(saveInterval*60*1000);
}

void UpdateFeeds::saveMemoryDatabase()
{
  if (mainApp->isClosing() || !mainApp->storeDBMemory()) return;
  if (updateObject_->isSaveMemoryDatabase) return;

  emit signalSaveMemoryDatabase();
}

//------------------------------------------------------------------------------
UpdateObject::UpdateObject(QObject *parent)
  : FeedReadState(parent)
  , isSaveMemoryDatabase(false)
  , updateFeedsCount_(0)
{
  setObjectName("updateObject_");

  updateModelTimer_ = new QTimer(this);
  updateModelTimer_->setSingleShot(true);
  connect(updateModelTimer_, &QTimer::timeout, this, [this] { emit signalUpdateModel(); });
}

UpdateObject::~UpdateObject()
{

}

void UpdateObject::slotGetScheduledFeeds(bool globalEnabled, int globalIntervalSeconds)
{
  checkScheduledFeeds(globalEnabled, globalIntervalSeconds);
  // At most one scheduler check may wait behind other SQL work.
  emit scheduledFeedsChecked();
}

void UpdateObject::checkScheduledFeeds(bool globalEnabled, int globalIntervalSeconds)
{
  if (shutdownPrepared_) return;
  auto databaseAccess = Database::backgroundAccess();
  const QDateTime now = QDateTime::currentDateTimeUtc();
  QSqlQuery q(db_);
  if (!q.exec("SELECT f.id, f.xmlUrl, f.lastBuildDate, f.authentication, f.disableUpdate, "
              "f.updateIntervalEnable, f.updateInterval, f.updateIntervalType, f.updated, a.value, f.created "
              "FROM feeds f LEFT JOIN "
              "(SELECT feedId, max(value) AS value FROM feeds_ex "
              "WHERE name='lastUpdateAttempt' GROUP BY feedId) a ON a.feedId=f.id "
              "WHERE f.xmlUrl!=''")) {
    qWarning() << "Could not check scheduled feeds:" << q.lastError().text();
    return;
  }
  QSet<QString> existing;
  bool queued = false;
  while (q.next()) {
    const int id = q.value(0).toInt();
    const QString identity = updateIdentity(id, q.value(1).toString(), q.value(10).toString());
    existing.insert(identity);
    if (q.value(4).toBool()) continue;
    if (!lastUpdateAttempts_.contains(identity)) {
      const auto attempt = scheduleAttempt(q.value(9).toString(), identity,
                                           FeedDate::storedDate(q.value(8).toString()));
      // A clock correction or imported future timestamp must not defer forever.
      lastUpdateAttempts_.insert(identity, attempt > now ? now : attempt);
    }
    if (feedIdList_.contains(id)) continue;
    const int interval = effectiveFeedInterval(q.value(5), q.value(6).toInt(), q.value(7).toInt(),
                                               globalEnabled, globalIntervalSeconds);
    if (interval <= 0) continue;
    QDateTime &attempt = lastUpdateAttempts_[identity];
    if (attempt > now) attempt = now;
    if (!attempt.isValid() || attempt.secsTo(now) >= interval) {
      queued = addFeedInQueue(id, q.value(1).toString(),
                              FeedDate::storedDate(q.value(2).toString()),
                              q.value(3).toInt()) || queued;
    }
  }
  if (q.lastError().isValid()) {
    qWarning() << "Could not read scheduled feeds:" << q.lastError().text();
  } else {
    for (auto it = lastUpdateAttempts_.begin(); it != lastUpdateAttempts_.end();) {
      if (!existing.contains(it.key())) it = lastUpdateAttempts_.erase(it);
      else ++it;
    }
  }
  if (queued) emit showProgressBar(updateFeedsCount_);
}

void UpdateObject::readFeedSchedule(int feedId, bool globalEnabled, int globalIntervalSeconds)
{
  QDateTime lastSuccess, lastAttempt, nextCheck;
  bool queued = false;
  bool available = false;
  if (!shutdownPrepared_) {
    auto databaseAccess = Database::backgroundAccess();
    QSqlQuery q(db_);
    q.prepare("SELECT xmlUrl, created, updated, disableUpdate, updateIntervalEnable, "
              "updateInterval, updateIntervalType, "
              "(SELECT max(value) FROM feeds_ex WHERE feedId=feeds.id AND name='lastUpdateAttempt') "
              "FROM feeds WHERE id=? AND xmlUrl!=''");
    q.addBindValue(feedId);
    if (q.exec() && q.next()) {
      available = true;
      const QString identity = updateIdentity(feedId, q.value(0).toString(), q.value(1).toString());
      const QString stored = q.value(7).toString();
      lastSuccess = FeedDate::storedDate(q.value(2).toString());
      lastAttempt = storedUpdateAttempt(stored, identity);
      const auto pending = pendingPolls_.constFind(feedId);
      if (pending != pendingPolls_.cend() && pending->identity == identity) {
        if (pending->attempt.isValid()) lastAttempt = pending->attempt;
        if (pending->success.isValid()) lastSuccess = pending->success;
      }
      const int interval = effectiveFeedInterval(q.value(4), q.value(5).toInt(), q.value(6).toInt(),
                                                 globalEnabled, globalIntervalSeconds);
      queued = queuedUpdateIdentities_.value(feedId) == identity;
      if (!q.value(3).toBool() && interval > 0) {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QDateTime attempt = lastUpdateAttempts_.value(identity);
        if (!lastUpdateAttempts_.contains(identity))
          attempt = scheduleAttempt(stored, identity, lastSuccess);
        nextCheck = attempt.isValid() ? qMin(attempt, now).addSecs(interval) : now;
      }
    }
  }
  emit feedScheduleRead(feedId, available, lastSuccess, lastAttempt, nextCheck, queued);
}

void UpdateObject::recordUpdateAttempt(int feedId, QString identity, QDateTime startedAt)
{
  if (shutdownPrepared_) return;
  auto databaseAccess = Database::backgroundAccess();
  QSqlQuery q(db_);
  if (!q.prepare("SELECT xmlUrl, created FROM feeds WHERE id=?")) {
    qWarning() << "Could not prepare feed identity lookup:" << q.lastError().text();
    return;
  }
  q.addBindValue(feedId);
  if (!q.exec()) {
    qWarning() << "Could not check feed identity:" << q.lastError().text();
    return;
  }
  // A late start notification must not attach to a deleted/replaced subscription.
  if (!q.next() || updateIdentity(feedId, q.value(0).toString(), q.value(1).toString()) != identity)
    return;
  q.finish();
  lastUpdateAttempts_.insert(identity, startedAt);
  pendingPoll(feedId, identity).attempt = startedAt;
}

UpdateObject::PendingPoll &UpdateObject::pendingPoll(int feedId, const QString &identity)
{
  auto &poll = pendingPolls_[feedId];
  if (poll.identity != identity) {
    poll = PendingPoll{};
    poll.identity = identity;
  }
  return poll;
}

bool UpdateObject::flushPolls(QSqlDatabase &db, QString &error)
{
  if (pendingPolls_.isEmpty()) return true;
  const bool saved = DbTransaction::run(db, "Save feed check times", [&](QSqlQuery &q) {
    QSet<int> parents;
    for (auto it = pendingPolls_.cbegin(); it != pendingPolls_.cend(); ++it) {
      const int id = it.key();
      const PendingPoll &poll = it.value();
      // A feed may have been removed, replaced or edited since its last poll.
      if (!q.prepare("SELECT xmlUrl, created, parentId, (SELECT id FROM feeds_ex "
                     "WHERE feedId=feeds.id AND name='lastUpdateAttempt' LIMIT 1) "
                     "FROM feeds WHERE id=?")) return false;
      q.addBindValue(id);
      if (!q.exec()) return false;
      if (!q.next()) {
        if (q.lastError().isValid()) return false;
        continue;
      }
      const QString identity = updateIdentity(id, q.value(0).toString(), q.value(1).toString());
      const int parent = q.value(2).toInt();
      const QVariant attemptId = q.value(3);
      q.finish();
      if (identity != poll.identity) continue;
      if (parent > 0 && poll.success.isValid()) parents.insert(parent);

      if (poll.attempt.isValid()) {
        const QJsonObject state{{"identity", identity}, {"time", poll.attempt.toString(Qt::ISODate)}};
        const QString value = QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
        if (!q.prepare(attemptId.isNull()
                       ? "INSERT INTO feeds_ex(value, feedId, name) VALUES (?, ?, 'lastUpdateAttempt')"
                       : "UPDATE feeds_ex SET value=? WHERE id=?")) return false;
        q.addBindValue(value);
        q.addBindValue(attemptId.isNull() ? QVariant(id) : attemptId);
        if (!q.exec()) return false;
        q.finish();
      }
      if (poll.success.isValid() || !poll.status.isEmpty()) {
        if (!q.prepare("UPDATE feeds SET updated=COALESCE(?,updated), "
                       "status=COALESCE(?,status) WHERE id=?")) return false;
        q.addBindValue(poll.success.isValid()
            ? QVariant(FeedDate::stored(poll.success)) : QVariant());
        q.addBindValue(poll.status.isEmpty() ? QVariant() : QVariant(poll.status));
        q.addBindValue(id);
        if (!q.exec()) return false;
        q.finish();
      }
    }
    return FeedCounters::rollupParents(db, parents.values(), true, false, nullptr, nullptr, &error);
  }, &error);
  if (saved) pendingPolls_.clear();
  return saved;
}

/** @brief Process update feed action
 *---------------------------------------------------------------------------*/
void UpdateObject::slotGetFeed(int feedId, QString feedUrl, QDateTime date, int auth, bool force)
{
  addFeedInQueue(feedId, feedUrl, date, auth, true, force);

  emit showProgressBar(updateFeedsCount_);
}

/** @brief Process update all feeds action
 *---------------------------------------------------------------------------*/
void UpdateObject::slotGetAllFeedsStartup()
{
  queueAllFeeds(false);
}

void UpdateObject::slotGetAllFeeds()
{
  queueAllFeeds(true);
}

void UpdateObject::queueAllFeeds(bool manual)
{
  auto databaseAccess = Database::backgroundAccess();
  QSqlQuery q(db_);
  q.exec("SELECT id, xmlUrl, lastBuildDate, authentication FROM feeds WHERE xmlUrl!='' AND disableUpdate=0");
  while (q.next()) {
    addFeedInQueue(q.value(0).toInt(), q.value(1).toString(),
                   FeedDate::storedDate(q.value(2).toString()), q.value(3).toInt(), manual);
  }
  emit showProgressBar(updateFeedsCount_);
}

/** @brief Import feeds from OPML-file
 *
 * Calls open file system dialog with filter *.opml.
 * Adds all feeds to DB include hierarchy, ignore duplicate feeds
 *---------------------------------------------------------------------------*/
void UpdateObject::slotImportFeeds(const QString &xmlData, bool upgradeHttp)
{
  auto reportFailure = [this](const QString &error) {
    emit signalMessageStatusBar(error, 5000);
    emit importFinished(false);
  };
  // Validate the entire prepared document before taking the database lock or
  // writing any subscriptions. Keep the GUI and worker on the same policy.
  int httpCount = 0;
  QString validationError;
  if (!OpmlInput::inspect(xmlData, httpCount, validationError)) {
    reportFailure(validationError);
    return;
  }

  auto databaseAccess = Database::backgroundAccess();
  int outlineCount = 0;
  int importedFolders = 0;
  int skippedFeeds = 0;
  QSqlQuery existing(db_);
  QList<int> idsList;
  QList<QString> urlsList;
  QXmlStreamReader xml(xmlData);

  QHash<QString, int> knownUrls;
  if (!existing.exec("SELECT id, xmlUrl FROM feeds WHERE xmlUrl != ''")) {
    reportFailure(tr("Could not check existing subscriptions."));
    return;
  }
  while (existing.next()) knownUrls.insert(FeedUrl::identity(FeedUrl::normalize(existing.value(1).toString())), existing.value(0).toInt());
  if (existing.lastError().isValid()) {
    reportFailure(tr("Could not check existing subscriptions."));
    return;
  }
  existing.finish();

  QString error;
  if (!DbTransaction::run(db_, "Import OPML", [&](QSqlQuery &q) {
    // Store hierarchy of "outline" tags. Next nested outline is pushed to stack.
    // When it closes, pop it out from stack. Top of stack is the root outline.
    QStack<int> parentIdsStack;
    parentIdsStack.push(0);
    while (!xml.atEnd()) {
      xml.readNext();
      if (xml.isStartElement()) {
        // Search for "outline" only
        if (xml.name() == QLatin1String("outline")) {
          qDebug() << outlineCount << "+:" << xml.prefix().toString()
                   << ":" << xml.name().toString();

          QString textString(xml.attributes().value("text").toString());
          QString titleString(xml.attributes().value("title").toString());
          QString xmlUrlString(xml.attributes().value("xmlUrl").toString());
          if (textString.isEmpty()) textString = titleString;

          //Folder finded
          if (xmlUrlString.isEmpty()) {
            int rowToParent = 0;
            if (!q.exec(QString("SELECT count(id) FROM feeds WHERE parentId='%1'").
                        arg(parentIdsStack.top()))) return false;
            if (!q.next()) return false;
            rowToParent = q.value(0).toInt();

            if (!q.prepare("INSERT INTO feeds(text, title, xmlUrl, created, f_Expanded, parentId, rowToParent) "
                      "VALUES (:text, :title, :xmlUrl, :feedCreateTime, 0, :parentId, :rowToParent)")) return false;
            q.bindValue(":text", textString);
            q.bindValue(":title", textString);
            q.bindValue(":xmlUrl", "");
            q.bindValue(":feedCreateTime",
                        QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
            q.bindValue(":parentId", parentIdsStack.top());
            q.bindValue(":rowToParent", rowToParent);
            if (!q.exec()) return false;
            parentIdsStack.push(q.lastInsertId().toInt());
            ++importedFolders;
          }
          // Feed finded
          else {
            QUrl url = FeedUrl::normalize(xmlUrlString);
            if (upgradeHttp) url = FeedUrl::upgrade(url);
            xmlUrlString = url.toString();
            // Compare normalized identities, including HTTP/HTTPS equivalents,
            // without modifying any existing subscription.
            const QString identity = FeedUrl::identity(url);
            const bool isFeedDuplicated = knownUrls.contains(identity);
            if (isFeedDuplicated) {
              ++skippedFeeds;
              qDebug() << "duplicate feed:" << LogFile::urlForLog(QUrl(xmlUrlString)) << textString;
            } else {
              int rowToParent = 0;
              if (!q.exec(QString("SELECT count(id) FROM feeds WHERE parentId='%1'").
                          arg(parentIdsStack.top()))) return false;
              if (!q.next()) return false;
              rowToParent = q.value(0).toInt();

              if (!q.prepare("INSERT INTO feeds(text, title, description, xmlUrl, htmlUrl, created, parentId, rowToParent) "
                        "VALUES(?, ?, ?, ?, ?, ?, ?, ?)")) return false;
              q.addBindValue(textString);
              q.addBindValue(xml.attributes().value("title").toString());
              q.addBindValue(xml.attributes().value("description").toString());
              q.addBindValue(xmlUrlString);
              q.addBindValue(xml.attributes().value("htmlUrl").toString());
              q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
              q.addBindValue(parentIdsStack.top());
              q.addBindValue(rowToParent);
              if (!q.exec()) return false;

              knownUrls.insert(identity, q.lastInsertId().toInt());
              idsList.append(q.lastInsertId().toInt());
              urlsList.append(xmlUrlString);
            }
            parentIdsStack.push(knownUrls.value(identity));
          }
        }
      } else if (xml.isEndElement()) {
        if (xml.name() == QLatin1String("outline")) {
          parentIdsStack.pop();
          ++outlineCount;
        }
      }
      qDebug() << parentIdsStack;
    }
    if (xml.error()) {
      error = QString("Import error: Line = %1, Column = %2; Error = %3").
          arg(xml.lineNumber()).arg(xml.columnNumber()).arg(xml.errorString());
      return false;
    }
    return true;
  }, &error)) {
    reportFailure(tr("Import failed: %1").arg(error));
    return;
  }
  DatabaseBackup::subscriptionsChanged("import OPML");
  emit signalMessageStatusBar(
      tr("Import complete: %1 feeds and %2 folders imported; %3 duplicate feeds skipped.")
          .arg(idsList.count()).arg(importedFolders).arg(skippedFeeds), 5000);

  // This connection is blocking: the UI must be able to acquire access while
  // rebuilding its feed model. The import transaction and query are finished.
  slotRefreshInfoTray();
  databaseAccess.unlock();
  emit signalUpdateFeedsModel();

  bool updatesQueued = false;
  for (int i = 0; i < idsList.count(); i++) {
    if (addFeedInQueue(idsList.at(i), urlsList.at(i), QDateTime(), 0))
      updatesQueued = true;
  }
  emit importFinished(updatesQueued);
  emit showProgressBar(updateFeedsCount_);
}

void UpdateObject::announceFeedProgress(int feedId)
{
  auto databaseAccess = Database::backgroundAccess();
  QSqlQuery q(db_);
  q.prepare("SELECT text FROM feeds WHERE id=?");
  q.addBindValue(feedId);
  const QString name = q.exec() && q.next() ? q.value(0).toString() : QString();
  emit feedProgressQueued(feedId, name);
}

// ----------------------------------------------------------------------------
bool UpdateObject::addFeedInQueue(int feedId, const QString &feedUrl,
                                  const QDateTime &date, int auth, bool manual, bool force)
{
  auto databaseAccess = Database::backgroundAccess();
  QSqlQuery enabledQuery(db_);
  enabledQuery.prepare("SELECT disableUpdate, xmlUrl, created FROM feeds WHERE id = ?");
  enabledQuery.addBindValue(feedId);
  if (!enabledQuery.exec()) {
    qWarning() << "Cannot check whether feed updates are disabled:" << enabledQuery.lastError().text();
    return false;
  }
  if (!enabledQuery.next() || (!force && enabledQuery.value(0).toBool()) ||
      enabledQuery.value(1).toString() != feedUrl)
    return false;
  const QString identity = updateIdentity(feedId, enabledQuery.value(1).toString(),
                                          enabledQuery.value(2).toString());
  enabledQuery.finish();

  int feedIdIndex = feedIdList_.indexOf(feedId);
  if (feedIdIndex > -1) {
    // A manual request can take over a pending automatic refresh without
    // issuing another network request or counting another refresh cycle.
    if (manual) manualFeeds_.insert(feedId);
    return false;
  } else {
    // Joining an active update must not reset its notification sound guard.
    if (feedIdList_.isEmpty()) emit updateCycleStarted();
    feedIdList_.append(feedId);
    queuedUpdateIdentities_.insert(feedId, identity);
    if (manual) manualFeeds_.insert(feedId);
    updateFeedsCount_ = updateFeedsCount_ + 2;
    QString userInfo;
    if (auth == 1) {
      CredentialStore::Credentials creds;
      if (CredentialStore::load(db_, CredentialScope::feed(QUrl(feedUrl)), creds)) {
        userInfo = CredentialScope::encodedUserInfo(creds.username, creds.password);
      }
    }
    announceFeedProgress(feedId);
    emit signalRequestUrl(feedId, feedUrl, date, userInfo, identity);
    return true;
  }
}

/** @brief Process network request completion
 *---------------------------------------------------------------------------*/
void UpdateObject::getUrlDone(int result, int feedId, QString feedUrlStr,
                              QString error, QByteArray data, QDateTime dtReply,
                              QString codecName)
{
  qDebug() << "getUrl result = " << result << "error: " << error << "url: " << LogFile::urlForLog(QUrl(feedUrlStr));

  // Stop also cancels requests still waiting in the queue. Apply the ordinary
  // interval so the next scheduler tick does not immediately restart them.
  if (result == -7 && queuedUpdateIdentities_.contains(feedId))
    recordUpdateAttempt(feedId, queuedUpdateIdentities_.value(feedId), QDateTime::currentDateTimeUtc());

  if (updateFeedsCount_ > 0) {
    updateFeedsCount_--;
  }

  if (!data.isEmpty() && !queuedUpdateIdentities_.contains(feedId)) {
    finishUpdate(feedId, false, 0, "cancelled");
    return;
  }
  if (!data.isEmpty()) {
    emit feedProgressStage(feedId, tr("Processing…"));
    emit xmlReadyParse(data, feedId, dtReply, codecName, queuedUpdateIdentities_.value(feedId));
  } else {
    QString status = "0";
    if (result == -7) {
      status = "cancelled";
    } else if (result < 0) {
      status = QString("%1 %2").arg(result).arg(error);
      qWarning() << QString("Request failed: result = %1, error - %2, url - %3").
                    arg(result).arg(error).arg(LogFile::urlForLog(QUrl(feedUrlStr)));
    }
    // A matching HEAD response or an HTTP 304 can complete without a body.
    finishUpdate(feedId, false, 0, status);
  }
}

void UpdateObject::finishUpdate(int feedId, bool changed, int newCount, QString status)
{
  auto databaseAccess = Database::backgroundAccess();
  if (updateFeedsCount_ > 0) {
    updateFeedsCount_--;
  }
  bool finish = false;
  if (updateFeedsCount_ <= 0) {
    finish = true;
  }

  int feedIdIndex = feedIdList_.indexOf(feedId);
  if (feedIdIndex > -1) {
    feedIdList_.takeAt(feedIdIndex);
  }
  const QString queuedIdentity = queuedUpdateIdentities_.take(feedId);

  const bool manual = manualFeeds_.remove(feedId) != 0;
  QSqlQuery q(db_);
  QString finalStatus, updated;
  const bool prepared = q.prepare("SELECT status, xmlUrl, created FROM feeds WHERE id=?");
  if (prepared) q.addBindValue(feedId);
  if (!prepared || !q.exec() || !q.next()) {
    if (q.lastError().isValid())
      qWarning() << "Cannot read feed health for" << feedId << q.lastError();
  } else if (!shutdownPrepared_ &&
             queuedIdentity == updateIdentity(feedId, q.value(1).toString(), q.value(2).toString())) {
    auto &poll = pendingPoll(feedId, queuedIdentity);
    const QString previous = poll.status.isEmpty() ? q.value(0).toString() : poll.status;
    q.finish();
    const auto now = QDateTime::currentDateTimeUtc();
    const bool success = status == "0";
    const bool cancelled = status == "cancelled";
    if (success) poll.success = now;
    status = FeedHealth::finish(previous, status, manual, now);
    if (!cancelled) {
      poll.status = status;
      // Keep routine successes in RAM. Failures and recoveries must survive
      // a crash, and a later flush must never restore an older healthy state.
      const auto old = FeedHealth::read(previous);
      if (!success || old.failures || old.warning || !old.error.isEmpty()) {
        if (q.prepare("UPDATE feeds SET status=? WHERE id=?")) {
          q.addBindValue(status);
          q.addBindValue(feedId);
          if (q.exec()) poll.status.clear();
        }
        if (!poll.status.isEmpty())
          qWarning() << "Could not save feed health for" << feedId << q.lastError();
      }
    }
    finalStatus = status;
    updated = FeedDate::stored(poll.success);
  }
  if (!shutdownPrepared_)
    emit setStatusFeed(feedId, queuedIdentity, finalStatus, updated);

  emit feedProgressFinished(feedId);
  emit feedUpdated(feedId, changed, newCount, finish);
}

/** @brief Start timer if feed is present in queue
 *---------------------------------------------------------------------------*/
void UpdateObject::slotNextUpdateFeed(bool finish)
{
  if (!updateModelTimer_->isActive()) {
    if (finish)
      updateModelTimer_->start(UPDATE_INTERVAL_MIN);
    else
      updateModelTimer_->start(UPDATE_INTERVAL);
  }
}

void UpdateObject::slotMarkFeedRead(int id, bool isFolder, bool openFeed)
{
  auto databaseAccess = Database::backgroundAccess();
  QString error;
  if (!DbTransaction::run(db_, "Mark articles read", [&](QSqlQuery &q) {
    const QString scope = isFolder ? getIdFeedsString(id, error) : QStringLiteral("feedId=%1").arg(id);
    if (scope.isEmpty()) return false;
    const QString mark = isFolder || openFeed
        ? QStringLiteral("UPDATE news SET read=2 WHERE read!=2 AND deleted==0 AND (%1)")
        : QStringLiteral("UPDATE news SET read=1 WHERE read==0 AND (%1)");
    return q.exec(mark.arg(scope)) &&
           q.exec(QStringLiteral("UPDATE news SET new=0 WHERE new==1 AND (%1)").arg(scope));
  }, &error)) return;

  if (!openFeed || isFolder)
    slotUpdateStatus(id, true);
}

/** @brief Update status of current feed or feed of current tab
 *---------------------------------------------------------------------------*/
void UpdateObject::slotUpdateStatus(int feedId, bool changed)
{
  auto databaseAccess = Database::backgroundAccess();
  if (changed) {
    slotRecountFeedCounts(feedId);
  }
  slotRefreshInfoTray();
}

static bool collectUnreadFeedIds(QSqlQuery &q, QList<int> &ids)
{
  if (!q.exec(QStringLiteral("SELECT id FROM feeds WHERE unread!=0"))) return false;
  while (q.next()) ids.append(q.value(0).toInt());
  return !q.lastError().isValid();
}

void UpdateObject::slotMarkAllFeedsRead()
{
  auto databaseAccess = Database::backgroundAccess();
  QList<int> idList;
  if (!DbTransaction::run(db_, "Mark all feeds read", [&](QSqlQuery &q) {
    return q.exec(QStringLiteral("UPDATE news SET read=2 WHERE read!=2 AND deleted==0")) &&
           q.exec(QStringLiteral("UPDATE news SET new=0 WHERE new==1 AND deleted==0")) &&
           collectUnreadFeedIds(q, idList);
  })) return;

  // Feed recounts start their own transactions.
  for (int id : std::as_const(idList))
    slotRecountFeedCounts(id);
  slotRecountCategoryCounts();

  slotRefreshInfoTray();

  emit signalMarkAllFeedsRead();
}

void UpdateObject::slotMarkReadCategory(int type, int idLabel)
{
  auto databaseAccess = Database::backgroundAccess();
  QString qStr;
  switch (type) {
  case NewsTabWidget::TabTypeUnread:
    qStr = "feedId > 0 AND deleted = 0 AND read < 2";
    break;
  case NewsTabWidget::TabTypeStar:
    qStr = "feedId > 0 AND deleted = 0 AND starred = 1";
    break;
  case NewsTabWidget::TabTypeLabel:
    if (idLabel != 0) {
      qStr = QString("feedId > 0 AND deleted = 0 AND label LIKE '%,%1,%'").
          arg(idLabel);
    } else {
      qStr = QString("feedId > 0 AND deleted = 0 AND label!='' AND label!=','");
    }
    break;
  }

  QList<int> idList;
  if (!DbTransaction::run(db_, "Mark category read", [&](QSqlQuery &q) {
    return q.exec(QStringLiteral("UPDATE news SET read=1 WHERE %1").arg(qStr)) &&
           q.exec(QStringLiteral("UPDATE news SET new=0 WHERE %1").arg(qStr)) &&
           collectUnreadFeedIds(q, idList);
  })) return;

  emit signalMarkAllFeedsRead(0);
  for (int id : std::as_const(idList)) {
    slotUpdateStatus(id, true);
  }
}

/** @brief Save icon in DB and emit signal to update it
 *----------------------------------------------------------------------------*/
void UpdateObject::slotIconSave(QString feedUrl, QByteArray faviconData)
{
  auto databaseAccess = Database::backgroundAccess();
  if (feedUrl.isEmpty()) return;

  QSqlQuery q(db_);
  if (!q.prepare("SELECT id FROM feeds WHERE xmlUrl = ? LIMIT 2")) {
    qWarning() << "Could not prepare favicon lookup:" << q.lastError();
    return;
  }
  q.addBindValue(feedUrl);
  if (!q.exec() || !q.next()) {
    if (q.lastError().isValid()) qWarning() << "Favicon lookup failed:" << q.lastError();
    return;
  }
  const int feedId = q.value(0).toInt();
  // A URL alone cannot identify the intended feed if subscriptions share it.
  if (q.next()) return;
  if (q.lastError().isValid()) {
    qWarning() << "Favicon lookup failed:" << q.lastError();
    return;
  }

  const QString error = saveFeedIcon(feedId, faviconData, feedUrl);
  if (!error.isEmpty()) qWarning() << "Could not save favicon for feed" << feedId << error;
}

void UpdateObject::slotIconSaveById(int feedId, QByteArray faviconData, QString resultKey)
{
  auto databaseAccess = Database::backgroundAccess();
  const QString error = saveFeedIcon(feedId, faviconData, {});
  emit signalIconSaveFinished(resultKey, error.isEmpty() ? faviconData : QByteArray(), error);
}

QString UpdateObject::saveFeedIcon(int feedId, const QByteArray &faviconData, const QString &feedUrl)
{
  QSqlQuery q(db_);
  QString sql = QStringLiteral("UPDATE feeds SET image = ? WHERE id = ?");
  if (!feedUrl.isEmpty()) sql += QStringLiteral(" AND xmlUrl = ?");
  if (!q.prepare(sql)) return tr("Database error: %1").arg(q.lastError().text());
  q.addBindValue(faviconData.toBase64());
  q.addBindValue(feedId);
  if (!feedUrl.isEmpty()) q.addBindValue(feedUrl);
  if (!q.exec()) return tr("Database error: %1").arg(q.lastError().text());
  if (q.numRowsAffected() != 1) return tr("The feed was not updated.");

  emit signalIconUpdate(feedId, faviconData);
  return {};
}

void UpdateObject::prepareNewsFilter(int feedId, bool folder, quint64 request)
{
  {
    auto databaseAccess = Database::backgroundAccess();
    QString error;
    const QString scope = folder ? getIdFeedsString(feedId, error)
                                 : QStringLiteral("feedId=%1").arg(feedId);
    QSqlQuery query(db_);
    if (scope.isEmpty())
      qWarning() << "Cannot determine article filter scope:" << error;
    else if (!query.exec(QStringLiteral("UPDATE news SET read=2 WHERE read=1 AND (%1)").arg(scope)))
      qWarning() << "Cannot finalize temporarily read articles:" << query.lastError();
  }
  // Even on failure, display the selected filter against the committed state.
  emit newsFilterReady(feedId, request);
}

void UpdateObject::slotSqlQueryExec(QString query)
{
  auto databaseAccess = Database::backgroundAccess();
  QSqlQuery q(db_);
  if (!q.exec(query)) {
    qCritical() << __PRETTY_FUNCTION__ << __LINE__
                << "q.lastError(): " << q.lastError().text();
  }
}

/** @brief Mark all feeds Not New
 *---------------------------------------------------------------------------*/
void UpdateObject::slotMarkAllFeedsOld()
{
  auto databaseAccess = Database::backgroundAccess();
  QSqlQuery q(db_);
  q.exec("UPDATE news SET new=0 WHERE new==1 AND deleted==0");

  q.exec("SELECT id FROM feeds WHERE newCount!=0");
  while (q.next()) {
    slotRecountFeedCounts(q.value(0).toInt());
  }
  slotRecountCategoryCounts();

  emit signalUpdateNews(NewsTabWidget::RefreshWithPos);

  slotRefreshInfoTray();
}

void UpdateObject::saveMemoryDatabase()
{
  auto databaseAccess = Database::backgroundAccess();
  if (shutdownPrepared_) return;
  isSaveMemoryDatabase = true;
  QString error;
  if (!Database::sqliteDBMemFile(db_, error))
    emit signalMessageStatusBar(tr("Could not save the in-memory database: %1").arg(error), 30000);
  isSaveMemoryDatabase = false;
}

/** @brief Delete news from the feed by criteria
 *---------------------------------------------------------------------------*/
void UpdateObject::startCleanUp(bool isShutdown, QStringList feedsIdList, QList<int> foldersIdList)
{
  auto databaseAccess = Database::backgroundAccess();
  QString error;
  if (!db_.transaction()) {
    error = tr("Cannot start cleanup: %1").arg(db_.lastError().text());
    if (isShutdown) shutdownCleanupError_ = error;
    else emit signalCleanUpFailed(error);
    return;
  }
  if (isShutdown) {
    shutdownCleanupError_.clear();
    shutdownCleanup_ = ShutdownCleanup::TransactionOpen;
  }

  int countDeleted = 0;
  // All operation queries are destroyed before committing or rolling back.
  bool success = cleanUpArticles(isShutdown, feedsIdList, foldersIdList, countDeleted, error);
  if (success && !db_.commit()) {
    error = db_.lastError().text();
    success = false;
  }
  if (!success) {
    qWarning().noquote() << "Cleanup failed:" << error;
    if (isShutdown) {
      shutdownCleanupWarning_ = tr("Shutdown cleanup failed and was skipped. "
                                  "Previously committed changes from this session are preserved.\n%1")
                                  .arg(error);
      // The exit recovery path resolves this transaction before copying.
      return;
    }
    QString rollbackError;
    while (!rollbackCleanUp(rollbackError)) {
      emit signalCleanUpRollbackFailed(rollbackError);
      // Keep this SQL thread and the database access lock inside cleanup.
      // Processing queued work here could commit the partial cleanup through
      // another operation. Only the GUI's semaphore wakeup can retry rollback.
      cleanupRollbackRetry_.acquire();
    }
    emit signalCleanUpFailed(error);
    return;
  }
  if (isShutdown) shutdownCleanup_ = ShutdownCleanup::Finished;

  Settings settings("Settings");
  const bool vacuum = !isShutdown || (settings.value("cleanupOnShutdown", true).toBool() &&
      settings.value("optimizeDB", false).toBool());
  QString warning;
  // VACUUM itself commits a change. Check after retention and read-state
  // updates have committed, before an idle shutdown can dirty the database.
  if (vacuum && !(isShutdown && Database::memoryDatabaseUnchanged())) {
    QSqlQuery optimize(db_);
    if (!optimize.exec("VACUUM")) {
      warning = tr("Cleanup completed, but database optimization failed: %1")
                  .arg(optimize.lastError().text());
      qWarning().noquote() << warning;
    }
  }
  if (isShutdown && !warning.isEmpty()) shutdownCleanupWarning_ = warning;
  emit signalFinishCleanUp(countDeleted, warning);
}

void UpdateObject::retryCleanUpRollback()
{
  cleanupRollbackRetry_.release();
}

bool UpdateObject::rollbackCleanUp(QString &error)
{
  error.clear();
  QVariant value = db_.driver() ? db_.driver()->handle() : QVariant();
  sqlite3 *handle = value.isValid() && qstrcmp(value.typeName(), "sqlite3*") == 0
      ? *static_cast<sqlite3 **>(value.data()) : nullptr;
  if (!handle) {
    error = tr("The live SQLite connection is unavailable.");
    return false;
  }
  // SQLite may already have rolled back after a fatal error.
  if (sqlite3_get_autocommit(handle) || db_.rollback()) return true;
  error = tr("Cannot roll back cleanup: %1").arg(db_.lastError().text());
  return false;
}

bool UpdateObject::cleanUpArticles(bool isShutdown, const QStringList &feedsIdList,
                                  const QList<int> &foldersIdList, int &countDeleted,
                                  QString &error)
{
  bool cleanupOn = true;
  bool fullCleanUp = false;

  Settings settings(isShutdown ? "Settings" : "CleanUpWizard");
  if (isShutdown) {
    cleanupOn = settings.value("cleanupOnShutdown", true).toBool();
  } else {
    fullCleanUp = settings.value("fullCleanUp", false).toBool();
  }
  NewsRetention::Policy policy;
  policy.maxDayCleanUp = settings.value("maxDayClearUp", 30).toInt();
  policy.maxNewsCleanUp = settings.value("maxNewsClearUp", 200).toInt();
  policy.dayCleanUpOn = settings.value("dayClearUpOn", true).toBool();
  policy.newsCleanUpOn = settings.value("newsClearUpOn", true).toBool();
  policy.readCleanUp = settings.value("readClearUp", false).toBool();
  policy.neverUnreadCleanUp = settings.value("neverUnreadClearUp", true).toBool();
  policy.neverStarCleanUp = settings.value("neverStarClearUp", true).toBool();
  policy.neverLabelCleanUp = settings.value("neverLabelClearUp", true).toBool();
  bool cleanUpDeleted = settings.value("cleanUpDeleted", false).toBool();

  QSqlQuery q(db_);
  QString qStr;
  auto queryError = [&](const QSqlQuery &query) {
    error = query.lastError().text();
    if (error.isEmpty()) error = tr("A cleanup query did not return its expected result.");
    return false;
  };
  auto execute = [&](const QString &statement) {
    return q.exec(statement) || queryError(q);
  };
  const QString clearArticle = NewsRetention::clearArticleSql();
  auto removeArticles = [&](const QList<int> &ids, const QString &feedId,
                            bool hardDelete, bool onlyRead) {
    // Stay below SQLite's older parameter limit and bound each SQL statement.
    constexpr int batchSize = 256;
    QSqlQuery remove(db_);
    for (int offset = 0; offset < ids.size(); offset += batchSize) {
      const int count = qMin(batchSize, int(ids.size()) - offset);
      QStringList placeholders;
      for (int i = 0; i < count; ++i) placeholders.append(QStringLiteral("?"));
      QString statement = (hardDelete ? QStringLiteral("DELETE FROM news") : clearArticle) +
          QStringLiteral(" WHERE feedId=? AND id IN (") + placeholders.join(',') + QLatin1Char(')');
      if (onlyRead) statement += QStringLiteral(" AND read!=0");
      if (!remove.prepare(statement)) return queryError(remove);
      remove.addBindValue(feedId);
      for (int i = 0; i < count; ++i) remove.addBindValue(ids.at(offset + i));
      if (!remove.exec()) return queryError(remove);
      remove.finish();
    }
    return true;
  };

  // Only the automatic maximum-age policy also filters incoming entries.
  // The manual wizard must not purge identities using its independent limits.
  const QDateTime retentionCutoff = isShutdown && cleanupOn && policy.dayCleanUpOn
      ? NewsRetention::cutoff(policy.maxDayCleanUp) : QDateTime();

  if (isShutdown) {
    if (!execute("UPDATE news SET new=0 WHERE new==1")) return false;
    if (!execute("UPDATE news SET read=2 WHERE read==1")) return false;
    if (!execute("UPDATE feeds SET newCount=0 WHERE newCount!=0")) return false;
  }

  if (cleanupOn) {
    if (!isShutdown) {
      if (!execute("SELECT count(id) FROM news WHERE deleted < 2")) return false;
      if (!q.next()) return queryError(q);
      countDeleted = q.value(0).toInt();
    }

    const QString eligibleClause = NewsRetention::eligibilitySql(policy);
    const QDateTime currentDateTime = QDateTime::currentDateTime();

    // Run Cleanup for all feeds, except categories
    for (const QString &feedId : std::as_const(feedsIdList)) {
      int countDelNews = 0;
      int countAllNews = 0;

      if (retentionCutoff.isValid()) {
        const QString eligible = eligibleClause.isEmpty()
            ? QStringLiteral("deleted>=2 OR deleted<2")
            : QStringLiteral("deleted>=2 OR (deleted<2 AND %1)").arg(eligibleClause);
        if (!q.prepare("SELECT id, published FROM news WHERE feedId=? AND (" + eligible + ")"))
          return queryError(q);
        q.addBindValue(feedId);
        QList<int> expiredIds;
        if (!q.exec()) return queryError(q);
        while (q.next()) {
          if (NewsRetention::expired(q.value(1).toString(), retentionCutoff))
            expiredIds.append(q.value(0).toInt());
        }
        if (q.lastError().isValid()) return queryError(q);
        q.finish();
        if (!removeArticles(expiredIds, feedId, true, false)) return false;
      }

      qStr = QString("SELECT count(*) FROM news WHERE feedId=='%1' AND deleted==0").arg(feedId);
      if (!execute(qStr)) return false;
      if (!q.next()) return queryError(q);
      countAllNews = q.value(0).toInt();

      if (fullCleanUp) {
        if (!execute(QString("DELETE FROM news WHERE feedId=='%1' AND deleted >= 2").arg(feedId)))
          return false;
      }

      qStr = QString("SELECT id, received, published FROM news WHERE feedId=='%1' AND deleted == 0").
          arg(feedId);
      if (!eligibleClause.isEmpty()) qStr.append(QStringLiteral(" AND ") + eligibleClause);
      qStr.append(" ORDER BY published");
      if (!execute(qStr)) return false;
      QList<int> removeIds;
      QList<int> readRemoveIds;
      while (q.next()) {
        const int newsId = q.value(0).toInt();
        switch (NewsRetention::evaluateArticle(
            policy, isShutdown, countAllNews, countDelNews,
            q.value(1).toString(), q.value(2).toString(), currentDateTime)) {
        case NewsRetention::Disposition::Remove:
          removeIds.append(newsId);
          break;
        case NewsRetention::Disposition::RemoveIfRead:
          readRemoveIds.append(newsId);
          break;
        case NewsRetention::Disposition::Keep:
          break;
        }
      }
      if (q.lastError().isValid()) return queryError(q);
      // Complete selection before any DELETE or UPDATE of the selected rows.
      q.finish();
      if (!removeArticles(removeIds, feedId, fullCleanUp, false)) return false;
      if (!removeArticles(readRemoveIds, feedId, fullCleanUp, true)) return false;

      int undeleteCount = 0;
      int unreadCount = 0;
      int newCount = 0;
      if (!FeedCounters::countFeedArticles(db_, feedId.toInt(), undeleteCount, unreadCount,
                                           newCount, nullptr, &error)) {
        if (error.isEmpty()) error = tr("A cleanup query did not return its expected result.");
        return false;
      }

      if (!isShutdown) {
        qStr = QString("UPDATE feeds SET unread='%1', newCount='%2', undeleteCount='%3' WHERE id=='%4'").
            arg(unreadCount).arg(newCount).arg(undeleteCount).arg(feedId);
      } else {
        qStr = QString("UPDATE feeds SET unread='%1', undeleteCount='%2' WHERE id=='%3'").
            arg(unreadCount).arg(undeleteCount).arg(feedId);
      }
      if (!execute(qStr)) return false;
      q.finish();
    }

    // Run categories recount, because cleanup may change counts
    if (!FeedCounters::rollupParents(db_, foldersIdList, false, false, nullptr, nullptr, &error)) {
      if (error.isEmpty()) error = tr("A cleanup query did not return its expected result.");
      return false;
    }

    if (cleanUpDeleted) {
      if (!execute(NewsRetention::purgeDeletedSql())) return false;
    }
    if (!isShutdown) {
      if (!execute("SELECT count(id) FROM news WHERE deleted < 2")) return false;
      if (!q.next()) return queryError(q);
      countDeleted -= q.value(0).toInt();
    }
  }

  return true;
}

/** @brief Delete news from the feed by criteria
 *---------------------------------------------------------------------------*/
void UpdateObject::cleanUpShutdown()
{
  auto databaseAccess = Database::backgroundAccess();
  QSqlQuery q(db_);
  QStringList feedsIdList;
  QList<int> foldersIdList;
  if (!q.exec("SELECT id, xmlUrl FROM feeds")) {
    shutdownCleanupError_ = tr("Cannot select feeds for shutdown cleanup: %1").arg(q.lastError().text());
    return;
  }
  while (q.next()) {
    if (q.value(1).toString().isEmpty()) {
      foldersIdList << q.value(0).toInt();
    }
    else {
      feedsIdList << q.value(0).toString();
    }
  }
  if (q.lastError().isValid()) {
    shutdownCleanupError_ = tr("Cannot read feeds for shutdown cleanup: %1").arg(q.lastError().text());
    return;
  }
  q.finish();

  startCleanUp(true, feedsIdList, foldersIdList);
}

void UpdateObject::quitApp()
{
  auto databaseAccess = Database::backgroundAccess();
  if (!shutdownPrepared_) {
    shutdownPrepared_ = true;
  }
  retryQuitApp();
}

void UpdateObject::retryQuitApp(const QString &fileName)
{
  auto databaseAccess = Database::backgroundAccess();
  if (!shutdownPrepared_) return;
  auto reportFailure = [](const QString &error) {
    qCritical().noquote() << error;
    QMetaObject::invokeMethod(mainApp, [error] {
      mainApp->reportDatabaseSaveFailure(error);
    }, Qt::QueuedConnection);
  };
  QElapsedTimer timer;
  timer.start();
  if (shutdownCleanup_ == ShutdownCleanup::NotStarted) {
    cleanUpShutdown();
    if (shutdownCleanup_ == ShutdownCleanup::NotStarted) {
      reportFailure(shutdownCleanupError_);
      return;
    }
  }
  if (shutdownCleanup_ == ShutdownCleanup::TransactionOpen) {
    QString error;
    if (!rollbackCleanUp(error)) {
      reportFailure(error);
      return;
    }
    shutdownCleanup_ = ShutdownCleanup::Finished;
    qWarning().noquote() << shutdownCleanupWarning_;
  }
  // Routine scheduler metadata must never prevent a recovery export.
  QString pollError;
  if (fileName.isEmpty() && !flushPolls(db_, pollError)) {
    qWarning().noquote() << "Could not save feed check times:" << pollError;
    // Do not snapshot a partially committed transaction if rollback failed.
    QString rollbackError;
    if (!rollbackCleanUp(rollbackError)) {
      shutdownCleanup_ = ShutdownCleanup::TransactionOpen;
      reportFailure(rollbackError);
      return;
    }
  }
  const qint64 cleanupMs = timer.restart();
  qint64 memdbMs = 0;
  if (mainApp->storeDBMemory()) {
    QString error;
    if (!Database::sqliteDBMemFile(db_, error, true, fileName)) {
      // Keep the SQL context and its live database alive for another attempt.
      reportFailure(error);
      return;
    }
    memdbMs = timer.restart();
  }
  timer.restart();
  const auto backup = DatabaseBackup::create(db_, DatabaseBackup::Trigger::Exit);
  const qint64 exitBackupMs = timer.elapsed();
  qInfo().noquote() << QStringLiteral(
      "[perf] UpdateObject::retryQuitApp: total=%1 ms (cleanup=%2, memdbSave=%3, exitBackup=%4)")
      .arg(cleanupMs + memdbMs + exitBackupMs)
      .arg(cleanupMs).arg(memdbMs).arg(exitBackupMs);
  const QString cleanupWarning = shutdownCleanupWarning_;
  QMetaObject::invokeMethod(mainApp, [backup, fileName, cleanupWarning] {
    if (!cleanupWarning.isEmpty())
      QMessageBox::warning(nullptr, MainApplication::tr("Shutdown cleanup"), cleanupWarning);
    DatabaseBackup::report(backup, false);
    if (!fileName.isEmpty()) {
      QMessageBox::information(nullptr, MainApplication::tr("Database recovery"),
          MainApplication::tr("The database was saved to:\n%1\n\n"
                              "If you saved it outside the normal database location, restore "
                              "this copy to %2 before starting the application again.")
                              .arg(fileName, mainApp->dbFileName()));
    }
    mainApp->quitApplication();
  }, Qt::QueuedConnection);
}
