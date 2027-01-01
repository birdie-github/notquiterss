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
#include "preferences/fontstyle.h"
#include "common/tooltip.h"
#include "database/pendingdatabase.h"
#include "backup/databasebackup.h"
#include <utility>
#include "mainapplication.h"

#include "network/cookiejar.h"
#include "database/database.h"
#include "globals.h"
#include "network/networkmanager.h"
#include "preferences/settings.h"
#include "widgets/appicon.h"
#include "splashscreen.h"
#include "feeds/update/updatefeeds.h"
#include "projectmetadata.h"
#include "commandline.h"
#include "common/logfile.h"
#include <cstdio>
#include <QElapsedTimer>
#include <QTimer>
#include <QHelpEvent>
#include <QTextDocument>
#include <QToolTip>

#include <QScreen>
#include <QStyleHints>
#include <QDesktopServices>
#include <QProcess>
#include <QThread>
#include <QDrag>
#include <QScopedValueRollback>
#include <QDir>
#include <QFileInfo>
#ifdef Q_OS_MACOS
#include <QFileOpenEvent>
#endif
#ifdef Q_OS_LINUX
#include <QCryptographicHash>
#include <QRegularExpression>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifndef QT_NO_SESSIONMANAGER
#include <QSessionManager>
#endif
#include "articles/rendering/articlecontent.h"

namespace {
#ifdef Q_OS_LINUX
QString linuxInstanceId()
{
  // AppImage mount paths change on every launch. Resolve the existing part
  // of the profile path even before the first instance creates the directory.
  const QString dataDir = QDir::cleanPath(Globals::defaultDataDir());
  QFileInfo path(dataDir);
  QString suffix;
  QString canonical = path.canonicalFilePath();
  while (canonical.isEmpty() && !path.isRoot()) {
    suffix.prepend("/" + path.fileName());
    path.setFile(path.absolutePath());
    canonical = path.canonicalFilePath();
  }
  const QString profile = canonical.isEmpty() ? dataDir : QDir::cleanPath(canonical + suffix);
  // QtLocalPeer uses the first six letters and a checksum of the full ID.
  const QByteArray key = (ProjectMetadata::bundleId() + "/" + profile).toUtf8();
  return QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex());
}

// Releases through 0.95.16 use QtLocalPeer's executable-path key on Linux.
// Share a read lock between modern profiles while excluding its write lock.
QString lockLegacyInstance(QFile &file)
{
  const QString path = QCoreApplication::applicationFilePath();
  QString prefix = QFileInfo(path).fileName();
  prefix.remove(QRegularExpression(QStringLiteral("[^a-zA-Z]")));
  const QByteArray id = path.toUtf8();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const quint16 checksum = qChecksum(QByteArrayView(id));
#else
  const quint16 checksum = qChecksum(id.constData(), uint(id.size()));
#endif
  const QString name = QStringLiteral("qtsingleapp-%1-%2-%3-lockfile")
      .arg(prefix.left(6), QString::number(checksum, 16), QString::number(getuid(), 16));
  const QByteArray filename = QFile::encodeName(QDir::temp().filePath(name));
  const QString failure = QCoreApplication::translate("MainApplication",
      "Cannot secure the compatibility lock for older versions:\n%1").arg(QFile::decodeName(filename));
  const int fd = open(filename.constData(), O_RDONLY | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0600);
  if (fd < 0) return failure;
  if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
    close(fd);
    return failure;
  }

  struct stat status;
  if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_uid != getuid())
    return failure;

  struct flock lock = {};
  lock.l_type = F_RDLCK;
  lock.l_whence = SEEK_SET;
  if (fcntl(fd, F_OFD_SETLK, &lock) == 0) return {};
  if (errno == EACCES || errno == EAGAIN)
    return QCoreApplication::translate("MainApplication",
        "An older version is still running. Quit it completely, including from the system tray, and try again.");
  return failure;
}
#endif

QString styleMsText(qint64 ns)
{
  return QString::number(ns / 1e6, 'f', 2);
}

// Format only the displayed copy. Some widgets also use their original
// tooltip as the unelided title. Qt already wraps rich text itself.
class ToolTipFilter final : public QObject
{
public:
  using QObject::QObject;

  bool eventFilter(QObject *object, QEvent *event) override
  {
    if (event->type() != QEvent::ToolTip) return false;
    auto *widget = qobject_cast<QWidget *>(object);
    if (!widget) return false;
    const QString text = widget->toolTip();
    if (text.size() <= ToolTip::limit || Qt::mightBeRichText(text)) return false;
    const QString wrapped = ToolTip::wrap(text);
    if (wrapped == text) return false;
    const auto *help = static_cast<QHelpEvent *>(event);
    QToolTip::showText(help->globalPos(), wrapped, widget, QRect(), widget->toolTipDuration());
    event->accept();
    return true;
  }
};

class FirstPaintTimer final : public QObject
{
public:
  explicit FirstPaintTimer(QWidget *window) : QObject(window)
  {
    window->installEventFilter(this);
  }

private:
  bool eventFilter(QObject *window, QEvent *event) override
  {
    if (event->type() == QEvent::Show) {
      timer_.start();
    } else if (event->type() == QEvent::Hide) {
      timer_.invalidate();
    } else if (event->type() == QEvent::Paint && timer_.isValid()) {
      window->removeEventFilter(this);
      const qint64 beforePaint = timer_.nsecsElapsed();
      // Child widgets paint after the main window. Sample on the next
      // event-loop turn to include their work in the first frame estimate.
      QTimer::singleShot(0, this, [this, beforePaint] {
        const qint64 elapsed = timer_.nsecsElapsed();
        qInfo().noquote() << QStringLiteral(
            "[perf] MainWindow::firstPaint: showToPaint=%1 ms, paintToNextTurn=%2 ms, total=%3 ms")
            .arg(beforePaint / 1e6, 0, 'f', 2)
            .arg((elapsed - beforePaint) / 1e6, 0, 'f', 2)
            .arg(elapsed / 1e6, 0, 'f', 2);
        deleteLater();
      });
    }
    return false;
  }

