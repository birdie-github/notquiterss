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
#ifndef MAINAPPLICATION_H
#define MAINAPPLICATION_H

#define mainApp MainApplication::getInstance()

#include "preferences/languagecatalog.h"
#include "preferences/applicationstyle.h"
#include <QtWidgets>
#include <qtsingleapplication.h>
#include <QLocale>
#include <QLibraryInfo>
#include <QNetworkProxy>

#include "network/cookiejar.h"
#include "mainwindow/mainwindow.h"

class NetworkManager;
class SplashScreen;
class UpdateFeeds;

class MainApplication : public QtSingleApplication
{
  Q_OBJECT
public:
  explicit MainApplication(int &argc, char** argv);
  ~MainApplication();
  int startupExitCode() const { return startupExitCode_; }

  static MainApplication *getInstance();

  bool isPortable() const;
  void beginShutdown();
  void beginTeardown();
  bool finishModalOperations();
  bool isClosing() const;
  bool isNoDebugOutput() const;
  void showClosingWidget();
  void reportDatabaseSaveFailure(const QString &error, bool canSkipCleanup);

  QString resourcesDir() const;
  QString dataDir() const;
  QString absolutePath(const QString &path) const;
  QString portablePath(const QString &path) const;
  QString dbFileName() const;
  QString soundNotifyDefaultFile() const;
  QString styleSheetNewsDefaultFile() const;

  bool storeDBMemory() const;
  bool dbFileExists() const { return dbFileExists_; }
  bool isSaveDataLastFeed() const;
  void sqlQueryExec(const QString &query);

  MainWindow *mainWindow();
  NetworkManager *networkManager();
  CookieJar *cookieJar();
  UpdateFeeds *updateFeeds();
  void runUserFilter(int feedId, int filterId);
  bool openExternalUrl(const QUrl &url);
#ifdef NQRSS_ENABLE_DONATE_BUTTON
  void openDonationPage(QWidget *parent);
#endif

  LanguageCatalog languageCatalog() const;
  QList<ApplicationStyle> applicationStyles() const;
  const ApplicationStyle &applicationStyle() const { return applicationStyle_; }
  void applyApplicationStyle(const QString &id);
  QFont defaultInterfaceFont() const { return systemFont_; }
  void setInterfaceFont(const QFont &font);
  void setTranslateApplication();
  QString language() const { return langFileName_; }
  void setLanguage(const QString &lang) { langFileName_ = lang; }

  QNetworkProxy networkProxy() const { return networkProxy_; }
  void proxyLoadSettings();
  void proxySaveSettings(const QNetworkProxy &proxy);

public slots:
  void receiveMessage(const QString &message);
  void quitApplication();

signals:
  void systemThemeRefreshed();
  void signalRunUserFilter(int feedId, int filterId);
  void signalSqlQueryExec(const QString &query);

private:
#ifndef QT_NO_SESSIONMANAGER
  void commitData(QSessionManager &manager);
  bool committingSession_ = false;
#endif
  bool event(QEvent *event) override;
  void scheduleSystemThemeRefresh();
  void dispatchCommands();
  QStringList pendingCommands_;
  QTimer commandTimer_;
  bool commandsReady_ = false;
  bool dispatchingCommands_ = false;

  void saveCookies();
  void createSettings();
  bool connectDatabase();
  bool confirmPrerelease();
  void setStyleApplication();
  void applyInterfaceFont(bool reset = false);
  void showSplashScreen();
  void closeSplashScreen();
  void setProgressSplashScreen(int value);

  void setProxy();

  enum class ShutdownPhase { Running, ClosingDialogs, Teardown };
  ShutdownPhase shutdownPhase_ = ShutdownPhase::Running;
  int startupExitCode_ = 0;

  bool storeDBMemory_ = false;
  bool dbFileExists_ = false;
  bool isSaveDataLastFeed_ = false;
  ApplicationStyle applicationStyle_;
  QList<ApplicationStyle> startupStyles_;
  QString systemStyleName_;
  QFont systemFont_;
  bool systemThemeRefreshPending_ = false;
  bool showSplashScreen_ = false;
  bool updateFeedsStartUp_ = false;

  QTranslator *translator_ = nullptr;
  QTranslator *qt_translator_ = nullptr;
  QString langFileName_;
  SplashScreen *splashScreen_ = nullptr;
  MainWindow *mainWindow_ = nullptr;
  NetworkManager *networkManager_ = nullptr;
  CookieJar *cookieJar_ = nullptr;
  UpdateFeeds *updateFeeds_ = nullptr;
  QWidget *closingWidget_ = nullptr;

  QNetworkProxy networkProxy_;

};

#endif // MAINAPPLICATION_H
