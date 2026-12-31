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
#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QtWidgets>
#include "preferences/shortcutregistry.h"
#include <QtSql>
#include <QElapsedTimer>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QSet>
#include <functional>
#include <QUrl>
#include <map>
#include <memory>
#include <optional>

#include "articles/categoriestreewidget.h"
#include "feeds/feedsmodel.h"
#include "articles/feedreadstate.h"
#include "feeds/feedsview.h"
#include "feeds/findfeed.h"
#include "articles/newsheader.h"
#include "articles/newsmodel.h"
#include "articles/newstabwidget.h"
#include "articles/newsview.h"
#include "notifications/notificationswidget.h"
#include "articles/tabbar.h"
#include "preferences/optionsdialog.h"
#include "app/updateappdialog.h"
#include "articles/rendering/articleview.h"
#include "feeds/update/parseobject.h"
#include "widgets/toolbutton.h"

#define TAB_WIDGET_PERMANENT 0

#define NEW_TAB_FOREGROUND 1
#define NEW_TAB_BACKGROUND 2

#define MAX_TAB_WIDTH 150

enum FeedReedType {
  FeedReadSwitchingFeed,
  FeedReadClosingTab,
  FeedReadPlaceToTray,
  FeedReadTypeCount,
  FeedReadSwitchingTab
};

class FeedPropertiesDialog;
class StatusBarController;
class TrayIconController;
class SoundPlayer;
class DownloadManager;

class MainWindow : public QMainWindow
{
  Q_OBJECT
public:
  explicit MainWindow(QWidget *parent = nullptr);
  ~MainWindow();
  void requestDefaultFeedIcons();
  bool shouldFetchDefaultFeeds() const { return hasNewDefaultFeeds_ && updateFeedsEnable_; }
  bool openArticleUrl(const QUrl &url);

  void loadSettings();
  void saveSettings();
  void saveArticleLayout() const;
  void updateNewsActionStates(bool hasSelection, bool hasNews, bool hasArticle);
  static const int kColorOptionCount = 23;
  // Component IDs stay stable regardless of the display order in Options.
  static const int kFontOptionCount = 5;
  static constexpr int kApplicationFont = kFontOptionCount;
  static const char *colorSettingKey(int row);
  static const char *fontFamilySettingKey(int row);
  static const char *fontSizeSettingKey(int row);
  void applyFeedViewStyle(QTreeView *view) const;
  void applyNewsViewStyle(NewsView *view, NewsModel *model) const;
  QString defaultColorForOption(int row) const;
  QFont fontForOption(int row) const;
  void setFontForOption(int row, const QFont &font);
  static QFont defaultFontForOption(int row, const QFont &base);

  bool showSplashScreen_;
  bool showTrayIcon_;
  bool startingTray_;
  bool isMinimizeToTray_;
  QSystemTrayIcon *trayIcon() const;
  void hideToTrayOrMinimize();

  enum class NotificationDeleteResult {
    Deleted,
    Protected,
    Failed,
  };

  void recountCategoryCounts();
  bool markReadInNotification(int feedId, int newsId, int read);
  bool isNewsDeleteProtected(int newsId) const;
  NotificationDeleteResult deleteNewsInNotification(int feedId, int newsId);

  void setToolBarStyle(const QString &styleStr);
  void setToolBarIconSize(QToolBar *toolbar, int iconSize);
  static void populateToolbarActions(QToolBar *toolbar, const QList<QAction *> &actions,
                                     const QString &spec);
  void popupToolbarMenu(QAction *action, QMenu *menu, bool includeNewsToolBar = true);
  void showToolbarContextMenu(QWidget *anchor, const QPoint &pos, QToolBar *toolbar);

  static QStringList nameLabels() {
    QStringList nameLabels;
    nameLabels << "Important" << "Work" << "Personal"
               << "To Do" << "Later" << "Fun";
    return nameLabels;
  }
  static QStringList trNameLabels() {
    QStringList trNameLabels;
    trNameLabels << tr("Important") << tr("Work") << tr("Personal")
                 << tr("To Do") << tr("Later") << tr("Fun");
    return trNameLabels;
  }

  QSqlDatabase db_;
  FeedsModel *feedsModel_;
  FeedsProxyModel *feedsProxyModel_;
  FeedsView *feedsView_;
  CategoriesTreeWidget *categoriesTree_;
  QStackedWidget *stackedWidget_;