  QElapsedTimer timer_;
};
} // namespace

MainApplication::MainApplication(int &argc, char **argv)
#ifdef Q_OS_LINUX
  : QtSingleApplication(linuxInstanceId(), argc, argv)
#else
  : QtSingleApplication(argc, argv)
#endif
{
  setApplicationName(ProjectMetadata::name());
  // Qt appends the display name to dialog titles. Only MainWindow adds branding.
  setApplicationDisplayName(QStringLiteral(""));
  setDesktopFileName(ProjectMetadata::name());
  setOrganizationName(ProjectMetadata::organization());
  setApplicationVersion(ProjectMetadata::version());
  // QApplication has consumed Qt's platform arguments by this point.
  auto options = CommandLine::parse(arguments());
  if (!options.error.isEmpty()) {
    LogFile::prepareConsole();
    const QByteArray error = (options.error + "\nUse --help for usage.\n").toLocal8Bit();
    std::fwrite(error.constData(), 1, size_t(error.size()), stderr);
    startupExitCode_ = 1;
    beginTeardown();
    return;
  }
  // isRunning() starts the listener. Startup dialogs and the splash screen
  // can process messages before the main window and workers are ready.
  connect(this, &MainApplication::messageReceived, this, &MainApplication::receiveMessage);
  if (isRunning()) {
    if (options.debug)
      qInfo() << "An instance is already running. Restart it with --debug to enable its console logging.";
    if (!sendMessage(options.messages.isEmpty() ? QStringLiteral("--show") : options.messages.join('\n'))) {
      LogFile::prepareConsole();
      std::fputs("Could not confirm delivery to the running instance.\n", stderr);
      startupExitCode_ = 1;
    }
    beginTeardown();
    return;
  }
  if (!options.prepareStartup()) {
    beginTeardown();
    return;
  }

#ifdef Q_OS_LINUX
  const QString lockError = lockLegacyInstance(legacyInstanceLock_);
  if (!lockError.isEmpty()) {
    startupExitCode_ = 1;
    beginTeardown();
    qCritical().noquote() << lockError;
    QMessageBox dialog(QMessageBox::Critical, applicationName(), lockError, QMessageBox::Ok);
    dialog.setTextFormat(Qt::PlainText);
    dialog.exec();
    return;
  }
#endif

  // Only the primary instance should initialize the profile and its log file.
  globals.init();
  setWindowIcon(QIcon(":/icons/application-256"));
  setQuitOnLastWindowClosed(false);
  installEventFilter(new ToolTipFilter(this));

  QElapsedTimer stepTimer;
  stepTimer.start();

  createSettings();
  AppIcon::initialize(AppSettings::iconStyle.get());
  AppIcon::setFaviconSharpening(AppSettings::sharpenFavicons.get());
  setTranslateApplication();
  const qint64 settingsMs = stepTimer.elapsed();
  // Run before applying the theme (which saves settings), replacing a pending
  // database, initializing SQL, or starting any feed workers.
  if (!confirmPrerelease()) {
    beginTeardown();
    return;
  }

  stepTimer.restart();

  // Keep the real platform style as the source for System. Fixed themes
  // use Fusion so their palette is authoritative instead of being mixed with
  // platform-specific light/dark rendering.
  systemStyleName_ = style()->objectName();
  systemFont_ = QApplication::font();
  const qint64 platformNs = stepTimer.nsecsElapsed();
  setStyleApplication();
  const qint64 themeEndNs = stepTimer.nsecsElapsed();
  showSplashScreen();
  const qint64 splashEndNs = stepTimer.nsecsElapsed();
  const qint64 styleMs = stepTimer.restart();

  if (!connectDatabase()) {
    startupExitCode_ = 1;
    beginTeardown();
    closeSplashScreen();
    return;
  }
  setProgressSplashScreen(30);
  const qint64 dbMs = stepTimer.restart();

  mainWindow_ = new MainWindow();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
  connect(styleHints(), &QStyleHints::colorSchemeChanged,
          this, &MainApplication::scheduleSystemThemeRefresh);
#endif
  startupStyles_.clear();
  const qint64 mainWindowMs = stepTimer.restart();
  setProgressSplashScreen(60);

  // Initialize shared network objects on the GUI thread before starting workers.
  networkManager();

  updateFeeds_ = new UpdateFeeds(mainWindow_);
  // Favicon requests need the worker connections installed above.
  mainWindow_->requestDefaultFeedIcons();
  setProgressSplashScreen(90);
  const qint64 netWorkersMs = stepTimer.restart();

  // Startup must create its first article tab synchronously. Starting the SQL
  // worker earlier can make slotFeedClicked defer that creation while startup
  // still expects currentNewsTab to exist. Signals emitted during restoration
  // are queued to the workers, whose connections are already installed.
  mainWindow_->restoreFeedsOnStartUp();
#ifndef QT_NO_SESSIONMANAGER
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  // Closing windows after commitData can turn close-to-tray into a logout veto.
  QGuiApplication::setFallbackSessionManagementEnabled(false);
#endif
  connect(this, &QGuiApplication::commitDataRequest, this, &MainApplication::commitData,
          Qt::DirectConnection);
#endif
  updateFeeds_->start();
  setProgressSplashScreen(100);
  const qint64 restoreMs = stepTimer.restart();

  new FirstPaintTimer(mainWindow_);
  // The tray icon itself is shown on the first event loop iteration.
  if (!mainWindow_->startingTray_ || !mainWindow_->showTrayIcon_ ||
      !QSystemTrayIcon::isSystemTrayAvailable()) {
    mainWindow_->show();
  }
  mainWindow_->isMinimizeToTray_ = false;

  closeSplashScreen();
  const qint64 showMs = stepTimer.elapsed();
  qInfo().noquote() << QStringLiteral(
      "[perf] MainApplication::startupStyle: total=%1 ms (platform=%2, theme=%3, splash=%4, splashEnabled=%5)")
      .arg(styleMsText(splashEndNs)).arg(styleMsText(platformNs))
      .arg(styleMsText(themeEndNs - platformNs)).arg(styleMsText(splashEndNs - themeEndNs))
      .arg(showSplashScreen_);
  const qint64 startupTotalMs =
      settingsMs + styleMs + dbMs + mainWindowMs + netWorkersMs + restoreMs + showMs;
  qInfo().noquote() << QStringLiteral(
      "[perf] MainApplication::startup: total=%1 ms (settings=%2, style=%3, db=%4, mainWindow=%5, net+workers=%6, restore=%7, show=%8)")
      .arg(startupTotalMs).arg(settingsMs).arg(styleMs).arg(dbMs).arg(mainWindowMs)
      .arg(netWorkersMs).arg(restoreMs).arg(showMs);

  // Enter the main loop before starting shutdown, even for an early --exit.
  if (pendingCommands_.contains(QStringLiteral("--exit"))) {
    QTimer::singleShot(0, mainWindow_, &MainWindow::quitApp);
    return;
  }
  pendingCommands_ = options.messages + pendingCommands_;

  if (mainWindow_->showTrayIcon_) {
    QTimer::singleShot(0, mainWindow_->trayIcon(), &QSystemTrayIcon::show);
  }

#ifdef Q_OS_MACOS
  // Wait until the event loop starts so launch activation can leave the
  // reader in the tray. Cocoa also sends ApplicationActive on Dock reopen.
  QTimer::singleShot(0, mainWindow_, [this] {
    connect(this, &QGuiApplication::applicationStateChanged, mainWindow_,
            [this](Qt::ApplicationState state) {
      if (state != Qt::ApplicationActive || isClosing() || !mainWindow_->isHidden()) return;
      // A dialog can activate the application before Qt registers it as modal.
      QTimer::singleShot(0, mainWindow_, [this] {
        if (isClosing() || applicationState() != Qt::ApplicationActive ||
            !mainWindow_->isHidden() || activeModalWidget() || activePopupWidget())
          return;
        mainWindow_->showWindows();
        mainWindow_->raise();
      });
    });
  });
#endif

  if ((updateFeedsStartUp_ || mainWindow_->shouldFetchDefaultFeeds()) &&
      !pendingCommands_.contains("--update-all")) {
    QTimer::singleShot(0, mainWindow_, [this] {
      if (!isClosing()) emit mainWindow_->signalGetAllFeedsStartup();
    });
  }

  DatabaseBackup::instance()->start();
  commandTimer_.setSingleShot(true);
  connect(&commandTimer_, &QTimer::timeout, this, &MainApplication::dispatchCommands);
  commandsReady_ = true;
  if (!pendingCommands_.isEmpty()) commandTimer_.start(0);
}

