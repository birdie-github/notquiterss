// SPDX-License-Identifier: GPL-3.0-or-later
#include "feedmove.h"
#include "database/transaction.h"
#include "feeds/feedcounters.h"

#include <QCoreApplication>
#include <QHash>
#include <QVariant>
#include <utility>

bool FeedMove::apply(QSqlDatabase db, const QSet<int> &ids, int target, Position position,
                     bool &changed, QString &error)
{
  changed = false;
  bool modified = false;
  const bool ok = DbTransaction::run(db, "Move feeds", [&](QSqlQuery &q) {
    // Match FeedsModel order, including siblings hidden by a filter.
    QHash<int, QList<int>> children;
    QHash<int, int> parent;
    QSet<int> missing = ids;
    bool targetIsFolder = target == 0;
    q.setForwardOnly(true);
    if (!q.exec("SELECT id, parentId, COALESCE(xmlUrl,'')='' FROM feeds "
                "ORDER BY parentId, rowToParent")) return false;
    while (q.next()) {
      const int id = q.value(0).toInt();
      const int folder = q.value(1).toInt();
      if (id <= 0) return false;
      parent.insert(id, folder);
      children[folder].append(id);
      if (id == target) targetIsFolder = q.value(2).toBool();
    }
    if (q.lastError().isValid()) return false;
    q.finish();

    // Walk in tree order. Descendants of a selected folder move with it,
    // even when independently selected. None can serve as the drop target.
    QList<int> block;
    QSet<int> affected;
    bool reachable = target == 0 && position == Position::Into;
    struct Entry { int id; bool covered; };
    QList<Entry> pending{{0, false}};
    while (!pending.isEmpty()) {
      const Entry entry = pending.takeLast();
      const int id = entry.id;
      const bool selected = missing.remove(id);
      if (selected && !entry.covered) {
        block.append(id);
        affected.insert(parent.value(id));
      }
      const bool covered = selected || entry.covered;
      if (id == target && id != 0) reachable = !covered;
      const auto rows = children.value(id);
      for (auto it = rows.crbegin(); it != rows.crend(); ++it)
        pending.append(Entry{*it, covered});
    }
    if (!reachable || block.isEmpty() || ids.contains(0) ||
        (position == Position::Into && !targetIsFolder) ||
        !missing.isEmpty()) {
      error = QCoreApplication::translate("FeedMove", "The selected items cannot be moved there.");
      return false;
    }

    const int destination = position == Position::Into ? target : parent.value(target);
    affected.insert(destination);
    // Build the final order once. Inserting after the same anchor repeatedly
    // would reverse the selection.
    QList<int> order;
    for (int id : children.value(destination)) {
      if (ids.contains(id)) continue;
      if (id == target && position == Position::Before) order += block;
      order.append(id);
      if (id == target && position == Position::After) order += block;
    }
    if (position == Position::Into) order += block;
    if (order == children.value(destination)) return true;

    if (!q.prepare("UPDATE feeds SET parentId=? WHERE id=?")) return false;
    for (int id : std::as_const(block)) {
      if (parent.value(id) == destination) continue;
      q.bindValue(0, destination);
      q.bindValue(1, id);
      if (!q.exec() || q.numRowsAffected() != 1) return false;
    }
    q.finish();
    if (!FeedCounters::writeSiblingOrder(db, order, nullptr, &error)) return false;
    for (int folder : std::as_const(affected)) {
      if (folder != destination &&
          !FeedCounters::renumberSiblings(db, folder, -1, nullptr, &error)) return false;
    }
    if (affected.size() > 1 &&
        !FeedCounters::rollupParents(db, affected.values(), false, true, nullptr, nullptr, &error))
      return false;
    modified = true;
    return true;
  }, &error);
  changed = ok && modified;
  return ok;
}
