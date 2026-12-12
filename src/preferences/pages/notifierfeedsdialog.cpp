// SPDX-License-Identifier: GPL-3.0-or-later
#include "notifierfeedsdialog.h"
#include "feeds/feedselectiontree.h"
#include "preferences/optionsdialog.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QHash>
#include <QSignalBlocker>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTreeWidget>

NotifierFeedsDialog::NotifierFeedsDialog(QWidget *parent)
  : Dialog(parent)
{
  setWindowTitle(OptionsDialog::tr("Selection of feeds"));
  setMinimumSize(300, 300);

  feedsTreeNotify_ = new QTreeWidget(this);
  FeedSelectionTree::configure(feedsTreeNotify_, QStringLiteral("feedsTreeNotify_"));

  pageLayout->addWidget(feedsTreeNotify_);
  buttonBox->addButton(QDialogButtonBox::Close);

  connect(feedsTreeNotify_, &QTreeWidget::itemChanged,
          this, [this](QTreeWidgetItem *item, int column) {
    if (column == 0) FeedSelectionTree::cascadeChecks(feedsTreeNotify_, item);
  });
}

bool NotifierFeedsDialog::load(QSqlDatabase &db, bool defaultIconFeeds, QString &error)
{
  if (loadNotifierOk_) return true;
  QElapsedTimer timer;
  timer.start();

  QHash<int, int> notifyByFeed;
  {
    QSqlQuery qNotify(db);
    qNotify.setForwardOnly(true);
    if (!qNotify.exec(QStringLiteral("SELECT feedId, value FROM feeds_ex WHERE name='showNotification'"))) {
      error = qNotify.lastError().text();
      return false;
    }
    while (qNotify.next())
      notifyByFeed.insert(qNotify.value(0).toInt(), qNotify.value(1).toInt());
    if (qNotify.lastError().isValid()) {
      error = qNotify.lastError().text();
      return false;
    }
  }

  if (!FeedSelectionTree::populate(feedsTreeNotify_, db, defaultIconFeeds,
                                   OptionsDialog::tr("All Feeds"), -1, error))
    return false;

  {
    const QSignalBlocker blocker(feedsTreeNotify_);
    bool allChecked = true;
    QTreeWidgetItem *root = feedsTreeNotify_->topLevelItem(0);
    for (QTreeWidgetItemIterator it(feedsTreeNotify_); *it; ++it) {
      QTreeWidgetItem *item = *it;
      if (item == root) continue;
      const int feedIdInt = item->text(1).toInt();
      const bool checked = notifyByFeed.value(feedIdInt) == 1;
      item->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
      if (!checked) allChecked = false;
    }
    if (root) root->setCheckState(0, allChecked ? Qt::Checked : Qt::Unchecked);
  }

  loadNotifierOk_ = true;
  qInfo().noquote() << QStringLiteral("[perf] OptionsDialog::loadNotifier: %1 ms").arg(timer.elapsed());
  return true;
}

bool NotifierFeedsDialog::apply(QSqlDatabase &db, QSqlQuery &q, QString &error)
{
  if (!loadNotifierOk_) return true;
  if (!q.prepare(QStringLiteral(
          "UPDATE feeds_ex SET value=? WHERE feedId=? AND name='showNotification'")))
    return false;

  // Only create missing rows on OK, inside the same transaction as the edits.
  QSqlQuery insert(db);
  if (!insert.prepare(QStringLiteral(
          "INSERT INTO feeds_ex(feedId, name, value) VALUES (?, 'showNotification', ?)"))) {
    error = insert.lastError().text();
    return false;
  }
  const auto *root = feedsTreeNotify_->topLevelItem(0);
  for (QTreeWidgetItemIterator it(feedsTreeNotify_); *it; ++it) {
    const auto *item = *it;
    if (item == root) continue;
    const int id = item->text(1).toInt();
    const int checked = item->checkState(0) == Qt::Checked ? 1 : 0;
    q.bindValue(0, checked);
    q.bindValue(1, id);
    if (!q.exec()) return false;
    if (q.numRowsAffected() == 0) {
      insert.bindValue(0, id);
      insert.bindValue(1, checked);
      if (!insert.exec()) {
        error = insert.lastError().text();
        return false;
      }
    }
  }
  return true;
}
