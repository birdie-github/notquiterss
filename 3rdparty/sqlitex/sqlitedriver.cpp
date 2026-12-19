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

#include "sqlitedriver.h"
#include <cstdint>
#include <utility>

#include "sqliteextension.h"

#include <qcoreapplication.h>
#include <qvariant.h>
#include <QDateTime>
#include <QThread>
#include <qsqlerror.h>
#include <qsqlfield.h>
#include <qsqlindex.h>
#include <qsqlquery.h>
#include <qstringlist.h>
#include <qvector.h>
#include <qdebug.h>
#include <qsqldriverplugin.h>

#if defined Q_OS_WIN
# include <qt_windows.h>
#else
# include <unistd.h>
#endif

#include <sqlite3.h>

Q_DECLARE_OPAQUE_POINTER(sqlite3*)
Q_DECLARE_OPAQUE_POINTER(sqlite3_stmt*)
Q_DECLARE_METATYPE(sqlite3*)
Q_DECLARE_METATYPE(sqlite3_stmt*)

static QString _q_escapeIdentifier(const QString &identifier)
{
  QString res = identifier;
  if (!identifier.isEmpty() && identifier.left(1) != QString(QLatin1Char('"')) && identifier.right(1) != QString(QLatin1Char('"')) ) {
    res.replace(QLatin1Char('"'), QLatin1String("\"\""));
    res.prepend(QLatin1Char('"')).append(QLatin1Char('"'));
    res.replace(QLatin1Char('.'), QLatin1String("\".\""));
  }
  return res;
}

static QMetaType::Type qGetColumnType(const QString &tpName)
{
  const QString typeName = tpName.toLower();

  if (typeName == QLatin1String("integer")
      || typeName == QLatin1String("int"))
    return QMetaType::Int;
  if (typeName == QLatin1String("double")
      || typeName == QLatin1String("float")
      || typeName == QLatin1String("real")
      || typeName.startsWith(QLatin1String("numeric")))
    return QMetaType::Double;
  if (typeName == QLatin1String("blob"))
    return QMetaType::QByteArray;
  return QMetaType::QString;
}

static QSqlError qMakeError(sqlite3 *access, const QString &descr, QSqlError::ErrorType type,
                            int errorCode = -1)
{
  return QSqlError(descr,
                   QString(reinterpret_cast<const QChar *>(sqlite3_errmsg16(access))),
                   type, errorCode == -1 ? QString() : QString::number(errorCode));
}

#if defined(SQLITEDRIVER_DEBUG)
static void trace( void* /*arg*/, const char* query )
{
  qDebug() << "SQLite:" << QString::fromUtf8( query );
}
#endif

class SQLiteDriverPrivate
{
public:
  inline SQLiteDriverPrivate() : access(0) {}
  sqlite3 *access;
  QList <SQLiteResult *> results;
  bool immediateTransactions = false;
};


class SQLiteResultPrivate
{
public:
  SQLiteResultPrivate(SQLiteResult *res);
  void cleanup();
  bool fetchNext(SqlCachedResult::ValueCache &values, int idx, bool initialFetch);
  // initializes the recordInfo and the cache
  void initColumns(bool emptyResultset);
  void finalize();

  SQLiteResult* q;
  sqlite3 *access;

  sqlite3_stmt *stmt;

  bool skippedStatus; // the status of the fetchNext() that's skipped
  bool skipRow; // skip the next fetchNext()?
  QSqlRecord rInf;
  QVector<QVariant> firstRow;
};

SQLiteResultPrivate::SQLiteResultPrivate(SQLiteResult* res) : q(res), access(0),
  stmt(0), skippedStatus(false), skipRow(false)
{
}

void SQLiteResultPrivate::cleanup()
{
  finalize();
  rInf.clear();
  skippedStatus = false;
  skipRow = false;
  q->setAt(QSql::BeforeFirstRow);
  q->setActive(false);
  q->cleanup();
}

void SQLiteResultPrivate::finalize()
{
  if (!stmt)
    return;

  sqlite3_finalize(stmt);
  stmt = 0;
}

