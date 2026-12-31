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
#include "notificationsnewsitem.h"
#include "widgets/appicon.h"
#include "common/tooltip.h"

NewsItem::NewsItem(int idFeed, int idNews, int width, QWidget * parent)
  : QWidget(parent)
  , feedId_(idFeed)
  , newsId_(idNews)
  , read_(false)
{
  setCursor(Qt::PointingHandCursor);

  iconLabel_ = new AppIcon::Label(this);
  iconLabel_->setFixedWidth(19);

  textLabel_ = new QLabel(this);
  textLabel_->setTextFormat(Qt::PlainText);
  textLabel_->setFixedWidth(width);
  textLabel_->setStyleSheet("QLabel:hover {color: #1155CC;}");

  readButton_ = new ToolButton(this);
  readButton_->setIcon(AppIcon::icon(":/icons/article-unread"));
  readButton_->setToolTip(tr("Mark Read/Unread"));
  readButton_->setAutoRaise(true);

  openExternalBrowserButton_ = new ToolButton(this);
  openExternalBrowserButton_->setIcon(AppIcon::icon(":/icons/article-open-in-browser"));
  openExternalBrowserButton_->setToolTip(tr("Open in External Browser"));
  openExternalBrowserButton_->setAutoRaise(true);

  deleteButton_ = new ToolButton(this);
  deleteButton_->setIcon(AppIcon::icon(":/icons/clear"));
  deleteButton_->setToolTip(tr("Delete News"));
  deleteButton_->setAutoRaise(true);

  QHBoxLayout *mainLayout = new QHBoxLayout();
  mainLayout->setContentsMargins(0, 0, 0, 0);
  mainLayout->setSpacing(1);
  mainLayout->addWidget(readButton_);
  mainLayout->addWidget(iconLabel_);
  mainLayout->addWidget(textLabel_, 1);
  mainLayout->addStretch(0);
  mainLayout->addWidget(openExternalBrowserButton_);
  mainLayout->addWidget(deleteButton_);
  setLayout(mainLayout);

  connect(readButton_, &QAbstractButton::clicked, this, &NewsItem::markRead);
  connect(deleteButton_, &QAbstractButton::clicked, this, &NewsItem::deleteNews);

  installEventFilter(this);
}

NewsItem::~NewsItem()
{

}

void NewsItem::setText(const QString &text)
{
  QString titleStr = textLabel_->fontMetrics().elidedText(
        text, Qt::ElideRight, textLabel_->sizeHint().width());
  textLabel_->setText(titleStr);
  textLabel_->setToolTip(ToolTip::wrapAsHtml(text));
}

void NewsItem::setFontText(const QFont & font)
{
  textLabel_->setFont(font);
}

void NewsItem::setColorText(const QString &color, const QString &linkColor)
{
  textLabel_->setStyleSheet(QString(
                              "QLabel {color: %1;}"
                              "QLabel:hover {color: %2;}").
                            arg(color).arg(linkColor));
}

void NewsItem::setDeleteProtected(bool protectedDeletion)
{
  if (protectedDeletion) {
    deleteButton_->setIcon(QIcon(QStringLiteral(":/icons/padlock")));
    deleteButton_->setToolTip(tr("Protected from deletion (starred or labeled)"));
    deleteButton_->setCursor(Qt::ArrowCursor);
    deleteButton_->setAttribute(Qt::WA_AlwaysShowToolTips);
    deleteButton_->setEnabled(false);
  } else {
    deleteButton_->setIcon(AppIcon::icon(QStringLiteral(":/icons/clear")));
    deleteButton_->setToolTip(tr("Delete News"));
    deleteButton_->unsetCursor();
    deleteButton_->setAttribute(Qt::WA_AlwaysShowToolTips, false);
    deleteButton_->setEnabled(true);
  }
}

void NewsItem::markDeleted()
{
  QFont font = textLabel_->font();
  font.setBold(false);
  textLabel_->setFont(font);
  setDisabled(true);
}

bool NewsItem::eventFilter(QObject *obj, QEvent *event)
{
  if ((event->type() == QEvent::MouseButtonPress) && isEnabled()) {
    setRead(true);
    emit signalTitleClicked(feedId_, newsId_);
    return true;
  }
  return QObject::eventFilter(obj, event);
}

void NewsItem::setRead(bool read)
{
  read_ = read;
  readButton_->setIcon(AppIcon::icon(read ? ":/icons/article-read" : ":/icons/article-unread"));
  QFont font = textLabel_->font();
  font.setBold(!read);
  textLabel_->setFont(font);
}

void NewsItem::markRead()
{
  emit signalMarkRead(feedId_, newsId_, !read_);
}

void NewsItem::deleteNews()
{
  emit signalDeleteNews(feedId_, newsId_);
}
