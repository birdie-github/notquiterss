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
#include "feeds/update/feeddate.h"
#include "widgets/appicon.h"
#include "common/tooltip.h"
#include "database/transaction.h"
#include "widgets/databaseui.h"
#include "database/database.h"
#include "common/common.h"
#include <utility>
#include "newstabwidget.h"

#include "app/mainapplication.h"
#include "downloads/downloadmanager.h"
#include "preferences/settings.h"
#include "sharing/shareservice.h"
#include "articles/cleanup/newsretention.h"
#include "articles/rendering/articlecontent.h"
#include <QBuffer>
#include <QDebug>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QMessageBox>
#include <QSaveFile>
#include <QElapsedTimer>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSqlError>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>

#if defined(Q_OS_WIN)
#include <qt_windows.h>
#endif

namespace {
void makeRtlAlignmentAbsolute(QTextDocument *document)
{
  for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
    QTextBlockFormat format = block.blockFormat();
    if (format.alignment() & Qt::AlignRight) {
      format.setAlignment(format.alignment() | Qt::AlignAbsolute);
      QTextCursor(block).setBlockFormat(format);
    }
  }
}

QString escapeHtmlAttr(const QString &value)
{
  return value.toHtmlEscaped().replace(QChar(39), QLatin1String("&#39;"));
}

QString formatAuthorLinks(QString authorName, const QString &authorEmail,
                          const QString &authorUri, bool parseInlineEmail)
{
  if (parseInlineEmail) {
    static const QRegularExpression emailRx(
        QStringLiteral("(^\\S+@\\S+\\.\\S+)"),
        QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = emailRx.match(authorName);
    if (match.hasMatch()) {
      authorName.replace(match.captured(1), QString(" <a href=\"mailto:%1\">%1</a>").arg(match.captured(1)));
    }
  }
  QString authorString = authorName;
  if (!authorEmail.isEmpty())
    authorString.append(QString(" <a href=\"mailto:%1\">e-mail</a>").arg(authorEmail));
  if (!authorUri.isEmpty())
    authorString.append(QString(" <a href=\"%1\">page</a>").arg(authorUri));
  return authorString;
}
}

NewsTabWidget::NewsTabWidget(QWidget *parent, TabType type, int feedId, int feedParId)
  : QWidget(parent)
  , type_(type)
  , feedId_(feedId)
  , feedParId_(feedParId)
  , currentNewsIdOld(-1)
  , autoLoadImages_(true)
{
  mainWindow_ = mainApp->mainWindow();
  db_ = QSqlDatabase::database();
  feedsView_ = mainWindow_->feedsView_;
  feedsModel_ = mainWindow_->feedsModel_;
  feedsProxyModel_ = mainWindow_->feedsProxyModel_;

  newsIconTitle_ = new AppIcon::Label();
  newsIconMovie_ = new QMovie(":/icons/article-loading-light", QByteArray(), this);
  newsIconTitle_->setMovie(newsIconMovie_);
  newsTextTitle_ = new QLabel();
  newsTextTitle_->setTextFormat(Qt::PlainText);
  newsTextTitle_->setObjectName("newsTextTitle_");

  closeButton_ = new QToolButton();
  closeButton_->setFixedSize(15, 15);
  closeButton_->setCursor(Qt::ArrowCursor);
  closeButton_->setStyleSheet(AppIcon::styleSheet(QStringLiteral(
        "QToolButton { background-color: transparent;"
        "border: none; padding: 0px;"
        "image: url(:/icons/close); }"
        "QToolButton:hover {"
        "image: url(:/icons/close-hover); }")));
  connect(closeButton_, &QAbstractButton::clicked, this, &NewsTabWidget::slotTabClose);

  QHBoxLayout *newsTitleLayout = new QHBoxLayout();
  // Layout margins use logical pixels; Qt applies the display scale factor.
  newsTitleLayout->setContentsMargins(4, 0, 4, 0);
  newsTitleLayout->setSpacing(0);
  newsTitleLayout->addWidget(newsIconTitle_);
  newsTitleLayout->addSpacing(3);
  newsTitleLayout->addWidget(newsTextTitle_, 1);
  newsTitleLayout->addWidget(closeButton_);

  newsTitleLabel_ = new QWidget();
  newsTitleLabel_->setObjectName("newsTitleLabel_");
  newsTitleLabel_->setMinimumHeight(16);
  newsTitleLabel_->setLayout(newsTitleLayout);
  newsTitleLabel_->setVisible(false);

  bool showCloseButtonTab = AppSettings::showCloseButtonTab.get();
  if (!showCloseButtonTab) {
    closeButton_->hide();
    newsTitleLabel_->setFixedWidth(MAX_TAB_WIDTH-15);
  } else {
    newsTitleLabel_->setFixedWidth(MAX_TAB_WIDTH);
  }

  if (supportsArticles()) {
    createNewsList();
    createArticleWidget();

    newsTabWidgetSplitter_ = new QSplitter(this);
    newsTabWidgetSplitter_->setObjectName("newsTabWidgetSplitter");

    if ((mainWindow_->browserPosition_ == TOP_POSITION) ||
        (mainWindow_->browserPosition_ == LEFT_POSITION)) {
      newsTabWidgetSplitter_->addWidget(webWidget_);
      newsTabWidgetSplitter_->addWidget(newsWidget_);
    } else {
      newsTabWidgetSplitter_->addWidget(newsWidget_);
      newsTabWidgetSplitter_->addWidget(webWidget_);
    }
  }

  QVBoxLayout *layout = new QVBoxLayout();
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  if (type_ == TabTypeDownloads)
    layout->addWidget(mainWindow_->downloadManager_);
  else
    layout->addWidget(newsTabWidgetSplitter_);
  setLayout(layout);

  if (type_ < TabTypeDownloads) {
    newsTabWidgetSplitter_->setHandleWidth(1);

    if ((mainWindow_->browserPosition_ == RIGHT_POSITION) ||
        (mainWindow_->browserPosition_ == LEFT_POSITION)) {
      newsTabWidgetSplitter_->setOrientation(Qt::Horizontal);
      newsTabWidgetSplitter_->setStyleSheet(
            QString("QSplitter::handle {background: qlineargradient("
                    "x1: 0, y1: 0, x2: 0, y2: 1,"
                    "stop: 0 %1, stop: 0.07 %2);}").
            arg(newsPanelWidget_->palette().window().color().name()).
            arg(qApp->palette().color(QPalette::Mid).name()));
    } else {
      newsTabWidgetSplitter_->setOrientation(Qt::Vertical);
      newsTabWidgetSplitter_->setStyleSheet(
            QString("QSplitter::handle {background: %1; margin-top: 1px; margin-bottom: 1px;}").
            arg(qApp->palette().color(QPalette::Mid).name()));
    }
  }

  connect(this, &NewsTabWidget::signalSetTextTab, mainWindow_, &MainWindow::setTextTitle);

  if (type_ < TabTypeDownloads) {
    connect(newsView_->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this](const QItemSelection &, const QItemSelection &) {
              updateActionStates();
            });
    connect(newsModel_, &QAbstractItemModel::modelReset,
            this, &NewsTabWidget::updateActionStates);
    connect(newsModel_, &QAbstractItemModel::rowsInserted,
            this, [this](const QModelIndex &, int, int) { updateActionStates(); });
    connect(newsModel_, &QAbstractItemModel::rowsRemoved,
            this, [this](const QModelIndex &, int, int) { updateActionStates(); });
    connect(articleView_, &ArticleView::articleContentChanged,
            this, &NewsTabWidget::updateActionStates);
  }
}

void NewsTabWidget::disconnectObjects()
{
  ++renderRequest_;
  disconnect(this);
  if (type_ != TabTypeDownloads) {
    articleSearchTimer_->stop();
    articleView_->disconnect(this);
    articleView_->disconnectObjects();
  }
}

/** @brief Create news list with all related panels
 *----------------------------------------------------------------------------*/
void NewsTabWidget::createNewsList()
{
  newsView_ = new NewsView(this);
  newsView_->setFrameStyle(QFrame::NoFrame);
  // NewsModel supplies focus colors for every cell in the current row.
  newsView_->setAllColumnsShowFocus(true);
  newsModel_ = new NewsModel(this, newsView_);
  newsModel_->setTable("news");
  newsModel_->setFilter(feedFilterStr_);
  newsHeader_ = new NewsHeader(newsModel_, newsView_);

  newsView_->setModel(newsModel_);
  newsView_->setHeader(newsHeader_);

  newsHeader_->init();

  newsToolBar_ = new QToolBar(this);
  newsToolBar_->setObjectName("newsToolBar");
  newsToolBar_->setStyleSheet("QToolBar { border: none; padding: 0px; }");
  newsToolBar_->setContextMenuPolicy(Qt::CustomContextMenu);

  MainWindow::populateToolbarActions(newsToolBar_, mainWindow_->actions(), AppSettings::newsToolBar.get());
  separatorRAct_ = newsToolBar_->addSeparator();
  separatorRAct_->setObjectName("separatorRAct");
  newsToolBar_->addAction(mainWindow_->restoreNewsAct_);

  findText_ = new FindTextContent(this);
  findText_->setMinimumWidth(200);
  findText_->setMaximumWidth(400);

  QHBoxLayout *newsPanelLayout = new QHBoxLayout();
  newsPanelLayout->setContentsMargins(2, 2, 2, 2);
  newsPanelLayout->setSpacing(2);
  newsPanelLayout->addWidget(newsToolBar_);
  // Give the search field spare space before stretching the toolbar.
  newsPanelLayout->addWidget(findText_, 1);

  newsPanelWidget_ = new QWidget(this);
  newsPanelWidget_->setObjectName("newsPanelWidget_");
  newsPanelWidget_->setStyleSheet(
        QString("#newsPanelWidget_ {border-bottom: 1px solid %1;}").
        arg(qApp->palette().color(QPalette::Mid).name()));

  newsPanelWidget_->setLayout(newsPanelLayout);
  if (!mainWindow_->newsToolbarToggle_->isChecked())
    newsPanelWidget_->hide();

  QVBoxLayout *newsLayout = new QVBoxLayout();
  newsLayout->setContentsMargins(0, 0, 0, 0);
  newsLayout->setSpacing(0);
  newsLayout->addWidget(newsPanelWidget_);
  newsLayout->addWidget(newsView_);

  newsWidget_ = new QWidget(this);
  newsWidget_->setLayout(newsLayout);

  markNewsReadTimer_ = new QTimer(this);
  articleSearchTimer_ = new QTimer(this);
  articleSearchTimer_->setSingleShot(true);
  articleSearchTimer_->setInterval(250);

  newspaperHeadHtml_ = Common::readAllFileContents(":/html/newspaper_head");
  newspaperHtml_ = Common::readAllFileContents(":/html/newspaper_description");
  newspaperHtmlRtl_ = Common::readAllFileContents(":/html/newspaper_description_rtl");
  htmlString_ = Common::readAllFileContents(":/html/description");
  htmlRtlString_ = Common::readAllFileContents(":/html/description_rtl");

  connect(newsView_, &QAbstractItemView::pressed, this, &NewsTabWidget::slotNewsViewClicked);
  connect(newsView_, &NewsView::pressKeyUp, this, &NewsTabWidget::slotNewsUpPressed);
  connect(newsView_, &NewsView::pressKeyDown, this, &NewsTabWidget::slotNewsDownPressed);
  connect(newsView_, &NewsView::pressKeyHome, this, &NewsTabWidget::slotNewsHomePressed);
  connect(newsView_, &NewsView::pressKeyEnd, this, &NewsTabWidget::slotNewsEndPressed);
  connect(newsView_, &NewsView::pressKeyPageUp, this, &NewsTabWidget::slotNewsPageUpPressed);
  connect(newsView_, &NewsView::pressKeyPageDown, this, &NewsTabWidget::slotNewsPageDownPressed);
  connect(newsView_, &NewsView::signalSetItemRead, this, &NewsTabWidget::slotSetItemRead);
  connect(newsView_, &NewsView::signalSetItemStar, this, &NewsTabWidget::slotSetItemStar);
  connect(newsView_, &NewsView::signalDoubleClicked, this, &NewsTabWidget::slotNewsViewDoubleClicked);
  connect(newsView_, &NewsView::signalMiddleClicked, this, &NewsTabWidget::slotNewsMiddleClicked);
  connect(newsView_, &NewsView::signaNewslLabelClicked, this, &NewsTabWidget::slotNewslLabelClicked);
  connect(markNewsReadTimer_, &QTimer::timeout, this, &NewsTabWidget::slotMarkReadTimeout);
  connect(newsView_, &QWidget::customContextMenuRequested, this, &NewsTabWidget::showContextMenuNews);

  connect(articleSearchTimer_, &QTimer::timeout, this, &NewsTabWidget::slotFindText);
  connect(findText_, &QLineEdit::textChanged, this, [this](const QString &text) {
    if (text.isEmpty() || findText_->findGroup_->checkedAction()->objectName() == "findInBrowserAct")
      slotFindText();
    else {
      const bool pending = articleSearchTimer_->isActive();
      articleSearchTimer_->start();
      if (!pending) updateActionStates();
    }
  });
  connect(findText_, &FindTextContent::signalSelectFind, this, &NewsTabWidget::slotSelectFind);
  connect(findText_, &QLineEdit::returnPressed, this, &NewsTabWidget::slotSelectFind);
  connect(findText_, &FindTextContent::signalVisible, mainWindow_, &MainWindow::findText);

  newsPanelWidget_->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(newsToolBar_, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
    mainWindow_->showToolbarContextMenu(newsToolBar_, pos, newsToolBar_);
  });
  connect(newsPanelWidget_, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
    mainWindow_->showToolbarContextMenu(newsPanelWidget_, pos, newsToolBar_);
  });
  connect(mainWindow_->newsToolbarToggle_, &QAction::toggled, newsPanelWidget_, &QWidget::setVisible);
}

