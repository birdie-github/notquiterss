// SPDX-License-Identifier: GPL-3.0-or-later
#include "feeddeletion.h"
#include "database/transaction.h"
#include "feeds/feedcounters.h"

#include <QCoreApplication>
#include <QMap>
#include <QQueue>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <QVariant>
#include <utility>

bool FeedDeletion::pruneFilterScopes(QSqlQuery &q)
{
  // Only explicit scopes contain comma-delimited IDs. Leave '*' (all feeds)
  // and ',' (no feeds) alone. Finish the scan before updating any filters.
  QMap<qint64, QString> scopes;
  if (!q.exec(QStringLiteral("SELECT id, feeds FROM filters WHERE feeds LIKE ',%,'"))) return false;
  while (q.next()) scopes.insert(q.value(0).toLongLong(), q.value(1).toString());
  if (q.lastError().isValid()) return false;
  q.finish();
  if (scopes.isEmpty()) return true;

  QSet<QString> liveIds;
  if (!q.exec(QStringLiteral("SELECT id FROM feeds"))) return false;
  while (q.next()) liveIds.insert(q.value(0).toString());
  if (q.lastError().isValid()) return false;
  q.finish();

  if (!q.prepare(QStringLiteral("UPDATE filters SET feeds=? WHERE id=?"))) return false;
  for (auto it = scopes.cbegin(); it != scopes.cend(); ++it) {
    QString scope = QStringLiteral(",");
    const auto ids = it.value().split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &id : ids) {
      if (liveIds.contains(id)) scope += id + QLatin1Char(',');
    }
    if (scope == it.value()) continue;
    q.bindValue(0, scope);
    q.bindValue(1, it.key());
    if (!q.exec() || q.numRowsAffected() != 1) return false;
  }
  return true;
}

bool FeedDeletion::apply(QSqlDatabase db, const QList<int> &ids, QString &error)
{
  error.clear();
  if (ids.isEmpty()) return true;
  return DbTransaction::run(db, "Delete feeds", [&](QSqlQuery &q) {
    auto execute = [&](const QString &sql, const QVariantList &values) {
      if (!q.prepare(sql)) return false;
      for (const QVariant &value : values) q.addBindValue(value);
      return q.exec();
    };

    QQueue<int> pending;
    for (int id : ids) pending.enqueue(id);
    QSet<int> removed;
    QList<int> order;
    QSet<int> parents;
    while (!pending.isEmpty()) {
      const int id = pending.dequeue();
      // Overlapping selections must neither repeat deletes nor loop forever.
      if (removed.contains(id)) continue;
      if (!execute("SELECT parentId FROM feeds WHERE id=?", {id})) return false;
      if (!q.next()) {
        error = q.lastError().isValid() ? q.lastError().text()
            : QCoreApplication::translate("FeedDeletion",
                "A selected feed or folder no longer exists. Please select it again.");
        return false;
      }
      parents.insert(q.value(0).toInt());
      removed.insert(id);
      order.append(id);
      if (!execute("SELECT id FROM feeds WHERE parentId=?", {id})) return false;
      while (q.next()) pending.enqueue(q.value(0).toInt());
      if (q.lastError().isValid()) return false;
    }
    for (int id : std::as_const(removed)) parents.remove(id);

    for (auto it = order.crbegin(); it != order.crend(); ++it) {
      const int id = *it;
      // Bound per-feed operations avoid expression/parameter limits for a large
      // subtree. Remove dependent records before their owning feed.
      for (const char *sql : {"DELETE FROM news_ex WHERE feedId=?",
                              "DELETE FROM news WHERE feedId=?",
                              "DELETE FROM feeds_ex WHERE feedId=?",
                              "DELETE FROM feeds WHERE id=?"}) {
        if (!execute(QString::fromLatin1(sql), {id})) return false;
      }
      if (q.numRowsAffected() != 1) {
        error = QCoreApplication::translate("FeedDeletion", "A selected feed or folder could not be deleted.");
        return false;
      }
    }

    if (!pruneFilterScopes(q)) return false;
    for (int parent : std::as_const(parents)) {
      if (!FeedCounters::renumberSiblings(db, parent, -1, nullptr, &error))
        return false;
    }
    const QList<int> startParents(parents.cbegin(), parents.cend());
    if (!FeedCounters::rollupParents(db, startParents, false, true, nullptr, nullptr, &error))
      return false;
    return true;
  }, &error);
}
