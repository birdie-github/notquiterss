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
#include "notificationswidget.h"
#include "widgets/appicon.h"
#include "common/tooltip.h"
#include <QPointer>
#include <QScreen>

#include "app/mainapplication.h"
#include "articles/cleanup/newsretention.h"
#include "articles/rendering/articlecontent.h"
#include "notificationsfeeditem.h"
#include "notificationsnewsitem.h"
#include "preferences/optionsdialog.h"
#include "preferences/pages/notificationssettingspage.h"

NotificationWidget::NotificationWidget(QList<int> idFeedList,
                                       QList<int> cntNewNewsList,
                                       QList<int> idColorList,
                                       QStringList colorList,
                                       QWidget *parentWidget,
                                       QWidget *parent)
  : QWidget(parent)
  , idFeedList_(idFeedList)
{
  Qt::WindowFlags flags;
#ifdef Q_OS_MAC
  flags = Qt::FramelessWindowHint | Qt::SplashScreen | Qt::X11BypassWindowManagerHint | Qt::WindowStaysOnTopHint;
#else
  flags = Qt::FramelessWindowHint | Qt::Tool | Qt::X11BypassWindowManagerHint | Qt::WindowStaysOnTopHint;
#endif
  setWindowFlags(flags);

  setAttribute(Qt::WA_TranslucentBackground);
  setFocusPolicy(Qt::NoFocus);
  setAttribute(Qt::WA_AlwaysShowToolTips);

  int numberItems;
  int widthList;
  const auto *mainWindow = mainApp->mainWindow();
  const auto *options = idFeedList.isEmpty() ? qobject_cast<OptionsDialog *>(parentWidget) : nullptr;
  const auto [fontFamily, fontSize, textColor, backgroundColor, linkColor] = options
      ? options->notificationPreviewAppearance()
      : OptionsDialog::NotificationAppearance{
          mainWindow->notificationFontFamily_, mainWindow->notificationFontSize_,
          mainWindow->notifierTextColor_, mainWindow->notifierBackgroundColor_,
          mainWindow->linkColor_};
  const auto *notifier = options ? options->notifierPage() : nullptr;
  bool showTitlesFeedsNotify;
  bool showIconFeedNotify;
  bool showButtonMarkAllNotify;
  bool showButtonMarkReadNotify;
  bool showButtonExBrowserNotify;
  bool showButtonDeleteNotify;

  if (idFeedList.count() || !notifier) {
    screen_ = mainWindow->screenNotify_;
    position_ = mainWindow->positionNotify_;
    transparency_ = mainWindow->transparencyNotify_;
    timeShowNews_ = mainWindow->timeShowNewsNotify_;
    numberItems = mainWindow->countShowNewsNotify_;
    widthList = mainWindow->widthTitleNewsNotify_;

    showTitlesFeedsNotify = mainWindow->showTitlesFeedsNotify_;
    showIconFeedNotify = mainWindow->showIconFeedNotify_;
    showButtonMarkAllNotify = mainWindow->showButtonMarkAllNotify_;
    showButtonMarkReadNotify = mainWindow->showButtonMarkReadNotify_;
    showButtonExBrowserNotify = mainWindow->showButtonExBrowserNotify_;
    showButtonDeleteNotify = mainWindow->showButtonDeleteNotify_;
    closeNotify_ = mainWindow->closeNotify_;
  } else {
    const int screenIdx = notifier->screenNotify_->currentIndex();
    screen_ = screenIdx >= 0 ? screenIdx - 1 : mainWindow->screenNotify_;
    position_ = notifier->positionNotify_->currentIndex();
    transparency_ = notifier->transparencyNotify_->value();
    timeShowNews_ = notifier->timeShowNewsNotify_->value();
    numberItems = notifier->countShowNewsNotify_->value();
    widthList = notifier->widthTitleNewsNotify_->value();

    showTitlesFeedsNotify = notifier->showTitlesFeedsNotify_->isChecked();
    showIconFeedNotify = notifier->showIconFeedNotify_->isChecked();
    showButtonMarkAllNotify = notifier->showButtonMarkAllNotify_->isChecked();
    showButtonMarkReadNotify = notifier->showButtonMarkReadNotify_->isChecked();
    showButtonExBrowserNotify = notifier->showButtonExBrowserNotify_->isChecked();
    showButtonDeleteNotify = notifier->showButtonDeleteNotify_->isChecked();
    closeNotify_ = notifier->closeNotify_->isChecked();

    for (int i = 0; i < 10; i++) {
      cntNewNewsList << 9;
    }
  }

  if (screen_ == -1) {
    screen_ = QGuiApplication::screens().indexOf(mainWindow->screen());
  }

  int transparency = 255*(100-transparency_)/100;
  QColor color(backgroundColor);
  int redColor = color.red()-20;
  if (redColor < 0) redColor = 0;
  int greenColor = color.green()-20;
  if (greenColor < 0) greenColor = 0;
  int blueColor = color.blue()-20;
  if (blueColor < 0) blueColor = 0;

  iconTitle_ = new QLabel(this);
  QPixmap titleIcon(":/icons/application-64");
  const qreal iconScale = devicePixelRatioF();
  const int iconPixels = qRound(16 * iconScale);
  titleIcon = titleIcon.scaled(iconPixels, iconPixels, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation);
  titleIcon.setDevicePixelRatio(iconScale);
  iconTitle_->setPixmap(titleIcon);
  iconTitle_->setStyleSheet("background: none;");
  textTitle_ = new QLabel(this);
  textTitle_->setStyleSheet("background: none;");

  closeButton_ = new QToolButton(this);
  closeButton_->setToolTip(tr("Close"));
  closeButton_->setStyleSheet(AppIcon::styleSheet(QStringLiteral(
        "QToolButton { border: none; padding: 0px; background: none; "
        "image: url(:/icons/close); }"
        "QToolButton:hover {"
        "image: url(:/icons/close-hover); }")));

  QHBoxLayout *titleLayout = new QHBoxLayout();
  titleLayout->setContentsMargins(4, 4, 4, 4);
  titleLayout->setSpacing(5);
  titleLayout->addWidget(iconTitle_);
  titleLayout->addWidget(textTitle_, 1);
  titleLayout->addWidget(closeButton_);

  QWidget *titlePanel_ = new QWidget(this);
  titlePanel_->setCursor(Qt::PointingHandCursor);
  titlePanel_->setObjectName("titleNotification");
  titlePanel_->setLayout(titleLayout);
  titlePanel_->installEventFilter(this);
  titlePanel_->setStyleSheet(QString("#titleNotification { background: rgba(%1, %2, %3, %4); }").
                             arg(redColor).arg(greenColor).
                             arg(blueColor).arg(transparency));

  numPage_ = new QLabel(this);
  numPage_->setStyleSheet("background: none;");

  ToolButton *markAllReadButton_ = new ToolButton(this);
  markAllReadButton_->setToolTip(tr("Mark All News Read"));
  markAllReadButton_->setIcon(AppIcon::icon(":/icons/mark-read-all"));
  markAllReadButton_->setAutoRaise(true);
  markAllReadButton_->setStyleSheet("background: none;");
  prevButton_ = new ToolButton(this);
  prevButton_->setIcon(AppIcon::icon(":/icons/arrow-left"));
  prevButton_->setToolTip(tr("Previous Page"));
  prevButton_->setEnabled(false);
  prevButton_->setAutoRaise(true);
  prevButton_->setStyleSheet("background: none;");
  nextButton_ = new ToolButton(this);
  nextButton_->setIcon(AppIcon::icon(":/icons/arrow-right"));
  nextButton_->setToolTip(tr("Next Page"));
  nextButton_->setAutoRaise(true);
  nextButton_->setStyleSheet("background: none;");

  QHBoxLayout *bottomLayout = new QHBoxLayout();
  bottomLayout->setContentsMargins(2, 2, 2, 2);
  bottomLayout->setSpacing(1);
  bottomLayout->addSpacing(3);
  bottomLayout->addWidget(numPage_);
  bottomLayout->addStretch(1);
  if (showButtonMarkAllNotify) {
    bottomLayout->addWidget(markAllReadButton_);
    bottomLayout->addSpacing(5);
  }
  bottomLayout->addWidget(prevButton_);
  bottomLayout->addWidget(nextButton_);
  bottomLayout->addSpacing(3);

  QWidget *bottomPanel_ = new QWidget(this);
  bottomPanel_->setObjectName("bottomNotification");
  bottomPanel_->setLayout(bottomLayout);
  bottomPanel_->setStyleSheet(QString("#bottomNotification { background: rgba(%1, %2, %3, %4); }").
                              arg(redColor).arg(greenColor).
                              arg(blueColor).arg(transparency));

  stackedWidget_ = new QStackedWidget(this);
  stackedWidget_->setStyleSheet("background: none;");

  QVBoxLayout *mainLayout = new QVBoxLayout();
  mainLayout->setContentsMargins(1, 1, 1, 1);
  mainLayout->setSpacing(0);
  mainLayout->addWidget(titlePanel_);
  mainLayout->addWidget(stackedWidget_);
  mainLayout->addWidget(bottomPanel_);

  QWidget *mainWidget = new QWidget(this);
  mainWidget->setObjectName("notificationWidget");
  mainWidget->setLayout(mainLayout);
  mainWidget->setMouseTracking(true);
  mainWidget->setStyleSheet(QString("#notificationWidget { background: rgba(%1, %2, %3, %4); }").
                            arg(color.red()).arg(color.green()).
                            arg(color.blue()).arg(transparency));

  QVBoxLayout *layout = new QVBoxLayout();
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(mainWidget);

  setLayout(layout);

  addPage(false);
  int articleCount = 0;

  if (!idFeedList.isEmpty()) {
    int countItems = 0;
    for (int i = 0; i < idFeedList.count(); i++) {
      QSqlQuery q;
      QString qStr;
      QString titleFeed;
      QPixmap icon;
      int idFeed = idFeedList[i];
      int cntNews;

      qStr = QString("SELECT text, image, newCount, xmlUrl, htmlUrl FROM feeds WHERE id=='%1'").
          arg(idFeed);
      q.exec(qStr);
      if (q.next()) {
        cntNews = q.value(2).toInt();
        if (!cntNews)
          continue;

        titleFeed = q.value(0).toString();
        QByteArray byteArray = q.value(1).toByteArray();
        if (!byteArray.isNull()) {
          icon.loadFromData(QByteArray::fromBase64(byteArray));
        } else {
          icon.load(AppIcon::imagePath(":/icons/feed-default"));
        }
      } else {
        continue;
      }
      const QUrl feedUrl(q.value(3).toString());
      const QUrl homeUrl(q.value(4).toString());

      if (showTitlesFeedsNotify) {
        if (countItems >= (numberItems - 1)) {
          countItems = 1;
          addPage();
        } else countItems++;

        FeedItem *feedItem = new FeedItem(widthList, this);
        feedItem->setIcon(icon);
        feedItem->setFontTitle(QFont(fontFamily, fontSize, -1, true));
        feedItem->setColorText(textColor);
        feedItem->setTitle(titleFeed, cntNewNewsList[i]);
        pageLayout_->addWidget(feedItem);
      }

      int cntNewNews = 0;

      qStr = QString("SELECT id, title, starred, label, link_href, link_alternate FROM news WHERE new=1 AND feedId=='%1' ORDER BY received DESC").
          arg(idFeed);
      q.exec(qStr);
      while (q.next()) {
        if (cntNewNews >= cntNewNewsList[i]) break;
        else cntNewNews++;

        if (countItems >= numberItems) {
          addPage();
          if (showTitlesFeedsNotify) {
            countItems = 2;

            FeedItem *feedItem = new FeedItem(widthList, this);
            feedItem->setIcon(icon);
            feedItem->setFontTitle(QFont(fontFamily, fontSize, -1, true));
            feedItem->setColorText(textColor);
            feedItem->setTitle(titleFeed, cntNewNewsList[i]);
            pageLayout_->addWidget(feedItem);
          } else {
            countItems = 1;
          }
        } else countItems++;

        int idNews = q.value(0).toInt();
        idNewsList_.append(idNews);
        pendingNews_.insert(idNews);
        ++articleCount;
        NewsItem *newsItem = new NewsItem(idFeed, idNews, widthList, this);
        newsItem->setFontText(QFont(fontFamily, fontSize, QFont::Bold));
        newsItem->setText(q.value(1).toString());
        int index = idColorList.indexOf(idNews);
        if (index != -1)
          newsItem->setColorText(colorList.at(index), linkColor);
        else
          newsItem->setColorText(textColor, linkColor);
        newsItem->iconLabel_->setPixmap(icon);
        newsItem->iconLabel_->setToolTip(ToolTip::wrapAsHtml(titleFeed));
        newsItem->readButton_->setVisible(showButtonMarkReadNotify);
        newsItem->iconLabel_->setVisible(showIconFeedNotify);
        newsItem->openExternalBrowserButton_->setVisible(showButtonExBrowserNotify);
        newsItem->deleteButton_->setVisible(showButtonDeleteNotify);
        newsItem->setDeleteProtected(NewsRetention::isDeleteProtected(
            mainWindow->notDeleteStarred_, mainWindow->notDeleteLabeled_,
            q.value(2).toInt(), q.value(3).toString()));
        pageLayout_->addWidget(newsItem);

        connect(newsItem, &NewsItem::signalMarkRead, this, &NotificationWidget::slotMarkRead);
        connect(newsItem, &NewsItem::signalTitleClicked, this, &NotificationWidget::slotOpenNew);
        QString link = q.value(4).toString().trimmed();
        if (link.isEmpty()) link = q.value(5).toString().trimmed();
        const QUrl url = link.isEmpty() ? QUrl() : ArticleContent::resolveArticleUrl(feedUrl, homeUrl, link);
        newsItem->openExternalBrowserButton_->setEnabled(!url.isEmpty());
        connect(newsItem->openExternalBrowserButton_, &QAbstractButton::clicked, this,
                [this, newsItem, idFeed, idNews, url] {
          QPointer<NewsItem> item(newsItem);
          auto *window = mainApp->mainWindow();
          if (closing_ || !window || !window->openArticleUrl(url) || !item) return;
          item->setRead(true);
          slotMarkRead(idFeed, idNews, 1);
        });
        connect(newsItem, &NewsItem::signalDeleteNews, this, &NotificationWidget::slotDeleteNews);
      }
    }
  }
  // Review
  else {
    int countItems = 0;
    for (int i = 0; i < 10; i++) {
      if (showTitlesFeedsNotify) {
        if (countItems >= (numberItems - 1)) {
          countItems = 1;
          addPage();
        } else countItems++;

        FeedItem *feedItem = new FeedItem(widthList, this);
        feedItem->setIcon(QPixmap(AppIcon::imagePath(":/icons/feed-default")));
        feedItem->setFontTitle(QFont(fontFamily, fontSize, -1, true));
        feedItem->setColorText(textColor);
        feedItem->setTitle(QString("Title Feed %1").arg(i+1), 9);
        pageLayout_->addWidget(feedItem);
      }

      for (int y = 0; y < cntNewNewsList.at(i); y++) {
        if (countItems >= numberItems) {
          addPage();
          if (showTitlesFeedsNotify) {
            countItems = 2;

            FeedItem *feedItem = new FeedItem(widthList, this);
            feedItem->setIcon(QPixmap(AppIcon::imagePath(":/icons/feed-default")));
            feedItem->setFontTitle(QFont(fontFamily, fontSize, -1, true));
            feedItem->setColorText(textColor);
            feedItem->setTitle(QString("Title Feed %1").arg(i+1), 9);
            pageLayout_->addWidget(feedItem);
          } else {
            countItems = 1;
          }
        } else countItems++;

        ++articleCount;
        NewsItem *newsItem = new NewsItem(0, 0, widthList, this);
        newsItem->setFontText(QFont(fontFamily, fontSize, QFont::Bold));
        newsItem->setColorText(textColor, linkColor);
        newsItem->setText("Test News Test News Test News Test News Test News");
        newsItem->iconLabel_->setPixmap(QPixmap(AppIcon::imagePath(":/icons/feed-default")));
        newsItem->iconLabel_->setToolTip(QString("Title Feed %1").arg(i+1));
        newsItem->readButton_->setVisible(showButtonMarkReadNotify);
        newsItem->iconLabel_->setVisible(showIconFeedNotify);
        newsItem->openExternalBrowserButton_->setVisible(showButtonExBrowserNotify);
        newsItem->deleteButton_->setVisible(showButtonDeleteNotify);
        pageLayout_->addWidget(newsItem);
      }
    }
  }

  textTitle_->setText(tr("Incoming News: %1").arg(articleCount));
  nextButton_->setEnabled(stackedWidget_->count() > 1);

  pageLayout_->addStretch();
  numPage_->setText(QString(tr("Page %1 of %2").arg("1").arg(stackedWidget_->count())));

  showTimer_ = new QTimer(this);
  showTimer_->setSingleShot(true);
  connect(showTimer_, &QTimer::timeout, this, &NotificationWidget::requestClose);
  connect(closeButton_, &QAbstractButton::clicked, this, &NotificationWidget::requestClose);
  connect(prevButton_, &QAbstractButton::clicked, this, &NotificationWidget::previousPage);
  connect(nextButton_, &QAbstractButton::clicked, this, &NotificationWidget::nextPage);
  connect(markAllReadButton_, &QAbstractButton::clicked, this, &NotificationWidget::signalMarkAllRead);
  connect(markAllReadButton_, &QAbstractButton::clicked, this, &NotificationWidget::requestClose);

  if (timeShowNews_ != 0)
    showTimer_->start(timeShowNews_*1000);
}