/** @brief Call context menu of selected news in news list
 *----------------------------------------------------------------------------*/
void NewsTabWidget::showContextMenuNews(const QPoint &pos)
{
  if (!newsView_->currentIndex().isValid()) return;

  QMenu menu;
  menu.addAction(mainWindow_->restoreNewsAct_);
  menu.addSeparator();
  menu.addAction(mainWindow_->openInExternalBrowserAct_);
  menu.addSeparator();
  menu.addAction(mainWindow_->markNewsRead_);
  menu.addAction(mainWindow_->markAllNewsRead_);
  menu.addSeparator();
  menu.addAction(mainWindow_->markStarAct_);
  menu.addAction(mainWindow_->newsLabelMenuAction_);
  menu.addAction(mainWindow_->shareMenuAct_);
  menu.addAction(mainWindow_->copyLinkAct_);
  menu.addSeparator();
  menu.addAction(mainWindow_->updateFeedAct_);
  menu.addSeparator();
  menu.addAction(mainWindow_->deleteNewsAct_);
  menu.addAction(mainWindow_->deleteAllNewsAct_);

  menu.exec(newsView_->viewport()->mapToGlobal(pos));
}

/** @brief Create web-widget and control panel
 *----------------------------------------------------------------------------*/
void NewsTabWidget::createArticleWidget()
{
  articleView_ = new ArticleView(this);
  imageLoadProgress_ = new QProgressBar(this);
  imageLoadProgress_->setRange(0, 100);
  imageLoadProgress_->setFixedHeight(15);
  imageLoadProgress_->hide();
  QVBoxLayout *layout = new QVBoxLayout();
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(articleView_, 1);
  layout->addWidget(imageLoadProgress_);
  webWidget_ = new QWidget(this);
  webWidget_->setLayout(layout);
  webWidget_->setMinimumSize(100, 100);
  connect(articleView_, &ArticleView::loadStarted, this, &NewsTabWidget::slotLoadStarted);
  connect(articleView_, &ArticleView::loadFinished, this, &NewsTabWidget::slotLoadFinished);
  connect(articleView_, &ArticleView::linkClicked, this, &NewsTabWidget::slotLinkClicked);
  connect(articleView_, &ArticleView::linkHovered, this, &NewsTabWidget::slotLinkHovered);
  connect(articleView_, &ArticleView::loadProgress, imageLoadProgress_, &QProgressBar::setValue);
  connect(articleView_, &ArticleView::showContextMenu, this, &NewsTabWidget::showArticleContextMenu);
  connect(mainWindow_->autoLoadImagesToggle_, &QAction::triggered, this, [this] { setAutoLoadImages(); });
}

/** @brief Reapply all visual state derived from the active theme/settings.
 *----------------------------------------------------------------------------*/
void NewsTabWidget::refreshAppearance(bool reloadArticle)
{
  if (type_ == TabTypeDownloads) return;

  const QColor background = qApp->palette().color(QPalette::Base);
  const QString divider = qApp->palette().color(QPalette::Mid).name();
  newsIconMovie_->setFileName(background.lightness() < 128
      ? ":/icons/article-loading-dark" : ":/icons/article-loading-light");

  newsPanelWidget_->setStyleSheet(
        QString("#newsPanelWidget_ {border-bottom: 1px solid %1;}").arg(divider));
  if ((mainWindow_->browserPosition_ == RIGHT_POSITION) ||
      (mainWindow_->browserPosition_ == LEFT_POSITION)) {
    newsTabWidgetSplitter_->setStyleSheet(
          QString("QSplitter::handle {background: qlineargradient("
                  "x1: 0, y1: 0, x2: 0, y2: 1,"
                  "stop: 0 %1, stop: 0.07 %2);}").
          arg(newsPanelWidget_->palette().window().color().name()).
          arg(divider));
  } else {
    newsTabWidgetSplitter_->setStyleSheet(
          QString("QSplitter::handle {background: %1; margin-top: 1px; margin-bottom: 1px;}").
          arg(divider));
  }

  newsView_->setFont(QFont(mainWindow_->newsListFontFamily_, mainWindow_->newsListFontSize_));
  newsModel_->formatDate_ = mainWindow_->formatDate_;
  newsModel_->formatTime_ = mainWindow_->formatTime_;
  newsModel_->simplifiedDateTime_ = mainWindow_->simplifiedDateTime_;
  newsModel_->textColor_ = mainWindow_->newsListTextColor_;
  QString listStyle;
  if (!mainWindow_->newsListBackgroundColor_.isEmpty())
    listStyle = QStringLiteral("#newsView_ {background: %1;}").arg(mainWindow_->newsListBackgroundColor_);
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  // The Windows 11 style can paint selected and hovered items alike.
  // Keep the selection visible on every selected row, including on hover.
  if (mainApp->applicationStyle().id == ApplicationStyles::automaticId()) {
    listStyle += QStringLiteral(
        "#newsView_::item:selected, #newsView_::item:selected:hover {"
        "background-color: %1; color: %2;}")
        .arg(mainWindow_->focusedNewsBGColor_.isEmpty() ? QStringLiteral("palette(highlight)")
                                                       : mainWindow_->focusedNewsBGColor_,
             mainWindow_->focusedNewsTextColor_.isEmpty() ? QStringLiteral("palette(highlighted-text)")
                                                         : mainWindow_->focusedNewsTextColor_);
  }
#endif
  newsView_->setStyleSheet(listStyle);
  newsModel_->newNewsTextColor_ = mainWindow_->newNewsTextColor_;
  newsModel_->unreadNewsTextColor_ = mainWindow_->unreadNewsTextColor_;
  newsModel_->focusedNewsTextColor_ = mainWindow_->focusedNewsTextColor_;
  newsModel_->focusedNewsBGColor_ = mainWindow_->focusedNewsBGColor_;

  Settings settings;
  const QString styleSheetNews = settings.value(
        "Settings/styleSheetNews", mainApp->styleSheetNewsDefaultFile()).toString();
  QFile file(mainApp->absolutePath(styleSheetNews));
  const QByteArray styleData = file.open(QFile::ReadOnly)
      ? file.readAll() : Common::readAllFileByteContents(":/style/newsStyle");
  cssString_ = QString::fromUtf8(styleData).
      arg(mainWindow_->newsTextFontFamily_).
      arg(mainWindow_->newsTextFontSize_).
      arg(mainWindow_->newsTitleFontFamily_).
      arg(mainWindow_->newsTitleFontSize_).
      arg(0).
      arg(qApp->palette().color(QPalette::Dark).name()).
      arg(mainWindow_->newsBackgroundColor_).
      arg(mainWindow_->newsTitleBackgroundColor_).
      arg(mainWindow_->linkColor_).
      arg(mainWindow_->titleColor_).
      arg(mainWindow_->dateColor_).
      arg(mainWindow_->authorColor_).
      arg(mainWindow_->newsTextColor_);
  file.close();
  cssString_.replace(QRegularExpression("\\.title\\s*\\{"), ".title, .title a {");

  articleView_->setFont(QFont(mainWindow_->newsTextFontFamily_, mainWindow_->newsTextFontSize_));
  QPalette articlePalette = qApp->palette();
  articlePalette.setColor(QPalette::Base, QColor(mainWindow_->newsBackgroundColor_));
  articlePalette.setColor(QPalette::Text, QColor(mainWindow_->newsTextColor_));
  articleView_->setPalette(articlePalette);

  newsView_->setAlternatingRowColors(mainWindow_->alternatingRowColorsNews_);
  QPalette newsPalette = qApp->palette();
  newsPalette.setColor(QPalette::AlternateBase, mainWindow_->alternatingRowColors_);
  newsView_->setPalette(newsPalette);
  newsView_->viewport()->update();

  if (reloadArticle) reloadDisplayedArticle();
}

void NewsTabWidget::reloadDisplayedArticle()
{
  if (mainWindow_->newsLayout_ == 1)
    loadNewspaper(RefreshWithPos);
  else if (newsView_->currentIndex().isValid())
    updateArticleView(newsView_->currentIndex(), true);
}

/** @brief Read settings from ini-file
 *----------------------------------------------------------------------------*/
void NewsTabWidget::setSettings(bool init, bool newTab)
{
  if (type_ == TabTypeDownloads) return;

  if (newTab) {
    newsTabWidgetSplitter_->restoreState(mainWindow_->articleLayout_.splitterState);
    mainWindow_->setToolBarIconSize(newsToolBar_, AppSettings::newsToolBarIconSize.get());
  }

  QModelIndex feedIndex = feedsModel_->indexById(feedId_);

  if (init) {
    if (type_ == TabTypeFeed) {
      const int displayEmbeddedImages =
          feedsModel_->dataField(feedIndex, "displayEmbeddedImages").toInt();
      if (displayEmbeddedImages == 2)
        autoLoadImages_ = true;
      else if (displayEmbeddedImages == 1)
        autoLoadImages_ = mainWindow_->autoLoadImages_;
      else
        autoLoadImages_ = false;
    } else {
      autoLoadImages_ = mainWindow_->autoLoadImages_;
    }
    articleView_->setZoomFactor(qreal(mainWindow_->defaultZoomPages_)/100.0);
  }

  if (init && newTab)
    refreshAppearance(false);
  else if (!init)
    reloadDisplayedArticle();
  setAutoLoadImages(false);
  articleView_->setPreloadPages(effectivePreloadPages());

  if (!newTab)
    newsModel_->setFilter("feedId=-1");
  newsHeader_->setColumns(feedIndex);
  if (type_ == TabTypeFeed && feedIndex.isValid()) {
    mainWindow_->slotCountsStatusBar(
        feedsModel_->dataField(feedIndex, "unread").toInt(),
        feedsModel_->dataField(feedIndex, "undeleteCount").toInt());
  }
  mainWindow_->slotUpdateStatus(feedId_, false);
  mainWindow_->newsFilter_->setEnabled(type_ == TabTypeFeed);
  separatorRAct_->setVisible(type_ == TabTypeDel);
  mainWindow_->restoreNewsAct_->setVisible(type_ == TabTypeDel);

  switch (mainWindow_->newsLayout_) {
  case 1:
    newsWidget_->setVisible(false);
    break;
  default:
    newsWidget_->setVisible(true);
  }
  updateEmptyState();
}

