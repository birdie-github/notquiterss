// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCoreApplication>
#include <QDebug>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

namespace DbTransaction {
// Run synchronously on the connection's owning thread. Return false from work
// on any failure. Callers may supply a more specific diagnostic in *error.
// Publish model changes and signals only after run() succeeds.
template<class Work>
[[nodiscard]] bool run(QSqlDatabase &db, const char *operation, Work work,
                       QString *error = nullptr)
{
  QString local;
  QString &detail = error ? *error : local;
  detail.clear();
  if (!db.transaction()) {
    detail = db.lastError().text();
    qWarning() << operation << "begin failed:" << detail;
    return false;
  }

  // Install only after BEGIN succeeds. A failed nested BEGIN must never
  // commit or roll back a transaction owned by the caller.
  auto rollback = qScopeGuard([&] {
    if (!db.rollback()) {
      const QString reason = db.lastError().text();
      qCritical() << operation << "rollback failed:" << reason;
      detail += '\n' + QCoreApplication::translate("Database", "Rollback failed: %1").arg(reason);
    }
  });
  {
    QSqlQuery query(db);
    if (!work(query)) {
      if (detail.isEmpty()) detail = query.lastError().text();
      if (detail.isEmpty()) detail = QCoreApplication::translate("Database", "Database operation failed.");
      qWarning() << operation << "failed:" << detail;
      return false;
    }
  }
  if (!db.commit()) {
    detail = db.lastError().text();
    qWarning() << operation << "commit failed:" << detail;
    return false;
  }
  rollback.dismiss();
  return true;
}
} // namespace DbTransaction
