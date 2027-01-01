// SPDX-License-Identifier: GPL-3.0-or-later
#include "databasebackup.h"
#include "database/database.h"
#include "feeds/update/updatefeeds.h"
#include "platform/filemanager.h"
#include "app/mainapplication.h"
#include "mainwindow/mainwindow.h"
#include "preferences/settings.h"
#include "projectmetadata.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSqlDriver>
#include <QTemporaryDir>
#include <QThread>
#include <QDebug>
#include <sqlite3.h>
#include <memory>
#include <algorithm>
#include <atomic>
#include <charconv>

namespace {
using Handle = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
QMutex backupMutex;
// Protected by backupMutex. The observer's version is meaningful only in this process.
struct VerifiedBackup {
  qint64 version = -1;
  QString digest;
  QString directory;
};
VerifiedBackup verifiedBackup;
const QString exitErrorKey = QStringLiteral("Backup/pendingExitError");
QString lastAutomaticError; // GUI thread only
bool upgradeBackupHandled = false;
std::atomic<bool> subscriptionPending{false};
const char *triggerName(DatabaseBackup::Trigger trigger)
{
  switch (trigger) {
  case DatabaseBackup::Trigger::Manual: return "manual";
  case DatabaseBackup::Trigger::Subscription: return "subscription";
  case DatabaseBackup::Trigger::Schedule: return "schedule";
  case DatabaseBackup::Trigger::Exit: return "exit";
  case DatabaseBackup::Trigger::Upgrade: return "upgrade";
  case DatabaseBackup::Trigger::Prerelease: return "prerelease";
  }
  return "unknown";
}
QString sqlError(sqlite3 *db) { return QString::fromUtf8(sqlite3_errmsg(db)); }
bool execute(sqlite3 *db, const char *sql, QString &error)
{
  if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK) return true;
  error = sqlError(db);
  return false;
}

bool copySnapshot(sqlite3 *source, sqlite3 *raw, QString &error)
{
  sqlite3_backup *copy = sqlite3_backup_init(raw, "main", source, "main");
  if (!copy) { error = sqlError(raw); return false; }
  QElapsedTimer lockWait;
  int rc;
  for (;;) {
    rc = sqlite3_backup_step(copy, 256);
    if (rc == SQLITE_OK) {
      lockWait.invalidate();
      continue;
    }
    if (rc != SQLITE_BUSY && rc != SQLITE_LOCKED) break;
    if (!lockWait.isValid()) lockWait.start();
    if (lockWait.elapsed() >= 10000) break;
    sqlite3_sleep(20);
  }
  const int finishRc = sqlite3_backup_finish(copy);
  if (rc != SQLITE_DONE || finishRc != SQLITE_OK) {
    error = DatabaseBackup::tr("SQLite snapshot failed (code %1): %2").arg(rc).arg(sqlError(raw));
    return false;
  }

  return true;
}

// Hash logical rows, not SQLite page counters/free space. This also observes
// changes made through other connections and survives application restarts.
QString fingerprint(sqlite3 *db, QString &error)
{
  QCryptographicHash hash(QCryptographicHash::Sha256);
  const auto append = [&hash](const char *data, int size) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 3, 0)
    hash.addData(QByteArrayView(data, size));
#else
    hash.addData(data, size);