void NewsTabWidget::updateEmptyState()
{
  if (type_ != TabTypeFeed || feedId_ != 0) {
    if (emptyState_) {
      emptyState_->hide();
      newsTabWidgetSplitter_->show();
    }
    return;
  }

  if (!emptyState_) {
    emptyState_ = new QWidget(this);
    auto *column = new QVBoxLayout(emptyState_);
    column->addStretch();
    emptyHeading_ = new QLabel(emptyState_);
    QFont heading = emptyHeading_->font();
    heading.setBold(true);
    emptyHeading_->setFont(heading);
    emptyMessage_ = new QLabel(emptyState_);
    for (auto *label : {emptyHeading_, emptyMessage_}) {
      label->setAlignment(Qt::AlignCenter);
      label->setWordWrap(true);
      column->addWidget(label);
    }

    auto *buttons = new QHBoxLayout();
    buttons->addStretch();
    auto makeButton = [&](QAction *action) {
      auto *button = new QPushButton(emptyState_);
      // Keep the menu action's icon and enabled state, but use a standalone caption.
      auto syncAction = [button, action] {
        button->setIcon(action->icon());
        button->setEnabled(action->isEnabled());
      };
      syncAction();
      connect(action, &QAction::changed, button, syncAction);
      connect(button, &QPushButton::clicked, action, &QAction::trigger);
      buttons->addWidget(button);
      return button;
    };
    addFeedButton_ = makeButton(mainWindow_->addFeedAct_);
    importFeedsButton_ = makeButton(mainWindow_->importFeedsAct_);
    buttons->addStretch();
    column->addLayout(buttons);
    column->addStretch();
    layout()->addWidget(emptyState_);
    connect(feedsModel_, &QAbstractItemModel::modelReset, this, &NewsTabWidget::updateEmptyState);
  }

  // A filtered tree can be empty even when subscriptions exist.
  const bool noFeeds = !feedsModel_->hasSubscriptions();
  emptyHeading_->setText(tr("No feeds yet"));
  emptyHeading_->setVisible(noFeeds);
  emptyMessage_->setText(noFeeds ? tr("Add a feed or import an OPML file to get started.")
                                 : tr("Select a feed to view its articles."));
  addFeedButton_->setText(tr("Add Feed"));
  importFeedsButton_->setText(tr("Import Feeds"));
  addFeedButton_->setVisible(noFeeds);
  importFeedsButton_->setVisible(noFeeds);
  newsTabWidgetSplitter_->hide();
  emptyState_->show();
  setTextTab(tr("Articles"));
}

/** @brief Reload translation
 *----------------------------------------------------------------------------*/
void NewsTabWidget::retranslateStrings() {
  newspaperCache_.clear();
  if (type_ != TabTypeDownloads) {
    imageLoadProgress_->setFormat(tr("Loading... (%p%)"));
    findText_->retranslateStrings();
    newsHeader_->retranslateStrings();
    if (emptyState_) updateEmptyState();
    setAutoLoadImages(false);
  }

  closeButton_->setToolTip(tr("Close Tab"));
}


void NewsTabWidget::refreshFeedDisplay(bool images)
{
  if (type_ == TabTypeDownloads) return;
  if (images && type_ == TabTypeFeed) {
    const QModelIndex index = feedsModel_->indexById(feedId_);
    const int policy = feedsModel_->dataField(index, "displayEmbeddedImages").toInt();
    autoLoadImages_ = policy == 2 || (policy == 1 && mainWindow_->autoLoadImages_);
    setAutoLoadImages(false);
  }
  articleView_->setPreloadPages(effectivePreloadPages());
  if (mainWindow_->newsLayout_ == 1)
    loadNewspaper(RefreshWithPos);
  else if (newsView_->currentIndex().isValid())
    updateArticleView(newsView_->currentIndex(), true);
}

void NewsTabWidget::setAutoLoadImages(bool apply)
{
  if (type_ == TabTypeDownloads || mainWindow_->currentNewsTab != this) return;
  if (apply) autoLoadImages_ = !autoLoadImages_;
  articleView_->setPreloadPages(effectivePreloadPages());
  mainWindow_->autoLoadImagesToggle_->setText(autoLoadImages_ ? tr("Hide Images") : tr("Load Images"));
  mainWindow_->autoLoadImagesToggle_->setToolTip(autoLoadImages_ ?
      tr("Hide images in this article pane") : tr("Load images in this article pane"));
  mainWindow_->autoLoadImagesToggle_->setIcon(AppIcon::icon(autoLoadImages_ ? ":/icons/image-auto-load-enabled" : ":/icons/image-auto-load-disabled"));
  if (apply) {
    if (mainWindow_->newsLayout_ == 1) loadNewspaper(RefreshWithPos);
    else updateArticleView(newsView_->currentIndex());
  }
}

int NewsTabWidget::effectivePreloadPages() const
{
  if (!autoLoadImages_ || mainWindow_->newsLayout_ != 1)
    return 0;
  if (type_ == TabTypeFeed) {
    const QModelIndex feedIndex = feedsModel_->indexById(feedId_);
    if (feedIndex.isValid()) {
      const QVariant v = feedsModel_->dataField(feedIndex, "preloadImages");
      const int preload = v.isNull() ? -1 : v.toInt();
      if (preload >= 0)
        return qBound(0, preload, 10);
    }
  }
  return qBound(0, mainWindow_->preloadNewspaperPages_, 10);
}

/** @brief Process mouse click in news list
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotNewsViewClicked(QModelIndex index)
{
  slotNewsViewSelected(index);
}

// ----------------------------------------------------------------------------
void NewsTabWidget::slotNewsViewSelected(QModelIndex index, bool clicked)
{
  if (mainWindow_->newsLayout_ == 1) return;

  int newsId = newsModel_->dataField(index.row(), "id").toInt();
  if (mainWindow_->markNewsReadOn_ && mainWindow_->markPrevNewsRead_ &&
      (newsId != currentNewsIdOld)) {
    QModelIndex startIndex = newsModel_->index(0, newsModel_->fieldIndex("id"));
    QModelIndexList indexList = newsModel_->match(startIndex, Qt::EditRole, currentNewsIdOld);
    if (!indexList.isEmpty()) {
      slotSetItemRead(indexList.first(), 1);
    }
  }

  if (!index.isValid()) {
    hideArticleContent();
    currentNewsIdOld = newsId;
    return;
  }

  if (!((newsId == currentNewsIdOld) &&
        newsModel_->dataField(index.row(), "read").toInt() >= 1) ||
      clicked) {
    markNewsReadTimer_->stop();
    if (mainWindow_->markNewsReadOn_ && mainWindow_->markCurNewsRead_) {
      if (mainWindow_->markNewsReadTime_ == 0) {
        slotSetItemRead(index, 1);
      } else {
        markNewsReadTimer_->start(mainWindow_->markNewsReadTime_*1000);
      }
    }

    if (type_ == TabTypeFeed)
      mainWindow_->lastFeedArticle_.insert(feedId_, newsId);
    else if (type_ == TabTypeLabel)
      mainWindow_->lastLabelArticle_.insert(labelId_, newsId);

    updateArticleView(index);
    mainWindow_->statusBar()->showMessage(linkNewsString_, 3000);
  }
  currentNewsIdOld = newsId;
}

// ----------------------------------------------------------------------------
void NewsTabWidget::slotNewsViewDoubleClicked(QModelIndex index)
{
  Q_UNUSED(index)
  openInExternalBrowserNews();
}

// ----------------------------------------------------------------------------
void NewsTabWidget::slotNewsMiddleClicked(QModelIndex index)
{
  Q_UNUSED(index)
  openInExternalBrowserNews();
}

/** @brief Process pressing UP-key
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotNewsUpPressed(QModelIndex index)
{
  if (type_ >= TabTypeDownloads) return;

  int row;
  if (!index.isValid()) {
    if (!newsView_->currentIndex().isValid())
      row = 0;
    else
      row = newsView_->currentIndex().row() - 1;
    if (row < 0)
      return;
    index = newsModel_->index(row, newsModel_->fieldIndex("title"));
    newsView_->setCurrentIndex(index);
  } else {
    row = index.row();
  }

  int value = newsView_->verticalScrollBar()->value();
  int pageStep = newsView_->verticalScrollBar()->pageStep();
  if (row < (value + pageStep/2))
    newsView_->verticalScrollBar()->setValue(row - pageStep/2);

  slotNewsViewSelected(index);
}

/** @brief Process pressing DOWN-key
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotNewsDownPressed(QModelIndex index)
{
  if (type_ >= TabTypeDownloads) return;

  int row;
  if (!index.isValid()) {
    if (!newsView_->currentIndex().isValid())
      row = 0;
    else
      row = newsView_->currentIndex().row() + 1;
    if (row >= newsModel_->rowCount())
      return;
    index = newsModel_->index(row, newsModel_->fieldIndex("title"));
    newsView_->setCurrentIndex(index);
  } else {
    row = index.row();
  }

  int value = newsView_->verticalScrollBar()->value();
  int pageStep = newsView_->verticalScrollBar()->pageStep();
  if (row > (value + pageStep/2))
    newsView_->verticalScrollBar()->setValue(row - pageStep/2);
  slotNewsViewSelected(index);
}

/** @brief Process pressing HOME-key
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotNewsHomePressed(QModelIndex index)
{
  slotNewsViewSelected(index);
}

/** @brief Process pressing END-key
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotNewsEndPressed(QModelIndex index)
{
  slotNewsViewSelected(index);
}

/** @brief Process pressing PageUp-key
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotNewsPageUpPressed(QModelIndex index)
{
  if (!supportsArticles()) return;

  int row;
  if (!index.isValid()) {
    if (!newsView_->currentIndex().isValid())
      row = 0;
    else
      row = newsView_->currentIndex().row() - newsView_->verticalScrollBar()->pageStep();
    if (row < 0)
      row = 0;
    index = newsModel_->index(row, newsModel_->fieldIndex("title"));
    newsView_->setCurrentIndex(index);
  }

  slotNewsViewSelected(index);
}

/** @brief Process pressing PageDown-key
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotNewsPageDownPressed(QModelIndex index)
{
  if (!supportsArticles()) return;

  int row;
  if (!index.isValid()) {
    if (!newsView_->currentIndex().isValid())
      row = 0;
    else
      row = newsView_->currentIndex().row() + newsView_->verticalScrollBar()->pageStep();
    if (row >= newsModel_->rowCount())
      row = newsModel_->rowCount()-1;
    index = newsModel_->index(row, newsModel_->fieldIndex("title"));
    newsView_->setCurrentIndex(index);
  }

  slotNewsViewSelected(index);
}

/** @brief Mark news Read
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotSetItemRead(QModelIndex index, int read)
{
  markNewsReadTimer_->stop();
  if (!index.isValid() || (newsModel_->rowCount() == 0)) return;

  bool changed = false;
  int newsId = newsModel_->dataField(index.row(), "id").toInt();

  if (read == 1) {
    if (newsModel_->dataField(index.row(), "new").toInt() == 1) {
      newsModel_->setData(
            newsModel_->index(index.row(), newsModel_->fieldIndex("new")),
            0);
      mainApp->sqlQueryExec(QString("UPDATE news SET new=0 WHERE id=='%1'").arg(newsId));
    }
    if (newsModel_->dataField(index.row(), "read").toInt() == 0) {
      newsModel_->setData(
            newsModel_->index(index.row(), newsModel_->fieldIndex("read")),
            1);
      mainApp->sqlQueryExec(QString("UPDATE news SET read=1 WHERE id=='%1'").arg(newsId));
      changed = true;
    }
  } else {
    if (newsModel_->dataField(index.row(), "read").toInt() != 0) {
      newsModel_->setData(
            newsModel_->index(index.row(), newsModel_->fieldIndex("read")),
            0);
      mainApp->sqlQueryExec(QString("UPDATE news SET read=0 WHERE id=='%1'").arg(newsId));
      changed = true;
    }
  }

  if (changed) {
    newsView_->viewport()->update();
    int feedId = newsModel_->dataField(index.row(), "feedId").toInt();
    mainWindow_->slotUpdateStatus(feedId);
    mainWindow_->recountCategoryCounts();
  }
}

/** @brief Mark news Star
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotSetItemStar(QModelIndex index, int starred)
{
  if (!index.isValid()) return;

  newsModel_->setData(index, starred);

  int newsId = newsModel_->dataField(index.row(), "id").toInt();
  mainApp->sqlQueryExec(QString("UPDATE news SET starred='%1' WHERE id=='%2'").
                        arg(starred).arg(newsId));
  mainWindow_->recountCategoryCounts();
}

void NewsTabWidget::slotMarkReadTimeout()
{
  slotSetItemRead(newsView_->currentIndex(), 1);
}

NewsTabWidget::SelectedBatch NewsTabWidget::collectNewsBatch(
    const QList<QModelIndex> &indexes, bool checkDeleteProtection) const
{
  SelectedBatch batch;
  batch.ids.reserve(indexes.count());
  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  const int feedIdCol = newsModel_->fieldIndex(QStringLiteral("feedId"));
  const int starredCol = checkDeleteProtection ? newsModel_->fieldIndex(QStringLiteral("starred")) : -1;
  const int labelCol = checkDeleteProtection ? newsModel_->fieldIndex(QStringLiteral("label")) : -1;

  for (int i = indexes.count() - 1; i >= 0; --i) {
    const int row = indexes.at(i).row();
    if (checkDeleteProtection && isDeleteProtected(row, starredCol, labelCol))
      continue;
    batch.ids.append(newsModel_->index(row, idCol).data(Qt::EditRole).toInt());
    batch.feedIds.insert(newsModel_->index(row, feedIdCol).data(Qt::EditRole).toInt());
  }
  return batch;
}

bool NewsTabWidget::isDeleteProtected(int row, int starredCol, int labelCol) const
{
  if (type_ == TabTypeDel) return false;
  return NewsRetention::isDeleteProtected(
      mainWindow_->notDeleteStarred_,
      mainWindow_->notDeleteLabeled_,
      newsModel_->index(row, starredCol).data(Qt::EditRole).toInt(),
      newsModel_->index(row, labelCol).data(Qt::EditRole).toString());
}

bool NewsTabWidget::execBatchNewsUpdate(const QString &sqlPrefix,
                                        const QVector<int> &ids,
                                        const QVariantList &bindValues)
{
  if (ids.isEmpty()) return true;
  return DbTransaction::run(db_, "Update article batch", [&](QSqlQuery &q) {
    constexpr int batchSize = 500;
    for (int offset = 0; offset < ids.size(); offset += batchSize) {
      const int count = qMin(batchSize, ids.size() - offset);
      QStringList idStrings;
      idStrings.reserve(count);
      for (int i = 0; i < count; ++i) {
        idStrings.append(QString::number(ids.at(offset + i)));
      }
      const QString sql = sqlPrefix + QStringLiteral(" WHERE id IN (") +
          idStrings.join(QLatin1Char(',')) + QLatin1Char(')');
      if (bindValues.isEmpty()) {
        if (!q.exec(sql)) return false;
      } else {
        if (!q.prepare(sql)) return false;
        for (const QVariant &value : bindValues) q.addBindValue(value);
        if (!q.exec()) return false;
      }
      q.finish();
    }
    return true;
  });
}

void NewsTabWidget::revertAndRefreshNewsModel()
{
  const QModelIndex currentIdx = newsView_->currentIndex();
  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  const int currentNewsId = currentIdx.isValid()
      ? newsModel_->index(currentIdx.row(), idCol).data(Qt::EditRole).toInt()
      : -1;

  newsModel_->revertAll();
  newsModel_->select();
  while (newsModel_->canFetchMore())
    newsModel_->fetchMore();

  if (currentNewsId > 0) {
    const int titleCol = newsModel_->fieldIndex(QStringLiteral("title"));
    for (int row = 0; row < newsModel_->rowCount(); ++row) {
      if (newsModel_->index(row, idCol).data(Qt::EditRole).toInt() == currentNewsId) {
        newsView_->setCurrentIndex(newsModel_->index(row, titleCol));
        break;
      }
    }
  }
  newsView_->viewport()->update();
}

void NewsTabWidget::notifyFeedsUpdated(const QSet<int> &feedIds)
{
  for (int feedId : feedIds) {
    mainWindow_->slotUpdateStatus(feedId);
  }
  mainWindow_->recountCategoryCounts();
}

void NewsTabWidget::refreshAfterRowRemoval(int previousRow)
{
  while (newsModel_->canFetchMore())
    newsModel_->fetchMore();

  const int rowCount = newsModel_->rowCount();
  const int targetRow = qMin(previousRow, rowCount - 1);
  const QModelIndex targetIndex = newsModel_->index(targetRow, newsModel_->fieldIndex(QStringLiteral("title")));
  newsView_->setCurrentIndex(targetIndex);
  slotNewsViewSelected(targetIndex);
}

/** @brief Mark selected news Read
 *----------------------------------------------------------------------------*/