MainApplication::~MainApplication()
{
  // The main thread outlives QApplication, including on early startup exits.
  Settings::releaseThreadStorage();
}

MainApplication *MainApplication::getInstance()
{
  return static_cast<MainApplication*>(QCoreApplication::instance());
}

bool MainApplication::event(QEvent *event)
{
  if (event->type() == QEvent::ApplicationPaletteChange)
    scheduleSystemThemeRefresh();
#ifdef Q_OS_MACOS
  if (event->type() == QEvent::FileOpen) {
    const QUrl url = static_cast<QFileOpenEvent *>(event)->url();
    if (url.isValid() && url.scheme() == QLatin1String("feed")) {
      // Launch Services may deliver URLs before the main window is ready.
      // Keep encoded separators inside a single queued command.
      receiveMessage(url.toString(QUrl::FullyEncoded));
      event->accept();
      return true;
    }
  }
#endif
  return QtSingleApplication::event(event);
}

void MainApplication::scheduleSystemThemeRefresh()
{
  if (!mainWindow_ || isClosing() || !applicationStyle_.followsSystem() ||
      systemThemeRefreshPending_) return;

  // colorSchemeChanged precedes the new palette. Coalesce both notifications
  // and keep the guard set while repolishing widgets and rebuilding the views.
  systemThemeRefreshPending_ = true;
  QTimer::singleShot(0, mainWindow_, [this] {
    if (!isClosing() && applicationStyle_.followsSystem()) {
      setStyleSheet(styleSheet());
      emit systemThemeRefreshed();
    }
    systemThemeRefreshPending_ = false;
  });
}

void MainApplication::receiveMessage(const QString &message)
{
  if (isClosing() || message.isEmpty()) return;
  const auto commands = message.split('\n', Qt::SkipEmptyParts);
  if (commandsReady_ && commands.contains(QStringLiteral("--exit"))) {
    // Don't wait behind a deferred URL or an open Add Feed wizard.
    mainWindow_->quitApp();
    return;
  }
  pendingCommands_.append(commands);
  if (commandsReady_ && !dispatchingCommands_ && !commandTimer_.isActive())
    commandTimer_.start(0);
}

