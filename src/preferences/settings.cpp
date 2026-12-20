/* ============================================================
* QuiteRSS is an open-source cross-platform RSS/Atom news feeds reader
* © 2011-2020 QuiteRSS Project
* © 2026 Artem S. Tashkinov <aros@gmx.com> and ChatGPT
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <https://www.gnu.org/licenses/>.
* ============================================================ */
#include "settings.h"
#include "common/logfile.h"
#include <QDebug>

#include <QCoreApplication>
#include <memory>

namespace {
// Initialized once on the main thread, before any workers are started.
QString settingsFileName;
QString settingsOrganization;
QString settingsApplication;
bool settingsCreated = false;
}

void Settings::createSettings(const QString &fileName)
{
  Q_ASSERT(!settingsCreated);
  settingsFileName = fileName;
  settingsOrganization = QCoreApplication::organizationName();
  settingsApplication = QCoreApplication::applicationName();
  settingsCreated = true;
  storage();
}

QSettings *Settings::storage()
{
  Q_ASSERT(settingsCreated);
  // Distinct objects per thread, kept alive across temporary Settings wrappers.
  // QSettings shares changes to the same location within this process.
  static thread_local std::unique_ptr<QSettings> settings = []() {
    std::unique_ptr<QSettings> result(settingsFileName.isEmpty()
        ? new QSettings(QSettings::IniFormat, QSettings::UserScope,
                        settingsOrganization, settingsApplication)
        : new QSettings(settingsFileName, QSettings::IniFormat));
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // Read settings written by either Qt major version, including Unicode values.
    result->setIniCodec("UTF-8");
#endif
    return result;
  }();
  return settings.get();
}

bool Settings::syncSettings()
{
  storage()->sync();
  return storage()->status() == QSettings::NoError;
}

QString Settings::fileName()
{
  return storage()->fileName();
}

QString Settings::fullKey(const QString &key) const
{
  // Leave slash normalization to QSettings, including legacy shortcut keys.
  return prefix_.isEmpty() ? key : prefix_ + '/' + key;
}

void Settings::setValue(const QString &key, const QVariant &value)
{
  QSettings *settings = storage();
  const QString name = fullKey(key);

  // Only an explicit value in this INI can make a write redundant.
  // Each thread owns its QSettings instance. Keep normal reads inheriting defaults.
  const bool fallbacks = settings->fallbacksEnabled();
  settings->setFallbacksEnabled(false);
  const QVariant old = settings->value(name);
  settings->setFallbacksEnabled(fallbacks);

  // INI reloads integers and booleans as strings. Compare their exact
  // serialized spelling so that e.g. "01" and "1" remain distinct.
  const int type = value.userType();
  switch (type) {
  case QMetaType::Bool:
  case QMetaType::Int:
  case QMetaType::UInt:
  case QMetaType::LongLong:
  case QMetaType::ULongLong:
    if (old.userType() == QMetaType::QString && old.toString() == value.toString())
      return;
    [[fallthrough]];
  case QMetaType::QString:
  case QMetaType::QByteArray:
  case QMetaType::QDate:
  case QMetaType::QTime:
    if (old.userType() == type && old == value)
      return;
    break;
  default:
    break;
  }
  // Log keys and types only. Settings can contain credentials and private paths.
  if (LogFile::consoleLoggingEnabled()) {
    qInfo() << "[ini] set" << name
            << (old.isValid() ? old.typeName() : "<missing>") << "->"
            << (value.isValid() ? value.typeName() : "<invalid>");
  }
  settings->setValue(name, value);
}

QVariant Settings::value(const QString &key, const QVariant &defaultValue)
{
  return storage()->value(fullKey(key), defaultValue);
}

bool Settings::contains(const QString &key)
{
  return storage()->contains(fullKey(key));
}

void Settings::remove(const QString &key)
{
  const QString name = fullKey(key);
  if (LogFile::consoleLoggingEnabled())
    qInfo() << "[ini] remove requested" << name;
  storage()->remove(name);
}

namespace AppSettings {
const Setting<QString> externalBrowser = {"Settings/externalBrowser", QString()};
const Setting<QString> iconStyle = {"Settings/iconStyle", QStringLiteral("automatic")};
const Setting<QString> toolBarStyle = {"Settings/toolBarStyle", QStringLiteral("toolBarStyleTuI_")};
const Setting<int> toolBarIconSize = {"Settings/toolBarIconSizePx", defaultToolBarIconSize};
const Setting<int> feedsToolBarIconSize = {"Settings/feedsToolBarIconSizePx", defaultToolBarIconSize};
const Setting<int> newsToolBarIconSize = {"Settings/newsToolBarIconSizePx", defaultToolBarIconSize};
} // namespace AppSettings
