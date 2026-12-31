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
#ifndef GLOBALS_H
#define GLOBALS_H

#include <QString>
#include <QMutex>
#include <QSet>
#include "network/websiteoverrides.h"

class Globals
{
public:
  Globals();

  void init();
  static QString defaultDataDir();
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
  static bool useGdiFontsAtStartup();
#endif

  QString userAgent() const;
  QString requestUserAgent(const QUrl &url) const;
  const WebsiteOverrides &overrides() const { return overrides_; }
  static QString defaultUserAgent();
  void setUserAgent(bool useCustom, const QString &customUserAgent);

  // public on purpose
  bool noDebugOutput_;
  bool isInit_;
  bool isPortable_;
  QString resourcesDir_;
  QString dataDir_;
  QString soundNotifyDir_;

private:
  mutable QMutex userAgentMutex_;
  QString userAgent_;
  WebsiteOverrides overrides_;
  mutable QMutex userAgentLogMutex_;
  mutable QSet<QString> loggedUserAgentHosts_;

};

extern Globals globals;

#endif // GLOBALS_H
