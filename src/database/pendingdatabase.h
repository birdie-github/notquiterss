// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PENDINGDATABASE_H
#define PENDINGDATABASE_H

#include <QString>
#include <functional>

namespace PendingDatabase {
// Run before opening the application's SQL connections. On failure startup must
// stop, and the pending file is retained for recovery or another attempt.
using Prepare = std::function<bool(const QString &path, QString &error)>;
bool install(const QString &databasePath, QString &error, const Prepare &prepare);
}

#endif // PENDINGDATABASE_H