  bool showFeedsTabPermanent_;

  NewsTabWidget *currentNewsTab;

  QAction *newsToolbarToggle_;
  QAction *categoriesPanelToggle_;
  QAction *statusBarToggle_;
  QAction *newsFilter_;
  QAction *openDescriptionNewsAct_;
  QAction *openInExternalBrowserAct_;
  QAction *markNewsRead_;
  QAction *markAllNewsRead_;
  QAction *markStarAct_;
  QAction *updateFeedAct_;
  QAction *deleteNewsAct_;
  QAction *deleteAllNewsAct_;
  QAction *newsKeyUpAct_;
  QAction *newsKeyDownAct_;
  QAction *newsKeyPageUpAct_;
  QAction *newsKeyPageDownAct_;
  QAction *prevUnreadNewsAct_;
  QAction *nextUnreadNewsAct_;
  QAction *autoLoadImagesToggle_;
  QAction *printAct_;
  QAction *printPreviewAct_;
  QAction *savePageAsAct_;
  QAction *restoreNewsAct_;
  QAction *restoreLastNewsAct_;
  QAction *newsLabelAction_;
  QAction *newsLabelMenuAction_;
  QAction *showLabelsMenuAct_;
  QAction *findTextAct_;
  QAction *openHomeFeedAct_;
  QAction *shareMenuAct_;
  QAction *copyLinkAct_;
  QAction *articlePageUpAct_;
  QAction *articlePageDownAct_;
  QAction *nextFolderAct_;
  QAction *prevFolderAct_;
  QAction *expandFolderAct_;
  QAction *closeTabAct_;
  QAction *closeOtherTabsAct_;
  QAction *closeAllTabsAct_;
  QAction *settingPageLabelsAct_;

  QActionGroup *newsFilterGroup_;
  QActionGroup *newsLabelGroup_;
  QActionGroup *shareGroup_;

  QMenu *newsLabelMenu_;
  QMenu *shareMenu_;
  QMenu *newsSortByMenu_;

  QString newsListFontFamily_;
  int newsListFontSize_;
  QString newsTitleFontFamily_;
  int newsTitleFontSize_;
  QString newsTextFontFamily_;
  int newsTextFontSize_;
  QString notificationFontFamily_;
  int notificationFontSize_;
  QString feedsListTextColor_;
  QString feedsListBackgroundColor_;
  QString focusedFeedTextColor_;
  QString focusedFeedBGColor_;
  QString newsListTextColor_;
  QString newsListBackgroundColor_;
  QString newNewsTextColor_;
  QString unreadNewsTextColor_;
  QString focusedNewsTextColor_;
  QString focusedNewsBGColor_;
  QString linkColor_;
  QString titleColor_;
  QString dateColor_;
  QString authorColor_;
  QString newsTextColor_;
  QString newsTitleBackgroundColor_;
  QString newsBackgroundColor_;
  QString alternatingRowColors_;
  QString notifierTextColor_;
  QString notifierBackgroundColor_;
  QSet<int> customColorRows_;
  QString formatDate_;
  QString formatTime_;

  bool markNewsReadOn_;
  bool markCurNewsRead_;
  int  markNewsReadTime_;
  bool markPrevNewsRead_;
  bool markReadSwitchingFeed_;
  bool markReadClosingTab_;
  bool markReadMinimize_;
  bool alternatingRowColorsNews_;
  bool simplifiedDateTime_;
  bool notDeleteStarred_;
  bool notDeleteLabeled_;
  bool markIdenticalNewsRead_;
  bool avoidOldNews_;
  QDate avoidedOldNewsDate_;

  bool autoLoadImages_;
  int preloadNewspaperPages_;

  QString downloadLocation_;
  int defaultZoomPages_;

  int newsLayout_;
  int browserPosition_;

  Qt::WindowStates oldState_ = Qt::WindowNoState;

  bool hideFeedsOpenTab_;
  bool showToggleFeedsTree_;
  bool defaultIconFeeds_;

