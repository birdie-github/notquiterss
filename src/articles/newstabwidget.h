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
#ifndef NEWSTABWIDGET_H
#define NEWSTABWIDGET_H

#include <QtWidgets>
#include <QtSql>

#include "feeds/feedsproxymodel.h"
#include "feeds/feedsmodel.h"
#include "feeds/feedsview.h"
#include "findtext.h"
#include "widgets/lineedit.h"
#include "widgets/appicon.h"
#include "newsheader.h"
#include "newsmodel.h"
#include "newsview.h"
#include "articles/rendering/articleview.h"

class MainWindow;

#define TOP_POSITION    0
#define BOTTOM_POSITION 1
#define RIGHT_POSITION  2
#define LEFT_POSITION   3

#define RESIZESTEP 25   // News list/browser size step

class NewsTabWidget : public QWidget
{
  Q_OBJECT
public:
  enum TabType {
    TabTypeFeed,
    TabTypeUnread,
    TabTypeStar,
    TabTypeDel,
    TabTypeLabel,
    TabTypeDownloads = 6
  };

  enum RefreshNewspaper {
    RefreshAll,
    RefreshInsert,
    RefreshWithPos
  };

  explicit NewsTabWidget(QWidget *parent, TabType type, int feedId = -1, int feedParId = -1);

  bool supportsArticles() const { return type_ < TabTypeDownloads; }
  void disconnectObjects();

  void retranslateStrings();
  enum class SettingsMode { NewTab, ReuseTab, ActivateTab, ApplyOptions };
  void setSettings(SettingsMode mode = SettingsMode::NewTab);
  void refreshFeedDisplay(bool images);
  void refreshAppearance(bool reloadArticle = false);
  void setNewsLayout();
  void setBrowserPosition();
  void markNewsRead();
  void markAllNewsRead();
  void markNewsStar();
  void setLabelNews(int labelId);
  void deleteNews();
  void deleteAllNewsList();
  void restoreNews();
  void slotCopyLinkNews();
  void showLabelsMenu();

  bool openUrl(const QUrl &url);
  void openInExternalBrowserNews();

  void updateArticleView(QModelIndex index, bool preservePosition = false);
  void loadNewspaper(int refresh = RefreshAll);
  void hideArticleContent();
  QString getLinkNews(int row);
  QUrl articleUrl(int row) const;

  void reduceNewsList();
  void increaseNewsList();

  void applyPendingArticleSearch();
  int findUnreadNews(bool next, int start, int stop) const;

  const QString &tabTitle() const { return tabTitle_; }
  void setTextTab(const QString &text);
  void updateActionStates();
  void appendSearchFilter(QString &filterStr);

  void slotShareNews(QAction *action);

  /*! \brief Convert \a countString to unreadCount depending on \a type_
   * \param countString from categories tree
   * \return unreadCount for displaying in status
   */
  int getUnreadCount(QString countString);

  TabType type_;
  int feedId_;
  int feedParId_;
  int currentNewsIdOld;
  bool autoLoadImages_;
  int labelId_ = 0;
  QString feedFilterStr_ = QStringLiteral("feedId=-1");
  QString categoryFilterStr_;

  FindTextContent *findText_ = nullptr;

  NewsModel *newsModel_ = nullptr;
  NewsView *newsView_ = nullptr;
  NewsHeader *newsHeader_ = nullptr;
  QToolBar *newsToolBar_ = nullptr;
  QSplitter *newsTabWidgetSplitter_ = nullptr;

  QWidget *newsWidget_ = nullptr;
  ArticleView *articleView_ = nullptr;

  AppIcon::Label *newsIconTitle_;
  QMovie *newsIconMovie_;
  QLabel *newsTextTitle_;
  QWidget *newsTitleLabel_;
  QToolButton *closeButton_;

