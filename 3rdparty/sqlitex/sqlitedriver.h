/**************************************************************************
* Extensible SQLite driver for Qt5
* Copyright (C) 2011-2012 Michał Męciński
* © 2011-2020 QuiteRSS Project
* © 2026 Artem S. Tashkinov <aros@gmx.com> and ChatGPT
*
* This library is free software: you can redistribute it and/or modify
* it under the terms of the GNU Lesser General Public License version 2.1
* as published by the Free Software Foundation.
*
* This library is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU Lesser General Public License for more details.
*
* You should have received a copy of the GNU Lesser General Public License
* along with this library.  If not, see <https://www.gnu.org/licenses/>.
*
* This library is based on the QtSql module of the Qt Toolkit
* Copyright (C) 2012 Nokia Corporation and/or its subsidiary(-ies).
**************************************************************************/

#ifndef SQLITEDRIVER_H
#define SQLITEDRIVER_H

#include <QSqlDriver>
#include <QSqlResult>

#include "sqlcachedresult.h"

struct sqlite3;

class SQLiteDriverPrivate;
class SQLiteResultPrivate;
class SQLiteDriver;

class SQLiteResult : public SqlCachedResult
{
  friend class SQLiteDriver;
  friend class SQLiteResultPrivate;
public:
  explicit SQLiteResult(const SQLiteDriver* db);
  ~SQLiteResult() override;
  QVariant handle() const override;

protected:
  bool gotoNext(SqlCachedResult::ValueCache& row, int idx) override;
  bool reset(const QString &query) override;
  bool prepare(const QString &query) override;
  bool exec() override;
  int size() override;
  int numRowsAffected() override;
  QVariant lastInsertId() const override;
  QSqlRecord record() const override;
  void detachFromResultSet() override;

  void setLastError(const QSqlError& e) override;

private:
  SQLiteResultPrivate* d;
};

class SQLiteDriver : public QSqlDriver
{
  Q_OBJECT
  friend class SQLiteResult;
public:
  explicit SQLiteDriver(QObject *parent = nullptr);
  explicit SQLiteDriver(sqlite3 *connection, QObject *parent = nullptr);
  ~SQLiteDriver() override;
  bool hasFeature(DriverFeature f) const override;
  bool open(const QString & db,
            const QString & user,
            const QString & password,
            const QString & host,
            int port,
            const QString & conOpts) override;
  void close() override;
  QSqlResult *createResult() const override;
  bool beginTransaction() override;
  bool commitTransaction() override;
  bool rollbackTransaction() override;
  QStringList tables(QSql::TableType) const override;

  QSqlRecord record(const QString& tablename) const override;
  QSqlIndex primaryIndex(const QString &table) const override;
  QVariant handle() const override;
  QString escapeIdentifier(const QString &identifier, IdentifierType) const override;

protected:
  void setLastError(const QSqlError& e) override;

private:
  SQLiteDriverPrivate* d;
};

#endif