#endif
  };
  // Preserve the stored digest format: each SQLite type (1..5) is itself
  // a one-byte field, followed by the decimal byte count and the raw value.
  const auto field = [&append](const char *data, int size, int type = 0) {
    char prefix[16]; // "1:T" + up to 10 decimal digits + ':'
    char *end = prefix;
    if (type) {
      *end++ = '1';
      *end++ = ':';
      *end++ = char('0' + type);
    }
    end = std::to_chars(end, prefix + sizeof(prefix) - 1, size).ptr;
    *end++ = ':';
    append(prefix, int(end - prefix));
    if (size) append(data, size);
  };
  sqlite3_stmt *tables = nullptr;
  if (sqlite3_prepare_v2(db, "SELECT name, sql FROM sqlite_master WHERE type='table' "
                           "AND name NOT LIKE 'sqlite_%' ORDER BY name", -1, &tables, nullptr) != SQLITE_OK) {
    error = sqlError(db); return {};
  }
  int rc;
  while ((rc = sqlite3_step(tables)) == SQLITE_ROW) {
    const QByteArray name(reinterpret_cast<const char *>(sqlite3_column_text(tables, 0)));
    field(name.constData(), int(name.size()));
    const auto *schema = reinterpret_cast<const char *>(sqlite3_column_text(tables, 1));
    field(schema, sqlite3_column_bytes(tables, 1));
    QByteArray quoted = name;
    quoted.replace("\"", "\"\"");
    const QByteArray sql = "SELECT * FROM \"" + quoted + "\" ORDER BY rowid";
    sqlite3_stmt *rows = nullptr;
    if (sqlite3_prepare_v2(db, sql.constData(), -1, &rows, nullptr) != SQLITE_OK) {
      error = sqlError(db); break;
    }
    const int columns = sqlite3_column_count(rows);
    int rowRc;
    while ((rowRc = sqlite3_step(rows)) == SQLITE_ROW) {
      append("3:row", 5);
      for (int i = 0; i < columns; ++i) {
        const int type = sqlite3_column_type(rows, i);
        const auto *data = static_cast<const char *>(sqlite3_column_blob(rows, i));
        field(data, sqlite3_column_bytes(rows, i), type);
      }
    }
    if (rowRc != SQLITE_DONE) error = sqlError(db);
    sqlite3_finalize(rows);
    if (!error.isEmpty()) break;
  }
  if (rc != SQLITE_DONE && error.isEmpty()) error = sqlError(db);
  sqlite3_finalize(tables);
  return error.isEmpty() ? QString::fromLatin1(hash.result().toHex()) : QString();
}

bool filterCopy(sqlite3 *db, QString &error)
{
  return execute(db,
      "PRAGMA secure_delete=ON; BEGIN;"
      "DELETE FROM news WHERE COALESCE(starred,0)!=1 AND "
      "(label IS NULL OR trim(label, ', ')= '');"
      "DELETE FROM news_ex WHERE newsId IS NULL OR newsId NOT IN (SELECT id FROM news);"
      "UPDATE feeds SET currentNews=0 WHERE currentNews NOT IN (SELECT id FROM news);"
      "UPDATE labels SET currentNews=0 WHERE currentNews NOT IN (SELECT id FROM news);"
      "UPDATE feeds SET "
      "unread=(SELECT count(*) FROM news WHERE feedId=feeds.id AND deleted=0 AND read=0),"
      "newCount=(SELECT count(*) FROM news WHERE feedId=feeds.id AND deleted=0 AND new=1),"
      "undeleteCount=(SELECT count(*) FROM news WHERE feedId=feeds.id AND deleted=0);"
      "WITH RECURSIVE descendants(root,id) AS ("
      "SELECT id,id FROM feeds UNION "
      "SELECT d.root,f.id FROM descendants d JOIN feeds f ON f.parentId=d.id) "
      "UPDATE feeds SET "
      "unread=(SELECT count(*) FROM news WHERE deleted=0 AND read=0 AND feedId IN "
      "(SELECT id FROM descendants WHERE root=feeds.id)),"
      "newCount=(SELECT count(*) FROM news WHERE deleted=0 AND new=1 AND feedId IN "
      "(SELECT id FROM descendants WHERE root=feeds.id)),"
      "undeleteCount=(SELECT count(*) FROM news WHERE deleted=0 AND feedId IN "
      "(SELECT id FROM descendants WHERE root=feeds.id)) "
      "WHERE xmlUrl IS NULL OR xmlUrl='';"
      "COMMIT; VACUUM;", error);
}
}

QString DatabaseBackup::directory()
{
  return QDir(mainApp->dataDir()).filePath(ProjectMetadata::backup());
}

void DatabaseBackup::skipUpgradeBackup()
{
  QMutexLocker lock(&backupMutex);
  upgradeBackupHandled = true;
}

