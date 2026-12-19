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

#include "sqliteextension.h"

#include <QString>
#include <QDebug>

#include <sqlite3.h>
#include <QRegularExpression>

#include <QCollator>
#include <QLocale>
#include <climits>

static int localeCompare( void* /*arg*/, int len1, const void* data1, int len2, const void* data2 )
{
  static thread_local const QCollator collator([]() {
    QCollator c{QLocale(QLocale::English)}; // Fixed: braces prevent function declaration parsing
    c.setCaseSensitivity(Qt::CaseInsensitive);
    return c;
  }());

  auto str1 = QStringView( reinterpret_cast<const QChar*>( data1 ), len1 / sizeof( QChar ) );
  auto str2 = QStringView( reinterpret_cast<const QChar*>( data2 ), len2 / sizeof( QChar ) );

  return collator.compare( str1, str2 );
}

static int nocaseCompare( void* /*arg*/, int len1, const void* data1, int len2, const void* data2 )
{
  QString string1 = QString::fromRawData( reinterpret_cast<const QChar*>( data1 ), len1 / sizeof( QChar ) );
  QString string2 = QString::fromRawData( reinterpret_cast<const QChar*>( data2 ), len2 / sizeof( QChar ) );

  return QString::compare( string1, string2, Qt::CaseInsensitive );
}

static void regexpFunction( sqlite3_context* context, int /*argc*/, sqlite3_value** argv )
{
  const void* data1 = sqlite3_value_text16( argv[ 0 ] );
  int len1 = sqlite3_value_bytes16( argv[ 0 ] );
  const void* data2 = sqlite3_value_text16( argv[ 1 ] );
  int len2 = sqlite3_value_bytes16( argv[ 1 ] );

  if ( !data1 || !data2 )
    return;

  QString string1 = QString::fromRawData( reinterpret_cast<const QChar*>( data1 ), len1 / sizeof( QChar ) );
  QString string2 = QString::fromRawData( reinterpret_cast<const QChar*>( data2 ), len2 / sizeof( QChar ) );

  QRegularExpression pattern(string1,
      QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
  const QRegularExpressionMatch match = pattern.match(string2);

  sqlite3_result_int( context, match.hasMatch() ? 1 : 0 );
}

static void upperFunction(sqlite3_context* context, int /*argc*/, sqlite3_value** argv)
{
  const void* data = sqlite3_value_text16(argv[0]);
  int len = sqlite3_value_bytes16(argv[0]);

  if (!data) return;

  QString string = QString::fromRawData(reinterpret_cast<const QChar*>(data), len/sizeof(QChar));
  string = string.toUpper();

  if (string.size() > INT_MAX / int(sizeof(QChar))) {
    sqlite3_result_error_toobig(context);
    return;
  }
  sqlite3_result_text16(context, string.utf16(), int(string.size() * sizeof(QChar)), SQLITE_TRANSIENT);
}

void installSQLiteExtension( sqlite3* db )
{
  sqlite3_create_collation( db, "LOCALE", SQLITE_UTF16, nullptr, &localeCompare );
  sqlite3_create_collation( db, "NOCASE", SQLITE_UTF16, nullptr, &nocaseCompare );
  sqlite3_create_function( db, "UPPER", 1, SQLITE_UTF16, nullptr, &upperFunction, nullptr, nullptr );
  sqlite3_create_function( db, "regexp", 2, SQLITE_UTF16, nullptr, &regexpFunction, nullptr, nullptr );
}
