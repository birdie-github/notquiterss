// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QCoreApplication>

namespace DatabaseSchema {
inline constexpr int version = 17;
// Check every version row before changing journal mode or installing a backup.
// Older databases may have no version row at all.
inline constexpr char versionQuery[] =
    "SELECT max(CAST(value AS INTEGER)) FROM info WHERE name='version'";

inline bool supported(qint64 found, QString &error)
{
  if (found <= version) return true;
  error = QCoreApplication::translate("Database",
      "Database schema version %1 is newer than the supported version %2. "
      "Please use a newer version of NotQuiteRSS.").arg(found).arg(version);
  return false;
}
}