  int screenNotify_;
  int positionNotify_;
  int transparencyNotify_;
  int countShowNewsNotify_;
  int widthTitleNewsNotify_;
  int timeShowNewsNotify_;
  bool showTitlesFeedsNotify_;
  bool showIconFeedNotify_;
  bool showButtonMarkAllNotify_;
  bool showButtonMarkReadNotify_;
  bool showButtonExBrowserNotify_;
  bool showButtonDeleteNotify_;
  bool closeNotify_;

public slots:
  void restoreFeedsOnStartUp();
  void addFeed();
  void addFeedFromUrl(const QString &url);
  void addFolder();
  void deleteItemFeedsTree();
  void slotImportFeeds();
  void slotImportFinished(bool updatesQueued);
  void slotExportFeeds();
  void slotFeedClicked(QModelIndex index);
  void setFeedsFilter(bool clicked = true);
  void slotGetFeed();
  void slotGetAllFeeds();
  void slotStopUpdate();
  void showProgressBar(int addToMaximum);
  void queueFeedProgress(int feedId, QString name);
  void setFeedProgressStage(int feedId, QString stage);
  void finishFeedProgress(int feedId);
  void showMessageStatusBar(QString message, int timeout = 0);
  void slotCountsStatusBar(int unreadCount, int allCount);
  void slotPlaySound(const QString &path);
  void slotAddColorList(int id, const QString &color);
  void showOptionDlg(int index = -1);
  void initOptionPage(int page);
  void slotPlaceToTray();
  void slotActivationTray(QSystemTrayIcon::ActivationReason reason);
  void slotTrayOpenNotifyTimer();
  void showWindows(bool trayClick = false);
  void quitApp();
  void myEmptyWorkingSet();
  void slotUpdateFeed(int feedId, bool changed, int newCount, bool finish);
  void slotFeedCountsUpdate(FeedCountStruct counts);
  void slotUpdateNews(int refresh);
  void slotUpdateStatus(int feedId, bool changed = true);
  void slotScheduledFeedsChecked();
  void setNewsFilter(QAction*, bool clicked = true);
  void finishNewsFilter(int feedId, quint64 request);
  void slotCloseTab(int index);
  void feedsModelReload(bool checkFilter = false);
  void setStatusFeed(int feedId, QString status);
  void slotPrint();
  void slotPrintPreview();

  void slotRecountCategoryCounts(CategoryCounts counts);
  void slotFeedsViewportUpdate();
  void slotRefreshNewsView(int nextUnread = -1);
  void slotIconFeedPreparing(QString feedUrl, QByteArray byteArray);
  void slotIconFeedUpdate(int feedId, QByteArray faviconData);
  void findText();
  void slotRefreshInfoTray(GlobalFeedStats stats);
  void updateGlobalStatusBar();
  void setTextTitle(const QString &text, NewsTabWidget *widget);

signals:
  void articleSettingsChanged(bool markIdenticalNewsRead, bool avoidOldNews, QDate avoidedOldNewsDate);
  void quitRequested();
  void signalQuitApp();
  void signalPlaceToTray();
  void signalGetScheduledFeeds(bool globalEnabled, int globalIntervalSeconds);
  void signalGetFeed(int feedId, QString feedUrl, QDateTime date, int auth, bool force);
  void signalGetAllFeeds();
  void signalGetAllFeedsStartup();
  void signalStopUpdate();
  void signalImportFeeds(const QString &xmlData, bool upgradeHttp);
  void faviconRequestUrl(QString urlString, QString feedUrl);
  void signalIconFeedReady(QString feedUrl, QByteArray faviconData);
  void signalRefreshInfoTray();
  void signalNextUpdate(bool finish);
  void signalRecountCategoryCounts();
  void prepareNewsFilter(int feedId, bool folder, quint64 request);
  void signalSetFeedRead(int readType, int feedId, int idException, QList<int> idNewsList,
                         bool markAllRead = false, int articleToMarkRead = 0);
  void signalUpdateStatus(int feedId, bool changed);
  void signalMarkAllFeedsRead();
  void signalMarkFeedRead(int id, bool isFolder, bool openFeed);
  void signalRefreshNewsView(int nextUnread);
  void signalSetFeedsFilter(bool clicked = false);
  void signalMarkAllFeedsOld();
  void signalMarkReadCategory(int type, int idLabel);

private slots:
  void showMainMenu();
  void slotVisibledFeedsWidget();
  void setFeedRead(int type, int feedId, FeedReedType feedReadType,
                   NewsTabWidget *widgetTab = nullptr, int idException = -1);
  void markFeedRead();