NotificationWidget::~NotificationWidget()
{

}

void NotificationWidget::showEvent(QShowEvent*)
{
  const QList<QScreen *> screens = QGuiApplication::screens();
  // Fall back if the main window has no screen or a saved monitor was removed.
  QScreen *screen = screen_ >= 0 && screen_ < screens.size()
      ? screens.at(screen_) : QGuiApplication::primaryScreen();
  if (!screen) return;
  const QRect available = screen->availableGeometry();
  QPoint point;
  switch (position_) {
  case 0:
    point = available.topLeft();
    break;
  case 1:
    point = available.topRight() - QPoint(width(), 0);
    break;
  case 2:
    point = available.bottomLeft() - QPoint(0, height());
    break;
  default:
    point = available.bottomRight() - QPoint(width(), height());
    break;
  }
  move(point);
}

bool NotificationWidget::eventFilter(QObject *obj, QEvent *event)
{
  if (event->type() == QEvent::MouseButtonPress) {
    QPointer<NotificationWidget> guard(this);
    emit signalShow();
    if (guard) requestClose();
    return true;
  } else {
    return QObject::eventFilter(obj, event);
  }
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
void NotificationWidget::enterEvent(QEnterEvent*)
#else
void NotificationWidget::enterEvent(QEvent*)
#endif
{
  showTimer_->stop();
}

void NotificationWidget::leaveEvent(QEvent*)
{
  if (!closing_ && timeShowNews_ != 0)
    showTimer_->start(timeShowNews_*1000);
}

void NotificationWidget::addPage(bool next)
{
  if (next) pageLayout_->addStretch();

  pageLayout_ = new QVBoxLayout();
  pageLayout_->setContentsMargins(5, 5, 5, 5);
  pageLayout_->setSpacing(0);
  QWidget *pageWidget = new QWidget(this);
  pageWidget->setLayout(pageLayout_);
  stackedWidget_->addWidget(pageWidget);
}

void NotificationWidget::nextPage()
{
  stackedWidget_->setCurrentIndex(stackedWidget_->currentIndex()+1);
  if (stackedWidget_->currentIndex()+1 == stackedWidget_->count())
    nextButton_->setEnabled(false);
  if (stackedWidget_->currentIndex() != 0)
    prevButton_->setEnabled(true);
  numPage_->setText(QString(tr("Page %1 of %2").
                            arg(stackedWidget_->currentIndex()+1).
                            arg(stackedWidget_->count())));
}

void NotificationWidget::previousPage()
{
  stackedWidget_->setCurrentIndex(stackedWidget_->currentIndex()-1);
  if (stackedWidget_->currentIndex() == 0)
    prevButton_->setEnabled(false);
  if (stackedWidget_->currentIndex()+1 != stackedWidget_->count())
    nextButton_->setEnabled(true);
  numPage_->setText(QString(tr("Page %1 of %2").
                            arg(stackedWidget_->currentIndex()+1).
                            arg(stackedWidget_->count())));
}

void NotificationWidget::closeEvent(QCloseEvent *event)
{
  QWidget::closeEvent(event);
  // A window-manager close must also release any waiting batch.
  requestClose();
}

void NotificationWidget::requestClose()
{
  if (closing_) return;
  closing_ = true;
  showTimer_->stop();
  emit signalClose();
}

void NotificationWidget::slotMarkRead(int feedId, int newsId, int read)
{
  if (closing_) return;
  if (read) pendingNews_.remove(newsId);
  else pendingNews_.insert(newsId);
  QPointer<NotificationWidget> guard(this);
  emit signalMarkRead(feedId, newsId, read);
  if (guard && pendingNews_.isEmpty()) requestClose();
}

void NotificationWidget::slotDeleteNews(int feedId, int newsId)
{
  if (closing_) return;
  QPointer<NewsItem> newsItem = qobject_cast<NewsItem *>(sender());
  if (!idFeedList_.isEmpty()) {
    auto *mainWindow = mainApp->mainWindow();
    if (!mainWindow) return;

    const auto result = mainWindow->deleteNewsInNotification(feedId, newsId);
    if (result == MainWindow::NotificationDeleteResult::Protected) {
      if (newsItem) newsItem->setDeleteProtected(true);
      return;
    }
    if (result != MainWindow::NotificationDeleteResult::Deleted)
      return;
  }

  if (!newsItem) return;
  newsItem->markDeleted();
  idNewsList_.removeOne(newsId);
  pendingNews_.remove(newsId);
  if (pendingNews_.isEmpty()) requestClose();
}

void NotificationWidget::slotOpenNew(int feedId, int newsId)
{
  if (closing_) return;
  pendingNews_.remove(newsId);
  QPointer<NotificationWidget> guard(this);
  emit signalOpenNews(feedId, newsId);
  if (guard && closeNotify_) requestClose();
}