void NewsTabWidget::markNewsRead()
{
  if (type_ >= TabTypeDownloads) return;
  markNewsReadTimer_->stop();

  const QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(0);
  const int cnt = indexes.count();
  if (cnt == 0) return;

  if (cnt == 1) {
    const QModelIndex curIndex = indexes.at(0);
    const int newsId = newsModel_->dataField(curIndex.row(), "id").toInt();
    const int nextRead = (newsModel_->dataField(curIndex.row(), "read").toInt() == 0) ? 1 : 0;
    slotSetItemRead(curIndex, nextRead);
    if (mainWindow_->newsLayout_ == 1 &&
        !articleView_->updateArticleReadState(newsId, false, nextRead != 0)) {
      loadNewspaper(RefreshWithPos);
    }
    return;
  }

  QSet<int> feedIds;
  QVector<int> updatedIds;
  updatedIds.reserve(cnt);

  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  const int feedIdCol = newsModel_->fieldIndex(QStringLiteral("feedId"));
  const int readCol = newsModel_->fieldIndex(QStringLiteral("read"));
  const int newCol = newsModel_->fieldIndex(QStringLiteral("new"));

  bool markRead = false;
  for (int i = cnt - 1; i >= 0; --i) {
    if (newsModel_->index(indexes.at(i).row(), readCol).data(Qt::EditRole).toInt() == 0) {
      markRead = true;
      break;
    }
  }

  for (int i = cnt - 1; i >= 0; --i) {
    const int row = indexes.at(i).row();
    newsModel_->setData(newsModel_->index(row, newCol), 0);
    newsModel_->setData(newsModel_->index(row, readCol), markRead ? 1 : 0);

    updatedIds.append(newsModel_->index(row, idCol).data(Qt::EditRole).toInt());
    feedIds.insert(newsModel_->index(row, feedIdCol).data(Qt::EditRole).toInt());
  }

  if (!execBatchNewsUpdate(QStringLiteral("UPDATE news SET new=0, read=?"), updatedIds, {markRead ? 1 : 0})) {
    revertAndRefreshNewsModel();
    return;
  }
  notifyFeedsUpdated(feedIds);
  newsView_->viewport()->update();

  if (mainWindow_->newsLayout_ == 1) {
    bool updatedInPlace = true;
    for (int newsId : std::as_const(updatedIds)) {
      if (!articleView_->updateArticleReadState(newsId, false, markRead)) {
        updatedInPlace = false;
        break;
      }
    }
    if (!updatedInPlace)
      loadNewspaper(RefreshWithPos);
  }
}

/** @brief Mark all news of the feed Read
 *----------------------------------------------------------------------------*/
void NewsTabWidget::markAllNewsRead()
{
  if (!canApplyBulkAction()) return;
  markNewsReadTimer_->stop();

  const int cnt = newsModel_->rowCount();

  QSet<int> feedIds;
  QVector<int> updatedIds;
  updatedIds.reserve(cnt);

  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  const int feedIdCol = newsModel_->fieldIndex(QStringLiteral("feedId"));
  const int readCol = newsModel_->fieldIndex(QStringLiteral("read"));
  const int newCol = newsModel_->fieldIndex(QStringLiteral("new"));

  for (int i = cnt - 1; i >= 0; --i) {
    const int isRead = newsModel_->index(i, readCol).data(Qt::EditRole).toInt();
    const int isNew = newsModel_->index(i, newCol).data(Qt::EditRole).toInt();
    if (isRead == 0 || isNew == 1) {
      updatedIds.append(newsModel_->index(i, idCol).data(Qt::EditRole).toInt());
      feedIds.insert(newsModel_->index(i, feedIdCol).data(Qt::EditRole).toInt());
    }
  }

  if (updatedIds.isEmpty()) return;

  if (!execBatchNewsUpdate(QStringLiteral("UPDATE news SET read = CASE WHEN read = 0 THEN 1 ELSE read END, new = 0"),
                           updatedIds)) {
    return;
  }

  const int currentRow = newsView_->currentIndex().row();

  newsModel_->select();

  while (newsModel_->canFetchMore())
    newsModel_->fetchMore();

  if (mainWindow_->newsLayout_ == 1) {
    bool updatedInPlace = (newsModel_->rowCount() == cnt);
    if (updatedInPlace) {
      for (int newsId : std::as_const(updatedIds)) {
        if (!articleView_->updateArticleReadState(newsId, false, true)) {
          updatedInPlace = false;
          break;
        }
      }
    }
    if (!updatedInPlace)
      loadNewspaper(RefreshWithPos);
  }

  newsView_->setCurrentIndex(newsModel_->index(currentRow, newsModel_->fieldIndex("title")));
  notifyFeedsUpdated(feedIds);
}

/** @brief Mark selected news Starred
 *----------------------------------------------------------------------------*/
void NewsTabWidget::markNewsStar()
{
  if (type_ >= TabTypeDownloads) return;

  const QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(
        newsModel_->fieldIndex("starred"));

  const int cnt = indexes.count();
  if (cnt == 0) return;

  if (cnt == 1) {
    const QModelIndex curIndex = indexes.at(0);
    const int newsId = newsModel_->dataField(curIndex.row(), "id").toInt();
    const int nextStar = (curIndex.data(Qt::EditRole).toInt() == 0) ? 1 : 0;
    slotSetItemStar(curIndex, nextStar);
    if (mainWindow_->newsLayout_ == 1 &&
        !articleView_->updateArticleStarState(newsId, nextStar != 0)) {
      loadNewspaper(RefreshWithPos);
    }
    return;
  }

  bool markStar = false;
  for (int i = cnt - 1; i >= 0; --i) {
    if (indexes.at(i).data(Qt::EditRole).toInt() == 0) {
      markStar = true;
      break;
    }
  }

  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  QVector<int> updatedIds;
  updatedIds.reserve(cnt);

  for (int i = cnt - 1; i >= 0; --i) {
    const QModelIndex curIndex = indexes.at(i);
    newsModel_->setData(curIndex, markStar ? 1 : 0);
    updatedIds.append(newsModel_->index(curIndex.row(), idCol).data(Qt::EditRole).toInt());
  }

  if (!execBatchNewsUpdate(QStringLiteral("UPDATE news SET starred=?"), updatedIds, {markStar ? 1 : 0})) {
    revertAndRefreshNewsModel();
    return;
  }
  mainWindow_->recountCategoryCounts();

  if (mainWindow_->newsLayout_ == 1) {
    bool updatedInPlace = true;
    for (int newsId : std::as_const(updatedIds)) {
      if (!articleView_->updateArticleStarState(newsId, markStar)) {
        updatedInPlace = false;
        break;
      }
    }
    if (!updatedInPlace)
      loadNewspaper(RefreshWithPos);
  }
}

/** @brief Delete selected news
 *----------------------------------------------------------------------------*/
