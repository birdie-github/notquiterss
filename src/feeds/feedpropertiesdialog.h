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
#ifndef FEEDPROPERTIESDIALOG_H
#define FEEDPROPERTIESDIALOG_H

#include "widgets/dialog.h"
#include "feedbulksettings.h"
#include "widgets/lineedit.h"
#include "widgets/toolbutton.h"

namespace LanguageFonts { class FeedBox; }

//! Feed properties structure
typedef struct {
  //! General properties
  struct general{
    QString text; //!< Text field from feed-xml
    QString title; //!< Title field from feed-xml
    QString url; //!< URL field from feed-xml
    QString homepage; //!< Homepage field from feed-xml
    QByteArray image;
    bool disableUpdate;
    bool useGlobalUpdate; //!< Inherit the global periodic update schedule
    QString globalUpdateDescription;
    bool updateEnable; //!< Flag enabling a custom periodic schedule
    int updateInterval; //!< Update interval
    int intervalType; //!< Update interval type (sec, min, day)
    int displayOnStartup; //!< Flag to display feed on startup in sepatare tab
    bool starred; //!< Starred feed (favourite)
    bool duplicateNewsMode; //!< Automatically delete news duplicates
    bool avoidedOldSingleNewsDateOn; //!< Avoid adding news before this date into the database
    bool addSingleNewsAnyDateOn; //!< Add news with any date into the database
    QDate globalPublicationCutoff; //!< Invalid when the global restriction is off
    QDate avoidedOldSingleNewsDate; //!< Date to avoid
  } general;

  //! Autthentication properties
  struct authentication{
    bool on;        //!< Enabling flag
    QString user;   //!< Username
    QString pass;   //!< User password
  } authentication;

  //! Display properties
  struct display {
    int displayEmbeddedImages; //!< Display embedded images
    bool useGlobalPreload; //!< Inherit global newspaper image preloading setting
    QString globalPreloadDescription;
    int preloadPages; //!< Preload pages in newspaper mode (0-10)
    QStringList configuredLanguages;
    QString detectedLanguage;
    QString languageOverride;
    int layoutDirection; //!< LTR or RTL layout
  } display;

  //! Columns properties
  struct column {
    QList<int> columns; //!< Indexes list of columns to display
    int sortBy; //!< Index of column to sort by
    int sortType; //!< Type of sort (ascending|descending - 0|1)
    QList<int> indexList; //!< Indexes list of all columns
    QStringList nameList; //!< Names list of all columns
  } column;

  //! Columns default properties
  struct columnDefault {
    QList<int> columns; //!< List of column to display
    int sortBy; //!< Name of column to sort by
    int sortType; //!< Type of sort (ascending|descending)
  } columnDefault;

  //! Status properties
  struct status {
    QString feedStatus; //!< Feed status
    QString description; //!< Feed description
    QDateTime createdTime; //!< Time when feed created
    int undeleteCount; //!< Number of all news
    int newCount; //!< Number of new news
    int unreadCount; //!< Number of unread news
    int feedsCount; //!< Number of feeds
  } status;

} FEED_PROPERTIES;

//! Feed properties dialog
class FeedPropertiesDialog : public Dialog
{
  Q_OBJECT
public:
  explicit FeedPropertiesDialog(bool isFeed, QWidget *parent, bool bulk = false);

  FeedBulkSettings::Columns columnSettings() const;
  FeedBulkSettings::Changes bulkChanges();
  bool loadBulkTargets(QSqlDatabase db, bool defaultIcons, QString &error);
  QList<int> bulkFeedIds() const;
  QString bulkActionName() const;
  void bulkApplySucceeded(int count);

