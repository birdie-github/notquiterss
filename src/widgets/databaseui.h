// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "database/database.h"
#include <QMessageBox>

namespace DatabaseUi {
inline QString busyMessage()
{
  return QCoreApplication::translate("Database", "The database is busy. Please try again shortly.");
}

// For explicit user actions only. Release access before entering a modal loop.
[[nodiscard]] inline Database::AccessLock tryAccess(QWidget *parent)
{
  auto access = Database::tryAccess();
  if (!access.owns_lock())
    QMessageBox::warning(parent, parent->windowTitle(), busyMessage());
  return access;
}
}