void NewsTabWidget::deleteNews()
{
  if (type_ >= TabTypeDownloads) return;

  const QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(newsModel_->fieldIndex("deleted"));
  const int cnt = indexes.count();
  if (cnt == 0) return;

  QSet<int> feedIds;
  const int feedIdCol = newsModel_->fieldIndex(QStringLiteral("feedId"));
  const int starredCol = newsModel_->fieldIndex(QStringLiteral("starred"));
  const int labelCol = newsModel_->fieldIndex(QStringLiteral("label"));
  const int previousRow = indexes.at(0).row();

  if (type_ != TabTypeDel && cnt == 1) {
    const QModelIndex curIndex = indexes.at(0);
    if (isDeleteProtected(curIndex.row(), starredCol, labelCol))
      return;

    slotSetItemRead(curIndex, 1);

    newsModel_->setData(curIndex, 1);
    newsModel_->setData(newsModel_->index(curIndex.row(), newsModel_->fieldIndex("deleteDate")),
                        QDateTime::currentDateTime().toString(Qt::ISODate));

    feedIds.insert(newsModel_->index(curIndex.row(), feedIdCol).data(Qt::EditRole).toInt());
    newsModel_->submitAll();
  } else {
    const SelectedBatch batch = collectNewsBatch(indexes, type_ != TabTypeDel);
    feedIds = batch.feedIds;
    if (!batch.ids.isEmpty()) {
      const bool updated = (type_ != TabTypeDel)
          ? execBatchNewsUpdate(QStringLiteral("UPDATE news SET new=0, read=2, deleted=1, deleteDate=?"),
                                batch.ids, {QDateTime::currentDateTime().toString(Qt::ISODate)})
          : execBatchNewsUpdate(NewsRetention::clearArticleSql(), batch.ids);
      if (!updated)
        return;
      newsModel_->select();
    }
  }

  refreshAfterRowRemoval(previousRow);
  notifyFeedsUpdated(feedIds);
  loadNewspaper(RefreshWithPos);
}

/** @brief Delete all news of the feed
 *----------------------------------------------------------------------------*/
void NewsTabWidget::deleteAllNewsList()
{
  if (!canApplyBulkAction()) return;

  const int cnt = newsModel_->rowCount();

  QSet<int> feedIds;
  QVector<int> ids;
  ids.reserve(cnt);

  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  const int feedIdCol = newsModel_->fieldIndex(QStringLiteral("feedId"));
  const int starredCol = newsModel_->fieldIndex(QStringLiteral("starred"));
  const int labelCol = newsModel_->fieldIndex(QStringLiteral("label"));

  for (int i = cnt - 1; i >= 0; --i) {
    if (isDeleteProtected(i, starredCol, labelCol))
      continue;

    ids.append(newsModel_->index(i, idCol).data(Qt::EditRole).toInt());
    feedIds.insert(newsModel_->index(i, feedIdCol).data(Qt::EditRole).toInt());
  }

  if (ids.isEmpty()) return;

  const bool updated = (type_ != TabTypeDel)
      ? execBatchNewsUpdate(QStringLiteral("UPDATE news SET new=0, read=2, deleted=1, deleteDate=?"),
                            ids, {QDateTime::currentDateTime().toString(Qt::ISODate)})
      : execBatchNewsUpdate(NewsRetention::clearArticleSql(), ids);
  if (!updated)
    return;

  newsModel_->select();
  while (newsModel_->canFetchMore()) newsModel_->fetchMore();
  loadNewspaper(RefreshWithPos);

  slotNewsViewSelected(QModelIndex());
  notifyFeedsUpdated(feedIds);
}

/** @brief Restore deleted news
 *----------------------------------------------------------------------------*/
void NewsTabWidget::restoreNews()
{
  if (type_ >= TabTypeDownloads) return;

  const QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(newsModel_->fieldIndex("deleted"));
  const int cnt = indexes.count();
  if (cnt == 0) return;

  QSet<int> feedIds;
  if (feedId_ > 0)
    feedIds.insert(feedId_);

  const int feedIdCol = newsModel_->fieldIndex(QStringLiteral("feedId"));
  const int previousRow = indexes.at(0).row();

  if (cnt == 1) {
    const QModelIndex curIndex = indexes.at(0);
    feedIds.insert(newsModel_->index(curIndex.row(), feedIdCol).data(Qt::EditRole).toInt());
    newsModel_->setData(curIndex, 0);
    newsModel_->setData(newsModel_->index(curIndex.row(), newsModel_->fieldIndex("deleteDate")), "");
    newsModel_->submitAll();
  } else {
    const SelectedBatch batch = collectNewsBatch(indexes, false);
    feedIds.unite(batch.feedIds);
    if (!batch.ids.isEmpty()) {
      if (!execBatchNewsUpdate(QStringLiteral("UPDATE news SET deleted=0, deleteDate=''"), batch.ids))
        return;
      newsModel_->select();
    }
  }

  while (newsModel_->canFetchMore())
    newsModel_->fetchMore();

  loadNewspaper(RefreshWithPos);
  refreshAfterRowRemoval(previousRow);
  notifyFeedsUpdated(feedIds);
}

/** @brief Copy news link
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotCopyLinkNews()
{
  if (type_ >= TabTypeDownloads) return;

  QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(0);

  int cnt = indexes.count();
  if (cnt == 0) return;

  QString copyStr;
  for (int i = cnt-1; i >= 0; --i) {
    if (!copyStr.isEmpty()) copyStr.append("\n");
    copyStr.append(getLinkNews(indexes.at(i).row()));
  }

  QClipboard *clipboard = QApplication::clipboard();
  clipboard->setText(copyStr);
}

QString NewsTabWidget::formatArticleDate(int row) const
{
  const QDateTime dtLocal = FeedDate::articleLocalTime(
      newsModel_->dataField(row, "published").toString(),
      newsModel_->dataField(row, "received").toString());
  if (QDateTime::currentDateTime().date() <= dtLocal.date())
    return dtLocal.toString(mainWindow_->formatTime_);
  return dtLocal.toString(mainWindow_->formatDate_ + " " + mainWindow_->formatTime_);
}

NewsTabWidget::CachedArticle NewsTabWidget::prepareCachedArticle(
    int row, int newsId, const QUrl &baseUrl, const QModelIndex &feedIndex,
    const QHash<int, QString> &bodies)
{
  const auto it = newspaperCache_.constFind(newsId);
  if (it != newspaperCache_.cend()) {
    articleView_->allowImages(it->allowedImages);
    return it.value();
  }

  const QString newsIdStr = QString::number(newsId);

  // Create author panel from news author
  QString authorString = formatAuthorLinks(
      escapeHtmlAttr(newsModel_->dataField(row, "author_name").toString()),
      escapeHtmlAttr(newsModel_->dataField(row, "author_email").toString()),
      escapeHtmlAttr(newsModel_->dataField(row, "author_uri").toString()),
      true);

  // If news author is absent, create author panel from feed author
  // @note(arhohryakov:2012.01.03) Author is got from current feed, because
  //   news is belong to it
  if (authorString.isEmpty()) {
    authorString = formatAuthorLinks(
        escapeHtmlAttr(feedsModel_->dataField(feedIndex, "author_name").toString()),
        escapeHtmlAttr(feedsModel_->dataField(feedIndex, "author_email").toString()),
        escapeHtmlAttr(feedsModel_->dataField(feedIndex, "author_uri").toString()),
        false);
  }

  QString commentsStr;
  const QString commentsUrl = escapeHtmlAttr(newsModel_->dataField(row, "comments").toString());
  if (!commentsUrl.isEmpty()) {
    commentsStr = QString("<a href=\"%1\"> %2</a>").arg(commentsUrl, tr("Comments"));
  }

  const QString category = escapeHtmlAttr(newsModel_->dataField(row, "category").toString());

  if (!authorString.isEmpty()) {
    authorString = QString(tr("Author: %1")).arg(authorString);
    if (!commentsStr.isEmpty())
      authorString.append(QString(" | %1").arg(commentsStr));
    if (!category.isEmpty())
      authorString.append(QString(" | %1").arg(category));
  } else {
    if (!commentsStr.isEmpty())
      authorString.append(commentsStr);
    if (!category.isEmpty()) {
      if (!commentsStr.isEmpty())
        authorString.append(QString(" | %1").arg(category));
      else
        authorString.append(category);
    }
  }

  const QString content = bodies.value(newsId);

  QString enclosureStr;
  const QString enclosureUrl = newsModel_->dataField(row, "enclosure_url").toString();
  if (!enclosureUrl.isEmpty()) {
    QString type = newsModel_->dataField(row, "enclosure_type").toString();
    if (type.contains("image")) {
      if (!content.contains(enclosureUrl) && autoLoadImages_) {
        enclosureStr = QString("<IMG SRC=\"%1\" class=\"enclosureImg\"><p>").arg(escapeHtmlAttr(enclosureUrl));
      }
    } else {
      if (type.contains("audio")) {
        type = tr("audio");
        enclosureStr.append("<p>");
      } else if (type.contains("video")) {
        type = tr("video");
        enclosureStr.append("<p>");
      } else {
        type = tr("media");
      }

      enclosureStr.append(QString("<a href=\"%1\" class=\"enclosure\"> %2 %3 </a><p>").
                          arg(escapeHtmlAttr(enclosureUrl), tr("Link to"), type));
    }
  }

  CachedArticle entry;
  entry.sanitizedAuthor = articleView_->prepareArticle(
      authorString, baseUrl, "author-" + newsIdStr + "-", false);
  entry.sanitizedContent = articleView_->prepareArticle(
      enclosureStr + content, baseUrl, "feed-" + newsIdStr + "-",
      autoLoadImages_, &entry.allowedImages);

  // A missing row or failed query must not poison the cache.
  if (bodies.contains(newsId)) newspaperCache_.insert(newsId, entry);
  return entry;
}

/** @brief Load/Update browser contents
 *----------------------------------------------------------------------------*/
void NewsTabWidget::updateArticleView(QModelIndex index, bool preservePosition)
{
  if (!index.isValid()) {
    hideArticleContent();
    return;
  }

  QElapsedTimer renderTimer;
  renderTimer.start();

  const quint64 request = ++renderRequest_;
  const int row = index.row();
  const int newsIdInt = newsModel_->dataField(row, "id").toInt();
  const QString newsId = QString::number(newsIdInt);
  const QUrl baseUrl = articleUrl(row);
  linkNewsString_ = baseUrl.toString();
  const QString linkString = ArticleContent::isExternalLink(baseUrl)
      ? escapeHtmlAttr(linkNewsString_) : QString();

  const int feedId = newsModel_->dataField(row, "feedId").toInt();
  const QModelIndex feedIndex = feedsModel_->indexById(feedId);
  const QModelIndex directionIndex = type_ == TabTypeFeed
      ? feedsModel_->indexById(feedId_) : feedIndex;

  if (newspaperCacheAutoLoadImages_ != autoLoadImages_) {
    newspaperCache_.clear();
    newspaperCacheAutoLoadImages_ = autoLoadImages_;
  }
  const bool wasCached = newspaperCache_.contains(newsIdInt);
  const auto bodies = newsModel_->articleBodies(wasCached ? QVector<int>{} : QVector<int>{newsIdInt});
  if (!bodies) {
    if (!preservePosition && !articleView_->document()->isEmpty()) {
      articleView_->beginArticles();
      articleView_->setArticleHtml(QString());
    }
    QTimer::singleShot(50, this, [this, request, newsIdInt, preservePosition] {
      if (request != renderRequest_ || mainApp->isClosing() || mainWindow_->newsLayout_ == 1) return;
      const QModelIndex current = newsView_->currentIndex();
      if (current.isValid() && newsModel_->dataField(current.row(), "id").toInt() == newsIdInt)
        updateArticleView(current, preservePosition);
    });
    return;
  }
  articleView_->beginArticles();
  articleView_->setPreloadPages(0);
  if (newspaperCache_.size() >= 64 && !wasCached)
    newspaperCache_.clear();

  const CachedArticle &cached = prepareCachedArticle(row, newsIdInt, baseUrl, feedIndex, *bodies);

  QString titleString = escapeHtmlAttr(newsModel_->dataField(row, "title").toString());
  if (!linkString.isEmpty()) {
    titleString = QString("<a href=\"%1\" class=\"unread\">%2</a>").
        arg(linkString, titleString);
  }

  const QString dateString = formatArticleDate(row);
  const QString authorString = cached.sanitizedAuthor +
      QString("<table class=\"labels\" id=\"labels%1\"><tr>%2</tr></table>")
      .arg(newsId, getHtmlLabels(row));

  const bool ltr = !feedsModel_->dataField(directionIndex, "layoutDirection").toInt();
  const QString cssStr = cssString_.
      arg(ltr ? "left" : "right").  // text-align
      arg(ltr ? "ltr" : "rtl").    // direction
      arg(ltr ? "right" : "left");  // "Date" text-align

  const QString separatorColor = qApp->palette().color(QPalette::Dark).name();
  QString htmlStr = (ltr ? htmlString_ : htmlRtlString_)
      .arg(cssStr, titleString, dateString, authorString,
           cached.sanitizedContent, separatorColor);

  // QTextDocument lays out the standalone zero-width anchor before the table
  // as a real text line.  Put it inside the existing title row instead so it
  // remains addressable without creating an empty line above the article.
  htmlStr.replace("<td class=\"title\">",
                  "<td class=\"title\"><a name=\"article-" + newsId +
                  "\">&#8203;</a>");
  const qint64 prepareMs = renderTimer.restart();
  articleView_->setArticleHtml(htmlStr, preservePosition);
  if (!ltr)
    makeRtlAlignmentAbsolute(articleView_->document());
  const qint64 setHtmlMs = renderTimer.elapsed();
  const qint64 totalMs = prepareMs + setHtmlMs;
  if (htmlStr.size() <= 128 * 1024 && totalMs >= 20) {
    qInfo().noquote() << QStringLiteral(
        "[perf] NewsTabWidget::updateArticleView(news=%1): total=%2 ms (prepare=%3, setHtml=%4, chars=%5, cached=%6)")
        .arg(newsIdInt).arg(totalMs).arg(prepareMs).arg(setHtmlMs)
        .arg(htmlStr.size()).arg(wasCached ? 1 : 0);
  }
}