void MainApplication::dispatchCommands()
{
  if (isClosing() || dispatchingCommands_) return;
  QScopedValueRollback<bool> dispatching(dispatchingCommands_, true);
  while (!pendingCommands_.isEmpty() && !isClosing()) {
    const QString param = pendingCommands_.takeFirst();
    if (param == "--update-all") {
      mainWindow_->slotGetAllFeeds();
    } else if (param.startsWith("feed:", Qt::CaseInsensitive)) {
      // A dialog can be hidden while its exec() caller is still unwinding.
      if (activeModalWidget() || activePopupWidget() || QThread::currentThread()->loopLevel() != 1) {
        pendingCommands_.prepend(param);
        commandTimer_.start(100);
        return;
      }
      mainWindow_->addFeedFromUrl(param);
    } else if (param == "--show" || param == "--hide" || param == "--toggle") {
      if (QWidget *modal = activeModalWidget()) {
        if (param == "--hide") continue;
        if (modal->isMinimized()) modal->showNormal();
        modal->raise();
        modal->activateWindow();
        continue;
      }
      const bool focused = mainWindow_->isActiveWindow() && !mainWindow_->isMinimized();
      if (param == "--hide" || (param == "--toggle" && focused)) {
        mainWindow_->hideToTrayOrMinimize();
      } else {
        mainWindow_->showWindows();
        mainWindow_->raise();
      }
    }
  }
}

void MainApplication::createSettings()
{
  Settings settings("Settings");
  storeDBMemory_ = AppSettings::storeDBMemory.get();
  isSaveDataLastFeed_ = settings.value("createLastFeed", false).toBool();
  showSplashScreen_ = AppSettings::showSplashScreen.get();
  updateFeedsStartUp_ = AppSettings::autoUpdatefeedsStartUp.get();

  langFileName_ = settings.value("langFileName").toString();

  proxyLoadSettings();
}

bool MainApplication::confirmPrerelease()
{
  const QString version = applicationVersion();
  if (!ProjectMetadata::isPrerelease)
    return true;

  QSettings confirmations(QFileInfo(Settings().fileName()).dir().filePath("prerelease.ini"),
                          QSettings::IniFormat);
  const QString key = "Versions/" + version;
  if (confirmations.value(key).toString() == QLatin1String("Confirmed"))
    return true;

  const bool hasData = QFileInfo::exists(dbFileName()) ||
      QFileInfo::exists(dbFileName() + ".bak") || QFileInfo::exists(Settings().fileName());
  QMessageBox warning(QMessageBox::Warning, tr("Pre-release version warning"),
      tr("You are using a test version of %1 (%2). It may contain bugs that could cause data loss.")
          .arg(applicationName().toHtmlEscaped(), version.toHtmlEscaped()), QMessageBox::NoButton);
  warning.setTextFormat(Qt::RichText);
  const QString issueLink = tr("Please report problems using the <a href=\"%1\">issue tracker</a>.")
      .arg(ProjectMetadata::issuesUrl().toHtmlEscaped());
  warning.setInformativeText(hasData
      ? tr("We recommend creating a full backup of your existing feeds and settings before continuing. "
           "This backup is available even if automatic backups are disabled.") + "<br/><br/>" + issueLink
      : issueLink);
  QPushButton *proceed = warning.addButton(hasData ? tr("Back up and continue") : tr("Continue"),
                                           QMessageBox::AcceptRole);
  QPushButton *skip = hasData
      ? warning.addButton(tr("Continue without backing up"), QMessageBox::ActionRole) : nullptr;
  QPushButton *exit = warning.addButton(tr("Exit"), QMessageBox::RejectRole);
  warning.setDefaultButton(proceed);
  warning.setEscapeButton(exit);
  warning.exec();
  if (warning.clickedButton() != proceed && (!skip || warning.clickedButton() != skip))
    return false;
  if (skip && warning.clickedButton() == skip)
    DatabaseBackup::skipUpgradeBackup();
  while (hasData && warning.clickedButton() == proceed) {
    const auto backup = DatabaseBackup::create(QSqlDatabase(), DatabaseBackup::Trigger::Prerelease);
    if (!backup.directory.isEmpty()) {
      // Retention cleanup can fail after a complete backup was published.
      if (!backup.error.isEmpty()) DatabaseBackup::report(backup, true, &warning);
      break;
    }
    QMessageBox failure(QMessageBox::Critical, tr("Backup failed"),
        backup.error.isEmpty() ? tr("No backup was created. The application has not started.")
                               : backup.error,
        QMessageBox::Retry | QMessageBox::Abort, &warning);
    failure.setTextFormat(Qt::PlainText);
    failure.button(QMessageBox::Abort)->setText(tr("Exit"));
    failure.setDefaultButton(QMessageBox::Retry);
    failure.setEscapeButton(QMessageBox::Abort);
    if (failure.exec() != QMessageBox::Retry) return false;
  }

  confirmations.setValue(key, "Confirmed");
  confirmations.sync();
  if (confirmations.status() != QSettings::NoError) {
    qWarning() << "Cannot save prerelease confirmation:" << confirmations.fileName();
    QMessageBox::warning(nullptr, tr("Pre-release version warning"),
        tr("Your confirmation could not be saved. The application will continue, "
           "but this warning will appear again next time."));
  }
  return true;
}

bool MainApplication::connectDatabase()
{
  QString title;
  QString message;
  QString replacementError;
  bool migrated = false;
  if (!PendingDatabase::install(dbFileName(), replacementError, [&migrated](const QString &path, QString &error) {
        migrated = Database::prepareDatabase(path, error);
        return migrated;
      })) {
    title = tr("Database replacement failed");
    message = tr("Cannot finish the pending database replacement. "
                 "The application has not started.\n\n%1\n\n"
                 "The pending file has been retained at:\n%2")
                  .arg(replacementError, dbFileName() + ".bak");
    qCritical().noquote() << message;
  } else {
    if (Database::initialization(message, migrated)) return true;
    title = Database::tr("Error");
  }

  if (showSplashScreen_) splashScreen_->hide();
  QMessageBox dialog(QMessageBox::Critical, title, message, QMessageBox::Ok);
  dialog.setTextFormat(Qt::PlainText);
  dialog.exec();
  return false;
}