DatabaseBackup::Result DatabaseBackup::create(QSqlDatabase db, Trigger trigger, int cleanOverride)
{
  QMutexLocker lock(&backupMutex);
  // One post-cleanup snapshot satisfies both triggers. Honour a pending
  // subscription request even when independent exit backups are disabled.
  if (trigger == Trigger::Exit && subscriptionPending.exchange(false) &&
      !AppSettings::backupExit.get())
    trigger = Trigger::Subscription;

  Result result;
  const char *triggerLabel = triggerName(trigger);
  Settings settings;
  const bool manual = trigger == Trigger::Manual;
  const bool prerelease = trigger == Trigger::Prerelease;
  const bool upgrade = trigger == Trigger::Upgrade || prerelease;
  // The startup gate already backed up this session, or the user declined.
  if (trigger == Trigger::Upgrade && upgradeBackupHandled) {
    qInfo() << "[backup] Skipped: trigger=" << triggerLabel << "startup backup already handled";
    result.skipped = true; return result;
  }
  const bool clean = !upgrade && (cleanOverride < 0 ? AppSettings::backupClean.get() : cleanOverride != 0);
  if (!manual && !upgrade && (!AppSettings::backupEnabled.get() ||
      (trigger == Trigger::Exit && !AppSettings::backupExit.get()) ||
      (trigger == Trigger::Subscription && !AppSettings::backupSubscriptions.get()) ||
      (trigger == Trigger::Schedule && !AppSettings::backupScheduled.get()))) {
    qInfo() << "[backup] Skipped: trigger=" << triggerLabel << "disabled in settings";
    result.skipped = true; return result;
  }
  qInfo() << "[backup] Starting: trigger=" << triggerLabel << "filtered=" << clean;
  const QString root = directory();
  auto fail = [&](const QString &error) {
    qWarning() << "[backup] Failed: trigger=" << triggerLabel << error;
    result.error = tr("Could not create a backup in %1:\n%2").arg(root, error);
    return result;
  };
  sqlite3 *live = nullptr;
  if (!prerelease) {
    // Initialization and live connections both use our linked SQLitex driver.
    QVariant value = db.driver() ? db.driver()->handle() : QVariant();
    if (!value.isValid() || qstrcmp(value.typeName(), "sqlite3*") != 0)
      return fail(tr("The live SQLite connection is unavailable."));
    live = *static_cast<sqlite3 **>(value.data());
    if (!live) return fail(tr("The live SQLite connection is closed."));
  }
  // A reader can hold a snapshot older than the observer's current version.
  // Only compare versions on an idle source while holding database access.
  const auto liveVersion = [live]() -> qint64 {
    return live && sqlite3_txn_state(live, "main") == SQLITE_TXN_NONE
        ? Database::dataVersion() : -1;
  };
  const QString dbName = ProjectMetadata::database() + ".backup";
  const QString iniName = QCoreApplication::applicationName() + ".ini.backup";
  const QString mode = clean ? QStringLiteral(":clean") : QStringLiteral(":full");
  const auto matchingDirectory = [&](const QString &digest) -> QString {
    // Older digests append a third field containing the settings hash.
    if (settings.value("Backup/lastDigest").toString().section(':', 0, 1) != digest) return {};
    const QString path = settings.value("Backup/lastDirectory").toString();
    if (path.isEmpty() || !QFileInfo(path + '/' + dbName).isFile() ||
        !QFileInfo(path + '/' + iniName).isFile()) return {};
    return path;
  };

  if (!manual && !upgrade && verifiedBackup.version >= 0 && verifiedBackup.digest.endsWith(mode) &&
      matchingDirectory(verifiedBackup.digest) == verifiedBackup.directory) {
    auto access = Database::backgroundAccess();
    if (liveVersion() == verifiedBackup.version) {
      qInfo() << "[backup] Skipped before snapshot: trigger=" << triggerLabel;
      result.skipped = true;
      return result;
    }
  }

  if (!QDir().mkpath(root)) return fail(tr("Cannot create the backup directory."));
  QTemporaryDir staging(QDir(root).filePath(".incomplete-XXXXXX"));
  if (!staging.isValid()) return fail(staging.errorString());
  qint64 snapshotVersion = -1;
  QString digest;
  if (prerelease) {
    // Protect both the current file and any pending replacement before
    // connectDatabase() renames it. Read-only SQLite snapshots include WAL data.
    for (const QString &path : QStringList{mainApp->dbFileName(), mainApp->dbFileName() + ".bak"}) {
      if (!QFileInfo::exists(path)) continue;
      sqlite3 *source = nullptr;
      const int sourceRc = sqlite3_open_v2(path.toUtf8().constData(), &source,
                                          SQLITE_OPEN_READONLY, nullptr);
      Handle sourceHandle(source, sqlite3_close);
      if (sourceRc != SQLITE_OK)
        return fail(source ? sqlError(source) : tr("Cannot open the database for backup."));
      sqlite3 *target = nullptr;
      const QString destination = staging.filePath(QFileInfo(path).fileName() + ".backup");
      const int targetRc = sqlite3_open(destination.toUtf8().constData(), &target);
      Handle targetHandle(target, sqlite3_close);
      if (targetRc != SQLITE_OK)
        return fail(target ? sqlError(target) : tr("Cannot open the backup database."));
      QString error;
      if (!copySnapshot(source, target, error)) return fail(error);
    }
  } else {
    sqlite3 *raw = nullptr;
    const int openRc = sqlite3_open(staging.filePath(dbName).toUtf8().constData(), &raw);
    Handle target(raw, sqlite3_close);
    if (openRc != SQLITE_OK) return fail(raw ? sqlError(raw) : tr("Cannot open the backup database."));
    QString error;
    {
      // Serialize the live read with the other parser. Filtering, hashing and
      // retention operate on the private copy and need no live database lock.
      auto access = Database::backgroundAccess();
      if (!upgrade) snapshotVersion = liveVersion();
      if (!copySnapshot(live, raw, error)) return fail(error);
      if (snapshotVersion >= 0 && liveVersion() != snapshotVersion)
        snapshotVersion = -1;
    }

    if (clean && !filterCopy(raw, error)) return fail(error);
    if (!upgrade) {
      digest = fingerprint(raw, error) + mode;
      if (!error.isEmpty()) return fail(error);
    }
    target.reset(); // Close every handle before publishing/renaming on Windows.
  }
  if (!manual && !upgrade) {
    const QString previous = matchingDirectory(digest);
    if (!previous.isEmpty()) {
      verifiedBackup = {snapshotVersion, digest, previous};
      qInfo() << "[backup] Skipped: trigger=" << triggerLabel << "database and backup mode unchanged";
      result.skipped = true; return result;
    }
  }
  // Only flush settings when copying the INI. Prerelease backups preserve
  // the original file before startup changes it, if one exists.
  if (!prerelease && !Settings::syncSettings())
    return fail(tr("Cannot write the current application settings."));
  QFile ini(settings.fileName());
  const QString stagedIni = staging.filePath(iniName);
  if ((!prerelease || ini.exists()) && !ini.copy(stagedIni))
    return fail(ini.errorString());
  if (!prerelease && !Settings::validateIniSnapshot(stagedIni))
    return fail(tr("Cannot back up the settings because the copied INI file could not be parsed."));
  if (prerelease && QDir(staging.path()).entryList(QDir::Files).isEmpty()) {
    qInfo() << "[backup] Skipped: trigger=" << triggerLabel << "no existing profile files";
    result.skipped = true; return result;
  }
  const QString stem = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss") +
      "_v" + QCoreApplication::applicationVersion();
  // Retention may already have removed the unsuffixed set or left gaps.
  QDir backupDir(root);
  qint64 last = backupDir.exists(stem) ? 1 : 0;
  const auto siblings = backupDir.entryList(QStringList{stem + "_*"}, QDir::AllEntries, QDir::Unsorted);
  for (const QString &sibling : siblings)
    last = qMax(last, qint64(sibling.mid(stem.size() + 1).toUInt()));
  const QString name = last ? stem + '_' + QString::number(last + 1) : stem;
  if (!backupDir.rename(staging.path(), backupDir.filePath(name)))
    return fail(tr("Cannot publish the completed backup."));
  staging.setAutoRemove(false);
  result.directory = backupDir.filePath(name);
  if (prerelease) upgradeBackupHandled = true;
  if (!upgrade) {
    settings.setValue("Backup/lastDigest", digest);
    settings.setValue("Backup/lastDirectory", result.directory);
    settings.setValue("Backup/lastSuccess", QDateTime::currentDateTimeUtc());
    if (!Settings::syncSettings())
      result.error = tr("Backup created in %1, but its scheduling state could not be saved.\n").arg(result.directory);
  }

  // Only touch complete sets created under our naming convention. Legacy and
  // unrelated files are deliberately outside this retention policy.
  const QRegularExpression pattern(
      R"(^([0-9]{4}-[0-9]{2}-[0-9]{2}_[0-9]{2}-[0-9]{2}-[0-9]{2})_v(?:[0-9]+(?:\.[0-9]+)*|[0-9]+\.[0-9]+\.[0-9]+-(?:alpha|beta|rc)(?:0|[1-9][0-9]*))(?:_([0-9]+))?$)");
  struct BackupSet {
    QString name;
    QString timestamp;
    qulonglong sequence;
  };
  QList<BackupSet> sets;
  bool newSetComplete = false;
  const auto entries = backupDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                                               QDir::Unsorted);
  for (const auto &entry : entries) {
    const auto match = pattern.match(entry.fileName());
    if (!match.hasMatch()) continue;
    const QDir set(entry.absoluteFilePath());
    if (set.entryList(QDir::Files | QDir::Hidden | QDir::System).size() != 2 ||
        !set.entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty() ||
        !QFileInfo(set.filePath(dbName)).isFile() || !QFileInfo(set.filePath(iniName)).isFile())
      continue;
    if (entry.fileName() == name) newSetComplete = true;
    sets.append(BackupSet{entry.fileName(), match.captured(1),
                          match.captured(2).isEmpty() ? 1 : match.captured(2).toULongLong()});
  }
  const int keep = qMax(1, AppSettings::backupKeep.get());
  if (newSetComplete && sets.size() > keep) {
    // Always protect the new set, even if the local clock moved backwards.
    std::sort(sets.begin(), sets.end(), [&name](const BackupSet &a, const BackupSet &b) {
      if ((a.name == name) != (b.name == name)) return a.name == name;
      if (a.timestamp != b.timestamp) return a.timestamp > b.timestamp;
      if (a.sequence != b.sequence) return a.sequence > b.sequence;
      return a.name > b.name;
    });
    for (int i = keep; i < sets.size(); ++i) {
      const QString path = backupDir.filePath(sets.at(i).name);
      if (!QDir(path).removeRecursively())
        result.error += tr("Backup created, but an old backup could not be removed: %1\n").arg(path);
    }
  }
  if (!upgrade && result.error.isEmpty())
    verifiedBackup = {snapshotVersion, digest, result.directory};
  qInfo() << "Database backup created:" << result.directory << "filtered:" << clean
          << "trigger:" << triggerLabel;
  return result;
}

