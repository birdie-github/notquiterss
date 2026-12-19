// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FEEDSELECTIONTREE_H
#define FEEDSELECTIONTREE_H
#include <QSqlDatabase>
#include <QStringList>
#include <QTreeWidget>

namespace FeedSelectionTree {
constexpr int IsFeedRole = Qt::UserRole;
void configure(QTreeWidget *tree, const QString &objectName = QString(),
               const QStringList &headers = {});
bool populate(QTreeWidget *tree, QSqlDatabase db, bool defaultIcons,
              const QString &rootTitle, int precheckedFeed, QString &error);
bool populateFolders(QTreeWidget *tree, QSqlDatabase db,
                     const QString &rootTitle, int currentFolderId, QString &error);
// The All Feeds root has ID zero, also used when the selection is cleared.
inline int currentFolderId(const QTreeWidget *tree)
{
  const auto *item = tree->currentItem();
  return item ? item->text(1).toInt() : 0;
}
QList<int> checkedFeeds(QTreeWidget *tree);
// Tri-state folder rollup for bulk feed selection.
// Omit changed to recompute folders from the current feed checks.
void updateChecks(QTreeWidget *tree, QTreeWidgetItem *changed = nullptr);
// Propagate check state to descendants and clear ancestors on uncheck.
void cascadeChecks(QTreeWidget *tree, QTreeWidgetItem *changed);
}
#endif