bool MainApplication::finishModalOperations()
{
#ifndef QT_NO_SESSIONMANAGER
  // Let the user answer any session-save warning before shutdown resumes.
  if (committingSession_) return false;
#endif

  // Keep every owner alive until modal callers have resumed and destroyed
  // their local dialogs. Closing the innermost window preserves cancellation
  // semantics (e.g. No/Cancel in QMessageBox), unlike forcing done(0).
  if (QWidget *popup = QApplication::activePopupWidget()) {
    popup->close();
    return false;
  }
  if (QWidget *modal = QApplication::activeModalWidget()) {
    modal->close();
    // A busy Clean Up wizard deliberately refuses close; wait for completion.
    return false;
  }
  // A hidden/accepted dialog can still have exec() frames on the stack, as
  // can a native dialog or drag operation. Never tear down from those loops.
  if (QThread::currentThread()->loopLevel() != 1) {
    QDrag::cancel();
    return false;
  }
  return true;
}

void MainApplication::saveCookies()
{
  QString error;
  if (cookieJar_ && !cookieJar_->saveCookies(&error))
    qWarning().noquote() << "Could not save cookies:" << error;
}

void MainApplication::quitApplication()
{
  // Also cover dialogs opened by a queued callback during worker shutdown.
  if (!finishModalOperations()) {
    QTimer::singleShot(25, this, &MainApplication::quitApplication);
    return;
  }
  QElapsedTimer timer;
  timer.start();
#ifndef QT_NO_SESSIONMANAGER
  disconnect(this, &QGuiApplication::commitDataRequest, this, &MainApplication::commitData);
#endif
  delete mainWindow_;
  mainWindow_ = nullptr;
  Database::shutdown();
  const qint64 mainWindowMs = timer.restart();
  delete networkManager_;
  const qint64 netMs = timer.restart();
  saveCookies();
  delete cookieJar_;
  const qint64 cookiesMs = timer.restart();
  delete closingWidget_;
  const qint64 closingWidgetMs = timer.elapsed();
  const qint64 totalMs = mainWindowMs + netMs + cookiesMs + closingWidgetMs;
  qInfo().noquote() << QStringLiteral(
      "[perf] MainApplication::quitApplication: total=%1 ms (mainWindow+workers=%2, network=%3, cookies=%4, closingWidget=%5)")
      .arg(totalMs).arg(mainWindowMs).arg(netMs).arg(cookiesMs).arg(closingWidgetMs);

  if (!Settings::syncSettings())
    qWarning() << "Failed to synchronize settings on exit";
  quit();
}

void MainApplication::showClosingWidget()
{
  closingWidget_ = new QWidget(0, Qt::Dialog | Qt::WindowStaysOnTopHint | Qt::WindowCloseButtonHint);
  closingWidget_->setFocusPolicy(Qt::NoFocus);
  QVBoxLayout *layout = new QVBoxLayout(closingWidget_);
  layout->addWidget(new QLabel(tr("Saving data...")));
  closingWidget_->resize(150, 20);
  closingWidget_->show();
  if (QScreen *screen = QGuiApplication::primaryScreen()) {
    const QRect available = screen->availableGeometry();
    closingWidget_->move(available.x() + available.width() - closingWidget_->frameSize().width(),
                         available.y() + available.height() - closingWidget_->frameSize().height());
  }
  closingWidget_->setFixedSize(closingWidget_->size());
}

void MainApplication::reportDatabaseSaveFailure(const QString &error, bool canSkipCleanup)
{
  closingWidget_->hide();
  QString message = canSkipCleanup
      ? tr("Database cleanup could not start. You can retry or exit without running cleanup.")
      : tr("Shutdown could not finish safely. The application will remain open "
           "to preserve its database. Fix the problem and retry.");
  if (storeDBMemory_)
    message += tr(" You can also save a recovery copy to another location.");
  QMessageBox dialog(QMessageBox::Critical, tr("Database save failed"),
      message + "\n\n" + error, QMessageBox::NoButton, closingWidget_);
  QPushButton *retry = dialog.addButton(tr("Retry"), QMessageBox::AcceptRole);
  QPushButton *recover = storeDBMemory_
      ? dialog.addButton(tr("Save recovery copy..."), QMessageBox::ActionRole) : nullptr;
  QPushButton *skip = canSkipCleanup
      ? dialog.addButton(tr("Exit without cleanup"), QMessageBox::ActionRole) : nullptr;
  dialog.setDefaultButton(retry);
  if (skip) dialog.setEscapeButton(retry);
  dialog.exec();

  QString fileName;
  if (recover && dialog.clickedButton() == recover) {
    fileName = QFileDialog::getSaveFileName(closingWidget_, tr("Save recovery copy"),
        dbFileName() + ".recovery", tr("All files (*)"));
  }
  const bool skipCleanup = skip && dialog.clickedButton() == skip;
  if (!skipCleanup && dialog.clickedButton() != retry && fileName.isEmpty()) {
    // Dismissing either dialog must not release the only current database.
    QTimer::singleShot(0, this, [this, error, canSkipCleanup] {
      reportDatabaseSaveFailure(error, canSkipCleanup);
    });
    return;
  }

  closingWidget_->show();
  UpdateObject *updater = updateFeeds_->updateObject_;
  QMetaObject::invokeMethod(updater, [updater, fileName, skipCleanup] {
    updater->retryQuitApp(fileName, skipCleanup);
  }, Qt::QueuedConnection);
}