void DatabaseBackup::createOnExit(QSqlDatabase db)
{
  const Result result = create(db, Trigger::Exit);
  if (result.error.isEmpty()) return;

  // An optional backup must never hold up final database and cookie writes.
  qWarning().noquote() << result.error;
  Settings().setValue(exitErrorKey, result.error);
  if (!Settings::syncSettings())
    qWarning() << "Could not save the exit backup warning";
}

void DatabaseBackup::report(const Result &result, bool manual, QWidget *parent)
{
  // Repeated automatic failures remain in the log without stacking dialogs.
  const QString created = result.directory.isEmpty() ? QString() :
      tr("Backup created:\n%1\n%2").arg(
          QDir(result.directory).filePath(ProjectMetadata::database() + ".backup"),
          QDir(result.directory).filePath(QCoreApplication::applicationName() + ".ini.backup"));
  if (!result.error.isEmpty()) {
    qWarning().noquote() << result.error;
    if (!manual && result.error == lastAutomaticError) return;
    if (!manual) lastAutomaticError = result.error;
    QMessageBox::warning(parent ? parent : QApplication::activeWindow(), tr("Database Backup"),
        created.isEmpty() ? result.error : created + "\n\n" + result.error);
  } else if (manual && !result.directory.isEmpty()) {
    QMessageBox dialog(QMessageBox::Information, tr("Database Backup"),
                       tr("Backup successfully created"), QMessageBox::Ok,
                       parent ? parent : QApplication::activeWindow());
    QPushButton *show = dialog.addButton(tr("Show"), QMessageBox::ActionRole);
    dialog.setDefaultButton(QMessageBox::Ok);
    dialog.exec();
    if (dialog.clickedButton() == show)
      FileManager::openDirectory(result.directory);
  }
  if (result.error.isEmpty() && !result.skipped) lastAutomaticError.clear();
}

