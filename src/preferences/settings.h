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
#ifndef SETTINGS_H
#define SETTINGS_H

#include <QSettings>
#include <QVariant>

class Settings
{
public:
  explicit Settings(const QString &prefix = QString()) : prefix_(prefix) {}

  static void createSettings(const QString &fileName = QString());
  static bool syncSettings();
  static bool validateIniSnapshot(const QString &path);
  static void releaseThreadStorage();
  QString fileName();

  void setValue(const QString &key, const QVariant &value = QVariant());
  QVariant value(const QString &key, const QVariant &defaultValue = QVariant());
  bool contains(const QString &key);
  void remove(const QString &key);

private:
  static QSettings *storage();
  QString fullKey(const QString &key) const;
  const QString prefix_;

};

namespace AppSettings {
// Shared fixed defaults. Keys are absolute, independent of any wrapper prefix.
template<typename T>
struct Setting
{
  const char *key;
  T defaultValue;

  T get() const { return qvariant_cast<T>(Settings().value(key, defaultValue)); }
  void set(const T &value) const { Settings().setValue(key, value); }
};

constexpr Setting<bool> requireTls13 = {"SSL-Configuration/requireTls13", false};

constexpr Setting<bool> backupEnabled = {"Backup/enabled", false};
constexpr Setting<bool> backupExit = {"Backup/onExit", true};
constexpr Setting<bool> backupSubscriptions = {"Backup/onSubscriptions", true};
constexpr Setting<bool> backupScheduled = {"Backup/scheduled", false};
constexpr Setting<bool> backupClean = {"Backup/clean", false};
constexpr Setting<int> backupFrequency = {"Backup/frequencyDays", 1};
constexpr Setting<int> backupKeep = {"Backup/keep", 10};

constexpr Setting<bool> showSplashScreen = {"Settings/showSplashScreen", true};
constexpr Setting<bool> autoUpdatefeedsStartUp = {"Settings/autoUpdatefeedsStartUp", false};
constexpr Setting<bool> storeDBMemory = {"Settings/storeDBMemory", false};
constexpr Setting<int> saveDBMemFileInterval = {"Settings/saveDBMemFileInterval", 30};
constexpr Setting<bool> showCloseButtonTab = {"Settings/showCloseButtonTab", true};
#ifdef NQRSS_ENABLE_DONATE_BUTTON
constexpr Setting<bool> hideDonateButton = {"Settings/hideDonateButton", false};
#endif
constexpr Setting<bool> updateCheckEnabled = {"Settings/updateCheckEnabled", true};
// Persist these IDs independently of the order of the options.
enum class FeedDoubleClick : int { Update = 0, NewTab = 1, Homepage = 2, MarkRead = 3, Properties = 4, Nothing = 5 };
constexpr Setting<int> feedDoubleClickAction = {"Settings/feedDoubleClickAction", int(FeedDoubleClick::Update)};
constexpr Setting<int> openingFeedAction = {"Settings/openingFeedAction", 0};
constexpr Setting<bool> openArticleOnFeedSelection = {"Settings/openNewsWebViewOn", true};
constexpr Setting<int> timeoutRequest = {"Settings/timeoutRequest", 15};
constexpr Setting<int> numberRequest = {"Settings/numberRequest", 10};
constexpr Setting<int> numberRepeats = {"Settings/numberRepeats", 2};

constexpr Setting<int> externalBrowserOn = {"Settings/externalBrowserOn", 1};
extern const Setting<QString> externalBrowser;
constexpr Setting<bool> returnFocusAfterLink = {"Settings/returnFocusAfterLink", false};
constexpr Setting<bool> returnFocusWaylandWarningShown = {"Settings/returnFocusWaylandWarningShown", false};
constexpr Setting<bool> highQualityImageScaling = {"Settings/highQualityImageScaling", false};

constexpr Setting<bool> useGdiFonts = {"Settings/useGdiFonts", false};
constexpr Setting<bool> sharpenFavicons = {"Settings/sharpenFavicons", true};
extern const Setting<QString> iconStyle;
extern const Setting<QString> toolBarStyle;
extern const Setting<QString> mainToolBar;
extern const Setting<QString> feedsToolBar;
extern const Setting<QString> newsToolBar;
inline constexpr int minToolBarIconSize = 16;
inline constexpr int maxToolBarIconSize = 64;
inline constexpr int defaultToolBarIconSize = 24;
extern const Setting<int> toolBarIconSize;
extern const Setting<int> feedsToolBarIconSize;
extern const Setting<int> newsToolBarIconSize;
} // namespace AppSettings

#endif // SETTINGS_H