  void slotShowAboutDlg();

  void showContextMenuFeed(const QPoint & pos);
  void slotFeedsFilter();
  void slotNewsFilter();
  void slotGetFeedsTimer();
  void slotShowUpdateAppDlg();
  void showFeedPropertiesDlg();
  void slotFeedMenuShow();
  void showNewsFiltersDlg(bool newFilter = false);
  void showFilterRulesDlg();
  void slotUpdateAppCheck();
  void slotNewVersion(const QString &newVersion);
  void slotFeedUpPressed();
  void slotFeedDownPressed();
  void slotFeedHomePressed();
  void slotFeedEndPressed();
  void slotFeedPageUpPressed();
  void slotFeedPageDownPressed();
  void slotFeedPrevious();
  void slotFeedNext();
  void setStyleApp(QAction*);
  void rebuildStyleMenu();
  void applyThemeColors(bool clearOverrides);
  void setThemeColorDefaults();
  QString colorValueForOption(int row) const;
  void setColorValueForOption(int row, const QString &value);
  void refreshApplicationAppearance();
  void slotSwitchFocus();
  void slotSwitchPrevFocus();
  void slotOpenFeedNewTab();
  void slotOpenCategoryNewTab();
  void slotTabCurrentChanged(int index);
  void slotTabMoved(int fromIndex, int toIndex);
  void feedsColumnVisible(QAction *action);
  void setNewsLayout(QAction *action);
  void setNewsLayout();
  void setBrowserPosition(QAction *action);
  void slotOpenSelectedArticle();

  void slotNewsUpPressed();
  void slotNewsDownPressed();
  void slotNewsPageUpPressed();
  void slotNewsPageDownPressed();
  void markNewsRead();
  void markAllNewsRead();
  void markNewsStar();
  void deleteNews();
  void deleteAllNewsList();
  void restoreNews();
  void openInExternalBrowserNews();
  void slotCopyLinkNews();
  void slotShowLabelsMenu();
  void slotArticlePageUp();
  void slotArticlePageDown();

  void showNotification(bool bShowRecentNews=false);
  void dismissNotification();
  void queueNotification(int feedId, int newCount);
  void slotOpenNew(int feedId, int newsId);
  void slotMarkAllReadNewsInNotification();

  void slotFindFeeds(QString);
  void slotSelectFind();
  void findFeedVisible(bool visible);

  void browserZoom(QAction*);
  void slotReportProblem();

  void slotSavePageAs();

  void setFullScreen();
  void setStayOnTop();
#ifdef HAVE_X11
  void setAllWorkspaces();
#endif
  void showMenuBar();

  void slotMoveIndex(const QModelIndex &indexWhere, FeedMove::Position position);


  void slotCategoriesClicked(QTreeWidgetItem *item, int, bool createTab = false);
  void clearDeleted();
  void slotMarkReadCategory(QTreeWidgetItem *item);
  void showNewsCategoriesTree();
  void feedsSplitterMoved(int pos, int);

  void setLabelNews(QAction *action);
  void setDefaultLabelNews();
  void getLabelNews();


  void lockMainToolbar(bool lock);
  void hideMainToolbar();

  void reduceNewsList();
  void increaseNewsList();

  void restoreLastNews();

  void nextUnreadNews();
  void prevUnreadNews();

  void slotIndentationFeedsTree();

  void customizeMainToolbar();
  void showCustomizeToolbarDlg(QAction *action);

  void slotShareNews(QAction *action);
  void showMenuShareNews();

  void slotOpenHomeFeed();

  void showNewsMenu();
  void showNewsSortByMenu();
  void setNewsSortByColumn();

  void slotNextFolder();
  void slotPrevFolder();
  void slotExpandFolder();

  void showDownloadManager(bool activate = true);
  void updateInfoDownloads(const QString &text);

  void cleanUp();

  void showSettingPageLabels();

  void createBackup();

private:
  friend class DatabaseBackup;
  friend class NewsHeader;
  friend class NewsTabWidget;