DatabaseBackup *DatabaseBackup::instance()
{
  Q_ASSERT(QThread::currentThread() == qApp->thread());
  static DatabaseBackup *service = new DatabaseBackup(qApp);
  return service;
}
DatabaseBackup::DatabaseBackup(QObject *parent) : QObject(parent)
{
  scheduleTimer_.setInterval(60000);
  subscriptionTimer_.setSingleShot(true);
  subscriptionTimer_.setInterval(1000);
  connect(&scheduleTimer_, &QTimer::timeout, this, &DatabaseBackup::scheduled);
  connect(&subscriptionTimer_, &QTimer::timeout, this, [this] {
    if (stopped_ || !subscriptionPending) return;
    if (subscriptionQueued_) {
      subscriptionTimer_.start();
      return;
    }
    subscriptionQueued_ = true;
    enqueue(Trigger::Subscription);
  });
}
void DatabaseBackup::start()
{
  stopped_ = false;
  Settings settings;
  const QString error = settings.value(exitErrorKey).toString();
  if (!error.isEmpty()) {
    // Show the previous error before the scheduler can retry the same backup.
    lastAutomaticError = error;
    auto *notice = new QMessageBox(QMessageBox::Warning, tr("Database Backup"),
                                   QString(), QMessageBox::Ok, mainApp->mainWindow());
    notice->setAttribute(Qt::WA_DeleteOnClose);
    notice->setTextFormat(Qt::PlainText);
    notice->setText(tr("There was a problem with the backup at the last shutdown.") +
                    QStringLiteral("\n\n") + error);
    notice->setModal(false);
    notice->show();
    settings.remove(exitErrorKey);
    if (!Settings::syncSettings())
      qWarning() << "Could not clear the exit backup warning";
  }
  nextScheduleCheck_ = QDateTime();
  scheduleTimer_.start();
  QTimer::singleShot(0, this, [this] { scheduled(); });
}
void DatabaseBackup::stop()
{
  stopped_ = true;
  scheduleTimer_.stop();
  subscriptionTimer_.stop();
}
void DatabaseBackup::manual(QWidget *parent, int cleanOverride)
{
  if (stopped_) return;
  if (manualQueued_) {
    QMessageBox::information(parent, tr("Database Backup"), tr("A backup is already in progress."));
    return;
  }
  mainApp->mainWindow()->showMessageStatusBar(tr("Backup requested."), 5000);
  manualParent_ = parent;
  manualQueued_ = true;
  enqueue(Trigger::Manual, cleanOverride < 0 ? int(AppSettings::backupClean.get()) : cleanOverride);
}

