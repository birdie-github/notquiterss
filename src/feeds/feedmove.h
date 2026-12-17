// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QSet>
#include <QSqlDatabase>
#include <QString>

namespace FeedMove {
enum class Position { Before, After, Into };

// The caller holds database access. Target 0 means append at the root.
bool apply(QSqlDatabase db, const QSet<int> &ids, int target, Position position,
           bool &changed, QString &error);
}