void NewsTabWidget::retryNewspaper(quint64 request, int refresh)
{
  QTimer::singleShot(100, this, [this, request, refresh] {
    if (request != renderRequest_ || mainApp->isClosing() || mainWindow_->newsLayout_ != 1) return;
    // Avoid walking the whole model on every tick during a long write.
    if (!Database::tryAccess().owns_lock()) return retryNewspaper(request, refresh);
    loadNewspaper(refresh);
  });
}

void NewsTabWidget::loadNewspaper(int refresh)
{
  if (!supportsArticles() || mainWindow_->newsLayout_ != 1) return;
  const quint64 request = ++renderRequest_;
  QString htmlStr;
  bool ltr = true;

  if (type_ == TabTypeFeed) {
    QModelIndex feedIndex = feedsModel_->indexById(feedId_);
    ltr = !feedsModel_->dataField(feedIndex, "layoutDirection").toInt();
  }

  if (newspaperCacheAutoLoadImages_ != autoLoadImages_) {
    newspaperCache_.clear();
    newspaperCacheAutoLoadImages_ = autoLoadImages_;
  }

  const int rowCount = newsModel_->rowCount();
  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  QVector<int> uncachedIds;
  QSet<int> activeIds;
  activeIds.reserve(rowCount);
  for (int idx = 0; idx < rowCount; ++idx) {
    const int newsIdInt = newsModel_->index(idx, idCol).data(Qt::EditRole).toInt();
    activeIds.insert(newsIdInt);
    if (!newspaperCache_.contains(newsIdInt))
      uncachedIds.append(newsIdInt);
  }
  const auto bodies = newsModel_->articleBodies(uncachedIds);
  if (!bodies) {
    if (refresh == RefreshAll && !articleView_->document()->isEmpty()) {
      articleView_->beginArticles();
      articleView_->setArticleHtml(QString());
    }
    retryNewspaper(request, refresh);
    return;
  }
  articleView_->beginArticles();
  articleView_->setPreloadPages(effectivePreloadPages());

  QHash<int, QString> feedIconHtmlById;
  QString cssStr = cssString_.arg(ltr ? "left" : "right")
      .arg(ltr ? "ltr" : "rtl").arg(ltr ? "right" : "left");
  QString body;
  for (int idx = 0; idx < rowCount; ++idx) {
    const int newsIdInt = newsModel_->index(idx, idCol).data(Qt::EditRole).toInt();
    const QString newsId = QString::number(newsIdInt);

    const QUrl baseUrl = articleUrl(idx);
    linkNewsString_ = baseUrl.toString();
    const QString linkString = ArticleContent::isExternalLink(baseUrl)
        ? escapeHtmlAttr(linkNewsString_) : QString();

    const int feedId = newsModel_->dataField(idx, "feedId").toInt();
    const QModelIndex feedIndex = feedsModel_->indexById(feedId);

    QString iconStr = "qrc:/icons/article-read";
    QString titleStyle = "read";
    if (newsModel_->dataField(idx, "new").toInt() == 1) {
      iconStr = "qrc:/icons/article-new";
      titleStyle = "unread";
    } else if (newsModel_->dataField(idx, "read").toInt() == 0) {
      iconStr = "qrc:/icons/article-unread";
      titleStyle = "unread";
    }
    using ArticleLinks::Action;
    auto button = [&](Action action, const QString &name, const QString &icon, const QString &title) {
      return QStringLiteral("<a href=\"%1\" title=\"%2\"><img width='16' height='16' "
                            "class='%3' id=\"%4%5\" src=\"%6\"/></a>")
          .arg(ArticleLinks::href(action, newsIdInt), title.toHtmlEscaped(),
               ArticleLinks::iconClass(), name, newsId, icon);
    };
    const QString readImg = button(Action::Read, "readAction", iconStr, tr("Mark Read/Unread"));

    auto feedIconIt = feedIconHtmlById.constFind(feedId);
    if (feedIconIt == feedIconHtmlById.cend()) {
      QString source = QStringLiteral("qrc:/icons/feed-default");
      QPixmap icon = feedsModel_->customFeedPixmap(feedIndex);
      if (!icon.isNull()) {
        // Keep up to 2x resolution for the 16px newspaper icon.
        if (icon.width() > 32 || icon.height() > 32)
          icon = icon.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QBuffer png;
        if (png.open(QIODevice::WriteOnly) && icon.save(&png, "PNG"))
          source = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.data().toBase64());
      }
      const QString iconHtml = QStringLiteral("<img width='16' height='16' class='%1' src=\"%2\"/>")
          .arg(ArticleLinks::iconClass(), escapeHtmlAttr(source));
      feedIconIt = feedIconHtmlById.insert(feedId, iconHtml);
    }
    const QString &feedImg = feedIconIt.value();

    QString titleString = escapeHtmlAttr(newsModel_->dataField(idx, "title").toString());
    if (!linkString.isEmpty()) {
      titleString = QString("<a href=\"%1\" class=\"%2\" id=\"title%3\">%4</a>").
          arg(linkString, titleStyle, newsId, titleString);
    }

    const QString dateString = formatArticleDate(idx);
    const CachedArticle &cached = prepareCachedArticle(
        idx, newsIdInt, baseUrl, feedIndex, *bodies);
    const QString authorString = cached.sanitizedAuthor +
        QString("<table class=\"labels\" id=\"labels%1\"><tr>%2</tr></table>")
        .arg(newsId, getHtmlLabels(idx));

    iconStr = (newsModel_->dataField(idx, "starred").toInt() == 1)
        ? QStringLiteral("qrc:/icons/article-starred")
        : QStringLiteral("qrc:/icons/article-unstarred");
    const QString starAction = QStringLiteral("<span class='star-action'>%1</span>")
        .arg(button(Action::Star, "starAction", iconStr, tr("Star Article")));
    const QString labelsMenu = QStringLiteral("<span class='labels-menu'>%1</span>")
        .arg(button(Action::Labels, "labelsMenu", "qrc:/icons/label-yellow", tr("Label")));
    const QString shareMenu = QStringLiteral("<span class='share-menu'>%1</span>")
        .arg(button(Action::Share, "shareMenu", "qrc:/icons/share", tr("Share")));
    const QString openBrowserAction = QStringLiteral("<span class='open-browser'>%1</span>")
        .arg(button(Action::Open, "openBrowser", "qrc:/icons/article-open-in-browser", tr("Open")));
    const QString deleteAction = QStringLiteral("<span class='delete-action'>%1</span>")
        .arg(button(Action::Delete, "deleteAction", "qrc:/icons/item-delete", tr("Delete")));
    const QString actionNews = starAction % " &nbsp; " % labelsMenu % " &nbsp; " % shareMenu %
        " &nbsp; " % openBrowserAction % " &nbsp; " % deleteAction;

    const QString border = (idx + 1 == rowCount) ? QStringLiteral("0") : QStringLiteral("1");
    if (ltr) {
      htmlStr = newspaperHtml_.arg(newsId, border, readImg, feedImg, titleString,
                                   dateString, authorString, cached.sanitizedContent, actionNews);
    } else {
      htmlStr = newspaperHtmlRtl_.arg(newsId, border, readImg, feedImg, titleString,
                                      dateString, authorString, cached.sanitizedContent, actionNews);
    }

    body += htmlStr;
  }

  for (auto it = newspaperCache_.begin(); it != newspaperCache_.end();) {
    if (!activeIds.contains(it.key()))
      it = newspaperCache_.erase(it);
    else
      ++it;
  }

  cssStr += QStringLiteral("\n.title img { vertical-align: middle; }");
  QString html = newspaperHeadHtml_.arg(cssStr);
  html.replace("</body>", body + "</body>");
  articleView_->setArticleHtml(html, refresh != RefreshAll);
  if (!ltr)
    makeRtlAlignmentAbsolute(articleView_->document());
}

/** @brief Asynchorous update web view
 *----------------------------------------------------------------------------*/

void NewsTabWidget::hideArticleContent()
{
  if (mainWindow_->newsLayout_ == 1) return;
  ++renderRequest_;

  articleView_->beginArticles();
  articleView_->setArticleHtml(QString());
}

void NewsTabWidget::slotLinkClicked(QUrl url)
{
  if (ArticleLinks::isAnchor(url)) {
    articleView_->scrollToAnchor(url.path());
    return;
  }
  if (ArticleLinks::isAction(url)) {
    // Publisher HTML is never allowed to contain this scheme.
    actionNewspaper(url);
    return;
  }
  openUrl(url);
}
//----------------------------------------------------------------------------
void NewsTabWidget::slotLinkHovered(const QString &link)
{
  if (ArticleLinks::isAction(QUrl(link))) return;

  mainWindow_->statusBar()->showMessage(link.simplified(), 3000);
}
//----------------------------------------------------------------------------

//----------------------------------------------------------------------------
void NewsTabWidget::slotLoadStarted()
{
  imageLoadProgress_->setValue(0);
  if (mainWindow_->newsLayout_ != 1)
    imageLoadProgress_->show();
}
//----------------------------------------------------------------------------
void NewsTabWidget::slotLoadFinished(bool)
{
  imageLoadProgress_->hide();
}

/** @brief Go to short news content
 *----------------------------------------------------------------------------*/

/** @brief Open news in external browser
 *----------------------------------------------------------------------------*/
void NewsTabWidget::openInExternalBrowserNews()
{
  if (type_ == TabTypeDownloads) return;

  QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(0);
  QSet<int> feedIds;
  QVector<int> unreadIds;

  int cnt = indexes.count();
  if (cnt == 0) return;

  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  const int feedIdCol = newsModel_->fieldIndex(QStringLiteral("feedId"));
  const int readCol = newsModel_->fieldIndex(QStringLiteral("read"));
  const int newCol = newsModel_->fieldIndex(QStringLiteral("new"));

  for (int i = cnt-1; i >= 0; --i) {
    QModelIndex curIndex = indexes.at(i);
    if (newsModel_->index(curIndex.row(), readCol).data(Qt::EditRole).toInt() == 0) {
      newsModel_->setData(newsModel_->index(curIndex.row(), newCol), 0);
      newsModel_->setData(newsModel_->index(curIndex.row(), readCol), 1);

      unreadIds.append(newsModel_->index(curIndex.row(), idCol).data(Qt::EditRole).toInt());
      feedIds.insert(newsModel_->index(curIndex.row(), feedIdCol).data(Qt::EditRole).toInt());
    }

    openUrl(articleUrl(curIndex.row()));
  }

  if (!unreadIds.isEmpty()) {
    if (!execBatchNewsUpdate(QStringLiteral("UPDATE news SET new=0, read=1"), unreadIds)) {
      revertAndRefreshNewsModel();
      return;
    }
    notifyFeedsUpdated(feedIds);
    newsView_->viewport()->update();
  }
}

