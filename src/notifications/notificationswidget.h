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
#ifndef NOTIFICATIONSWIDGET_H
#define NOTIFICATIONSWIDGET_H

#include <QtWidgets>
#include "widgets/appicon.h"
#include <QtSql>
#include <QSet>

#include "widgets/toolbutton.h"

class NotificationWidget : public QWidget
{
  Q_OBJECT
public:
  NotificationWidget(QList<int> idFeedList,
                     QList<int> cntNewNewsList,
                     QList<int> idColorList,
                     QStringList colorList,
                     QWidget *parentWidget,
                     QWidget *parent = 0);
  ~NotificationWidget();

  QList<int> idFeedList() { return idFeedList_; }
  QList<int> idNewsList() { return idNewsList_; }

signals:
  void signalShow();
  void signalClose();
  void signalOpenNews(int feedId, int newsId);
  void signalMarkRead(int feedId, int newsId, int read);
  void signalMarkAllRead();

protected:
  void closeEvent(QCloseEvent *event) override;
  void showEvent(QShowEvent*) override;
  bool eventFilter(QObject *obj, QEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  void enterEvent(QEnterEvent*) override;
#else
  void enterEvent(QEvent*) override;
#endif
  void leaveEvent(QEvent*) override;

private slots:
  void nextPage();
  void previousPage();
  void slotMarkRead(int feedId, int newsId, int read);
  void slotDeleteNews(int feedId, int newsId);
  void slotOpenNew(int feedId, int newsId);

private:
  void requestClose();
  void addPage(bool next = true);

  AppIcon::Label *iconTitle_;
  QLabel *textTitle_;
  QToolButton *closeButton_;
  QStackedWidget *stackedWidget_;
  QVBoxLayout *pageLayout_;
  QLabel *numPage_;
  ToolButton *prevButton_;
  ToolButton *nextButton_;

  QList<int> idFeedList_;
  QList<int> idNewsList_;
  QTimer *showTimer_;
  int timeShowNews_;
  int screen_;
  int position_;
  int transparency_;
  QSet<int> pendingNews_;
  bool closing_ = false;
  bool closeNotify_;

};

#endif // NOTIFICATIONSWIDGET_H