  struct ArticleLayout {
    QByteArray headerState; // Live layout, including automatic width adjustments.
    QByteArray savedHeaderState; // Only explicit column edits belong in the INI.
    QString columns;
    std::optional<int> sortBy;
    int sortOrder = Qt::DescendingOrder;
    QByteArray splitterState;
  };

  ArticleLayout articleLayout_;
  QByteArray trayGeometry_;
  void loadArticleLayout();
  void captureArticleLayout();
  void applyFeedsFilter(bool clicked, bool force);
  void updateFeedActionText();
  void updateSavePageActionText();
  QModelIndexList selectedFeedIndexes() const;
  void finishQuitApp();
  QTimer quitTimer_;
  QTimer returnFocusAfterLinkTimer_;

  enum class DeferredDatabaseUi { FeedSelection, TabSelection, FeedsReload, NewsRefresh, RefreshNewsView, FeedFilter, UnreadNavigation, NewsFilter,
                                  LabelsReload, NotificationFeedsReload, Notification, RecentNotification };
  void deferDatabaseUi(DeferredDatabaseUi operation, std::function<void()> retry);
  void retryDatabaseUi();
  QTimer databaseUiTimer_;
  QTimer updateNewsTimer_;
  std::map<DeferredDatabaseUi, std::function<void()>> deferredDatabaseUi_;

  void showBulkFeedSettings();
  QString updateScheduleDescription() const;
  QString imagePreloadDescription() const;
  void applyBulkFeedSettings(FeedPropertiesDialog *dialog);
  void processFeedQueue(const QString &url, int curFolderId, QStringList urls, int position);
  QString saveFolderProperties(FeedPropertiesDialog *dialog, int folderId);
  void refreshFeedSettings(const QList<int> &ids, bool columns, bool images, bool direction);
  bool bulkFeedSettingsConfirmed_ = false;
  void updateTrayToolTip();
  void updateTrayIconAppearance();
  void setStatusCounts(int unreadCount, int allCount);
  void updateCurrentTabStatusCounts(int updatedFeedId = -1);
  void closeEvent(QCloseEvent *event);
  bool eventFilter(QObject *obj, QEvent *event);
  void changeEvent(QEvent *event);

  void createFeedsWidget();
  void createNewsTab(int index);
  void createToolBarNull();
  void createActions();
  void createShortcut();
  void createMenu();
  void createToolBar();
  void createStatusBar();
  void applyPanelStyles();
  void applyCategoriesTreeStyle();
  void applyStatusBarStyle();
  bool canUseTray() const;
  void createTray();
  void createTabBarWidget();
  void createCentralWidget();
  void loadSettingsFeeds();
  void retranslateStrings();
  void refreshMenuIcons();
  void updateTrayWindowAction();
  void recountFeedCategories(const QList<int> &categoriesList);
  quint64 newsFilterRequest_ = 0;
  void applyNewsFilter(QAction *action, bool clicked);
  static QString labelFilter(int labelId);
  QString buildFeedNewsFilter(int feedId, const QAction *filterAction) const;
  // Values 0..3 are the user-configurable actions for ordinary feed opens.
  enum { OpenFirstUnread = 4, OpenLastUnread = 5 };
  void navigateUnread(bool next);
  void setCurrentTab(int index);
  void reusePermanentTab();
  void openFeed(QModelIndex index, std::optional<int> unreadAction);
  void openFeedById(int feedId, std::optional<int> openingAction);
  void showFeed(QModelIndex index, bool createTab, int openingAction);
  // Reading positions belong to this session and survive model reloads.
  QHash<int, int> lastFeedArticle_;
  QHash<int, int> lastLabelArticle_;
  void selectArticleOnOpen(NewsTabWidget *tab, int openingAction);
  void creatFeedTab(int feedId, int feedParId);
  void initUpdateFeeds();
  int globalFeedIntervalSeconds() const;
  void reloadLabels();
  void reloadNotificationFeeds();
  bool hasNewDefaultFeeds_ = false;

  int addTab(NewsTabWidget *widget);

  NewsModel *newsModel_;
#ifndef Q_OS_MAC
  QMenu *mainMenu_;
#endif
  ToolButton *mainMenuButton_;
  TabBar *tabBar_;
  QWidget *tabBarWidget_;
#ifdef NQRSS_ENABLE_DONATE_BUTTON
  QPushButton *donateButton_ = nullptr;
  QLabel *donationHeart_ = nullptr;
  void setDonateButtonHidden(bool hidden);
#endif
  QSplitter *mainSplitter_;
  QWidget *feedsPanel_;
  QFrame *feedsWidget_;
  QWidget *centralWidget_;

