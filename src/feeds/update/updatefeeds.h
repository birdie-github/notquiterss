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
#ifndef UPDATEFEEDS_H
#define UPDATEFEEDS_H

#include <QThread>
#include <QtSql>
#include <QQueue>
#include <QSet>
#include <QHash>
#include <QSemaphore>
#include <atomic>

#include "requestfeed.h"
#include "parseobject.h"
#include "articles/feedreadstate.h"
#include "backup/databasebackup.h"
#include "faviconobject.h"
#include "articles/newstabwidget.h"

class UpdateObject;
class MainWindow;

class UpdateFeeds : public QObject
{
  Q_OBJECT
public:
  explicit UpdateFeeds(QObject *parent, bool addFeed = false);
  ~UpdateFeeds();

  // Connect and move workers in the constructor; start them after UI setup.
  void start();
  void disconnectObjects();
  void startSaveTimer();

  UpdateObject *updateObject_;
  RequestFeed *requestFeed_;
  ParseObject *parseObject_;
  FaviconObject *faviconObject_;
  QThread *getFeedThread_;
  QThread *updateFeedThread_;
  QThread *getFaviconThread_;

public slots:
  void saveMemoryDatabase();

signals:
  void signalSaveMemoryDatabase();

private:
  bool addFeed_;
  QTimer *saveMemoryDBTimer_;

};

class UpdateObject : public FeedReadState
{
  Q_OBJECT
public:
  explicit UpdateObject(QObject *parent = nullptr);
  ~UpdateObject();

  DatabaseBackup::Result createBackup(DatabaseBackup::Trigger trigger, int cleanOverride);

  // Thread-safe: wake a rollback attempt without dispatching SQL-worker events.
  void retryCleanUpRollback();
  void quitApp(ParseObject &parser);

  // Caller holds Database's access lock and supplies its own thread's connection.
  bool flushPolls(QSqlDatabase &db, QString &error);

  std::atomic_bool isSaveMemoryDatabase;

public slots:
  void slotGetScheduledFeeds(bool globalEnabled, int globalIntervalSeconds);
  void readFeedSchedule(int feedId, bool globalEnabled, int globalIntervalSeconds);
  void recordUpdateAttempt(int feedId, QString identity, QDateTime startedAt);
  void slotGetFeed(int feedId, QString feedUrl, QDateTime date, int auth, bool force);
  void slotGetAllFeeds();
  void slotGetAllFeedsStartup();
  void slotImportFeeds(const QString &xmlData, bool upgradeHttp);
  void getUrlDone(int result, int feedId, QString feedUrlStr,
                  QString error, QByteArray data,
                  QDateTime dtReply, QString codecName);
  void finishUpdate(int feedId, bool changed, int newCount, QString status);
  void slotNextUpdateFeed(bool finish);
  void slotMarkFeedRead(int id, bool isFolder, bool openFeed);
  void slotUpdateStatus(int feedId, bool changed);
  void slotMarkAllFeedsRead();
  void slotMarkReadCategory(int type, int idLabel);
  void slotIconSave(QString feedUrl, QByteArray faviconData);
  void slotIconSaveById(int feedId, QByteArray faviconData, QString resultKey);
  void prepareNewsFilter(int feedId, bool folder, quint64 request);
  void slotSqlQueryExec(QString query);
  void slotMarkAllFeedsOld();
  void saveMemoryDatabase();
  void startCleanUp(bool isShutdown, QStringList feedsIdList, QList<int> foldersIdList);
  void retryQuitApp(const QString &fileName = QString(), bool skipCleanup = false);

signals:
  void newsFilterReady(int feedId, quint64 request);
  void showProgressBar(int value);
  void scheduledFeedsChecked();
  void feedScheduleRead(int feedId, bool available, QDateTime lastSuccess,
                        QDateTime lastAttempt, QDateTime nextCheck, bool queued);
  void importFinished(bool updatesQueued);
  void feedProgressQueued(int feedId, QString name);
  void feedProgressStage(int feedId, QString stage);
  void feedProgressFinished(int feedId);
  void signalMessageStatusBar(QString message, int timeout = 0);
  void signalUpdateFeedsModel();
  void signalRequestUrl(int feedId, QString urlString,
                        QDateTime date, QString userInfo, QString identity);
  void xmlReadyParse(QByteArray data, int feedId,
                     QDateTime dtReply, QString codecName, QString identity);
  void setStatusFeed(int feedId, QString identity, QString status, QString updated, QString lastModified);
  void feedUpdated(int feedId, bool changed, int newCount, bool finish);
  void signalUpdateModel(bool checkFilter = true);
  void signalUpdateNews(int refresh = NewsTabWidget::RefreshInsert);
  void signalMarkAllFeedsRead(int nextUnread = -1);
  void signalIconUpdate(int feedId, QByteArray faviconData);
  void signalIconSaveFinished(QString resultKey, QByteArray faviconData, QString error);
  void signalFinishCleanUp(int countDeleted, QString warning);
  void signalCleanUpFailed(QString error);
  void signalCleanUpRollbackFailed(QString error);

private slots:
  bool addFeedInQueue(int feedId, const QString &feedUrl,
                      const QDateTime &date, int auth, bool manual = false, bool force = false);

private:
  QString saveFeedIcon(int feedId, const QByteArray &faviconData, const QString &feedUrl);
  bool applyBulkArticleChanges(const char *operation, const QString &selectIds,
                               const QStringList &statements);
  void queueAllFeeds(bool manual);
  void checkScheduledFeeds(bool globalEnabled, int globalIntervalSeconds);
  void announceFeedProgress(int feedId);
  bool cleanUpArticles(bool isShutdown, const QStringList &feedsIdList,
                      const QList<int> &foldersIdList, int &countDeleted, QString &error);
  void cleanUpShutdown();
  bool rollbackCleanUp(QString &error);

  struct PendingPoll {
    QString identity;
    QDateTime attempt;
    QDateTime success;
    QString status;
  };
  PendingPoll &pendingPoll(int feedId, const QString &identity);
  QHash<int, PendingPoll> pendingPolls_;
  QHash<QString, QDateTime> lastUpdateAttempts_;
  QHash<int, QString> queuedUpdateIdentities_;
  QSet<int> manualFeeds_;
  QList<int> feedIdList_;
  int updateFeedsCount_;
  enum class ShutdownCleanup { NotStarted, TransactionOpen, Finished };
  ShutdownCleanup shutdownCleanup_ = ShutdownCleanup::NotStarted;
  QString shutdownCleanupError_;
  QSemaphore cleanupRollbackRetry_;
  QTimer *updateModelTimer_;

};

#endif // UPDATEFEEDS_H
