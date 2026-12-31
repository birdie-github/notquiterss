// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets/databaseui.h"
#include "mainwindow.h"
#include "widgets/appicon.h"
#include "database/transaction.h"
#include "database/credentialstore.h"
#include "network/credentialscope.h"
#include "backup/databasebackup.h"
#include "feeds/update/faviconobject.h"
#include "feeds/update/feeddate.h"
#include "feeds/feedbulksettings.h"
#include "feeds/feedpropertiesdialog.h"
#include "app/mainapplication.h"
#include "feeds/update/updatefeeds.h"
#include <QImage>
#include <QUuid>
#include <utility>

namespace {
bool sameFaviconImage(const QByteArray &first, const QByteArray &second)
{
  if (first == second)
    return true;
  if (first.isEmpty() || second.isEmpty())
    return false;
  const QImage firstImage = QImage::fromData(first);
  const QImage secondImage = QImage::fromData(second);
  return !firstImage.isNull() && firstImage == secondImage;
}

QString faviconDisplayUrl(const QString &htmlUrl, const QString &xmlUrl)
{
  const QUrl url = FaviconObject::initialPageUrl(htmlUrl, xmlUrl);
  if (url.isEmpty())
    return !htmlUrl.trimmed().isEmpty() ? htmlUrl.trimmed() : xmlUrl.trimmed();
  return url.toString();
}
}

void MainWindow::applyBulkFeedSettings(FeedPropertiesDialog *dialog)
{
  const auto changes = dialog->bulkChanges();
  if (changes.values().isEmpty()) return;

  const QList<int> ids = dialog->bulkFeedIds();
  QString error;
  if (ids.isEmpty()) return;

  if (!bulkFeedSettingsConfirmed_) {
    QMessageBox confirmation(QMessageBox::Warning,
        tr("Apply settings to %1 feeds?").arg(ids.size()),
        tr("Apply %1 to %2 selected feeds? Only this setting will be replaced. Other feed settings and folder settings will remain unchanged.").arg(dialog->bulkActionName()).arg(ids.size()),
        QMessageBox::Cancel, dialog);
    confirmation.setTextFormat(Qt::PlainText);
    auto *apply = confirmation.addButton(tr("Apply"), QMessageBox::AcceptRole);
    confirmation.setDefaultButton(QMessageBox::Cancel);
    confirmation.exec();
    if (confirmation.clickedButton() != apply) return;
    bulkFeedSettingsConfirmed_ = true;
  }

  auto access = DatabaseUi::tryAccess(dialog);
  if (!access.owns_lock()) return;
  const bool saved = FeedBulkSettings::apply(db_, ids, changes, error);
  access.unlock();
  if (!saved) {
    QMessageBox::warning(dialog, tr("Could not apply feed settings"), error);
    return;
  }

  const auto values = changes.values();
  for (int id : ids) {
    const QPersistentModelIndex index = feedsModel_->indexById(id);
    for (auto it = values.cbegin(); it != values.cend(); ++it)
      feedsModel_->setData(feedsModel_->indexSibling(index, it.key()), it.value());
  }
  refreshFeedSettings(ids, changes.columns.has_value(),
                      changes.images.has_value() || changes.preloadImages.has_value(),
                      changes.rightToLeft.has_value());
  if (changes.disabled.has_value() && hideDisabledFeeds_->isChecked())
    applyFeedsFilter(false, true);
  feedsView_->viewport()->update();
  DatabaseBackup::subscriptionsChanged("apply bulk feed settings");
  emit signalRefreshInfoTray();
  dialog->bulkApplySucceeded(ids.size());
}

