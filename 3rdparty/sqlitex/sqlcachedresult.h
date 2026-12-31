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

#ifndef SQLCACHEDRESULT_H
#define SQLCACHEDRESULT_H

#include <QSqlResult>
#include <QVector>

class QVariant;

class SqlCachedResultPrivate;

class SqlCachedResult: public QSqlResult
{
public:
  ~SqlCachedResult() override;

  typedef QVector<QVariant> ValueCache;

protected:
  SqlCachedResult(const QSqlDriver * db);

  void init(int colCount);
  void cleanup();
  void clearValues();

  virtual bool gotoNext(ValueCache &values, int index) = 0;

  QVariant data(int i) override;
  bool isNull(int i) override;
  bool fetch(int i) override;
  bool fetchNext() override;
  bool fetchPrevious() override;
  bool fetchFirst() override;
  bool fetchLast() override;

  int colCount() const;
  ValueCache &cache();

  void detachFromResultSet() override;
  void setNumericalPrecisionPolicy(QSql::NumericalPrecisionPolicy policy) override;

private:
  bool cacheNext();
  SqlCachedResultPrivate *d;
};

#endif