void SQLiteResultPrivate::initColumns(bool emptyResultset)
{
  int nCols = sqlite3_column_count(stmt);
  if (nCols <= 0)
    return;

  q->init(nCols);

  for (int i = 0; i < nCols; ++i) {
    QString colName = QString(reinterpret_cast<const QChar *>(
                                sqlite3_column_name16(stmt, i))
                              ).remove(QLatin1Char('"'));

    // must use typeName for resolving the type to match SQLiteDriver::record
    QString typeName = QString(reinterpret_cast<const QChar *>(
                                 sqlite3_column_decltype16(stmt, i)));

    // sqlite3_column_type is documented to have undefined behavior if the result set is empty
    int stp = emptyResultset ? -1 : sqlite3_column_type(stmt, i);

    QMetaType::Type fieldType;

    if (!typeName.isEmpty()) {
      fieldType = qGetColumnType(typeName);
    } else {
      // Get the proper type for the field based on stp value
      switch (stp) {
      case SQLITE_INTEGER:
        fieldType = QMetaType::Int;
        break;
      case SQLITE_FLOAT:
        fieldType = QMetaType::Double;
        break;
      case SQLITE_BLOB:
        fieldType = QMetaType::QByteArray;
        break;
      case SQLITE_TEXT:
        fieldType = QMetaType::QString;
        break;
      case SQLITE_NULL:
      default:
        fieldType = QMetaType::UnknownType;
        break;
      }
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QSqlField fld(colName, QMetaType(int(fieldType)));
#else
    QSqlField fld(colName, QVariant::Type(fieldType));
    fld.setSqlType(stp);
#endif
    rInf.append(fld);
  }
}

bool SQLiteResultPrivate::fetchNext(SqlCachedResult::ValueCache &values, int idx, bool initialFetch)
{
  int res;
  int i;

  if (skipRow) {
    // already fetched
    Q_ASSERT(!initialFetch);
    skipRow = false;
    for (int i=0;i<firstRow.count();i++)
      values[i]=firstRow[i];
    return skippedStatus;
  }
  skipRow = initialFetch;

  if (initialFetch) {
    firstRow.clear();
    firstRow.resize(sqlite3_column_count(stmt));
  }

  if (!stmt) {
    q->setLastError(QSqlError(QCoreApplication::translate("SQLiteResult", "Unable to fetch row"),
                              QCoreApplication::translate("SQLiteResult", "No query"), QSqlError::ConnectionError));
    q->setAt(QSql::AfterLastRow);
    return false;
  }
  res = sqlite3_step(stmt);

  switch (res) {
  case SQLITE_ROW:
    // check to see if should fill out columns
    if (rInf.isEmpty())
      // must be first call.
      initColumns(false);
    if (idx < 0 && !initialFetch)
      return true;
    for (i = 0; i < rInf.count(); ++i) {
      switch (sqlite3_column_type(stmt, i)) {
      case SQLITE_BLOB: {
        const auto *data = static_cast<const char *>(sqlite3_column_blob(stmt, i));
        values[i + idx] = QByteArray(data, sqlite3_column_bytes(stmt, i));
        break;
      }
      case SQLITE_INTEGER:
        values[i + idx] = sqlite3_column_int64(stmt, i);
        break;
      case SQLITE_FLOAT:
        switch (q->numericalPrecisionPolicy()) {
        case QSql::LowPrecisionInt32:
          values[i + idx] = sqlite3_column_int(stmt, i);
          break;
        case QSql::LowPrecisionInt64:
          values[i + idx] = sqlite3_column_int64(stmt, i);
          break;
        case QSql::LowPrecisionDouble:
        case QSql::HighPrecision:
        default:
          values[i + idx] = sqlite3_column_double(stmt, i);
          break;
        };
        break;
      case SQLITE_NULL:
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        values[i + idx] = QVariant(QMetaType(QMetaType::QString));
#else
        values[i + idx] = QVariant(QVariant::String);
#endif
        break;
      default: {
        const auto *text = static_cast<const QChar *>(sqlite3_column_text16(stmt, i));
        values[i + idx] = QString(text, sqlite3_column_bytes16(stmt, i) / sizeof(QChar));
        break;
      }
      }
    }
    return true;
  case SQLITE_DONE:
    if (rInf.isEmpty())
      // must be first call.
      initColumns(true);
    q->setAt(QSql::AfterLastRow);
    sqlite3_reset(stmt);
    return false;
  case SQLITE_CONSTRAINT:
  case SQLITE_ERROR:
    // SQLITE_ERROR is a generic error code and we must call sqlite3_reset()
    // to get the specific error message.
    res = sqlite3_reset(stmt);
    q->setLastError(qMakeError(access, QCoreApplication::translate("SQLiteResult",
                                                                   "Unable to fetch row"), QSqlError::ConnectionError, res));
    q->setAt(QSql::AfterLastRow);
    return false;
  case SQLITE_MISUSE:
  case SQLITE_BUSY:
  default:
    // something wrong, don't get col info, but still return false
    q->setLastError(qMakeError(access, QCoreApplication::translate("SQLiteResult",
                                                                   "Unable to fetch row"), QSqlError::ConnectionError, res));
    sqlite3_reset(stmt);
    q->setAt(QSql::AfterLastRow);
    return false;
  }
  return false;
}

SQLiteResult::SQLiteResult(const SQLiteDriver* db)
  : SqlCachedResult(db)
{
  Q_ASSERT(QThread::currentThread() == db->thread());
  d = new SQLiteResultPrivate(this);
  d->access = db->d->access;
  db->d->results.append(this);
}

SQLiteResult::~SQLiteResult()
{
  const SQLiteDriver * sqlDriver = qobject_cast<const SQLiteDriver *>(driver());
  Q_ASSERT(!sqlDriver || QThread::currentThread() == sqlDriver->thread());
  if (sqlDriver)
    sqlDriver->d->results.removeOne(this);
  d->cleanup();
  delete d;
}



bool SQLiteResult::reset(const QString &query)
{
  if (!prepare(query))
    return false;
  return exec();
}

bool SQLiteResult::prepare(const QString &query)
{
  if (!driver() || !driver()->isOpen() || driver()->isOpenError())
    return false;

  d->cleanup();

  setSelect(false);

  const void *pzTail = nullptr;

#if (SQLITE_VERSION_NUMBER >= 3003011)
  int res = sqlite3_prepare16_v2(d->access, query.constData(), (query.size() + 1) * sizeof(QChar),
                                 &d->stmt, &pzTail);
#else
  int res = sqlite3_prepare16(d->access, query.constData(), (query.size() + 1) * sizeof(QChar),
                              &d->stmt, &pzTail);
#endif

  if (res != SQLITE_OK) {
#if defined(SQLITEDRIVER_DEBUG)
    trace(nullptr, query.toUtf8().constData());
#endif
    setLastError(qMakeError(d->access, QCoreApplication::translate("SQLiteResult",
                                                                   "Unable to execute statement"), QSqlError::StatementError, res));
    d->finalize();
    return false;
  } else if (pzTail && !QString(reinterpret_cast<const QChar *>(pzTail)).trimmed().isEmpty()) {
    setLastError(qMakeError(d->access, QCoreApplication::translate("SQLiteResult",
                                                                   "Unable to execute multiple statements at a time"), QSqlError::StatementError, SQLITE_MISUSE));
    d->finalize();
    return false;
  }
  return true;
}

bool SQLiteResult::exec()
{
  const QVector<QVariant> values = boundValues();

  d->skippedStatus = false;
  d->skipRow = false;
  d->rInf.clear();
  clearValues();
  setLastError(QSqlError());

  int res = sqlite3_reset(d->stmt);
  if (res != SQLITE_OK) {
    setLastError(qMakeError(d->access, QCoreApplication::translate("SQLiteResult",
                                                                   "Unable to reset statement"), QSqlError::StatementError, res));
    d->finalize();
    return false;
  }
  int paramCount = sqlite3_bind_parameter_count(d->stmt);
  if (paramCount == values.count()) {
    for (int i = 0; i < paramCount; ++i) {
      res = SQLITE_OK;
      const QVariant value = values.at(i);

      bool nullValue = value.isNull();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
      // Qt 6 QVariant no longer asks the contained value whether it is null.
      // Retain Qt 5 binding semantics for nullable SQL value types.
      switch (value.userType()) {
      case QMetaType::QString: nullValue |= value.toString().isNull(); break;
      case QMetaType::QByteArray: nullValue |= value.toByteArray().isNull(); break;
      case QMetaType::QDate: nullValue |= value.toDate().isNull(); break;
      case QMetaType::QTime: nullValue |= value.toTime().isNull(); break;
      case QMetaType::QDateTime: nullValue |= value.toDateTime().isNull(); break;
      default: break;
      }
#endif
      if (nullValue) {
        res = sqlite3_bind_null(d->stmt, i + 1);
      } else {
        switch (value.userType()) {
        case QMetaType::QByteArray: {
          const QByteArray *ba = static_cast<const QByteArray*>(value.constData());
          res = sqlite3_bind_blob(d->stmt, i + 1, ba->constData(),
                                  ba->size(), SQLITE_TRANSIENT);
          break; }
        case QMetaType::Bool:
        case QMetaType::Short:
        case QMetaType::UShort:
        case QMetaType::Int:
          res = sqlite3_bind_int(d->stmt, i + 1, value.toInt());
          break;
        case QMetaType::Float:
        case QMetaType::Double:
          res = sqlite3_bind_double(d->stmt, i + 1, value.toDouble());
          break;
        case QMetaType::UInt:
        case QMetaType::LongLong:
          res = sqlite3_bind_int64(d->stmt, i + 1, value.toLongLong());
          break;
        case QMetaType::QString: {
          const QString *str = static_cast<const QString*>(value.constData());
          res = sqlite3_bind_text16(d->stmt, i + 1, str->utf16(),
                                    (str->size()) * sizeof(QChar), SQLITE_TRANSIENT);
          break; }
        case QMetaType::ULongLong: {
          const qulonglong number = value.toULongLong();
          if (number <= INT64_MAX) {
            res = sqlite3_bind_int64(d->stmt, i + 1, static_cast<sqlite3_int64>(number));
            break;
          }
          // Keep the decimal text binding for values outside SQLite's signed range.
          [[fallthrough]];
        }
        default: {
          QString str = value.toString();
          // SQLITE_TRANSIENT makes sure that sqlite buffers the data
          res = sqlite3_bind_text16(d->stmt, i + 1, str.utf16(),
                                    (str.size()) * sizeof(QChar), SQLITE_TRANSIENT);
          break; }
        }
      }
      if (res != SQLITE_OK) {
        setLastError(qMakeError(d->access, QCoreApplication::translate("SQLiteResult",
                                                                       "Unable to bind parameters"), QSqlError::StatementError, res));
        d->finalize();
        return false;
      }
    }
  } else {
    setLastError(QSqlError(QCoreApplication::translate("SQLiteResult",
                                                       "Parameter count mismatch"), QString(), QSqlError::StatementError));
    return false;
  }
  d->skippedStatus = d->fetchNext(d->firstRow, 0, true);
  if (lastError().isValid()) {
    setSelect(false);
    setActive(false);
    return false;
  }
  setSelect(!d->rInf.isEmpty());
  setActive(true);
  return true;
}

bool SQLiteResult::gotoNext(SqlCachedResult::ValueCache& row, int idx)
{
  return d->fetchNext(row, idx, false);
}

int SQLiteResult::size()
{
  return -1;
}

int SQLiteResult::numRowsAffected()
{
  return sqlite3_changes(d->access);
}

QVariant SQLiteResult::lastInsertId() const
{
  if (isActive()) {
    qint64 id = sqlite3_last_insert_rowid(d->access);
    if (id)
      return id;
  }
  return QVariant();
}

QSqlRecord SQLiteResult::record() const
{
  if (!isActive() || !isSelect())
    return QSqlRecord();
  return d->rInf;
}

void SQLiteResult::detachFromResultSet()
{
  if (d->stmt)
    sqlite3_reset(d->stmt);
}

QVariant SQLiteResult::handle() const
{
  return QVariant::fromValue(d->stmt);
}

void SQLiteResult::setLastError(const QSqlError& e)
{
#if defined(SQLITEDRIVER_DEBUG)
  if (e.isValid())
    qDebug() << "SQLite error:" << e.driverText() << e.databaseText();
#endif
  SqlCachedResult::setLastError(e);
}

/////////////////////////////////////////////////////////

SQLiteDriver::SQLiteDriver(QObject * parent)
  : QSqlDriver(parent)
{
  d = new SQLiteDriverPrivate();
}

SQLiteDriver::SQLiteDriver(sqlite3 *connection, QObject *parent)
  : QSqlDriver(parent)
{
  d = new SQLiteDriverPrivate();
  d->access = connection;
  setOpen(true);
  setOpenError(false);
}


SQLiteDriver::~SQLiteDriver()
{
  if (isOpen())
    close();
  delete d;
}

bool SQLiteDriver::hasFeature(DriverFeature f) const
{
  switch (f) {
  case BLOB:
  case Transactions:
  case Unicode:
  case LastInsertId:
  case PreparedQueries:
  case PositionalPlaceholders:
  case SimpleLocking:
  case FinishQuery:
  case LowPrecisionNumbers:
    return true;
  case QuerySize:
  case NamedPlaceholders:
  case BatchOperations:
  case EventNotifications:
  case MultipleResultSets:
  case CancelQuery:
    return false;
  }
  return false;
}

/*
   SQLite dbs have no user name, passwords, hosts or ports.
   just file names.
*/
bool SQLiteDriver::open(const QString & db, const QString &, const QString &, const QString &, int, const QString &conOpts)
{
  if (isOpen())
    close();

  if (db.isEmpty())
    return false;

  bool sharedCache = false;
  int openMode = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, timeOut=5000;
  bool uri = false;
  d->immediateTransactions = false;
  QStringList opts=QString(conOpts).remove(QLatin1Char(' ')).split(QLatin1Char(';'));
  for (const QString &option : std::as_const(opts)) {
    if (option.startsWith(QLatin1String("QSQLITE_BUSY_TIMEOUT="))) {
      bool ok;
      int nt = option.mid(21).toInt(&ok);
      if (ok)
        timeOut = nt;
    }
    if (option == QLatin1String("QSQLITE_OPEN_READONLY"))
      openMode = SQLITE_OPEN_READONLY;
    if (option == QLatin1String("QSQLITE_ENABLE_SHARED_CACHE"))
      sharedCache = true;
    if (option == QLatin1String("QSQLITE_OPEN_URI"))
      uri = true;
    if (option == QLatin1String("QSQLITE_IMMEDIATE_TRANSACTIONS"))
      d->immediateTransactions = true;
  }

  // Configure this connection only; never change SQLite's process-wide default.
  openMode |= sharedCache ? SQLITE_OPEN_SHAREDCACHE : SQLITE_OPEN_PRIVATECACHE;
  if (uri) openMode |= SQLITE_OPEN_URI;

  const int rc = sqlite3_open_v2(db.toUtf8().constData(), &d->access, openMode, nullptr);
  if (rc == SQLITE_OK) {
    sqlite3_busy_timeout(d->access, timeOut);
#if defined(SQLITEDRIVER_DEBUG)
    sqlite3_trace(d->access, trace, nullptr);
#endif
    setOpen(true);
    setOpenError(false);
    installSQLiteExtension(d->access);
    return true;
  } else {
    setLastError(qMakeError(d->access, tr("Error opening database"),
                            QSqlError::ConnectionError, rc));
    sqlite3_close_v2(d->access);
    d->access = nullptr;
    setOpenError(true);
    return false;
  }
}

void SQLiteDriver::close()
{
  Q_ASSERT(QThread::currentThread() == thread());
  if (isOpen()) {
    for (SQLiteResult *result : std::as_const(d->results))
      result->d->finalize();

    const int rc = sqlite3_close(d->access);
    if (rc != SQLITE_OK) {
      setLastError(qMakeError(d->access, tr("Error closing database"),
                              QSqlError::ConnectionError, rc));
      // Let SQLite release the connection when remaining native resources are freed.
      if (rc == SQLITE_BUSY)
        sqlite3_close_v2(d->access);
    }
    d->access = nullptr;
    setOpen(false);
    setOpenError(false);
  }
}

QSqlResult *SQLiteDriver::createResult() const
{
  return new SQLiteResult(this);
}

bool SQLiteDriver::beginTransaction()
{
  if (!isOpen() || isOpenError())
    return false;

  QSqlQuery q(createResult());
  if (!q.exec(d->immediateTransactions ? QLatin1String("BEGIN IMMEDIATE") : QLatin1String("BEGIN"))) {
    setLastError(QSqlError(tr("Unable to begin transaction"),
                           q.lastError().databaseText(), QSqlError::TransactionError));
    return false;
  }

  return true;
}

bool SQLiteDriver::commitTransaction()
{
  if (!isOpen() || isOpenError())
    return false;

  QSqlQuery q(createResult());
  if (!q.exec(QLatin1String("COMMIT"))) {
    setLastError(QSqlError(tr("Unable to commit transaction"),
                           q.lastError().databaseText(), QSqlError::TransactionError));
    return false;
  }

  return true;
}

bool SQLiteDriver::rollbackTransaction()
{
  if (!isOpen() || isOpenError())
    return false;

  QSqlQuery q(createResult());
  if (!q.exec(QLatin1String("ROLLBACK"))) {
    setLastError(QSqlError(tr("Unable to rollback transaction"),
                           q.lastError().databaseText(), QSqlError::TransactionError));
    return false;
  }

  return true;
}

QStringList SQLiteDriver::tables(QSql::TableType type) const
{
  QStringList res;
  if (!isOpen())
    return res;

  QSqlQuery q(createResult());
  q.setForwardOnly(true);

  QString sql = QLatin1String("SELECT name FROM sqlite_master WHERE %1 "
                              "UNION ALL SELECT name FROM sqlite_temp_master WHERE %1");
  if ((type & QSql::Tables) && (type & QSql::Views))
    sql = sql.arg(QLatin1String("type='table' OR type='view'"));
  else if (type & QSql::Tables)
    sql = sql.arg(QLatin1String("type='table'"));
  else if (type & QSql::Views)
    sql = sql.arg(QLatin1String("type='view'"));
  else
    sql.clear();

  if (!sql.isEmpty() && q.exec(sql)) {
    while (q.next())
      res.append(q.value(0).toString());
  }

  if (type & QSql::SystemTables) {
    // there are no internal tables beside this one:
    res.append(QLatin1String("sqlite_master"));
  }

  return res;
}

static QSqlIndex qGetTableInfo(QSqlQuery &q, const QString &tableName, bool onlyPIndex = false)
{
  QString schema;
  QString table(tableName);
  int indexOfSeparator = tableName.indexOf(QLatin1Char('.'));
  if (indexOfSeparator > -1) {
    schema = tableName.left(indexOfSeparator).append(QLatin1Char('.'));
    table = tableName.mid(indexOfSeparator + 1);
  }
  q.exec(QLatin1String("PRAGMA ") + schema + QLatin1String("table_info (") + _q_escapeIdentifier(table) + QLatin1String(")"));

  QSqlIndex ind;
  while (q.next()) {
    bool isPk = q.value(5).toInt();
    if (onlyPIndex && !isPk)
      continue;
    QString typeName = q.value(2).toString().toLower();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    QSqlField fld(q.value(1).toString(), QMetaType(int(qGetColumnType(typeName))));
#else
    QSqlField fld(q.value(1).toString(), QVariant::Type(qGetColumnType(typeName)));
#endif
    if (isPk && (typeName == QLatin1String("integer")))
      // INTEGER PRIMARY KEY fields are auto-generated in sqlite
      // INT PRIMARY KEY is not the same as INTEGER PRIMARY KEY!
      fld.setAutoValue(true);
    fld.setRequired(q.value(3).toInt() != 0);
    fld.setDefaultValue(q.value(4));
    ind.append(fld);
  }
  return ind;
}

QSqlIndex SQLiteDriver::primaryIndex(const QString &tblname) const
{
  if (!isOpen())
    return QSqlIndex();

  QString table = tblname;
  if (isIdentifierEscaped(table, QSqlDriver::TableName))
    table = stripDelimiters(table, QSqlDriver::TableName);

  QSqlQuery q(createResult());
  q.setForwardOnly(true);
  return qGetTableInfo(q, table, true);
}

QSqlRecord SQLiteDriver::record(const QString &tbl) const
{
  if (!isOpen())
    return QSqlRecord();

  QString table = tbl;
  if (isIdentifierEscaped(table, QSqlDriver::TableName))
    table = stripDelimiters(table, QSqlDriver::TableName);

  QSqlQuery q(createResult());
  q.setForwardOnly(true);
  return qGetTableInfo(q, table);
}

QVariant SQLiteDriver::handle() const
{
  return QVariant::fromValue(d->access);
}

QString SQLiteDriver::escapeIdentifier(const QString &identifier, IdentifierType type) const
{
  Q_UNUSED(type);
  return _q_escapeIdentifier(identifier);
}

void SQLiteDriver::setLastError(const QSqlError& e)
{
#if defined(SQLITEDRIVER_DEBUG)
  if (e.isValid())
    qDebug() << "SQLite error:" << e.driverText() << e.databaseText();
#endif
  QSqlDriver::setLastError(e);
}
