// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef NOTIFIERFEEDSDIALOG_H
#define NOTIFIERFEEDSDIALOG_H

#include "widgets/dialog.h"
#include <QHash>
#include <QList>

class QSqlDatabase;
class QSqlQuery;
class QTreeWidget;

/**
 * Dialog for choosing which feeds trigger desktop notifications.
 */
class NotifierFeedsDialog : public Dialog
{
  Q_OBJECT
public:
  explicit NotifierFeedsDialog(QWidget *parent = nullptr);

  [[nodiscard]] bool load(QSqlDatabase &db, bool defaultIconFeeds, QString &error);
  struct Changes {
    QList<int> enable, insert, disable;
    bool isEmpty() const { return enable.isEmpty() && insert.isEmpty() && disable.isEmpty(); }
    [[nodiscard]] bool apply(QSqlQuery &q) const;
  };
  Changes changes() const;
  bool isLoaded() const { return loadNotifierOk_; }

private:
  QTreeWidget *feedsTreeNotify_ = nullptr;
  QHash<int, bool> initialChecks_;
  bool loadNotifierOk_ = false;
};

#endif // NOTIFIERFEEDSDIALOG_H
