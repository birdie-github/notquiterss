// SPDX-License-Identifier: GPL-3.0-or-later
#include "notifierfeedsdialog.h"
#include "database/transaction.h"
#include "feeds/feedselectiontree.h"
#include "preferences/optionsdialog.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QHash>
#include <QSignalBlocker>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTreeWidget>
#include <QVector>
#include <utility>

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

void NotifierFeedsDialog::load(QSqlDatabase &db, bool defaultIconFeeds)
{
  if (loadNotifierOk_) return;
  QElapsedTimer timer;
  timer.start();

  QHash<int, int> notifyByFeed;
  {
    QSqlQuery qNotify(db);
    qNotify.setForwardOnly(true);
    if (!qNotify.exec(QStringLiteral("SELECT feedId, value FROM feeds_ex WHERE name='showNotification'"))) {
      qWarning() << "Cannot load notification settings:" << qNotify.lastError();
      return;
    }
    while (qNotify.next())
      notifyByFeed.insert(qNotify.value(0).toInt(), qNotify.value(1).toInt());
    if (qNotify.lastError().isValid()) {
      qWarning() << "Cannot read notification settings:" << qNotify.lastError();
      return;
    }
  }

  QString treeError;
  if (!FeedSelectionTree::populate(feedsTreeNotify_, db, defaultIconFeeds,
                                   OptionsDialog::tr("All Feeds"), -1, treeError)) {
    qWarning().noquote() << treeError;
    return;
  }

  QVector<int> missingFeedIds;
  {
    const QSignalBlocker blocker(feedsTreeNotify_);
    bool allChecked = true;
    QTreeWidgetItem *root = feedsTreeNotify_->topLevelItem(0);
    for (QTreeWidgetItemIterator it(feedsTreeNotify_); *it; ++it) {
      QTreeWidgetItem *item = *it;
      if (item == root) continue;
      const int feedIdInt = item->text(1).toInt();
      const auto found = notifyByFeed.constFind(feedIdInt);
      const bool checked = (found != notifyByFeed.constEnd() && found.value() == 1);
      if (found == notifyByFeed.constEnd()) missingFeedIds.append(feedIdInt);
      item->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
      if (!checked) allChecked = false;
    }
    if (root) root->setCheckState(0, allChecked ? Qt::Checked : Qt::Unchecked);
  }

  if (!missingFeedIds.isEmpty()) {
    if (!DbTransaction::run(db, "Initialize notification settings", [&](QSqlQuery &q) {
      if (!q.prepare(QStringLiteral(
              "INSERT INTO feeds_ex(feedId, name, value) VALUES (?, 'showNotification', '0')")))
        return false;
      for (int id : std::as_const(missingFeedIds)) {
        q.bindValue(0, id);
        if (!q.exec()) return false;
      }
      return true;
    })) return;
  }
  loadNotifierOk_ = true;
  qInfo().noquote() << QStringLiteral("[perf] OptionsDialog::loadNotifier: %1 ms").arg(timer.elapsed());
}

void NotifierFeedsDialog::apply(QSqlDatabase &db)
{
  if (!loadNotifierOk_) return;

  feedsTreeNotify_->expandAll();
  QTreeWidgetItem *treeWidgetItem =
      feedsTreeNotify_->itemBelow(feedsTreeNotify_->topLevelItem(0));
  if (!DbTransaction::run(db, "Save notification settings", [&](QSqlQuery &q) {
    if (!q.prepare(QStringLiteral(
            "UPDATE feeds_ex SET value=? WHERE feedId=? AND name='showNotification'")))
      return false;
    while (treeWidgetItem) {
      q.bindValue(0, treeWidgetItem->checkState(0) == Qt::Checked ? 1 : 0);
      q.bindValue(1, treeWidgetItem->text(1).toInt());
      if (!q.exec()) return false;
      treeWidgetItem = feedsTreeNotify_->itemBelow(treeWidgetItem);
    }
    return true;
  })) return;
}
