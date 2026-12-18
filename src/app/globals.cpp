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

Globals globals;

QString Globals::defaultUserAgent()
{
  return QStringLiteral("Mozilla/5.0 (iPhone; CPU iPhone OS 18_7_8 like Mac OS X) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/27.0 Mobile/15E148 Safari/604.1");
}

bool Globals::isValidUserAgent(const QString &value)
{
  return !value.trimmed().isEmpty() && !value.contains(QLatin1Char('\r')) &&
         !value.contains(QLatin1Char('\n'));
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
  const QString value = useCustom && isValidUserAgent(customUserAgent)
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

void Globals::init()
{
  // isPortable ...
#if defined(Q_OS_WIN)
  isPortable_ = true;
  QString fileName(QCoreApplication::applicationDirPath() + ("/" + ProjectMetadata::portableMarker()));
  if (!QFile::exists(fileName)) {
    isPortable_ = false;
  }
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
    dataDir_ = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)).filePath(QCoreApplication::applicationName());
    soundNotifyDir_ = QDir(resourcesDir_).filePath(ProjectMetadata::sounds());

    QDir dir(dataDir_);
    dir.mkpath(dataDir_);
  }

  // settings ...
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QString settingsFileName;
  const QString appName = QCoreApplication::applicationName();
  if (isPortable_) {
    settingsFileName = QDir(dataDir_).filePath(appName + ".ini");
  } else {
#if defined(Q_OS_WIN)
    // Let Qt resolve the roaming settings folder, including redirected profiles.
    // Using appName for both components gives <Roaming>/<appName>/<appName>.ini.
    settingsFileName = QSettings(QSettings::IniFormat, QSettings::UserScope,
                                 appName, appName).fileName();
#else
    const QString configDirectory =
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
            .filePath(appName);
    settingsFileName = QDir(configDirectory).filePath(appName + ".ini");
#endif
  }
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