QString MainWindow::saveFolderProperties(FeedPropertiesDialog *dialog, int folderId)
{
  const auto properties = dialog->getFeedProperties();
  const auto columns = dialog->columnSettings();
  const bool changeDisabled = dialog->folderDisableChanged();
  if (changeDisabled && !db_.transaction())
    return db_.lastError().text().isEmpty() ? tr("Could not start a transaction.") : db_.lastError().text();
  QSqlQuery q(db_);
  auto fail = [&](QString error) {
    q.finish();
    if (changeDisabled && !db_.rollback()) error += "\n" + db_.lastError().text();
    return error.isEmpty() ? tr("The database operation failed.") : error;
  };
  const int preloadMode = properties.display.useGlobalPreload ? -1 : properties.display.preloadPages;
  q.prepare("UPDATE feeds SET text = ?, displayEmbeddedImages = ?, preloadImages = ?, layoutDirection = ?, "
            "columns = ?, sort = ?, sortType = ? WHERE id = ? AND COALESCE(xmlUrl, '') = ''");
  q.addBindValue(properties.general.text);
  q.addBindValue(properties.display.displayEmbeddedImages);
  q.addBindValue(preloadMode);
  q.addBindValue(properties.display.layoutDirection);
  q.addBindValue(columns.columns);
  q.addBindValue(columns.sortBy);
  q.addBindValue(columns.sortOrder);
  q.addBindValue(folderId);
  if (!q.exec() || q.numRowsAffected() != 1) {
    return fail(q.lastError().isValid() ? q.lastError().text() : tr("The folder no longer exists."));
  }
  q.finish();

  QList<int> affectedFeeds;
  if (changeDisabled) {
    const QString subtree =
        "WITH RECURSIVE subtree(id) AS ("
        "SELECT id FROM feeds WHERE parentId = ? "
        "UNION SELECT f.id FROM feeds f JOIN subtree s ON f.parentId = s.id) ";
    if (!q.prepare(subtree + "SELECT id FROM feeds WHERE id IN (SELECT id FROM subtree) AND xmlUrl != ''")) {
      return fail(q.lastError().text());
    }
    q.addBindValue(folderId);
    if (!q.exec()) return fail(q.lastError().text());
    while (q.next()) affectedFeeds.append(q.value(0).toInt());
    if (q.lastError().isValid()) return fail(q.lastError().text());
    q.finish();
    if (!q.prepare(subtree + "UPDATE feeds SET disableUpdate = ? WHERE id IN (SELECT id FROM subtree) AND xmlUrl != ''")) {
      return fail(q.lastError().text());
    }
    q.addBindValue(folderId);
    q.addBindValue(properties.general.disableUpdate ? 1 : 0);
    if (!q.exec()) return fail(q.lastError().text());
    q.finish();
    if (!db_.commit()) return fail(db_.lastError().text());
  }

  // Update the cached model only after all database writes succeed. Schedules
  // and their timer counters are deliberately untouched by this bulk toggle.
  for (int id : affectedFeeds) {
    const auto feed = feedsModel_->indexById(id);
    feedsModel_->setData(feedsModel_->indexSibling(feed, "disableUpdate"),
                        properties.general.disableUpdate ? 1 : 0);
  }
  const QPersistentModelIndex index = feedsModel_->indexById(folderId);
  const QVariant oldPreloadVar = feedsModel_->dataField(index, "preloadImages");
  const int oldPreloadMode = oldPreloadVar.isNull() ? -1 : oldPreloadVar.toInt();
  const bool imagesChanged = feedsModel_->dataField(index, "displayEmbeddedImages").toInt()
      != properties.display.displayEmbeddedImages || oldPreloadMode != preloadMode;
  const bool directionChanged = feedsModel_->dataField(index, "layoutDirection").toInt()
      != properties.display.layoutDirection;
  const bool columnsChanged = feedsModel_->dataField(index, "columns").toString() != columns.columns ||
      feedsModel_->dataField(index, "sort").toInt() != columns.sortBy ||
      feedsModel_->dataField(index, "sortType").toInt() != columns.sortOrder;
  feedsModel_->setData(feedsModel_->indexSibling(index, "text"), properties.general.text);
  feedsModel_->setData(feedsModel_->indexSibling(index, "displayEmbeddedImages"), properties.display.displayEmbeddedImages);
  feedsModel_->setData(feedsModel_->indexSibling(index, "preloadImages"), preloadMode);
  feedsModel_->setData(feedsModel_->indexSibling(index, "layoutDirection"), properties.display.layoutDirection);
  feedsModel_->setData(feedsModel_->indexSibling(index, "columns"), columns.columns);
  feedsModel_->setData(feedsModel_->indexSibling(index, "sort"), columns.sortBy);
  feedsModel_->setData(feedsModel_->indexSibling(index, "sortType"), columns.sortOrder);
  for (int i = 0; i < stackedWidget_->count(); ++i) {
    auto *tab = qobject_cast<NewsTabWidget *>(stackedWidget_->widget(i));
    if (tab && tab->type_ == NewsTabWidget::TabTypeFeed && tab->feedId_ == folderId)
      tab->setTextTab(properties.general.text);
  }
  refreshFeedSettings({folderId}, columnsChanged, imagesChanged, directionChanged);
  if (changeDisabled && hideDisabledFeeds_->isChecked())
    applyFeedsFilter(false, true);
  feedsView_->viewport()->update();
  DatabaseBackup::subscriptionsChanged("save folder properties");
  if (changeDisabled)
    emit signalRefreshInfoTray();
  return {};
}

void MainWindow::refreshFeedSettings(const QList<int> &ids, bool columns, bool images, bool direction)
{
  for (int i = 0; i < stackedWidget_->count(); ++i) {
    auto *tab = qobject_cast<NewsTabWidget *>(stackedWidget_->widget(i));
    if (!tab || tab->type_ == NewsTabWidget::TabTypeDownloads) continue;
    const bool ownView = tab->type_ == NewsTabWidget::TabTypeFeed && ids.contains(tab->feedId_);
    if (ownView && columns)
      tab->newsHeader_->setColumns(feedsModel_->indexById(tab->feedId_));
    // Category article views use the source feed's direction. Folder views use
    // their own settings, so bulk feed edits must not change their presentation.
    bool sourceDirection = false;
    if (direction && tab->type_ != NewsTabWidget::TabTypeFeed &&
        tab->newsView_->currentIndex().isValid()) {
      const int row = tab->newsView_->currentIndex().row();
      sourceDirection = ids.contains(tab->newsModel_->dataField(row, "feedId").toInt());
    }
    if ((ownView && (images || direction)) || sourceDirection)
      tab->refreshFeedDisplay(ownView && images);
  }
}

QString MainWindow::updateScheduleDescription() const
{
  if (!updateFeedsEnable_) return tr("automatic updates disabled");
  if (updateFeedsIntervalType_ == -1)
    return updateFeedsInterval_ == 1 ? tr("every second") : tr("every %1 seconds").arg(updateFeedsInterval_);
  if (updateFeedsIntervalType_ == 0)
    return updateFeedsInterval_ == 1 ? tr("every minute") : tr("every %1 minutes").arg(updateFeedsInterval_);
  return updateFeedsInterval_ == 1 ? tr("every hour") : tr("every %1 hours").arg(updateFeedsInterval_);
}

