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
#include <QFile>
#include <QTemporaryFile>
#include <memory>
#include <utility>

namespace {
// Initialized once on the main thread, before any workers are started.
QString settingsFileName;
QString settingsOrganization;
QString settingsApplication;
bool settingsCreated = false;

struct ThreadSettings {
  std::unique_ptr<QSettings> store;
  bool retry = false;
  bool checkFormat = false;
};
thread_local ThreadSettings cache;

std::unique_ptr<QSettings> openSettings(const QString &fileName)
{
  std::unique_ptr<QSettings> result(fileName.isEmpty()
      ? new QSettings(QSettings::IniFormat, QSettings::UserScope,
                      settingsOrganization, settingsApplication)
      : new QSettings(fileName, QSettings::IniFormat));
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  result->setIniCodec("UTF-8");
#endif
  return result;
}

bool validIniFile(const QString &path)
{
  // QSettings shares parsed data by path. After a format error, reopening
  // the same path can silently reuse the successfully parsed subset.
  QFile source(path);
  if (!source.open(QIODevice::ReadOnly)) return false;
  const QByteArray data = source.readAll();
  if (source.error() != QFile::NoError) return false;
  QTemporaryFile snapshot(path + QStringLiteral(".XXXXXX"));
  if (!snapshot.open() || snapshot.write(data) != data.size() || !snapshot.flush())
    return false;
  snapshot.close();
  return Settings::validateIniSnapshot(snapshot.fileName());
}
}

bool Settings::validateIniSnapshot(const QString &path)
{
  // The caller supplies a fresh copy so Qt cannot reuse parsed source data.
  auto reader = openSettings(path);
  reader->setFallbacksEnabled(false);
  (void)reader->allKeys(); // Force lazy parsing of every section.
  return reader->status() == QSettings::NoError;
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
  if (!cache.store) cache.store = openSettings(settingsFileName);
  return cache.store.get();
}

void Settings::releaseThreadStorage()
{
  cache = {};
}

bool Settings::syncSettings()
{
  // Flush with the existing codec first. In Qt 5 a new instance can write
  // shared pending edits in its constructor, before setIniCodec() runs.
  storage()->sync();
  if (cache.retry) {
    // status() retains the first error. Check this retry with a fresh
    // instance while the original still holds the shared settings data.
    auto replacement = openSettings(settingsFileName);
    replacement->sync();
    cache.store = std::move(replacement);
  }
  const auto status = cache.store->status();
  cache.retry = status != QSettings::NoError;
  if (cache.retry) {
    if (status == QSettings::FormatError) cache.checkFormat = true;
    qWarning() << "[ini] Synchronization failed:" << status;
    return false;
  }
  if (cache.checkFormat) {
    if (!validIniFile(cache.store->fileName())) {
      qWarning() << "[ini] Could not verify settings after a format error";
      return false;
    }
    cache.checkFormat = false;
  }
  return true;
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
const Setting<QString> mainToolBar = {
  "Settings/mainToolBar",
  QStringLiteral("newAct,Separator,updateFeedAct,updateAllFeedsAct,"
                 "Separator,markFeedRead,Separator,autoLoadImagesToggle")
};
const Setting<QString> feedsToolBar = {
  "Settings/feedsToolBar2",
  QStringLiteral("newAct,Separator,updateAllFeedsAct,markFeedRead,"
                 "Separator,feedsFilter,findFeedAct")
};
const Setting<QString> newsToolBar = {
  "Settings/newsToolBar",
  QStringLiteral("markNewsRead,markAllNewsRead,Separator,markStarAct,"
                 "newsLabelAction,shareMenuAct,openInExternalBrowserAct,Separator,"
                 "nextUnreadNewsAct,prevUnreadNewsAct,Separator,"
                 "newsFilter,Separator,deleteNewsAct")
};
const Setting<int> toolBarIconSize = {"Settings/toolBarIconSizePx", defaultToolBarIconSize};
const Setting<int> feedsToolBarIconSize = {"Settings/feedsToolBarIconSizePx", defaultToolBarIconSize};
const Setting<int> newsToolBarIconSize = {"Settings/newsToolBarIconSizePx", defaultToolBarIconSize};
} // namespace AppSettings
