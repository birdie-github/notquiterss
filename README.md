# NotQuiteRSS

**An open-source, privacy-respecting desktop RSS and Atom reader for Linux, Windows and macOS.**

[![Linux Automated](https://github.com/birdie-github/notquiterss/actions/workflows/linux-automated.yml/badge.svg?branch=master)](https://github.com/birdie-github/notquiterss/actions/workflows/linux-automated.yml)
[![Linux AppImage](https://github.com/birdie-github/notquiterss/actions/workflows/linux-appimage.yml/badge.svg?branch=master)](https://github.com/birdie-github/notquiterss/actions/workflows/linux-appimage.yml)
[![Windows](https://github.com/birdie-github/notquiterss/actions/workflows/windows.yml/badge.svg?branch=master)](https://github.com/birdie-github/notquiterss/actions/workflows/windows.yml)
[![macOS](https://github.com/birdie-github/notquiterss/actions/workflows/macos.yml/badge.svg?branch=master)](https://github.com/birdie-github/notquiterss/actions/workflows/macos.yml)
![GitHub Downloads (all assets, all releases)](https://img.shields.io/github/downloads/birdie-github/notquiterss/total)

**[Download](https://github.com/birdie-github/notquiterss/releases) · [What's new](CHANGELOG.md) · [Migrating from QuiteRSS](#migrating-from-quiterss) · [Report a bug](https://github.com/birdie-github/notquiterss/issues) · [Translate](resources/external/translations/README.md)**

NotQuiteRSS continues the work of [QuiteRSS](https://github.com/QuiteRSS/quiterss).
It keeps the familiar three-pane layout, tabs and keyboard shortcuts, with a
choice of Classic and Newspaper views.

Organize feeds into folders, use filters to label incoming articles, or star
something to read later. You can follow one site at a time, browse a whole
folder or work through all your unread articles without touching the mouse.

## Privacy

- **No telemetry, analytics, built-in ads or trackers.** NotQuiteRSS doesn't
  tell its developers what you read or how you use the application.
- **Local storage.** Your subscriptions, articles, read status and settings
  are stored on your computer. No account or cloud service is required.
- **Direct feed updates.** NotQuiteRSS fetches feeds from publishers without
  routing your subscriptions through a NotQuiteRSS server.
- **No JavaScript in articles.** The article pane displays formatted feed
  content without running scripts.
- **Private image requests.** When fetching article images, NotQuiteRSS
  sends no cookies, saved feed credentials or referring page address.
- **Optional update checks.** By default, NotQuiteRSS checks GitHub for new
  releases. You can turn off **Automatically check for updates** in Options.

Feed publishers and third-party image hosts can still see requests to their
servers. Images can include tracking pixels. To prevent automatic article image
requests, turn off **Load images** in Options.

## Why switch from QuiteRSS?

### A lighter, faster reader

- **A smaller footprint.** Removing the embedded QtWebKit browser eliminates
  a major dependency. You can still read articles, view images, search, zoom,
  print and save articles inside NotQuiteRSS.
- **Faster startup and shutdown.** NotQuiteRSS skips unnecessary database
  copies and avoids rewriting unchanged settings.
- **Smoother browsing.** Switching feeds and tabs, searching large article
  collections and scrolling through Newspaper view take less work.
- **Faster feed updates.** Better download scheduling and indexed database
  lookups reduce the time spent fetching feeds and checking for duplicates.
- **Fewer disk writes.** Routine feed check times are saved together. Article
  selections stay in memory, and automatic backups skip unchanged data.
- **Less background activity.** Animated images pause in hidden article views,
  and the network queue wakes up less often when idle.

### Reliability and recovery

- **Fewer crashes and freezes.** Fixes cover startup, shutdown, database
  access, notification sounds, article filters and quitting from the system
  tray while a dialog is open.
- **Recovery if a save fails.** If the in-memory database can't be saved on
  exit, you can retry or save a recovery copy to another location.
- **[Automatic backups](docs/BACKUPS.md).** Schedule backups or run them when
  subscriptions change, on exit or before a database upgrade. Choose how many
  to keep. To save space, you can include just starred or labelled articles
  alongside your subscriptions and settings.
- **Safer cleanup.** Preview what automatic cleanup would remove. If cleanup
  fails partway through, the changes are rolled back.
- **Manual changes survive feed updates.** Automatic filters process new
  articles. An article you deliberately marked unread stays unread when
  the same item turns up in the next update.

### Better feed handling

- **More feeds work out of the box.** The reader handles common XML errors,
  unusual character encodings, relative links and missing publication dates.
- **Fewer duplicate articles.** Improved matching helps when publishers omit
  article IDs or links.
- **More complete articles.** When a feed supplies both a summary and the full
  article, NotQuiteRSS prefers the full text.
- **[Clearer feed errors](docs/FEED_ERRORS.md).** See which subscriptions are
  failing and why. Warnings clear after a successful update.
- **Easier feed discovery.** Enter a website address to find its feeds.
  The wizard shows progress and preserves the publisher's feed names.
- **Better handling of slow servers.** While one site is busy or waiting
  for a retry, downloads from other sites can continue.

### Everyday reading

- **[Global keyboard shortcuts](docs/GLOBAL_SHORTCUTS.md).** Bind a key
  combination to `notquiterss --toggle` to bring the reader forward from
  another application. Press it again to hide the reader.
- **Consistent unread navigation.** Next and Previous Unread Article follow
  the order of your articles and feeds in both directions, wrapping at the
  ends of the tree and respecting active article filters.
- **[Bulk feed configuration](docs/FEED_SETTINGS.md).** Change settings for
  several subscriptions at once from the Tools menu.
- **Searchable preferences.** Type a keyword in Options to find a setting,
  even if you don't remember which page it's on.
- **Search without losing your place.** Article searches handle special
  characters more reliably. Clearing a search restores your previous selection.
- **Filters for future subscriptions.** Create a rule once and apply it to
  every feed, including those you add later.
- **Quieter notifications.** New arrivals update the existing popup, and a
  feed update cycle plays just one notification sound.
- **Better image handling.** Choose high-quality image scaling, adjust image
  preloading in Newspaper view or right-click an image to save it.
- **More useful article counts.** The status bar shows counts for the current
  selection and totals across your subscriptions at the same time.
- **Database statistics.** See how much space your database takes up and
  which five feeds account for the most article data under
  **Help → About → Information**.

### A refreshed interface

- **Sharper icons on high-resolution screens.** Adjust icon sizes for each
  toolbar independently. Feed icons scale with the font.
- **Classic icons are still available.** Choose the original artwork, modern
  scalable icons or automatic selection based on size.
- **Dark and OLED themes.** Choose a dark palette or a black background,
  or use the system theme.
- **Easier customization.** Preview fonts and colors and reset them to
  their defaults.
- **More consistent controls.** Menus, dialogs, toolbars and selection
  highlights have been refined across themes and operating systems.

### Security

- **Stricter HTTPS checks.** NotQuiteRSS verifies certificates and requires
  TLS 1.2 or newer for HTTPS connections. You can require TLS 1.3 under
  **Options → Network**.
- **Site-specific credentials.** Saved feed logins are restricted to their
  intended sites.
- **More private diagnostic logs.** Sensitive details in URLs are masked.
- **Additional download checks.** The reader checks feed sizes and validates
  image data and website icons before displaying them.
- **[Website cookies](docs/COOKIES.md).** Manage or import cookies for feeds
  that require a login or browser verification.

### Modern platform support

- **Qt 5 and Qt 6 support**, with Qt 6 used for standard Windows builds.
- **Updated builds for Linux, Windows and macOS.**
- **A Linux AppImage** for running the reader without a system-wide install.
- **Built-in audio playback** for WAV, MP3 and FLAC notification sounds,
  without separate multimedia frameworks or codec packages.
- **An update checker** that shows release notes inside the application.

### What happened to the browser?

Web links open in your external browser. QuiteRSS's browser tabs, browser
preferences and ad blocker have been removed. If a feed supplies only an
excerpt or a page needs JavaScript, open the original article in your browser.
See [how articles are displayed](docs/ARTICLE_VIEW.md) for details.

## Download and installation

Choose a build from [GitHub Releases](https://github.com/birdie-github/notquiterss/releases).
See [INSTALL.md](INSTALL.md) for dependencies and instructions for building from source.

### Windows installer

Choose **Normal** to install for all users, or **Portable** to keep your feeds
and settings beside the executable in a writable folder. Close NotQuiteRSS
from the tray before upgrading. Select the same mode and folder as before.
Keep a backup of your portable folder, including `portable.dat`.

Normal installations can be removed from Installed Apps or by running
`unins000.exe` in the installation folder. Keep the matching `unins000.dat`
beside it. Your Windows profile and feed database are left alone. A portable
folder contains your data, so copy it somewhere safe before deleting it.

See [Windows packaging](packaging/windows/README.md) for build and unattended installation instructions.

### Windows and CPU requirements

| Build | Windows | CPU |
| --- | --- | --- |
| Standard 64-bit (Qt 6) | Windows 10 version 1809 or later, or Windows 11 | x86-64-v2 |
| Experimental 32-bit (Qt 5) | Targets Windows 7 and later. Compatibility on older Windows is unverified. | x86 with SSE2 |

**Windows 8 and 8.1 are unsupported by the standard Qt 6 build.**
The [experimental 32-bit Qt 5 build](https://github.com/birdie-github/notquiterss/releases/tag/0.95.5-alpha-win32)
is available as-is for users who want to try it on an older Windows version or
an SSE2-capable CPU that falls short of x86-64-v2. Please reproduce any issue
on the standard build before filing a bug report.

The standard build requires all **x86-64-v2** CPU features, including SSE3,
SSSE3, SSE4.1, SSE4.2, POPCNT, CMPXCHG16B, and LAHF/SAHF. Check the CPU model
even if it runs 64-bit Windows. For example, AMD Phenom and Phenom II CPUs lack
SSE4.1 and SSE4.2. Attempting to run the standard build on an incompatible CPU
may cause an *Illegal Instruction* exception (`0xC000001D`).

## Migrating from QuiteRSS

**Back up your QuiteRSS data first.** NotQuiteRSS uses separate directories
and does not migrate your files automatically.

- **Subscriptions only.** Export your feeds from QuiteRSS as OPML and import
  the file into NotQuiteRSS. OPML does not contain article history or read states.
- **Subscriptions and article history.** Close both applications and copy
  `feeds.db` from the old data directory to the new one. Keep the original
  copy. Replacing an existing NotQuiteRSS database will overwrite its contents.

The default paths for installed copies are listed below. On Linux, custom XDG
settings can change these locations.

| Platform | QuiteRSS | NotQuiteRSS |
| --- | --- | --- |
| Linux settings | `~/.config/QuiteRss/QuiteRss.ini` | `~/.config/NotQuiteRSS/NotQuiteRSS.ini` |
| Linux data | `~/.local/share/QuiteRss/QuiteRss` | `~/.local/share/NotQuiteRSS` |
| Windows settings | `%APPDATA%\QuiteRss\QuiteRSS.ini` | `%APPDATA%\NotQuiteRSS\NotQuiteRSS.ini` |
| Windows data | `%LOCALAPPDATA%\QuiteRss\QuiteRss` | `%LOCALAPPDATA%\NotQuiteRSS` |

QuiteRSS cookies use a different format and cannot be migrated directly.
See [Website cookies](docs/COOKIES.md) if a feed requires authentication.

### Database migration from other QuiteRSS forks is not supported

Please export your feeds (File -> Export Feeds) and import them instead.

### Using QuiteRSS styles

**Application themes (`.qss`).** You can try a QuiteRSS theme such as
`System2.qss` by copying it into NotQuiteRSS's installed `styles` directory
and selecting it under **View → Application Theme**. NotQuiteRSS loads a QSS
file without theme metadata as an overlay on the system palette. Compatibility
with legacy QuiteRSS themes is outside the project's support scope. Their
appearance can vary with Qt, the system palette, and changes to widget names
or layout. For the directory on your platform and the current theme format, see the
[theme guide](resources/external/themes/README.md).

**Article stylesheets (`.css`).** Article styling is configured separately
under **Options → Feeds → Display → Article style sheet**. If no stylesheet
path is saved, NotQuiteRSS looks for `news.css` in the installed `styles`
directory and falls back to its bundled stylesheet if that file cannot be
read. Legacy article CSS may need adapting because the article pane uses Qt
rich text, which supports a subset of browser CSS. See the
[article view guide](docs/ARTICLE_VIEW.md).

## Documentation

- [Release history](CHANGELOG.md) and [build instructions](INSTALL.md)
- [Backups and recovery](docs/BACKUPS.md), [feed settings](docs/FEED_SETTINGS.md) and [feed errors](docs/FEED_ERRORS.md)
- [Article display](docs/ARTICLE_VIEW.md) and [themes](resources/external/themes/README.md)
- [Website cookies](docs/COOKIES.md) and [network policy](docs/NETWORK_POLICY.md)
- [Global keyboard shortcuts](docs/GLOBAL_SHORTCUTS.md) and [command-line options, logging and troubleshooting](docs/LOGGING.md)
- [Project metadata and paths](docs/PROJECT_METADATA.md), [resource deployment](resources/README.md) and [database internals](docs/SQL_OWNERSHIP.md)

<details>
<summary>Why QtSingleApplication and miniaudio?</summary>

NotQuiteRSS keeps QtSingleApplication because reliably enforcing a single running
instance requires more than checking whether a local socket responds. Simultaneous
launches, unresponsive processes, and crash recovery need careful handling—especially
when two instances could overwrite the same user data. Removing this small dependency
would make the application responsible for maintaining that machinery, without a clear
benefit to users.

Notification sounds use miniaudio, compiled into the application, with support for
WAV, MP3, and FLAC. Users do not need to install or configure an external player.
Launching system commands would introduce platform-dependent format support and require
managing hung processes, overlapping playback, and shutdown cleanup. For a simple RSS
reader, keeping a consistent built-in audio backend is the more practical choice.

See [INSTALL.md](INSTALL.md) for the pinned miniaudio header preparation step.

</details>

## Contributing

[Report a bug](https://github.com/birdie-github/notquiterss/issues) or
[help translate NotQuiteRSS](resources/external/translations/README.md).
For translations, submit a pull request or attach your zipped translation file
to a GitHub issue. Partial translations and individual corrections are welcome.

For bug reports, please include your operating system, NotQuiteRSS and Qt
versions, steps to reproduce the problem and what you expected to happen.

## Credits and license

NotQuiteRSS is a fork of [QuiteRSS](https://github.com/QuiteRSS/quiterss).
See the [archived QuiteRSS website](https://web.archive.org/web/20220201032745/https://quiterss.org/),
[authors](AUTHORS) and [supporters](SUPPORTERS).

© 2011–2020 QuiteRSS Project<br>
© 2026 Artem S. Tashkinov and LLMs

Licensed under the [GNU General Public License](COPYING).