QString MainWindow::imagePreloadDescription() const
{
  if (!autoLoadImages_ || preloadNewspaperPages_ <= 0)
    return tr("disabled");
  return preloadNewspaperPages_ == 1
      ? tr("up to 1 page")
      : tr("up to %1 pages").arg(preloadNewspaperPages_);
}

void MainWindow::showBulkFeedSettings()
{
  FeedPropertiesDialog dialog(false, this, true);
  FEED_PROPERTIES properties{};
  properties.general.useGlobalUpdate = true;
  properties.general.globalUpdateDescription = updateScheduleDescription();
  properties.general.updateInterval = updateFeedsInterval_;
  properties.general.intervalType = updateFeedsIntervalType_;
  properties.general.avoidedOldSingleNewsDate = QDate::currentDate();
  properties.display.displayEmbeddedImages = 1;
  properties.display.useGlobalPreload = true;
  properties.display.globalPreloadDescription = imagePreloadDescription();
  properties.display.preloadPages = preloadNewspaperPages_;

  captureArticleLayout();
  for (const QString &column : articleLayout_.columns.split(",", Qt::SkipEmptyParts))
    properties.columnDefault.columns.append(column.toInt());
  auto *tab = qobject_cast<NewsTabWidget *>(stackedWidget_->widget(TAB_WIDGET_PERMANENT));
  properties.columnDefault.sortBy = articleLayout_.sortBy.value_or(tab->newsModel_->fieldIndex("published"));
  properties.columnDefault.sortType = articleLayout_.sortOrder;
  for (QAction *action : tab->newsHeader_->viewMenu_->actions()) {
    properties.column.indexList.append(action->data().toInt());
    properties.column.nameList.append(action->text());
    if (action->isChecked()) properties.column.columns.append(action->data().toInt());
  }
  if (!properties.columnDefault.columns.isEmpty())
    properties.column.columns = properties.columnDefault.columns;
  properties.column.sortBy = properties.columnDefault.sortBy;
  properties.column.sortType = properties.columnDefault.sortType;
  dialog.setFeedProperties(properties);
  QString error;
  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  const bool loaded = dialog.loadBulkTargets(db_, defaultIconFeeds_, error);
  access.unlock();
  if (!loaded) {
    QMessageBox::warning(this, tr("Could not load feeds"), error);
    return;
  }
  connect(&dialog, &FeedPropertiesDialog::applyRequested, &dialog, [this, &dialog] {
    applyBulkFeedSettings(&dialog);
  });

  QThread faviconThread;
  faviconThread.setObjectName(QStringLiteral("bulkFaviconThread_"));
  FaviconObject *faviconWorker = new FaviconObject();
  faviconWorker->moveToThread(&faviconThread);
  connect(&faviconThread, &QThread::finished, faviconWorker, &QObject::deleteLater);
  faviconThread.start(QThread::LowPriority);
  auto *saveWorker = mainApp->updateFeeds() ? mainApp->updateFeeds()->updateObject_ : nullptr;

  struct BulkFaviconTarget {
    int id;
    QString title;
    QString htmlUrl;
    QString xmlUrl;
    QString displayUrl;
    QByteArray existingIco;
  };
  struct BulkFaviconSession {
    QVector<BulkFaviconTarget> targets;
    QString requestToken;
    int currentIndex = -1;
    int tried = 0;
    int failed = 0;
    int unchanged = 0;
    int updated = 0;
    bool running = false;
    bool connectedLogged = false;
    bool saving = false;
    bool cancelRequested = false;
  } session;

  auto finishSession = [&](bool canceled) {
    if (!session.running) return;
    session.running = false;
    if (canceled) {
      dialog.appendFaviconLog(tr(" Canceled."), false);
    }
    const QString summary = tr("Tried to update: %1 feeds. %2 feeds failed. "
                               "%3 feeds unchanged. %4 feed icons updated.")
                                .arg(session.tried)
                                .arg(session.failed)
                                .arg(session.unchanged)
                                .arg(session.updated);
    dialog.finishFaviconUpdate(summary);
    if (session.updated > 0) {
      DatabaseBackup::subscriptionsChanged("update favicons");
    }
  };

  auto dispatchNext = [&]() {
    if (!session.running) return;
    ++session.currentIndex;
    if (session.currentIndex >= session.targets.size()) {
      finishSession(false);
      return;
    }
    session.connectedLogged = false;
    ++session.tried;
    const BulkFaviconTarget &target = session.targets.at(session.currentIndex);
    dialog.appendFaviconLog(QStringLiteral("%1. %2, %3.")
                                .arg(session.currentIndex + 1)
                                .arg(target.title, target.displayUrl),
                            true);
    dialog.updateFaviconStatusText(tr(" Connecting... 30"), false);
    session.requestToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QMetaObject::invokeMethod(faviconWorker,
        [faviconWorker, url = target.htmlUrl, feedUrl = target.xmlUrl, token = session.requestToken] {
          faviconWorker->requestUrlWithKey(url, feedUrl, token);
        }, Qt::QueuedConnection);
  };

  using FaviconLogResult = FeedPropertiesDialog::FaviconLogResult;
  auto finishTarget = [&]() {
    dialog.advanceFaviconProgress(session.currentIndex + 1, session.targets.size());
    if (session.cancelRequested) finishSession(true);
    else dispatchNext();
  };

  connect(this, &MainWindow::quitRequested,
          &dialog, &FeedPropertiesDialog::cancelFaviconUpdateForShutdown);
  connect(&dialog, &FeedPropertiesDialog::startFaviconUpdateRequested, &dialog, [&]() {
    if (mainApp->isClosing() || session.running) return;
    const QList<int> ids = dialog.bulkFeedIds();
    if (ids.isEmpty()) return;

    session = BulkFaviconSession{};
    session.targets.reserve(ids.size());
    for (int id : ids) {
      const QModelIndex index = feedsModel_->indexById(id);
      if (!index.isValid() || feedsModel_->isFolder(index)) continue;
      BulkFaviconTarget target;
      target.id = id;
      target.title = feedsModel_->dataField(index, QStringLiteral("text")).toString();
      target.htmlUrl = feedsModel_->dataField(index, QStringLiteral("htmlUrl")).toString();
      target.xmlUrl = feedsModel_->dataField(index, QStringLiteral("xmlUrl")).toString();
      target.displayUrl = faviconDisplayUrl(target.htmlUrl, target.xmlUrl);
      const QByteArray existingBase64 = feedsModel_->dataField(index, QStringLiteral("image")).toByteArray();
      if (!existingBase64.isEmpty())
        target.existingIco = QByteArray::fromBase64(existingBase64);
      session.targets.append(target);
    }
    if (session.targets.isEmpty()) return;

    session.running = true;
    dialog.startFaviconUpdate(session.targets.size());
    dialog.appendFaviconLog(tr("Updating feeds ..."), true);
    dispatchNext();
  });

  connect(&dialog, &FeedPropertiesDialog::cancelFaviconUpdateRequested, &dialog, [&]() {
    if (!session.running || session.cancelRequested) return;
    session.cancelRequested = true;
    QMetaObject::invokeMethod(faviconWorker, &FaviconObject::stopRequest, Qt::QueuedConnection);
    if (session.saving)
      dialog.appendFaviconLog(tr(" Canceling after the current save."), false);
    else
      finishSession(true);
  });

  connect(faviconWorker, &FaviconObject::signalConnecting, &dialog,
          [&](const QString &token, int secondsLeft) {
    if (!session.running || token != session.requestToken) return;
    if (!session.connectedLogged) {
      dialog.updateFaviconStatusText(tr(" Connecting... %1").arg(secondsLeft), false);
    }
  });

  connect(faviconWorker, &FaviconObject::signalConnected, &dialog, [&](const QString &token) {
    if (!session.running || token != session.requestToken) return;
    if (!session.connectedLogged) {
      session.connectedLogged = true;
      dialog.updateFaviconStatusText(tr(" Connected."), true);
    }
  });

  connect(faviconWorker, &FaviconObject::signalIconFailed, &dialog,
          [&](const QString &token, bool timedOut) {
    if (!session.running || session.saving || token != session.requestToken) return;
    ++session.failed;
    if (timedOut) {
      dialog.updateFaviconStatusText(tr(" Connection time out. Favicon unchanged."), true);
    } else {
      dialog.updateFaviconStatusText(tr(" Connection failed. Favicon unchanged."), true);
    }
    dialog.colorFaviconLogLine(FaviconLogResult::Failed);
    finishTarget();
  });

  connect(faviconWorker, &FaviconObject::signalIconRecived, &dialog,
          [&](const QString &token, const QByteArray &byteArray) {
    if (!session.running || session.saving || token != session.requestToken) return;
    if (!session.connectedLogged) {
      session.connectedLogged = true;
      dialog.updateFaviconStatusText(tr(" Connected."), true);
    }
    dialog.appendFaviconLog(tr(" Downloaded."), false);

    const BulkFaviconTarget &target = session.targets.at(session.currentIndex);
    const QByteArray faviconData = Dialog::prepareFaviconIcoData(byteArray);
    if (faviconData.isEmpty()) {
      ++session.failed;
      dialog.appendFaviconLog(tr(" Invalid icon data. Favicon unchanged."), false);
      dialog.colorFaviconLogLine(FaviconLogResult::Failed);
    } else if (sameFaviconImage(faviconData, target.existingIco)) {
      ++session.unchanged;
      dialog.appendFaviconLog(tr(" Favicon unchanged."), false);
      dialog.uncheckBulkTarget(target.id);
    } else {
      if (saveWorker && QMetaObject::invokeMethod(saveWorker,
          [saveWorker, id = target.id, faviconData, token] {
            saveWorker->slotIconSaveById(id, faviconData, token);
          }, Qt::QueuedConnection)) {
        session.saving = true;
        dialog.appendFaviconLog(tr(" Saving new icon..."), false);
        return;
      }
      ++session.failed;
      dialog.appendFaviconLog(tr(" Could not start saving the favicon."), false);
      dialog.colorFaviconLogLine(FaviconLogResult::Failed);
    }
    finishTarget();
  });

  if (saveWorker) {
    connect(saveWorker, &UpdateObject::signalIconSaveFinished, &dialog,
            [&](const QString &token, const QByteArray &faviconData, const QString &error) {
      if (!session.running || !session.saving || token != session.requestToken) return;
      session.saving = false;
      if (error.isEmpty()) {
        ++session.updated;
        const int feedId = session.targets.at(session.currentIndex).id;
        dialog.updateBulkTargetIcon(feedId, faviconData, defaultIconFeeds_);
        dialog.uncheckBulkTarget(feedId);
        dialog.appendFaviconLog(tr(" Favicon saved."), false);
        dialog.colorFaviconLogLine(FaviconLogResult::Updated);
      } else {
        ++session.failed;
        dialog.appendFaviconLog(tr(" Could not save the favicon. %1").arg(error), false);
        dialog.colorFaviconLogLine(FaviconLogResult::Failed);
      }
      finishTarget();
    });
  }

  dialog.exec();

  faviconThread.requestInterruption();
  faviconThread.quit();
  faviconThread.wait();
}