void DatabaseBackup::enqueue(Trigger trigger, int cleanOverride)
{
  // The window owns the layout. The SQL worker owns the live connection and
  // processes these requests before the quit signal from the same GUI thread.
  auto *window = mainApp->mainWindow();
  window->captureArticleLayout();
  window->saveArticleLayout();
  auto *worker = mainApp->updateFeeds()->updateObject_;
  QMetaObject::invokeMethod(worker, [this, worker, trigger, cleanOverride] {
    if (trigger == Trigger::Subscription) subscriptionPending = false;
    const Result result = worker->createBackup(trigger, cleanOverride);
    if (trigger == Trigger::Subscription && !result.error.isEmpty()) subscriptionPending = true;

    QMetaObject::invokeMethod(this, [this, trigger, result] {
      const bool manual = trigger == Trigger::Manual;
      if (manual) manualQueued_ = false;
      if (trigger == Trigger::Subscription) subscriptionQueued_ = false;
      if (stopped_ || mainApp->isClosing()) {
        if (!result.error.isEmpty()) {
          Settings().setValue(exitErrorKey, result.error);
          if (!Settings::syncSettings()) qWarning() << "Could not save the backup warning";
        }
        return;
      }
      QWidget *parent = manual ? manualParent_.data() : nullptr;
      report(result, manual, parent && parent->isVisible() ? parent : nullptr);
    }, Qt::QueuedConnection);
  }, Qt::QueuedConnection);
}

void DatabaseBackup::subscriptionsChanged(const char *reason)
{
  if (!AppSettings::backupEnabled.get() || !AppSettings::backupSubscriptions.get()) return;
  qInfo() << "[backup] Subscription backup requested by:" << reason;
  subscriptionPending = true;
  QMetaObject::invokeMethod(qApp, [] {
    auto *service = instance();
    if (!service->stopped_) service->subscriptionTimer_.start();
  }, Qt::QueuedConnection);
}
void DatabaseBackup::scheduled()
{
  if (stopped_ || !AppSettings::backupEnabled.get() || !AppSettings::backupScheduled.get()) return;
  const QDateTime now = QDateTime::currentDateTimeUtc();
  if (nextScheduleCheck_.isValid() && now < nextScheduleCheck_) return;
  const QDateTime last = Settings().value("Backup/lastSuccess").toDateTime();
  const int days = AppSettings::backupFrequency.get();
  const QDateTime due = days == 30 ? last.addMonths(1) : last.addDays(days == 2 || days == 7 ? days : 1);
  if (!last.isValid() || due <= now) {
    // A due but unchanged database (or a failing destination) should not cause
    // a full snapshot attempt every minute. Retry at most hourly.
    nextScheduleCheck_ = now.addSecs(3600);
    enqueue(Trigger::Schedule);
  }
}