#ifndef QT_NO_SESSIONMANAGER
void MainApplication::commitData(QSessionManager &manager)
{
  if (!mainWindow_ || committingSession_) return;
  QScopedValueRollback<bool> committing(committingSession_, true);

  // While dialogs unwind, normal shutdown has not saved settings or handed
  // pending polls to the worker yet. A session commit still needs both.
  const bool saveSession = shutdownPhase_ != ShutdownPhase::Teardown;
  if (saveSession) {
    mainWindow_->saveSettings();
    mainWindow_->saveArticleLayout();
  }

  QString error;
  if (storeDBMemory_ || saveSession) {
    // Use the GUI connection. A queued save may run too late, and waiting
    // indefinitely for a worker that needs the GUI would deadlock logout.
    QElapsedTimer wait;
    wait.start();
    auto access = Database::tryAccess();
    while (!access && wait.elapsed() < 2000) {
      QThread::msleep(10);
      access = Database::tryAccess();
    }
    if (access) {
      auto db = QSqlDatabase::database(QSqlDatabase::defaultConnection, false);
      if (saveSession && updateFeeds_)
        updateFeeds_->updateObject_->flushPolls(db, error);
      if (storeDBMemory_) {
        QString copyError;
        if (!Database::sqliteDBMemFile(db, copyError)) {
          if (!error.isEmpty()) error += QLatin1Char('\n');
          error += copyError.isEmpty() ? tr("Could not save the in-memory database.") : copyError;
        }
      }
    } else {
      error = storeDBMemory_ ? tr("The in-memory database is busy and could not be saved.")
                             : tr("The database is busy and feed check times could not be saved.");
    }
  }

  saveCookies();
  if (!Settings::syncSettings()) {
    if (!error.isEmpty()) error += QLatin1Char('\n');
    error += tr("Could not save application settings.");
  }
  if (error.isEmpty()) return;

  qCritical().noquote() << "Session save failed:" << error;
  if (!manager.allowsErrorInteraction()) return;
  const auto answer = QMessageBox::critical(nullptr, tr("Session save failed"),
      tr("Recent changes may be lost. Cancel logout?") + QStringLiteral("\n\n") + error,
      QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
  if (answer == QMessageBox::Yes)
    manager.cancel();
  else
    manager.release();
}
#endif

bool MainApplication::isPortable() const
{
  return globals.isPortable_;
}

void MainApplication::beginShutdown()
{
  shutdownPhase_ = ShutdownPhase::ClosingDialogs;
  commandTimer_.stop();
  pendingCommands_.clear();
}

void MainApplication::beginTeardown()
{
  shutdownPhase_ = ShutdownPhase::Teardown;
}

bool MainApplication::isClosing() const
{
  return shutdownPhase_ != ShutdownPhase::Running;
}

bool MainApplication::isNoDebugOutput() const
{
  return globals.noDebugOutput_;
}

QString MainApplication::resourcesDir() const
{
  return globals.resourcesDir_;
}

QString MainApplication::dataDir() const
{
  return globals.dataDir_;
}

QString MainApplication::absolutePath(const QString &path) const
{
  if (path.isEmpty() || !isPortable() || QDir::isAbsolutePath(path)) return path;
  return dataDir() % "/" % path;
}

QString MainApplication::portablePath(const QString &path) const
{
  if (path.isEmpty() || !isPortable() || QDir::isRelativePath(path)) return path;

  // External files must keep pointing to their original location after a move.
  const QString relative = QDir(dataDir()).relativeFilePath(QDir::cleanPath(path));
  if (QDir::isAbsolutePath(relative) || relative == ".." || relative.startsWith("../"))
    return path;
  return relative;
}

QString MainApplication::dbFileName() const
{
  return dataDir() % ("/" + ProjectMetadata::database());
}

bool MainApplication::isSaveDataLastFeed() const
{
  return isSaveDataLastFeed_;
}

bool MainApplication::storeDBMemory() const
{
  return storeDBMemory_;
}

QList<ApplicationStyle> MainApplication::applicationStyles() const
{
  if (!startupStyles_.isEmpty()) return startupStyles_;
  return ApplicationStyles::available(
      QDir(resourcesDir()).filePath(ProjectMetadata::styles()));
}

void MainApplication::applyApplicationStyle(const QString &id)
{
  QElapsedTimer timer;
  timer.start();
  const QString wantedId = id.isEmpty() ? ApplicationStyles::automaticId() : id;
  ApplicationStyle selected = ApplicationStyles::automaticDefault();
  bool found = false;
  for (const ApplicationStyle &style : applicationStyles()) {
    if (style.id == wantedId) { selected = style; found = true; break; }
  }
  if (!found)
    qWarning() << "Application style unavailable; using System:" << wantedId;

  const bool wasSystem = applicationStyle_.followsSystem();
  // The caller already refreshes the views after an explicit theme switch.
  QScopedValueRollback<bool> blockRefresh(systemThemeRefreshPending_, true);
  applicationStyle_ = selected;
  const qint64 discoveryNs = timer.nsecsElapsed();
  // Remove the previous QSS before changing styles/palettes so stale selectors
  // cannot participate while Qt repolishes widgets for the new theme.
  setStyleSheet(QString());
  const qint64 clearEndNs = timer.nsecsElapsed();

  if (selected.followsSystem()) {
    if (!wasSystem) {
      // Restore the native style before resolving colors against the current
      // platform theme, which may have changed while Fusion was active.
      if (QStyle *platformStyle = QStyleFactory::create(systemStyleName_))
        setStyle(platformStyle);
      else
        qWarning() << "Unable to restore platform style:" << systemStyleName_;
      setPalette(QPalette()); // No explicit roles, so future OS changes apply too.
    }
  } else {
    // Native styles can use OS theme state for subcontrols (checkbox borders,
    // button faces, menus, etc.) even after an application palette is set.
    // Fusion is palette-driven, so fixed themes remain independent of the OS.
    if (style()->objectName().compare(QStringLiteral("fusion"), Qt::CaseInsensitive) != 0) {
      if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion")))
        setStyle(fusion);
      else
        qWarning() << "Unable to create Fusion style for fixed application theme";
    }
    setPalette(ApplicationStyles::palette(selected, style()->standardPalette()));
  }
  const qint64 paletteEndNs = timer.nsecsElapsed();

  const QString sheet = AppIcon::styleSheet(ApplicationStyles::styleSheet(selected, palette()));
  const qint64 sheetEndNs = timer.nsecsElapsed();
  setStyleSheet(sheet);
  applyInterfaceFont();
  const qint64 applyEndNs = timer.nsecsElapsed();
  Settings().setValue("Settings/theme", selected.id);
  const qint64 totalNs = timer.nsecsElapsed();

  qInfo() << "Applied application QSS:" << selected.fileName;
  qInfo().noquote() << QStringLiteral(
      "[perf] MainApplication::applyApplicationStyle(%1): total=%2 ms "
      "(discovery=%3, clearQss=%4, style+palette=%5, buildQss=%6, setStyleSheet=%7, setThemeKey=%8)")
      .arg(selected.id).arg(styleMsText(totalNs)).arg(styleMsText(discoveryNs))
      .arg(styleMsText(clearEndNs - discoveryNs)).arg(styleMsText(paletteEndNs - clearEndNs))
      .arg(styleMsText(sheetEndNs - paletteEndNs)).arg(styleMsText(applyEndNs - sheetEndNs))
      .arg(styleMsText(totalNs - applyEndNs));
}

void MainApplication::setInterfaceFont(const QFont &selected)
{
  if (FontStyle::matches(selected, QApplication::font())) return;

  Settings settings("InterfaceFont");
  const bool reset = FontStyle::matches(selected, systemFont_);
  if (reset) {
    settings.remove("family");
    settings.remove("size");
    settings.remove("style");
  } else {
    settings.setValue("family", selected.family());
    settings.setValue("size", selected.pointSizeF());
    settings.setValue("style", FontStyle::attributes(selected));
  }
  applyInterfaceFont(reset);
}

void MainApplication::applyInterfaceFont(bool reset)
{
  Settings settings("InterfaceFont");
  const QString family = settings.value("family").toString();
  const qreal size = settings.value("size").toDouble();
  QFont font = systemFont_;
  if (!reset) {
    if (family.isEmpty() || size <= 0) return;
    font.setFamily(family);
    font.setPointSizeF(size);
    FontStyle::apply(font, settings.value("style").toStringList());
  }
  // A style change can restore platform fonts for menus and headers.
  QApplication::setFont(font);
  if (!styleSheet().isEmpty()) setStyleSheet(styleSheet());
}

void MainApplication::setStyleApplication()
{
  Settings settings("Settings");
  QString id = settings.value("theme").toString();
  // Share discovery with theme application and the initial menu builds.
  // Once the main window exists, menu openings should see edits on disk.
  QElapsedTimer timer;
  timer.start();
  startupStyles_ = applicationStyles();
  qInfo().noquote() << QStringLiteral("[perf] MainApplication::startupThemeDiscovery: total=%1 ms")
      .arg(styleMsText(timer.nsecsElapsed()));
  if (!settings.contains("theme")) {
    for (const ApplicationStyle &style : std::as_const(startupStyles_)) {
      if (style.isDefault) { id = style.id; break; }
    }
  }
  applyApplicationStyle(id);
}

LanguageCatalog MainApplication::languageCatalog() const
{
  return LanguageCatalog(resourcesDir() + ("/" + ProjectMetadata::translations()), dataDir() + ("/" + ProjectMetadata::translations()));
}

void MainApplication::setTranslateApplication()
{
  if (!translator_)
    translator_ = new QTranslator(this);
  removeTranslator(translator_);
  QString translationFile;
  if (langFileName_ != QLatin1String("en")) {
    const LanguageCatalog catalog = languageCatalog();
    if (langFileName_.isEmpty())
      langFileName_ = catalog.defaultLanguage(QLocale::system().uiLanguages());
    translationFile = catalog.translationFile(langFileName_);
  }
  if (!translationFile.isEmpty() && translator_->load(translationFile) &&
      translator_->filePath() == translationFile) {
    installTranslator(translator_);
  } else {
    langFileName_ = QStringLiteral("en");
  }

  if (!qt_translator_)
    qt_translator_ = new QTranslator(this);
  removeTranslator(qt_translator_);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  const QString qtTranslationsDir = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#else
  const QString qtTranslationsDir = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#endif
  QStringList directories{dataDir() + ("/" + ProjectMetadata::translations()), resourcesDir() + ("/" + ProjectMetadata::translations()),
                          resourcesDir() + ("/" + ProjectMetadata::qtTranslations()), qtTranslationsDir};
  directories.removeDuplicates();
  if (langFileName_ != QLatin1String("en")) {
    bool loaded = false;
    for (const QString &directory : directories) {
      // windeployqt may merge Qt module catalogs into qt_<locale>.qm.
      if (qt_translator_->load("qtbase_" + langFileName_, directory) ||
          qt_translator_->load("qt_" + langFileName_, directory)) {
        installTranslator(qt_translator_);
        loaded = true;
        if (LogFile::consoleLoggingEnabled())
          qDebug() << "[translations] Loaded Qt catalog:" << qt_translator_->filePath();
        break;
      }
    }
    if (!loaded && LogFile::consoleLoggingEnabled())
      qWarning() << "[translations] Cannot load Qt catalog for" << langFileName_
                 << "(qtbase_<locale>.qm or qt_<locale>.qm); searched:" << directories;
  }
}

void MainApplication::showSplashScreen()
{
  Settings settings;
  int versionDB = settings.value("VersionDB", "1").toInt();
  if ((versionDB != Database::version()) && QFile::exists(settings.fileName()))
    showSplashScreen_ = true;

  if (showSplashScreen_) {
    QElapsedTimer timer;
    timer.start();
    splashScreen_ = new SplashScreen();
    const qint64 constructNs = timer.nsecsElapsed();
    splashScreen_->show();
    const qint64 showEndNs = timer.nsecsElapsed();
    processEvents();
    const qint64 eventsEndNs = timer.nsecsElapsed();
    if ((versionDB != Database::version()) && QFile::exists(settings.fileName())) {
      splashScreen_->showStatus(QString("Converting database to version %1...").arg(Database::version()));
    }
    const qint64 totalNs = timer.nsecsElapsed();
    qInfo().noquote() << QStringLiteral(
        "[perf] MainApplication::showSplashScreen: total=%1 ms "
        "(construct=%2, show=%3, processEvents=%4, conversionMessage=%5)")
        .arg(styleMsText(totalNs)).arg(styleMsText(constructNs))
        .arg(styleMsText(showEndNs - constructNs)).arg(styleMsText(eventsEndNs - showEndNs))
        .arg(styleMsText(totalNs - eventsEndNs));
  }
}

void MainApplication::closeSplashScreen()
{
  if (showSplashScreen_) {
    if (mainWindow_ && mainWindow_->isVisible()) {
      splashScreen_->finish(mainWindow_);
    } else {
      splashScreen_->close();
    }
    splashScreen_->deleteLater();
  }
}

void MainApplication::setProgressSplashScreen(int value)
{
  if (showSplashScreen_)
    splashScreen_->setProgress(value);
}

MainWindow *MainApplication::mainWindow()
{
  return mainWindow_;
}

NetworkManager *MainApplication::networkManager()
{
  if (!networkManager_) {
    Q_ASSERT(QThread::currentThread() == thread());
    networkManager_ = new NetworkManager(false, this);
  }
  return networkManager_;
}

CookieJar *MainApplication::cookieJar()
{
  if (!cookieJar_) {
    Q_ASSERT(QThread::currentThread() == thread());
    Settings settings;
    if (settings.contains("Settings/saveCookies"))
      settings.remove("Settings/saveCookies");
    cookieJar_ = new CookieJar(dataDir() + "/" + ProjectMetadata::cookies(), this);
  }
  return cookieJar_;
}

QString MainApplication::soundNotifyDefaultFile() const
{
  return globals.soundNotifyDir_ % "/notification.wav";
}

QString MainApplication::styleSheetNewsDefaultFile() const
{
  return QDir(resourcesDir()).filePath(ProjectMetadata::styles() + "/news.css");
}

UpdateFeeds *MainApplication::updateFeeds()
{
  return updateFeeds_;
}

void MainApplication::runUserFilter(int feedId, int filterId)
{
  emit signalRunUserFilter(feedId, filterId);
}

void MainApplication::sqlQueryExec(const QString &query)
{
  emit signalSqlQueryExec(query);
}

void MainApplication::proxyLoadSettings()
{
  Settings settings("networkProxy");
  networkProxy_.setType(static_cast<QNetworkProxy::ProxyType>(
                          settings.value("type", QNetworkProxy::DefaultProxy).toInt()));
  networkProxy_.setHostName(settings.value("hostName", "").toString());
  networkProxy_.setPort(    settings.value("port",     "").toUInt());
  networkProxy_.setUser(    settings.value("user",     "").toString());
  networkProxy_.setPassword(settings.value("password", "").toString());

  setProxy();
}

void MainApplication::proxySaveSettings(const QNetworkProxy &proxy)
{
  networkProxy_ = proxy;

  Settings settings("networkProxy");
  settings.setValue("type",     networkProxy_.type());
  settings.setValue("hostName", networkProxy_.hostName());
  settings.setValue("port",     networkProxy_.port());
  settings.setValue("user",     networkProxy_.user());
  settings.setValue("password", networkProxy_.password());

  setProxy();
}

void MainApplication::setProxy()
{

  if (QNetworkProxy::DefaultProxy == networkProxy_.type())
    QNetworkProxyFactory::setUseSystemConfiguration(true);
  else
    QNetworkProxy::setApplicationProxy(networkProxy_);
}

#ifdef NQRSS_ENABLE_DONATE_BUTTON
void MainApplication::openDonationPage(QWidget *parent)
{
  if (!openExternalUrl(QUrl(ProjectMetadata::donationUrl())))
    QMessageBox::warning(parent, tr("Donate"), tr("Could not open the Ko-fi donation page."));
}
#endif

bool MainApplication::openExternalUrl(const QUrl &url)
{
  if (!ArticleContent::isExternalLink(url)) return false;
  const int mode = AppSettings::externalBrowserOn.get();
  if (url.scheme() == QLatin1String("mailto") || (mode != 2 && mode != -1)) {
    qInfo() << "Opening" << LogFile::urlForLog(url)
            << (url.scheme() == QLatin1String("mailto")
                ? "using default email application (system URL handler)"
                : "using default web browser (system URL handler)");
    const bool opened = QDesktopServices::openUrl(url);
    if (!opened) qInfo() << "Failed to hand off" << LogFile::urlForLog(url);
    return opened;
  }

  const QString command = AppSettings::externalBrowser.get().trimmed();
  const QString link = QString::fromUtf8(url.toEncoded());
  bool started = false;
  if (!command.isEmpty()) {
#ifdef Q_OS_MAC
    // Preserve the legacy macOS application-name/application-bundle behavior.
    const QStringList arguments = QStringList() << "-a" << command << link;
    qInfo() << "Launching" << QStringLiteral("open") << "for" << LogFile::urlForLog(url);
    started = QProcess::startDetached(QStringLiteral("open"), arguments);
#else
    // Preserve command arguments without passing article URLs through a shell.
    // Also accept an unquoted executable path containing spaces.
    QStringList arguments = QFileInfo(command).isFile()
        ? QStringList(command) : QProcess::splitCommand(command);
    if (!arguments.isEmpty()) {
      const QString program = arguments.takeFirst();
      arguments.append(link);
      qInfo() << "Launching" << program << "for" << LogFile::urlForLog(url);
      started = QProcess::startDetached(program, arguments);
    }
#endif
  }
  if (!started) {
    qInfo() << "Failed to launch custom browser for" << LogFile::urlForLog(url);
    QMessageBox::warning(mainWindow_, tr("External Browser"),
                         tr("Could not start the configured browser. Check the custom browser setting in Article View."));
  }
  return started;
}
