// SPDX-License-Identifier: GPL-3.0-or-later
#include "feedbulksettings.h"
#include "database/transaction.h"

#include <QCoreApplication>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

namespace FeedBulkSettings {
QMap<QString, QVariant> Changes::values() const
{
  QMap<QString, QVariant> result;
  if (disabled) result.insert("disableUpdate", *disabled ? 1 : 0);
  if (schedule) {
    result.insert("updateIntervalEnable", schedule->mode);
    result.insert("updateInterval", schedule->interval);
    result.insert("updateIntervalType", schedule->unit);
  }
  if (images) result.insert("displayEmbeddedImages", *images);
  if (preloadImages) result.insert("preloadImages", *preloadImages);
  if (rightToLeft) result.insert("layoutDirection", *rightToLeft ? 1 : 0);
  if (columns) {
    result.insert("columns", columns->columns);
    result.insert("sort", columns->sortBy);
    result.insert("sortType", columns->sortOrder);
  }
  return result;
}

bool saveLanguageOverride(QSqlQuery &q, int feedId, const QString &tag)
{
  if (!q.prepare("DELETE FROM feeds_ex WHERE feedId=? AND name='languageOverride'")) return false;
  q.addBindValue(feedId);
  if (!q.exec()) return false;
  if (tag.isEmpty()) return true;
  if (!q.prepare("INSERT INTO feeds_ex(feedId,name,value) VALUES(?,'languageOverride',?)")) return false;
  q.addBindValue(feedId);
  q.addBindValue(tag);
  return q.exec();
}

bool apply(QSqlDatabase db, const QList<int> &ids, const Changes &changes, QString &error)
{
  error.clear();
  const auto values = changes.values();
  if (ids.isEmpty() || (values.isEmpty() && !changes.languageOverride)) return true;
  return DbTransaction::run(db, "Apply bulk feed settings", [&](QSqlQuery &q) {
    QStringList assignments;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
      assignments.append(it.key() + " = ?"); // Keys are fixed above, never user input.
    // Language-only edits still need to reject folders and stale selections.
    const QString statement = values.isEmpty() ? QStringLiteral("SELECT 1 FROM feeds")
                                                : "UPDATE feeds SET " + assignments.join(", ");
    if (!q.prepare(statement + " WHERE id = ? AND xmlUrl != ''")) return false;
    for (int id : ids) {
      int position = 0;
      for (auto it = values.cbegin(); it != values.cend(); ++it)
        q.bindValue(position++, it.value());
      q.bindValue(position, id);
      if (!q.exec()) return false;
      if (values.isEmpty() ? !q.next() : q.numRowsAffected() != 1) {
        error = QCoreApplication::translate("FeedBulkSettings", "A selected feed no longer exists. No changes were applied.");
        return false;
      }
      q.finish();
    }
    if (changes.languageOverride) {
      for (int id : ids)
        if (!saveLanguageOverride(q, id, *changes.languageOverride)) return false;
    }
    return true;
  }, &error);
}
}