  FEED_PROPERTIES getFeedProperties(); //!< Get feed properties from dialog
  void setFeedProperties(FEED_PROPERTIES properties); //!< Set feed properties into dialog
  void setUpdateStatus(const QDateTime &lastSuccess, const QDateTime &lastAttempt,
                       const QString &nextCheck);
  void setFolderDisabledCounts(int total, int disabled);
  bool folderDisableChanged() const;
  void startFaviconUpdate(int totalFeeds);
  void appendFaviconLog(const QString &text, bool newLine = true);
  void updateFaviconStatusText(const QString &text, bool finalizeStatus = false);
  enum class FaviconLogResult { Updated, Failed };
  void colorFaviconLogLine(FaviconLogResult result);
  void advanceFaviconProgress(int current, int total);
  void finishFaviconUpdate(const QString &summary);
  void updateBulkTargetIcon(int feedId, const QByteArray &faviconData, bool defaultIcons);
  void uncheckBulkTarget(int feedId);

public slots:
  void slotFaviconUpdate(const QString &feedUrl, const QByteArray &faviconData);
  void cancelFaviconUpdateForShutdown();
  virtual void reject();

signals:
  void applyRequested();
  void startFaviconUpdateRequested();
  void cancelFaviconUpdateRequested();
  void signalLoadIcon(const QString &urlString, const QString &feedUrl);

protected:
  virtual void showEvent(QShowEvent *);
  virtual void closeEvent(QCloseEvent *event);

private slots:
  void setDefaultTitle();
  void loadDefaultIcon();
  void selectIcon();
  void showMenuAddButton();
  void addColumn(QAction *action);
  void defaultColumns();

private:
  QTabWidget *tabWidget;

  // Tab "General"
  LineEdit *editURL; //!< Feed URL
  LineEdit *editTitle; //!< Feed title
  QLabel *labelHomepage; //!< Link to feed's homepage
  QToolButton *selectIconButton_;
  QCheckBox *disableUpdate_;
  QLabel *folderDisabledCount_ = nullptr;
  bool folderInitiallyDisabled_ = false;
  QRadioButton *useGlobalUpdate_;
  QRadioButton *updateEnable_;
  QRadioButton *noScheduledUpdates_;
  QSpinBox *updateInterval_;
  QComboBox *updateIntervalType_;
  QCheckBox *displayOnStartup;
  QCheckBox *starredOn_;
  QCheckBox *duplicateNewsMode_;
  QRadioButton *anyPublicationDate_;
  QRadioButton *useGlobalPublicationDate_;
  QRadioButton *usePublicationCutoff_;
  QDateEdit *publicationCutoff_;

  QWidget *createGeneralTab();
  QGroupBox *createUpdateSchedule();
  QWidget *createImageEditor();
  QGroupBox *createImagePreloadEditor();
  QWidget *createTextEditor();
  QWidget *createFaviconUpdateEditor();

  // Tab "Display"
  QComboBox *imagePolicy_;
  QGroupBox *imagePreloadGroup_;
  QRadioButton *useGlobalPreload_;
  QRadioButton *customPreload_;
  QSpinBox *preloadPages_;
  LanguageFonts::FeedBox *languageBox_ = nullptr;
  QComboBox *textDirection_;

  QWidget *createDisplayTab();

  // Tab "Columns"
  QTreeWidget *columnsTree_;
  QComboBox *sortByColumnBox_;
  QComboBox *sortOrderBox_;

  QMenu *addButtonMenu_;

  QPushButton *addButton_;
  QWidget *createColumnsTab();

  // Tab "Authentication"
  QGroupBox *authentication_;
  LineEdit *user_;
  LineEdit *pass_;
  QWidget *createAuthenticationTab();

  // Tab "Status"
  QLabel *statusFeed_;
  QTextEdit *descriptionText_;
  QLabel *createdFeed_;
  QLabel *lastUpdateFeed_;
  QLabel *lastAttemptFeed_;
  QLabel *nextCheckFeed_;
  QLabel *newsCount_;
  QLabel *feedsCount_;
  QWidget *createStatusTab();

  FEED_PROPERTIES feedProperties;

  bool isFeed_;
  bool bulk_;
  bool initialized_ = false;
  bool faviconUpdateRunning_ = false;
  QLabel *bulkScope_ = nullptr;
  QLabel *bulkResult_ = nullptr;
  QComboBox *bulkAction_ = nullptr;
  QComboBox *bulkState_ = nullptr;
  QTreeWidget *bulkTargets_ = nullptr;
  QPushButton *faviconActionButton_ = nullptr;
  QProgressBar *faviconProgress_ = nullptr;
  QPlainTextEdit *faviconLog_ = nullptr;
  int faviconStatusPos_ = -1;
  QList<QWidget *> bulkEditors_;
  void updateBulkApplyButton();

};

#endif // FEEDPROPERTIESDIALOG_H