  ShortcutRegistry shortcutRegistry_;
  QString shareConfigurationMessage_;

  QAction *addAct_;
  QAction *addFeedAct_;
  QAction *addFeedTrayAct_;
  QAction *addFolderAct_;
  QAction *deleteFeedAct_;
  QAction *importFeedsAct_;
  QAction *exportFeedsAct_;
  QAction *mainToolbarToggle_;
  QAction *feedsToolbarToggle_;
  QAction *toolBarLockAct_;
  QAction *toolBarHideAct_;
  QAction *customizeMainToolbarAct_;
  QAction *customizeMainToolbarAct2_;
  QAction *customizeFeedsToolbarAct_;
  QAction *customizeNewsToolbarAct_;
  QAction *classicLayoutAct_;
  QAction *newspaperLayoutAct_;
  QAction *layoutToggle_;
  QAction *topBrowserPositionAct_;
  QAction *bottomBrowserPositionAct_;
  QAction *rightBrowserPositionAct_;
  QAction *leftBrowserPositionAct_;
  QAction *showCleanUpWizardAct_;
  QAction *showDownloadManagerAct_;
  QAction *setNewsFiltersAct_;
  QAction *bulkFeedSettingsAct_;
  QAction *websiteCookiesAct_;
  QAction *setFilterNewsAct_;
  QAction *optionsAct_;
  QAction *updateAllFeedsAct_;
  QAction *stopUpdateAct_;
  QAction *markAllFeedsRead_;
  QAction *indentationFeedsTreeAct_;
  QAction *collapseAllFoldersAct_;
  QAction *expandAllFoldersAct_;
  QAction *exitAct_;
  QAction *feedsFilter_;
  QAction *filterFeedsAll_;
  QAction *filterFeedsNew_;
  QAction *filterFeedsUnread_;
  QAction *filterFeedsStarred_;
  QAction *filterFeedsError_;
  QAction *hideDisabledFeeds_;

  QAction *filterNewsAll_;
  QAction *filterNewsNew_;
  QAction *filterNewsUnread_;
  QAction *filterNewsStar_;
  QAction *filterNewsNotStarred_;
  QAction *filterNewsUnreadStar_;
  QAction *filterNewsLastDay_;
  QAction *filterNewsLastWeek_;
  QAction *aboutAct_;
  QAction *updateAppAct_;
  QAction *reportProblemAct_;

  QAction *markFeedRead_;
  QAction *feedProperties_;
  QAction *showWindowAct_;
  QIcon trayHideIcon_;
  QIcon trayRestoreIcon_;
  QAction *feedKeyUpAct_;
  QAction *feedKeyDownAct_;
  QAction *switchFocusAct_;
  QAction *switchFocusPrevAct_;
  QAction *feedsWidgetVisibleAct_;
  QAction *openFeedNewTabAct_;
  QAction *placeToTrayAct_;

  QAction *zoomInAct_;
  QAction *zoomOutAct_;
  QAction *zoomTo100Act_;

  QActionGroup *customizeToolbarGroup_;
  QActionGroup *layoutGroup_;
  QActionGroup *styleGroup_;
  QActionGroup *browserPositionGroup_;
  QActionGroup *feedsFilterGroup_;
  QActionGroup *browserZoomGroup_;
  QActionGroup *newsSortByColumnGroup_;
  QActionGroup *newsSortOrderGroup_;

  QAction *feedsFilterAction_; //!< Filter name storage, needed to enable last used filter
  QAction *newsFilterAction_;  //!< Filter name storege, needed to enable last used filter
  QString mainNewsFilter_;

  QAction *showUnreadCount_;
  QAction *showUndeleteCount_;
  QAction *showLastUpdated_;
  QActionGroup *feedsColumnsGroup_;

  QAction *findFeedAct_;
  QAction *fullScreenAct_;
  QAction *stayOnTopAct_;
#ifdef HAVE_X11
  QAction *allWorkspacesAct_;
#endif

  QAction *nextTabAct_;
  QAction *prevTabAct_;