void MainWindow::showFeedPropertiesDlg()
{
  if (!feedsView_->selectIndex().isValid()) {
    feedProperties_->setEnabled(false);
    return;
  }

  QPersistentModelIndex index = feedsView_->selectIndex();
  int feedId = feedsModel_->idByIndex(index);
  bool isFeed = (index.isValid() && feedsModel_->isFolder(index)) ? false : true;

  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  FeedPropertiesDialog *feedPropertiesDialog = new FeedPropertiesDialog(isFeed, this);

  FEED_PROPERTIES properties{};
  FEED_PROPERTIES properties_tmp{};

  QByteArray byteArray = feedsModel_->dataField(index, "image").toByteArray();
  if (!byteArray.isNull()) {
    QPixmap icon;
    icon.loadFromData(QByteArray::fromBase64(byteArray));
    feedPropertiesDialog->setWindowIcon(icon);
  } else if (isFeed) {
    feedPropertiesDialog->setWindowIcon(AppIcon::icon(":/icons/feed-default"));
  } else {
    feedPropertiesDialog->setWindowIcon(AppIcon::icon(":/icons/folder"));
  }
  properties.general.image = QByteArray::fromBase64(byteArray);

  QString str(feedPropertiesDialog->windowTitle() +
              " '" +
              feedsModel_->dataField(index, "text").toString() +
              "'");
  feedPropertiesDialog->setWindowTitle(str);

  properties.general.text =
      feedsModel_->dataField(index, "text").toString();
  properties.general.title =
      feedsModel_->dataField(index, "title").toString();
  properties.general.url =
      feedsModel_->dataField(index, "xmlUrl").toString();
  properties.general.homepage =
      feedsModel_->dataField(index, "htmlUrl").toString();
  properties.general.displayOnStartup =
      feedsModel_->dataField(index, "displayOnStartup").toInt();
  properties.display.displayEmbeddedImages =
      feedsModel_->dataField(index, "displayEmbeddedImages").toInt();
  const QVariant preloadVar = feedsModel_->dataField(index, "preloadImages");
  const int preloadVal = preloadVar.isNull() ? -1 : preloadVar.toInt();
  properties.display.useGlobalPreload = (preloadVal < 0);
  properties.display.globalPreloadDescription = imagePreloadDescription();
  properties.display.preloadPages = preloadVal < 0 ? preloadNewspaperPages_ : qBound(0, preloadVal, 10);
  properties.display.configuredLanguages = feedsModel_->languageRules().keys();
  properties.display.detectedLanguage = feedsModel_->dataField(index, "language").toString();
  properties.display.languageOverride = feedsModel_->languageOverride(feedId);
  properties.display.layoutDirection =
      feedsModel_->dataField(index, "layoutDirection").toInt();

  properties.general.disableUpdate =
      feedsModel_->dataField(index, "disableUpdate").toBool();

  properties.general.useGlobalUpdate =
      feedsModel_->dataField(index, "updateIntervalEnable").isNull() ||
      feedsModel_->dataField(index, "updateIntervalEnable").toInt() == -1;
  properties.general.globalUpdateDescription = updateScheduleDescription();
  if (avoidOldNews_) properties.general.globalPublicationCutoff = avoidedOldNewsDate_;
  if (properties.general.useGlobalUpdate) {
    properties.general.updateEnable = updateFeedsEnable_;
    properties.general.updateInterval = updateFeedsInterval_;
    properties.general.intervalType = updateFeedsIntervalType_;
  } else {
    properties.general.updateEnable =
        feedsModel_->dataField(index, "updateIntervalEnable").toBool();
    properties.general.updateInterval =
        feedsModel_->dataField(index, "updateInterval").toInt();
    properties.general.intervalType =
        feedsModel_->dataField(index, "updateIntervalType").toInt();
  }

  if (feedsModel_->dataField(index, "label").toString().contains("starred"))
    properties.general.starred = true;
  else
    properties.general.starred = false;

  properties.general.duplicateNewsMode =
      feedsModel_->dataField(index, "duplicateNewsMode").toBool();

  properties.general.addSingleNewsAnyDateOn =
      feedsModel_->dataField(index, "addSingleNewsAnyDateOn").toBool();

  properties.general.avoidedOldSingleNewsDateOn =
      feedsModel_->dataField(index, "avoidedOldSingleNewsDateOn").toBool();

  properties.general.avoidedOldSingleNewsDate =
      feedsModel_->dataField(index, "avoidedOldSingleNewsDate").toDate();

  captureArticleLayout();
  for (const QString &column : articleLayout_.columns.split(",", Qt::SkipEmptyParts))
    properties.columnDefault.columns.append(column.toInt());
  auto *widget = static_cast<NewsTabWidget *>(stackedWidget_->widget(TAB_WIDGET_PERMANENT));
  properties.columnDefault.sortBy =
      articleLayout_.sortBy.value_or(widget->newsModel_->fieldIndex("published"));
  properties.columnDefault.sortType = articleLayout_.sortOrder;
  for (QAction *action : widget->newsHeader_->viewMenu_->actions()) {
    properties.column.indexList.append(action->data().toInt());
    properties.column.nameList.append(action->text());
  }

  const QString customColumns = feedsModel_->dataField(index, "columns").toString();
  if (customColumns.isEmpty()) {
    properties.column.columns = properties.columnDefault.columns;
    properties.column.sortBy = properties.columnDefault.sortBy;
    properties.column.sortType = properties.columnDefault.sortType;
  } else {
    for (const QString &column : customColumns.split(",", Qt::SkipEmptyParts))
      properties.column.columns.append(column.toInt());
    properties.column.sortBy = feedsModel_->dataField(index, "sort").toInt();
    properties.column.sortType = feedsModel_->dataField(index, "sortType").toInt();
  }

  properties.authentication.on = false;
  if (feedsModel_->dataField(index, "authentication").toInt() == 1) {
    properties.authentication.on = true;
  }
  QUrl url(feedsModel_->dataField(index, "xmlUrl").toString());
  CredentialStore::Credentials creds;
  if (CredentialStore::load(db_, CredentialScope::feed(url), creds)) {
    properties.authentication.user = creds.username;
    properties.authentication.pass = creds.password;
  }

  properties.status.feedStatus = feedsModel_->dataField(index, "status").toString();

  properties.status.createdTime = FeedDate::storedDate(
        feedsModel_->dataField(index, "created").toString()).toLocalTime();

  properties.status.undeleteCount = feedsModel_->dataField(index, "undeleteCount").toInt();
  properties.status.newCount      = feedsModel_->dataField(index, "newCount").toInt();
  properties.status.unreadCount   = feedsModel_->dataField(index, "unread").toInt();
  properties.status.description   = feedsModel_->dataField(index, "description").toString();

  properties.status.feedsCount = 0;
  if (!isFeed) {
    QSqlQuery q;
    QQueue<int> parentIds;
    parentIds.enqueue(feedId);
    while (!parentIds.empty()) {
      int parentId = parentIds.dequeue();
      q.exec(QString("SELECT id, xmlUrl FROM feeds WHERE parentId='%1'").arg(parentId));
      while (q.next()) {
        QString xmlUrl = q.value(1).toString();
        if (xmlUrl.isEmpty())
          parentIds.enqueue(q.value(0).toInt());
        else
          properties.status.feedsCount++;
      }
    }
  }

  access.unlock();
  feedPropertiesDialog->setFeedProperties(properties);
  if (!isFeed) {
    const auto counts = feedsModel_->folderDisabledCounts(feedId);
    feedPropertiesDialog->setFolderDisabledCounts(counts.first, counts.second);
  }
  properties_tmp = properties;

  bool statusRequestPending = false;
  if (isFeed) {
    auto *worker = mainApp->updateFeeds()->updateObject_;
    auto *statusTimer = new QTimer(feedPropertiesDialog);
    connect(worker, &UpdateObject::feedScheduleRead, feedPropertiesDialog,
            [this, feedPropertiesDialog, feedId, &statusRequestPending](
                int id, bool available, const QDateTime &lastSuccess, const QDateTime &lastAttempt,
                const QDateTime &nextCheck, bool queued) {
      if (id != feedId) return;
      statusRequestPending = false;
      QString text;
      if (!available) {
        text = QStringLiteral("—");
      } else if (queued) {
        text = tr("Queued or updating");
      } else if (!nextCheck.isValid()) {
        text = tr("Off");
      } else {
        const qint64 untilDueMs = QDateTime::currentDateTimeUtc().msecsTo(nextCheck);
        const qint64 graceMs = updateScheduleGraceMs_ - updateScheduleClock_.elapsed();
        const qint64 remainingMs = qMax(untilDueMs, graceMs);
        if (remainingMs <= 0) {
          text = tr("Due");
        } else {
          const qint64 seconds = (remainingMs + 999) / 1000;
          const QString duration = QStringLiteral("%1:%2:%3")
              .arg(seconds / 3600, 2, 10, QLatin1Char('0'))
              .arg(seconds / 60 % 60, 2, 10, QLatin1Char('0'))
              .arg(seconds % 60, 2, 10, QLatin1Char('0'));
          text = tr("In %1").arg(duration);
        }
      }
      feedPropertiesDialog->setUpdateStatus(lastSuccess, lastAttempt, text);
    });
    const auto refreshStatus = [this, worker, feedId, &statusRequestPending] {
      if (statusRequestPending || mainApp->isClosing()) return;
      const bool enabled = updateFeedsEnable_;
      const int interval = globalFeedIntervalSeconds();
      statusRequestPending = QMetaObject::invokeMethod(worker, [worker, feedId, enabled, interval] {
        worker->readFeedSchedule(feedId, enabled, interval);
      }, Qt::QueuedConnection);
    };
    connect(statusTimer, &QTimer::timeout, feedPropertiesDialog, refreshStatus);
    refreshStatus();
    statusTimer->start(1000);
  }

  // Reopen the same editor on contention so its unsaved values survive.
  while (true) {
    if (feedPropertiesDialog->exec() != QDialog::Accepted || mainApp->isClosing()) {
      delete feedPropertiesDialog;
      return;
    }
    access = DatabaseUi::tryAccess(this);
    if (access.owns_lock()) break;
    if (mainApp->isClosing()) {
      delete feedPropertiesDialog;
      return;
    }
  }

  if (!isFeed) {
    const QString error = saveFolderProperties(feedPropertiesDialog, feedId);
    access.unlock();
    delete feedPropertiesDialog;
    if (!error.isEmpty()) QMessageBox::warning(this, tr("Could not save folder properties"), error);
    return;
  }

  const auto columns = feedPropertiesDialog->columnSettings();
  properties = feedPropertiesDialog->getFeedProperties();
  delete feedPropertiesDialog;

  index = feedsModel_->indexById(feedId);

  const int preloadMode = properties.display.useGlobalPreload ? -1 : properties.display.preloadPages;
  properties.column.sortBy = columns.sortBy;
  properties.column.sortType = columns.sortOrder;

  // Store inheritance explicitly; matching the global interval is still custom.
  const int updateMode = properties.general.useGlobalUpdate ? -1 :
                         (properties.general.updateEnable ? 1 : 0);
  QString error;
  const bool languageChanged = properties.display.languageOverride != properties_tmp.display.languageOverride;
  const bool saved = DbTransaction::run(db_, "Save feed properties", [&](QSqlQuery &q) {
    if (languageChanged) {
      if (!q.prepare("DELETE FROM feeds_ex WHERE feedId=? AND name='languageOverride'")) return false;
      q.addBindValue(feedId);
      if (!q.exec()) return false;
      if (!properties.display.languageOverride.isEmpty()) {
        if (!q.prepare("INSERT INTO feeds_ex(feedId,name,value) VALUES(?,'languageOverride',?)")) return false;
        q.addBindValue(feedId);
        q.addBindValue(properties.display.languageOverride);
        if (!q.exec()) return false;
      }
    }
    if (!q.prepare("UPDATE feeds SET text = ?, xmlUrl = ?, displayOnStartup = ?, "
              "displayEmbeddedImages = ?, preloadImages = ?, layoutDirection = ?, "
              "label = ?, duplicateNewsMode = ?, addSingleNewsAnyDateOn = ?, avoidedOldSingleNewsDateOn = ?, avoidedOldSingleNewsDate = ?,"
              " authentication = ?, disableUpdate = ? WHERE id == ?")) return false;
    q.addBindValue(properties.general.text);
    q.addBindValue(properties.general.url);
    q.addBindValue(properties.general.displayOnStartup);
    q.addBindValue(properties.display.displayEmbeddedImages);
    q.addBindValue(preloadMode);
    q.addBindValue(properties.display.layoutDirection);
    if (properties.general.starred)
      q.addBindValue("starred");
    else
      q.addBindValue("");
    q.addBindValue(properties.general.duplicateNewsMode ? 1 : 0);
    q.addBindValue(properties.general.addSingleNewsAnyDateOn ? 1 : 0);
    q.addBindValue(properties.general.avoidedOldSingleNewsDateOn ? 1 : 0);
    q.addBindValue(properties.general.avoidedOldSingleNewsDate);
    q.addBindValue(properties.authentication.on ? 1 : 0);
    q.addBindValue(properties.general.disableUpdate ? 1 : 0);
    q.addBindValue(feedId);
    if (!q.exec()) return false;
    if (q.numRowsAffected() != 1) {
      error = tr("The feed no longer exists.");
      return false;
    }

    if (!q.prepare("UPDATE feeds SET columns = ?, sort = ?, sortType = ? WHERE id == ?")) return false;
    q.addBindValue(columns.columns);
    q.addBindValue(properties.column.sortBy);
    q.addBindValue(properties.column.sortType);
    q.addBindValue(feedId);
    if (!q.exec()) return false;

    if (!q.prepare("UPDATE feeds SET updateIntervalEnable = ?, updateInterval = ?, "
              "updateIntervalType = ? WHERE id == ?")) return false;
    q.addBindValue(updateMode);
    q.addBindValue(properties.general.updateInterval);
    q.addBindValue(properties.general.intervalType);
    q.addBindValue(feedId);
    if (!q.exec()) return false;

    if (properties.general.image != properties_tmp.general.image) {
      if (!q.prepare("UPDATE feeds SET image = ? WHERE id == ?")) return false;
      q.addBindValue(properties.general.image.toBase64());
      q.addBindValue(feedId);
      if (!q.exec()) return false;
    }

    if (feedsModel_->dataField(index, "authentication").toInt() || properties.authentication.on) {
      if (!CredentialStore::save(db_, CredentialScope::feed(QUrl(properties.general.url)),
                                 properties.authentication.user, properties.authentication.pass,
                                 properties.authentication.on)) {
        error = tr("Could not save feed credentials.");
        return false;
      }
    }
    return true;
  }, &error);
  access.unlock();
  if (!saved) {
    QMessageBox::warning(this, tr("Could not save feed properties"), error);
    return;
  }

  QModelIndex indexColumns = feedsModel_->indexSibling(index, "columns");
  QModelIndex indexSort = feedsModel_->indexSibling(index, "sort");
  QModelIndex indexSortType = feedsModel_->indexSibling(index, "sortType");
  feedsModel_->setData(indexColumns, columns.columns);
  feedsModel_->setData(indexSort, properties.column.sortBy);
  feedsModel_->setData(indexSortType, properties.column.sortType);

  if (currentNewsTab->feedId_ == feedId)
    currentNewsTab->newsHeader_->setColumns(index);

  QPersistentModelIndex indexText    = feedsModel_->indexSibling(index, "text");
  QPersistentModelIndex indexUrl     = feedsModel_->indexSibling(index, "xmlUrl");
  QPersistentModelIndex indexStartup = feedsModel_->indexSibling(index, "displayOnStartup");
  QModelIndex indexImages  = feedsModel_->indexSibling(index, "displayEmbeddedImages");
  QModelIndex indexPreload = feedsModel_->indexSibling(index, "preloadImages");
  QModelIndex indexRTL     = feedsModel_->indexSibling(index, "layoutDirection");
  QModelIndex indexLabel   = feedsModel_->indexSibling(index, "label");
  QModelIndex indexDuplicate = feedsModel_->indexSibling(index, "duplicateNewsMode");
  QModelIndex indexaddSingleNewsAnyDateOn = feedsModel_->indexSibling(index, "addSingleNewsAnyDateOn");
  QModelIndex indexavoidedOldSingleNewsDateOn = feedsModel_->indexSibling(index, "avoidedOldSingleNewsDateOn");
  QModelIndex indexavoidedOldSingleNewsDate = feedsModel_->indexSibling(index, "avoidedOldSingleNewsDate");
  QModelIndex indexAuthentication = feedsModel_->indexSibling(index, "authentication");
  QModelIndex indexDisableUpdate = feedsModel_->indexSibling(index, "disableUpdate");
  feedsModel_->setData(indexText, properties.general.text);
  feedsModel_->setData(indexUrl, properties.general.url);
  feedsModel_->setData(indexStartup, properties.general.displayOnStartup);
  feedsModel_->setData(indexImages, properties.display.displayEmbeddedImages);
  feedsModel_->setData(indexPreload, preloadMode);
  feedsModel_->setData(indexRTL, properties.display.layoutDirection);
  feedsModel_->setData(indexLabel, properties.general.starred ? "starred" : "");
  feedsModel_->setData(indexDuplicate, properties.general.duplicateNewsMode ? 1 : 0);
  feedsModel_->setData(indexaddSingleNewsAnyDateOn, properties.general.addSingleNewsAnyDateOn ? 1 : 0);
  feedsModel_->setData(indexavoidedOldSingleNewsDateOn, properties.general.avoidedOldSingleNewsDateOn ? 1 : 0);
  feedsModel_->setData(indexavoidedOldSingleNewsDate, properties.general.avoidedOldSingleNewsDate);
  feedsModel_->setData(indexAuthentication, properties.authentication.on ? 1 : 0);
  feedsModel_->setData(indexDisableUpdate, properties.general.disableUpdate ? 1 : 0);

  QPersistentModelIndex indexUpdateEnable   = feedsModel_->indexSibling(index, "updateIntervalEnable");
  QPersistentModelIndex indexUpdateInterval = feedsModel_->indexSibling(index, "updateInterval");
  QPersistentModelIndex indexIntervalType   = feedsModel_->indexSibling(index, "updateIntervalType");
  feedsModel_->setData(indexUpdateEnable, updateMode);
  feedsModel_->setData(indexUpdateInterval, properties.general.updateInterval);
  feedsModel_->setData(indexIntervalType, properties.general.intervalType);

  if (properties.general.image != properties_tmp.general.image) {
    slotIconFeedUpdate(feedId, properties.general.image);
  }

  for (int i = 0; i < stackedWidget_->count(); i++) {
    NewsTabWidget *widget = static_cast<NewsTabWidget *>(stackedWidget_->widget(i));
    if (widget->feedId_ == feedId) {
      if (properties.general.text != properties_tmp.general.text) {
        widget->setTextTab(properties.general.text);
      }
    }
  }

  if (languageChanged) feedsModel_->setLanguageOverride(feedId, properties.display.languageOverride);
  const bool preloadChanged =
      properties.display.useGlobalPreload != properties_tmp.display.useGlobalPreload ||
      (!properties.display.useGlobalPreload &&
       properties.display.preloadPages != properties_tmp.display.preloadPages);
  refreshFeedSettings({feedId}, false,
                      properties.display.displayEmbeddedImages != properties_tmp.display.displayEmbeddedImages || preloadChanged,
                      properties.display.layoutDirection != properties_tmp.display.layoutDirection);
  if (properties.general.disableUpdate != properties_tmp.general.disableUpdate &&
      hideDisabledFeeds_->isChecked()) {
    applyFeedsFilter(false, true);
  }
  feedsView_->viewport()->update();
  DatabaseBackup::subscriptionsChanged("save feed properties");
  emit signalRefreshInfoTray();
}