void NewsTabWidget::setNewsLayout()
{
  if (type_ >= TabTypeDownloads) return;

  switch (mainWindow_->newsLayout_) {
  case 1:
    imageLoadProgress_->hide();
    newsWidget_->setVisible(false);
    loadNewspaper();
    break;
  default:
    newsWidget_->setVisible(true);
    updateArticleView(newsView_->currentIndex());
  }
}

/** @brief Set browser position
 *----------------------------------------------------------------------------*/
void NewsTabWidget::setBrowserPosition()
{
  if (type_ >= TabTypeDownloads) return;

  int idx = newsTabWidgetSplitter_->indexOf(webWidget_);

  switch (mainWindow_->browserPosition_) {
  case TOP_POSITION: case LEFT_POSITION:
    newsTabWidgetSplitter_->insertWidget(0, newsTabWidgetSplitter_->widget(idx));
    break;
  default:
    newsTabWidgetSplitter_->insertWidget(1, newsTabWidgetSplitter_->widget(idx));
  }

  switch (mainWindow_->browserPosition_) {
  case RIGHT_POSITION: case LEFT_POSITION:
    newsTabWidgetSplitter_->setOrientation(Qt::Horizontal);
    newsTabWidgetSplitter_->setStyleSheet(
          QString("QSplitter::handle {background: qlineargradient("
                  "x1: 0, y1: 0, x2: 0, y2: 1,"
                  "stop: 0 %1, stop: 0.07 %2);}").
          arg(newsPanelWidget_->palette().window().color().name()).
          arg(qApp->palette().color(QPalette::Mid).name()));
    break;
  default:
    newsTabWidgetSplitter_->setOrientation(Qt::Vertical);
    newsTabWidgetSplitter_->setStyleSheet(
          QString("QSplitter::handle {background: %1; margin-top: 1px; margin-bottom: 1px;}").
          arg(qApp->palette().color(QPalette::Mid).name()));
  }

  newsTabWidgetSplitter_->setChildrenCollapsible(false);
}

/** @brief Close tab while press X-button
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotTabClose()
{
  mainWindow_->slotCloseTab(mainWindow_->stackedWidget_->indexOf(this));
}

/** @brief Open link
 *----------------------------------------------------------------------------*/

/** @brief Open link in browser
 *----------------------------------------------------------------------------*/
bool NewsTabWidget::openUrl(const QUrl &url)
{
  if (!ArticleContent::isExternalLink(url)) return false;
  return mainWindow_->openArticleUrl(url);
}
//----------------------------------------------------------------------------
void NewsTabWidget::appendSearchFilter(QString &filterStr)
{
  // Navigation and article-list filters apply the current search immediately.
  articleSearchTimer_->stop();

  const QString objectName = findText_->findGroup_->checkedAction()->objectName();
  if (objectName == QLatin1String("findInBrowserAct"))
    return;

  QString findText = findText_->text();
  if (findText.isEmpty())
    return;

  findText.replace(QLatin1String("'"), QLatin1String("''"));
  findText.replace(QLatin1String("!"), QLatin1String("!!"));
  findText.replace(QLatin1String("%"), QLatin1String("!%"));
  findText.replace(QLatin1String("_"), QLatin1String("!_"));
  findText = findText.toUpper();

  if (objectName == QLatin1String("findTitleAct")) {
    filterStr.append(
        QStringLiteral(" AND UPPER(title) LIKE '%%1%' ESCAPE '!'").arg(findText));
  } else if (objectName == QLatin1String("findAuthorAct")) {
    filterStr.append(
        QStringLiteral(" AND UPPER(author_name) LIKE '%%1%' ESCAPE '!'").arg(findText));
  } else if (objectName == QLatin1String("findCategoryAct")) {
    filterStr.append(
        QStringLiteral(" AND UPPER(category) LIKE '%%1%' ESCAPE '!'").arg(findText));
  } else if (objectName == QLatin1String("findContentAct")) {
    filterStr.append(
        QStringLiteral(" AND (UPPER(content) LIKE '%%1%' ESCAPE '!' OR UPPER(description) LIKE '%%1%' ESCAPE '!')")
        .arg(findText));
  } else if (objectName == QLatin1String("findLinkAct")) {
    filterStr.append(
        QStringLiteral(" AND (UPPER(link_href) LIKE '%%1%' ESCAPE '!' "
                       "OR UPPER(link_alternate) LIKE '%%1%' ESCAPE '!')")
        .arg(findText));
  } else {
    filterStr.append(
        QStringLiteral(" AND (UPPER(title) LIKE '%%1%' ESCAPE '!' OR UPPER(author_name) LIKE '%%1%' ESCAPE '!' "
                       "OR UPPER(category) LIKE '%%1%' ESCAPE '!' OR UPPER(content) LIKE '%%1%' ESCAPE '!' "
                       "OR UPPER(description) LIKE '%%1%' ESCAPE '!')")
        .arg(findText));
  }
}