  QAction *reduceNewsListAct_;
  QAction *increaseNewsListAct_;

  QAction *createBackupAct_;
  QAction *showMenuBarAct_;

  QMenu *fileMenu_;
  QMenu *newMenu_;
  QMenu *viewMenu_;
  QMenu *toolbarsMenu_;
  QMenu *customizeToolbarMenu_;
  QMenu *layoutMenu_;
  QMenu *styleMenu_;
  QMenu *browserPositionMenu_;
  QMenu *feedMenu_;
  QMenu *newsMenu_;
  QMenu *browserMenu_;
  QMenu *toolsMenu_;
  QMenu *helpMenu_;
  QMenu *feedsFilterMenu_;
  QMenu *newsFilterMenu_;
  QMenu *feedsColumnsMenu_;
  QMenu *browserZoomMenu_;

  QToolBar *mainToolbar_;
  QToolBar *feedsToolBar_;

  NewsView *newsView_;

  StatusBarController *statusBarController_;
  TrayIconController *trayIconController_ = nullptr;
  int statusUnreadCount_ = 0;
  int statusAllCount_ = 0;
  GlobalFeedStats globalStats_;

  QPushButton *pushButtonNull_;

  QTimer *updateFeedsTimer_ = nullptr;
  static constexpr int updateScheduleGraceMs_ = 60000;
  QElapsedTimer updateScheduleClock_;
  qint64 lastScheduleTickMs_ = 0;
  bool resumeGracePending_ = false;
  bool scheduledUpdatePending_ = false;
  bool updateFeedsEnable_;
  int  updateFeedsInterval_;
  int  updateFeedsIntervalType_;

  bool minimizingTray_;
  bool closingTray_;
  bool singleClickTray_;
  bool clearStatusNew_;
  bool emptyWorking_;
  int trayIconStyle_ = 0;
  int behaviorIconTray_;

  int openingFeedAction_;
  bool openArticleOnFeedSelection_;

  SoundPlayer *soundPlayer_;
  DownloadManager *const downloadManager_;

  bool soundNewNews_;
  QString soundNotifyPath_;
  bool showNotifyOn_;
  bool fullscreenModeNotify_;
  bool showNotifyInactiveApp_;
  bool onlySelectedFeeds_;
  QList<int> idFeedsNotifyList_;

  UpdateAppDialog *updateAppDialog_;

  bool cleanupOnShutdown_;
  int maxDayCleanUp_;
  int maxNewsCleanUp_;
  bool dayCleanUpOn_;
  bool newsCleanUpOn_;
  bool readCleanUp_;
  bool neverUnreadCleanUp_;
  bool neverStarCleanUp_;
  bool neverLabelCleanUp_;
  bool cleanUpDeleted_;
  bool optimizeDB_;

  struct NewNewsData
  {
    void add(int feedId, int count);
    QList<int> idFeedList_;
    QList<int> cntNewsList_;
  };

  NewNewsData newNews;
  NewNewsData recentNews;

  QList<int> idColorList_;
  QStringList colorList_;

  QTimer timerTrayOpenNotify;

  bool reopenFeedStartup_;
  bool openNewTabNextToActive_;

  // Keep the popup independent of the main window's minimized/tray state.
  std::unique_ptr<NotificationWidget> notificationWidget;
  bool feedUpdateActive_ = false;
  bool soundOnlyPending_ = false;

  FindFeed *findFeeds_;
  QWidget *findFeedsWidget_;
  std::optional<int> feedSearchSelection_; // No search, or a feed ID (0 for no selection).

  int feedIdOld_;


  QWidget *categoriesPanel_;
  QLabel *categoriesLabel_;
  ToolButton *showCategoriesButton_;
  QWidget *categoriesWidget_;
  QSplitter *feedsSplitter_;
  QByteArray feedsWidgetSplitterState_;

  qint64 activationStateChangedTime_ = 0;

  bool isStartImportFeed_;

  bool recountCategoryCountsOn_;
  bool recountCategoryCountsPending_ = false;

  OptionsDialog *optionsDialog_;

  struct SettingBindings;
  struct UiBindings;
  struct ThemeBindings;
  QString customColor(QString MainWindow::*member) const;

};

#endif // MAINWINDOW_H
