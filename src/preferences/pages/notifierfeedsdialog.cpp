// SPDX-License-Identifier: GPL-3.0-or-later
#include "notifierfeedsdialog.h"
#include "feeds/feedselectiontree.h"
#include "preferences/optionsdialog.h"

#include <QDebug>
#include <QElapsedTimer>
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

  initialChecks_.clear();
  {
    QSqlQuery qNotify(db);
    qNotify.setForwardOnly(true);
    // The index is not unique. Match the notification reader if any row is enabled.
    if (!qNotify.exec(QStringLiteral("SELECT feedId, MAX(value=1) FROM feeds_ex "
                                     "WHERE name='showNotification' GROUP BY feedId"))) {
      error = qNotify.lastError().text();
      return false;
    }
    while (qNotify.next())
      initialChecks_.insert(qNotify.value(0).toInt(), qNotify.value(1).toInt() == 1);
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
      const bool checked = initialChecks_.value(feedIdInt);
      item->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
      if (!checked) allChecked = false;
    }
    if (root) root->setCheckState(0, allChecked ? Qt::Checked : Qt::Unchecked);
  }

  loadNotifierOk_ = true;
  qInfo().noquote() << QStringLiteral("[perf] OptionsDialog::loadNotifier: %1 ms").arg(timer.elapsed());
  return true;
}

NotifierFeedsDialog::Changes NotifierFeedsDialog::changes() const
{
  Changes result;
  if (!loadNotifierOk_) return result;
  const auto *root = feedsTreeNotify_->topLevelItem(0);
  for (QTreeWidgetItemIterator it(feedsTreeNotify_); *it; ++it) {
    const auto *item = *it;
    if (item == root) continue;
    const int id = item->text(1).toInt();
    const bool checked = item->checkState(0) == Qt::Checked;
    if (checked == initialChecks_.value(id)) continue;

    // Missing rows mean unchecked. Reuse legacy zero rows when enabling.
    if (!checked) result.disable.append(id);
    else if (initialChecks_.contains(id)) result.enable.append(id);
    else result.insert.append(id);
  }
  return result;
}

bool NotifierFeedsDialog::Changes::apply(QSqlQuery &q) const
{
  const auto run = [&q](const QList<int> &ids, const QString &sql) {
    if (ids.isEmpty()) return true;
    if (!q.prepare(sql)) return false;
    for (int id : ids) {
      q.bindValue(0, id);
      if (!q.exec()) return false;
    }
    q.finish();
    return true;
  };
  return run(disable, QStringLiteral("DELETE FROM feeds_ex WHERE feedId=? AND name='showNotification'")) &&
         run(enable, QStringLiteral("UPDATE feeds_ex SET value=1 WHERE feedId=? AND name='showNotification'")) &&
         run(insert, QStringLiteral("INSERT INTO feeds_ex(feedId, name, value) VALUES (?, 'showNotification', 1)"));
}
