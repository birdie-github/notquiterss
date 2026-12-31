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
#include "projectmetadata.h"
#include "globals.h"
#include "common/logfile.h"

#include <QStandardPaths>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStringBuilder>
#include <QDebug>
#include <QMutexLocker>

#include "preferences/settings.h"
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <qt_windows.h>
#include <iterator>
#endif

Globals globals;

QString Globals::defaultUserAgent()
{
  return QStringLiteral("Mozilla/5.0 (iPhone; CPU iPhone OS 18_7_8 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/27.0 Mobile/15E148 Safari/604.1");
}

QString Globals::userAgent() const
{
  QMutexLocker lock(&userAgentMutex_);
  return userAgent_;
}

QString Globals::requestUserAgent(const QUrl &url) const
{
  const QString globalAgent = userAgent();
  const QString agent = overrides_.userAgent(url, globalAgent);
  if (agent != globalAgent) {
    QString host = QString::fromLatin1(QUrl::toAce(url.host())).toLower();
    if (host.endsWith(QLatin1Char('.'))) host.chop(1);
    // Feed requests and image/download requests can run on different threads.
    QMutexLocker lock(&userAgentLogMutex_);
    if (!loggedUserAgentHosts_.contains(host)) {
      loggedUserAgentHosts_.insert(host);
      qInfo().noquote() << "User-Agent override:" << host << agent;
    }
  }
  return agent;
}

void Globals::setUserAgent(bool useCustom, const QString &customUserAgent)
{
  const QString value = useCustom && WebsiteOverrides::isValidUserAgent(customUserAgent)
      ? customUserAgent.trimmed() : defaultUserAgent();
  QMutexLocker lock(&userAgentMutex_);
  userAgent_ = value;
}

Globals::Globals()
  : noDebugOutput_(true)
  , isInit_(false)
  , isPortable_(false)
  , resourcesDir_()
  , dataDir_()
  , soundNotifyDir_()
{

}

QString Globals::defaultDataDir()
{
  // Single-instance detection runs before the application name is set.
  return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
      .filePath(ProjectMetadata::name());
}

#ifdef Q_OS_WIN
namespace {
bool portableInstallation(const QString &appDir)
{
  return QFile::exists(QDir(appDir).filePath(ProjectMetadata::portableMarker()));
}

QString windowsSettingsFile(const QString &appDir, bool portable)
{
  const QString name = ProjectMetadata::name();
  if (portable) return QDir(appDir).filePath(name + ".ini");
  // Let Qt resolve the roaming settings folder, including redirected profiles.
  return QSettings(QSettings::IniFormat, QSettings::UserScope, name, name).fileName();
}
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
bool Globals::useGdiFontsAtStartup()
{
  // Qt selects the font engine before applicationDirPath() is available.
  wchar_t path[32768];
  const DWORD length = GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
  if (!length || length >= std::size(path)) return false;
  const QString dir = QFileInfo(QString::fromWCharArray(path, length)).absolutePath();
  QSettings ini(windowsSettingsFile(dir, portableInstallation(dir)), QSettings::IniFormat);
  const auto &option = AppSettings::useGdiFonts;
  return ini.value(option.key, option.defaultValue).toBool();
}
#endif
#endif

void Globals::init()
{
#ifdef Q_OS_WIN
  isPortable_ = portableInstallation(QCoreApplication::applicationDirPath());
#endif

  // Check Dir ...
#if defined(Q_OS_WIN)
  resourcesDir_ = QDir(QCoreApplication::applicationDirPath()).filePath(ProjectMetadata::root());
#else
#if defined(Q_OS_MAC)
  resourcesDir_ = QCoreApplication::applicationDirPath() + "/../Resources";
#else
  const QString appDir = QString::fromLocal8Bit(qgetenv("APPDIR"));
  if (!appDir.isEmpty())
    resourcesDir_ = QDir(appDir).filePath(QStringLiteral("usr/share/") + QCoreApplication::applicationName());
  else
    resourcesDir_ = RESOURCES_DIR;
#endif
#endif

  if (isPortable_) {
    dataDir_ = QCoreApplication::applicationDirPath();
    soundNotifyDir_ = QDir(resourcesDir_).filePath(ProjectMetadata::sounds());
  } else {
    dataDir_ = defaultDataDir();
    soundNotifyDir_ = QDir(resourcesDir_).filePath(ProjectMetadata::sounds());

    QDir dir(dataDir_);
    dir.mkpath(dataDir_);
  }

  // settings ...
  QSettings::setDefaultFormat(QSettings::IniFormat);
#ifdef Q_OS_WIN
  const QString settingsFileName = windowsSettingsFile(QCoreApplication::applicationDirPath(), isPortable_);
#else
  const QString appName = QCoreApplication::applicationName();
  const QString configDirectory =
      QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
          .filePath(appName);
  const QString settingsFileName = QDir(configDirectory).filePath(appName + ".ini");
#endif
  QDir().mkpath(QFileInfo(settingsFileName).absolutePath());
  Settings::createSettings(settingsFileName);

  Settings settings("Settings");
  noDebugOutput_ = settings.value("noDebugOutput", true).toBool() && !LogFile::consoleLoggingEnabled();
  LogFile::configure(QDir(dataDir_).filePath(ProjectMetadata::log()),
                     settings.value("logFileOutput", true).toBool(), noDebugOutput_);
  const bool hasCustomUserAgent = settings.contains("userAgent");
  const bool useCustomUserAgent = settings.contains("useCustomUserAgent")
      ? settings.value("useCustomUserAgent", false).toBool()
      : hasCustomUserAgent;
  setUserAgent(useCustomUserAgent,
               settings.value("userAgent", defaultUserAgent()).toString());

  overrides_.load(QDir(QFileInfo(settingsFileName).absolutePath()).filePath("overrides.ini"));
  if (!overrides_.error().isEmpty())
    qWarning() << overrides_.path() << overrides_.error();

  qInfo().noquote() << "User-Agent (global):" << userAgent();

  isInit_ = true;
}