  QAction *separatorRAct_ = nullptr;

public slots:
  void setAutoLoadImages(bool apply = true);
  void slotNewsViewClicked(QModelIndex index);
  void slotNewsViewSelected(QModelIndex index, bool clicked=false);
  void slotNewsViewDoubleClicked(QModelIndex index);
  void slotNewsMiddleClicked(QModelIndex index);
  void slotNewsUpPressed(QModelIndex index=QModelIndex());
  void slotNewsDownPressed(QModelIndex index=QModelIndex());
  void slotNewsHomePressed(QModelIndex index=QModelIndex());
  void slotNewsEndPressed(QModelIndex index=QModelIndex());
  void slotNewsPageUpPressed(QModelIndex index=QModelIndex());
  void slotNewsPageDownPressed(QModelIndex index=QModelIndex());

signals:
  void signalSetTextTab(const QString &text, NewsTabWidget *widget);

private slots:
  void showContextMenuNews(const QPoint &pos);
  void slotSetItemRead(QModelIndex index, int read);
  void slotSetItemStar(QModelIndex index, int starred);
  void slotMarkReadTimeout();

  void slotLinkClicked(QUrl url);
  void slotLinkHovered(const QString &link);
  void slotLoadStarted();
  void slotLoadFinished(bool);
  void showArticleContextMenu(const QPoint &p);

  void slotTabClose();

  void slotFindText();
  void slotSelectFind();

  void slotNewslLabelClicked(QModelIndex index);

private:
  void resizeNewsList(int delta);
  void saveImageAs(const QUrl &url, const QByteArray &data);
  void updateSplitterOrientation();
  void applyPanelStyle();
  void reloadDisplayedArticle();
  struct CachedArticle {
    QString sanitizedAuthor;
    QString sanitizedContent;
    QSet<QUrl> allowedImages;
  };

  struct SelectedBatch {
    QVector<int> ids;
    QSet<int> feedIds;
  };

  SelectedBatch collectNewsBatch(const QList<QModelIndex> &indexes, bool checkDeleteProtection) const;
  bool isDeleteProtected(int row, int starredCol, int labelCol) const;
  [[nodiscard]] bool execBatchNewsUpdate(const QString &sqlPrefix, const QVector<int> &ids,
                                         const QVariantList &bindValues = {});
  void revertAndRefreshNewsModel();
  void notifyFeedsUpdated(const QSet<int> &feedIds);
  void refreshAfterRowRemoval(int previousRow);

  bool canApplyBulkAction() const;
  void updateEmptyState();
  QWidget *emptyState_ = nullptr;
  QLabel *emptyHeading_ = nullptr;
  QLabel *emptyMessage_ = nullptr;
  QPushButton *addFeedButton_ = nullptr;
  QPushButton *importFeedsButton_ = nullptr;

  void createNewsList();
  void createArticleWidget();
  int effectivePreloadPages() const;
  QString formatArticleDate(int row) const;
  void retryNewspaper(quint64 request, int refresh);
  quint64 renderRequest_ = 0;
  CachedArticle prepareCachedArticle(int row, int newsId, const QUrl &baseUrl,
                                     const QModelIndex &feedIndex,
                                     const QHash<int, QString> &bodies);
  QString getHtmlLabels(int row);
  void actionNewspaper(QUrl url);

  MainWindow *mainWindow_;
  QSqlDatabase db_;

  FeedsModel *feedsModel_;
  FeedsProxyModel *feedsProxyModel_;
  FeedsView *feedsView_;

  QWidget *webWidget_ = nullptr;
  QProgressBar *imageLoadProgress_ = nullptr;

  QTimer *markNewsReadTimer_ = nullptr;
  QTimer *articleSearchTimer_ = nullptr;
  int filteredOutNewsId_ = -1;

  QString tabTitle_;
  QString linkNewsString_;

  QWidget *newsPanelWidget_ = nullptr;

  QString newspaperHeadHtml_;
  QString newspaperHtml_;
  QString newspaperHtmlRtl_;
  QString htmlString_;
  QString htmlRtlString_;
  QString cssString_;
  QSet<int> newspaperFeeds_;
  QHash<int, CachedArticle> newspaperCache_;
  bool newspaperCacheAutoLoadImages_ = false;

};

#endif // NEWSTABWIDGET_H
