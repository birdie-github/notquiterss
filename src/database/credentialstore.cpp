// SPDX-License-Identifier: GPL-3.0-or-later
#include "credentialstore.h"

#include <QByteArray>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {
QByteArray encodePassword(const QString &password)
{
  return password.toUtf8().toBase64();
}

QString decodePassword(const QVariant &value)
{
  return QString::fromUtf8(QByteArray::fromBase64(value.toByteArray()));
}
} // namespace

bool CredentialStore::loadAll(QList<Entry> &entries, QString &error, const QSqlDatabase &db)
{
  entries.clear();
  QSqlQuery q(db);
  q.setForwardOnly(true);
  const bool loaded = q.exec(QStringLiteral("SELECT id, server, username, password FROM passwords"));
  while (loaded && q.next()) {
    entries.append({q.value(0).toInt(),
                    q.value(1).toString(),
                    q.value(2).toString(),
                    decodePassword(q.value(3))});
  }
  if (!loaded || q.lastError().isValid()) {
    error = q.lastError().text();
    entries.clear();
    return false;
  }
  return true;
}

bool CredentialStore::load(const QSqlDatabase &db, const QString &server, Credentials &out)
{
  QSqlQuery q(db);
  q.setForwardOnly(true);
  if (!q.prepare(QStringLiteral("SELECT username, password FROM passwords WHERE server=?")))
    return false;
  q.addBindValue(server);
  if (!q.exec() || !q.next()) return false;
  out.username = q.value(0).toString();
  out.password = decodePassword(q.value(1));
  return true;
}

bool CredentialStore::insertIfMissing(const QSqlDatabase &db, const QString &server,
                                      const QString &username, const QString &password)
{
  QSqlQuery q(db);
  q.setForwardOnly(true);
  if (!q.prepare(QStringLiteral(
          "INSERT INTO passwords(server, username, password) "
          "SELECT ?, ?, ? WHERE NOT EXISTS (SELECT 1 FROM passwords WHERE server=?)")))
    return false;
  q.addBindValue(server);
  q.addBindValue(username);
  q.addBindValue(encodePassword(password));
  q.addBindValue(server);
  return q.exec();
}

bool CredentialStore::save(const QSqlDatabase &db, const QString &server,
                           const QString &username, const QString &password,
                           bool insertWhenMissing)
{
  QSqlQuery q(db);
  q.setForwardOnly(true);
  if (!q.prepare(QStringLiteral("UPDATE passwords SET username=?, password=? WHERE server=?")))
    return false;
  q.addBindValue(username);
  q.addBindValue(encodePassword(password));
  q.addBindValue(server);
  if (!q.exec()) return false;
  return !insertWhenMissing || q.numRowsAffected() > 0 ||
         insertIfMissing(db, server, username, password);
}

bool CredentialStore::removeById(QSqlQuery &q, int id)
{
  if (!q.prepare(QStringLiteral("DELETE FROM passwords WHERE id=?"))) return false;
  q.addBindValue(id);
  return q.exec();
}