//----------------------------------------------------------------------------
void NewsTabWidget::slotFindText()
{
  if (mainApp->isClosing()) return;

  if (findText_->findGroup_->checkedAction()->objectName() == "findInBrowserAct") {
    articleView_->highlightText(findText_->text());
  } else {
    int newsId = newsModel_->dataField(newsView_->currentIndex().row(), "id").toInt();
    // Remember an article hidden by the query, but prefer a newer selection.
    const bool clearing = findText_->text().isEmpty();
    const bool restoring = clearing && newsId <= 0 && filteredOutNewsId_ > 0;
    if (restoring) newsId = filteredOutNewsId_;
    if (clearing || newsId > 0) filteredOutNewsId_ = -1;

    QString filterStr;
    switch (type_) {
    case TabTypeUnread:
    case TabTypeStar:
    case TabTypeDel:
    case TabTypeLabel:
      filterStr = categoryFilterStr_;
      break;
    default:
      filterStr = feedFilterStr_;
    }

    appendSearchFilter(filterStr);

    newsModel_->setFilter(filterStr);

    QModelIndex index = newsModel_->index(0, newsModel_->fieldIndex("id"));
    QModelIndexList indexList = newsModel_->match(index, Qt::EditRole, newsId);
    if (indexList.count()) {
      int newsRow = indexList.first().row();
      const QModelIndex title = newsModel_->index(newsRow, newsModel_->fieldIndex("title"));
      newsView_->setCurrentIndex(title);
      if (restoring && mainWindow_->newsLayout_ != 1)
        updateArticleView(title);
    } else {
      if (!clearing && newsId > 0) filteredOutNewsId_ = newsId;
      currentNewsIdOld = newsId;
      hideArticleContent();
    }
    updateActionStates();
  }
}
//----------------------------------------------------------------------------
void NewsTabWidget::slotSelectFind()
{
  articleSearchTimer_->stop();
  articleView_->highlightText(QString());
  slotFindText();
  if (findText_->findGroup_->checkedAction()->objectName() == "findInBrowserAct") {
    articleView_->highlightText(findText_->text(), true);
    updateActionStates();
  }
}
//----------------------------------------------------------------------------
void NewsTabWidget::saveImageAs(const QUrl &url, const QByteArray &data)
{
  // URLs and inline MIME types need not match the validated image format.
  QBuffer buffer;
  buffer.setData(data);
  buffer.open(QIODevice::ReadOnly);
  QString format = QString::fromLatin1(QImageReader::imageFormat(&buffer)).toLower();
  if (format == QLatin1String("jpeg")) format = QStringLiteral("jpg");
  const QString caption = tr("Save Image As...");
  if (format.isEmpty()) {
    QMessageBox::warning(this, caption, tr("Could not determine the image format."));
    return;
  }

  QString name;
  if (ArticleContent::isRemoteImage(url))
    name = Common::cleanSuggestedFilename(QFileInfo(url.fileName()).completeBaseName());
  if (name.isEmpty() || name.toUtf8().size() > 240 || Common::isReservedDeviceName(name))
    name = QStringLiteral("image");

  Settings settings;
  const QString key = QStringLiteral("Settings/curDownloadLocation");
  const QDir dir = DownloadManager::saveDirectory(settings.value(key).toString());
  const QString extension = QLatin1Char('.') + format;
  QString path = QFileDialog::getSaveFileName(this, caption, dir.filePath(name + extension),
                                              tr("%1 Image (*.%2)").arg(format.toUpper(), format),
                                              nullptr, QFileDialog::DontConfirmOverwrite);
  if (path.isEmpty()) return;
  if (!path.endsWith(extension, Qt::CaseInsensitive) &&
      !(format == QLatin1String("jpg") && path.endsWith(QLatin1String(".jpeg"), Qt::CaseInsensitive)))
    path += extension;
  if (QFileInfo::exists(path) &&
      QMessageBox::question(this, caption,
                            tr("%1 already exists.\nDo you want to replace it?")
                                .arg(QDir::toNativeSeparators(path)),
                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
    return;

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
    QMessageBox::warning(this, caption, tr("Could not save %1:\n%2").arg(path, file.errorString()));
    return;
  }
  settings.setValue(key, QFileInfo(path).absolutePath());
}

void NewsTabWidget::showArticleContextMenu(const QPoint &p)
{
  QMenu menu(this);
  const QUrl link(articleView_->anchorAt(p));
  if (ArticleContent::isExternalLink(link)) {
    const bool email = link.scheme() == QLatin1String("mailto");
    menu.addAction(email ? tr("Open in Email Client") : tr("Open Link in Browser"),
                   this, [this, link]() { openUrl(link); });
    if (email && !link.path().isEmpty()) {
      menu.addAction(tr("Copy Email Address"), [link]() {
        QApplication::clipboard()->setText(link.path(QUrl::FullyDecoded));
      });
    } else {
      menu.addAction(tr("Copy Link Address"), [link]() {
        QApplication::clipboard()->setText(link.toString());
      });
    }
    if (!email) {
      menu.addAction(tr("Save Link As..."), this, [this, link]() {
        mainWindow_->downloadManager_->download(QNetworkRequest(link));
      });
    }
    menu.addSeparator();
  }

  const QUrl imageUrl = articleView_->imageAt(p);
  const bool remote = ArticleContent::isRemoteImage(imageUrl);
  if (remote || ArticleContent::isInlineImage(imageUrl)) {
    const QImage image = articleView_->image(imageUrl);
    if (remote) {
      menu.addAction(tr("Open Image in Browser"), this, [this, imageUrl]() {
        openUrl(imageUrl);
      });
    }
    const QByteArray data = articleView_->imageData(imageUrl);
    QAction *saveImage = menu.addAction(tr("Save Image As..."), this, [this, imageUrl, data]() {
      saveImageAs(imageUrl, data);
    });
    saveImage->setEnabled(!data.isEmpty());
    QAction *copyImage = menu.addAction(tr("Copy Image"), [image]() {
      QApplication::clipboard()->setImage(image);
    });
    copyImage->setEnabled(!image.isNull());
    if (remote) {
      menu.addAction(tr("Copy Image Address"), [imageUrl]() {
        QApplication::clipboard()->setText(imageUrl.toString());
      });
    }
    menu.addSeparator();
  }

  QAction *copy = menu.addAction(tr("Copy"), articleView_, &QTextEdit::copy);
  copy->setEnabled(articleView_->textCursor().hasSelection());
  menu.addAction(tr("Select All"), articleView_, &QTextEdit::selectAll);
  menu.addSeparator();
  menu.addAction(mainWindow_->autoLoadImagesToggle_);
  menu.addSeparator();
  menu.addAction(mainWindow_->savePageAsAct_);
  menu.addAction(mainWindow_->printPreviewAct_);
  menu.addAction(mainWindow_->printAct_);
  menu.exec(articleView_->viewport()->mapToGlobal(p));
}

/** @brief Set label for selected news
 *----------------------------------------------------------------------------*/
void NewsTabWidget::setLabelNews(int labelId)
{
  if (type_ >= TabTypeDownloads) return;

  const QList<QModelIndex> indexes = newsView_->selectionModel()->selectedRows(
        newsModel_->fieldIndex("label"));

  const int cnt = indexes.count();
  if (cnt == 0) return;

  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;

  const QString token = QString(",%1,").arg(labelId);
  bool setLabel = false;
  for (int i = cnt - 1; i >= 0; --i) {
    if (!indexes.at(i).data(Qt::EditRole).toString().contains(token)) {
      setLabel = true;
      break;
    }
  }

  const int idCol = newsModel_->fieldIndex(QStringLiteral("id"));
  QList<QModelIndex> deselectIndexes;
  bool modelChanged = false;
  if (!DbTransaction::run(db_, "Set article labels", [&](QSqlQuery &q) {
    if (!q.prepare(QStringLiteral("UPDATE news SET label=? WHERE id=?"))) return false;
    for (int i = cnt - 1; i >= 0; --i) {
      const QModelIndex index = indexes.at(i);
      QString strIdLabels = index.data(Qt::EditRole).toString();
      if (setLabel) {
        if (strIdLabels.contains(token)) continue;
        if (strIdLabels.isEmpty()) strIdLabels.append(QLatin1Char(','));
        strIdLabels.append(QString::number(labelId));
        strIdLabels.append(QLatin1Char(','));
      } else {
        strIdLabels.replace(token, QStringLiteral(","));
      }
      modelChanged = true;
      newsModel_->setData(index, strIdLabels);

      const int newsId = newsModel_->index(index.row(), idCol).data(Qt::EditRole).toInt();
      q.bindValue(0, strIdLabels);
      q.bindValue(1, newsId);
      if (!q.exec()) return false;
      if (newsId != currentNewsIdOld) {
        deselectIndexes.append(index);
      }
    }
    return true;
  })) {
    if (modelChanged) revertAndRefreshNewsModel();
    return;
  }
  access.unlock();
  for (const QModelIndex &index : std::as_const(deselectIndexes)) {
    newsView_->selectionModel()->select(
          index, QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
  }

  newsView_->viewport()->update();
  mainWindow_->recountCategoryCounts();
  if (mainWindow_->newsLayout_ == 1) loadNewspaper(RefreshWithPos);
  else updateArticleView(newsView_->currentIndex(), true);
}

void NewsTabWidget::slotNewslLabelClicked(QModelIndex index)
{
  if (!newsView_->selectionModel()->isSelected(index)) {
    newsView_->selectionModel()->clearSelection();
    newsView_->selectionModel()->select(
          index, QItemSelectionModel::Select|QItemSelectionModel::Rows);
  }
  mainWindow_->newsLabelMenu_->popup(
        newsView_->viewport()->mapToGlobal(newsView_->visualRect(index).bottomLeft()));
}

void NewsTabWidget::showLabelsMenu()
{
  if (type_ >= TabTypeDownloads) return;
  if (!newsView_->currentIndex().isValid()) return;

  for (int i = newsHeader_->count()-1; i >= 0; i--) {
    int lIdx = newsHeader_->logicalIndex(i);
    if (!newsHeader_->isSectionHidden(lIdx)) {
      int row = newsView_->currentIndex().row();
      slotNewslLabelClicked(newsModel_->index(row, lIdx));
      break;
    }
  }
}

void NewsTabWidget::reduceNewsList()
{
  resizeNewsList(-RESIZESTEP);
}

void NewsTabWidget::increaseNewsList()
{
  resizeNewsList(RESIZESTEP);
}

void NewsTabWidget::resizeNewsList(int delta)
{
  if (type_ >= TabTypeDownloads) return;

  const int index = newsTabWidgetSplitter_->indexOf(newsWidget_);
  if (index < 0) return;
  auto sizes = newsTabWidgetSplitter_->sizes();
  sizes[index] = qMax(0, sizes.at(index) + delta);
  newsTabWidgetSplitter_->setSizes(sizes);
}

void NewsTabWidget::applyPendingArticleSearch()
{
  if (articleSearchTimer_->isActive())
    slotFindText();
  while (newsModel_->canFetchMore())
    newsModel_->fetchMore();
}

// Scan in display order, excluding the stop row. Never wrap implicitly.
int NewsTabWidget::findUnreadNews(bool next, int start, int stop) const
{
  const int read = newsModel_->fieldIndex(QStringLiteral("read"));
  const int count = newsModel_->rowCount();
  for (int row = start; row >= 0 && row < count && row != stop; row += next ? 1 : -1) {
    if (newsModel_->index(row, read).data(Qt::EditRole).toInt() == 0)
      return row;
  }
  return -1;
}

/** @brief Set tab title
 *----------------------------------------------------------------------------*/
void NewsTabWidget::setTextTab(const QString &text)
{
  int padding = 15;

  if (closeButton_->isHidden())
    padding = 0;

  const QMargins margins = newsTitleLabel_->layout()->contentsMargins();
  QString textTab = newsTextTitle_->fontMetrics().elidedText(
        text, Qt::ElideRight, newsTitleLabel_->width() - 16 - 3 - padding
        - margins.left() - margins.right());
  newsTextTitle_->setText(textTab);
  tabTitle_ = text;
  newsTitleLabel_->setToolTip(ToolTip::wrapAsHtml(text));

  emit signalSetTextTab(text, this);
}

/** @brief Share news
 *----------------------------------------------------------------------------*/
void NewsTabWidget::slotShareNews(QAction *action)
{
  QList<QModelIndex> indexes;
  if (type_ < TabTypeDownloads) {
    indexes = newsView_->selectionModel()->selectedRows(0);
  }
  if (indexes.isEmpty()) {
    ShareServiceLoader::writeDiagnostic(
        QStringLiteral("service '%1' not opened: no article is selected")
        .arg(action->objectName()));
    return;
  }

  ShareServiceLoader::writeDiagnostic(
      QStringLiteral("triggered service '%1' for %2 article(s)")
      .arg(action->objectName()).arg(indexes.count()));

  for (int i = indexes.count()-1; i >= 0; --i) {
    QString title;
    QString linkString;
    if (type_ < TabTypeDownloads) {
      title = newsModel_->dataField(indexes.at(i).row(), "title").toString();
      linkString = getLinkNews(indexes.at(i).row());
    }

    QString error;
    const QUrl url = ShareServiceLoader::createUrl(
        action->data().toString(), title, linkString, &error);
    if (url.isEmpty()) {
      const QString message = tr("Cannot create the sharing URL for %1:\n%2")
          .arg(action->text(), error);
      ShareServiceLoader::writeDiagnostic(message);
      QMessageBox::warning(mainWindow_, tr("Article sharing"), message);
      continue;
    }
    if (!mainApp->openExternalUrl(url)) {
      const QString message = tr("The system could not open the sharing URL for %1.")
          .arg(action->text());
      ShareServiceLoader::writeDiagnostic(message);
      QMessageBox::warning(mainWindow_, tr("Article sharing"), message);
    }
  }
}
//-----------------------------------------------------------------------------
bool NewsTabWidget::canApplyBulkAction() const
{
  // A pending edit can either narrow or expand the visible list.
  return supportsArticles() && !mainApp->isClosing() &&
      !articleSearchTimer_->isActive() && newsModel_->rowCount() > 0 &&
      !newsModel_->lastError().isValid();
}

void NewsTabWidget::updateActionStates()
{
  if (mainWindow_->currentNewsTab != this) return;

  const bool hasSelection = supportsArticles() &&
      !newsView_->selectionModel()->selectedRows(0).isEmpty();
  const bool hasArticle = supportsArticles() &&
      articleView_ && !articleView_->document()->isEmpty();
  mainWindow_->updateNewsActionStates(hasSelection, canApplyBulkAction(), hasArticle);
}
//-----------------------------------------------------------------------------
int NewsTabWidget::getUnreadCount(QString countString)
{
  if (countString.isEmpty()) return 0;

  countString.remove(QRegularExpression("[()]", QRegularExpression::DotMatchesEverythingOption));
  switch (type_) {
  case TabTypeUnread:
    return countString.toInt();
  case TabTypeStar:
  case TabTypeLabel:
    return countString.section("/", 0, 0).toInt();
  default:
    return 0;
  }
}

QUrl NewsTabWidget::articleUrl(int row) const
{
  const int feedId = newsModel_->dataField(row, "feedId").toInt();
  const QModelIndex feed = feedsModel_->indexById(feedId);
  const QUrl base(feedsModel_->dataField(feed, "xmlUrl").toString());
  const QUrl home(feedsModel_->dataField(feed, "htmlUrl").toString());
  QString link = newsModel_->dataField(row, "link_href").toString();
  if (link.isEmpty()) link = newsModel_->dataField(row, "link_alternate").toString();
  return ArticleContent::resolveArticleUrl(base, home, link);
}

QString NewsTabWidget::getLinkNews(int row)
{
  QString linkString = newsModel_->dataField(row, "link_href").toString();
  if (linkString.isEmpty())
    linkString = newsModel_->dataField(row, "link_alternate").toString();
  return linkString.simplified();
}

QString NewsTabWidget::getHtmlLabels(int row)
{
  QStringList strLabelIdList = newsModel_->dataField(row, "label").toString().
      split(",", Qt::SkipEmptyParts);
  QString labelsString;
  QList<QTreeWidgetItem *> labelListItems = mainWindow_->categoriesTree_->getLabelListItems();
  for (QTreeWidgetItem *item : std::as_const(labelListItems)) {
    if (strLabelIdList.contains(item->text(2))) {
      strLabelIdList.removeOne(item->text(2));
      const QString source = item->data(0, CategoriesTreeWidget::ImageRole).toString();
      labelsString.append(QStringLiteral("<td><img width='16' height='16' class='%1' "
                                         "src=\"%2\"/></td>")
                          .arg(ArticleLinks::iconClass(), source));
      labelsString.append("<td>" % item->text(0).toHtmlEscaped());
      if (strLabelIdList.count())
        labelsString.append(",");
      labelsString.append("</td>");
    }
  }
  return labelsString;
}

void NewsTabWidget::actionNewspaper(QUrl url)
{
  if (mainWindow_->newsLayout_ != 1) return;
  using ArticleLinks::Action;
  Action action;
  int newsId;
  if (!ArticleLinks::parseAction(url, action, newsId)) return;
  QModelIndex first = newsModel_->index(0, newsModel_->fieldIndex("id"));
  const QModelIndexList matches = newsModel_->match(first, Qt::EditRole, newsId, 1, Qt::MatchExactly);
  if (matches.isEmpty()) return;
  const QModelIndex index = matches.first();
  const int row = index.row();
  if (action == Action::Read) {
    const int nextRead = newsModel_->dataField(row, "read").toInt() ? 0 : 1;
    slotSetItemRead(index, nextRead);
    if (!articleView_->updateArticleReadState(newsId, false, nextRead != 0))
      loadNewspaper(RefreshWithPos);
  } else if (action == Action::Star) {
    const int nextStar = newsModel_->dataField(row, "starred").toInt() ? 0 : 1;
    slotSetItemStar(newsModel_->index(row, newsModel_->fieldIndex("starred")), nextStar);
    if (!articleView_->updateArticleStarState(newsId, nextStar != 0))
      loadNewspaper(RefreshWithPos);
  } else if (action == Action::Open) {
    openUrl(articleUrl(row));
  } else if (action == Action::Labels || action == Action::Share || action == Action::Delete) {
    newsView_->selectionModel()->clearSelection();
    newsView_->selectionModel()->select(index, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    currentNewsIdOld = newsId;
    if (action == Action::Labels) mainWindow_->newsLabelMenu_->popup(QCursor::pos());
    else if (action == Action::Share) mainWindow_->shareMenu_->popup(QCursor::pos());
    else deleteNews();
  }
}
