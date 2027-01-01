Version 1.0.0-rc1 (2027-01-01)

**Linux upgrade from 0.95.16 or earlier:** Quit the old reader completely, including from the system tray, before starting the new version. NotQuiteRSS can detect an older copy running from the same location, but it may miss a separate installation or an older AppImage. Running both at once could damage your feed database.

### New features and improvements
* **Options → Appearance → Fonts by language** lets you choose different fonts for the article list, titles and text based on the language of each feed. The reader detects the language when the publisher supplies it, and you can override it in **Feed Properties → Display**. Preview your own text and get suggestions based on fonts already installed on your computer.
* Added an **Application font** setting under **Options → Appearance → Fonts** for menus, dialogs, buttons and other interface elements. You can keep your existing article and feed fonts or update them all at once.
* In Windows Qt 6 builds, **Options → Appearance → General** now offers legacy font rendering (GDI), which may make small text easier to read on some displays. Restart the application after changing this option.
* Choose what happens when you double-click a feed in **Options → Feeds → General**: update it, open it in a new tab, open its homepage in your browser, mark its articles as read, show its properties, or do nothing. Updating remains the default.
* In **Options → Feeds → Display**, you can now choose a date and time format or type your own and see a live preview. New installations follow your computer’s regional settings. If you’re upgrading, your saved formats stay the same.
* **Bulk configure feeds → Text properties** now lets you change the content language and text direction of multiple feeds at once, without having to change both settings.
* Simplified publication date settings in **Feed Properties**. Choose between accepting all articles, using the global setting (now shown in the dialog), or ignoring articles published before a date of your choice.
* Improved feed discovery on websites that list direct links to RSS or Atom feeds, including links represented by images.
* Article filters can now use the default notification text color automatically, rather than forcing a specific color that may be difficult to read with another theme.
* Small website icons now look sharper when enlarged, especially on high-resolution displays. If you prefer a softer look, turn off **Sharpen enlarged website icons** in **Options → Appearance → General**. The change takes effect without a restart.
* Made the startup splash screen sharper and added icons to several menu and system tray actions.
* Reduced unnecessary disk activity and work at shutdown. Automatic backups and database maintenance can now skip unchanged databases, and rearranging feeds, expanding folders and changing notification preferences require fewer database writes. Manual backups and safety backups before upgrades are unaffected.
* Added an Italian translation and updated the Russian and Simplified Chinese translations. The translation credits now acknowledge the use of AI alongside the human contributors.
* Want to help translate NotQuiteRSS? The **Help translate NotQuiteRSS** link in the language settings opens a [step-by-step guide](resources/external/translations/README.md). You can suggest a correction or send a partial translation through a GitHub issue.

### Bug fixes
* Restoring an older backup is safer. If the reader can't update the backup to the current database format, it leaves both the backup and your current database untouched.
* Fixed a problem where a backup with an unreadable settings file could replace a working backup. The reader now checks the copy before removing any older backups.
* Upgrading a large feed database can now require less free disk space, reducing the risk of an update failing when your drive is nearly full.
* Fixed images appearing stretched when an article specifies both their width and height, improved the display of images that are still loading or failed to load, restored some images that websites load on demand, and placed figure captions on their own lines.
* Fixed the article header not showing the full date when simplified date and time formatting was disabled, incorrect feed creation times, and empty spaces for labels without icons.
* Fixed selected font styles and weights not always being remembered or displayed correctly, including when marking articles as read or unread.
* Fixed a problem where starred or labeled articles could reappear in the **Unread** view after marking an entire category as read. Bulk article actions now save article changes and feed counts together, keeping the displayed counts consistent if an error occurs.
* Fixed a case where recently downloaded articles could be missed when saving an in-memory database during shutdown. The reader now finishes processing accepted feed updates before saving the database.
* Fixed feeds sometimes not being refreshed correctly because an article's publication date was mistaken for the feed's last modification date. Improved the error message when a server returns a web page instead of a feed.
* Fixed valid HTTPS feeds and article images sometimes failing to load on Windows because their security certificates were incorrectly rejected.
* Fixed the main window sometimes forgetting its size or position when quitting, and folders unexpectedly expanding or collapsing after the feed list refreshed.
* Fixed several appearance issues when starting the reader or switching themes, including category row highlighting, pane dividers, text placeholders and default colors.
* Fixed the current article being refreshed twice when applying Options, and exported HTML articles potentially having their text or links altered when setting the document title.
* Fixed the Add Feed wizard not growing to accommodate long error messages, the stray back arrow in wizards on Windows, and the **Help → About → Information** dialog opening partway down its list.
* Improved startup error messages when launching without a graphical desktop, and addressed various other minor issues.

Version 1.0.0-rc0 (2026-12-29)

This is the first release candidate for 1.0.0. The window title now shows the full version, so you can tell which build you're testing.

## Major features:
* **Improved icon rendering**. I highly recommend trying the Modern Style under Options -> Appearance -> Icon Style.
* **Improved feed detection**. If you don't want to provide the application with the correct feed URL, feeds are now discovered for the site root more reliably and quickly.
* **A Windows installer**. No more hassle with unpacking a 7z archive. Just run it to update the application (old, unused files will be automatically removed).
* **More energy efficient**. Previously, the program woke your system every second; now, it is down to 10 seconds.
* **Major theming refactoring and fixes**. Contrast has been improved throughout the application and rows are now properly highlighted.
* **Global shortcut support**. See below for details.
* **Over 70 bugs have been fixed**.

### If you're upgrading

* **Preview cleanup before deleting articles.** The wizard now uses the publication date, so an old story downloaded today may qualify for removal straight away. If that date is missing or invalid, the wizard uses the download date.
* **Check your saved cleanup choices.** The wizard now leaves articles in **Deleted** alone by default, but it remembers your previous choice. **Clean up 'Deleted'** now affects only the feeds you select in the wizard. Cleanup on exit still applies across feeds.
* **Update checks still offer stable releases only.** Download later candidates manually. Automatic checks will tell you when the final 1.0.0 release is available.

### Getting started and everyday use

* **New 64-bit Windows installer.** Choose **Normal** for all users or **Portable** to keep your data beside the program. To upgrade, quit the reader from the tray and choose the same folder and mode. Setup checks for files in use, verifies the new files and removes obsolete files from earlier installer versions.
* For normal installations, `unins000.exe` works even if the program is missing from **Installed apps**. For portable installations, back up the whole folder before deleting it. It contains your feeds and settings.
* **[Desktop keyboard shortcuts](docs/GLOBAL_SHORTCUTS.md).** Assign a key to show or hide the reader (`--toggle`), hide it (`--hide`) or refresh feeds in the background (`--update-all`). No keys are assigned by default.
* New users now see articles from the starter feed on first launch. The empty **Articles** tab offers **Add Feed** and **Import Feeds**, or prompts you to select an existing feed.
* The original green QuiteRSS article counter is back. Choose **Classic** under **Options → System Tray → Tray icon style**.
* Notification settings now show monitor names and identify your primary display. Choose **Same screen as the main window** to have popups follow the reader when you move it.
* Search results in **Options** stay highlighted for three seconds and follow the setting as you scroll. **Restore Defaults** now gives you the same toolbar buttons as a fresh installation.
* Changed your mind about a skipped update? Open **Help → Check for Updates** and clear **Don't remind me about this version**.

### Reading and appearance

* Article lists now use alternating row colors by default. If you already chose whether to alternate colors, the reader keeps your choice.
* Selected rows are easier to spot, even when articles have colored labels. In the Light, Dark and OLED themes, the row under the mouse is highlighted across its full width.
* Improved contrast in Dark and OLED, including menus, buttons, drop-down lists and progress bars. Notification headings, search results, error messages and startup text are also easier to read.
* Fixed white text on light backgrounds after switching Windows between dark and light mode. Switching back to the System theme now uses the current system colors.
* Articles follow your theme's text and background colors, so a publisher's black text no longer disappears on a dark background. Your own color choices are remembered even if they match the theme when you set them.
* Icons stay sharper when you zoom in or move between screens. Tooltips wrap more naturally. Titles in tooltips and notifications display as plain text, so a title containing HTML cannot load an image.

### Feeds, filters and downloads

* Importing the same OPML subscription list twice no longer leaves you with duplicate folders. Feeds nested under other feeds stay visible in the nearest folder. Exports preserve the publisher's title and description as well as your own feed names.
* Fixed missing or duplicate articles and incorrect categories in some feeds. Improved handling of unusual formatting in feed text and subscription lists.
* To reduce background activity, the reader checks for scheduled updates every 10 seconds. A feed may briefly say **Due** before downloading, even with a shorter interval. Updates resume more reliably after sleep.
* A new subscription can no longer pick up rules from a deleted feed. Filters run in the order shown, and folder checkboxes now reflect which feeds you selected, even inside collapsed folders.
* Clicking a notification now opens the correct article and tab, even during an update. If the reader is busy, the popup waits until it can show the articles. Fixed problems when switching or closing several tabs.
* You can close the **Downloads** tab without stopping a download. Quitting the reader still cancels unfinished downloads. Article commands on this tab can no longer change articles in another tab.
* **Save Link As** and **Save Image As** now respect changes to the download folder. Removed a misleading option since both commands always ask where to save the file.

### Cleanup, backups and reliability

* When several articles have the same publication time, the cleanup preview and the final result now agree on which ones to keep. Your current list refreshes after cleanup, including when you're viewing a category.
* If you select both **Clean up 'Deleted'** and **Purge database**, the wizard permanently removes those articles in one pass. You can't restore them afterward, and they may appear again if a feed still lists them.
* Backups run in the background while you use the reader. If a backup fails while quitting, the reader tells you the next time it starts.
* You can keep reading, searching and sorting while feeds update. If the reader is busy, it retries pending searches and shows the article you most recently selected. Fixed cases where read status, labels, deletions or notification counts could get out of sync.
* Fixed problems saving settings, editing subscriptions and upgrading older databases. An incomplete list of labels or saved passwords can no longer overwrite the full list.
* If you open several subscription links while the reader starts or while another dialog is open, **Add Feed** handles them one at a time. Starting a second copy no longer clears the first copy's log.
* Fixed several crashes and delays when quitting or signing out. If cleanup cannot start on an on-disk database, you can now choose **Exit without cleanup** instead of having to retry. Startup errors are no longer hidden behind the splash screen.

### Privacy and safety

* Website icons now load without cookies or saved logins. Secure feeds require secure icon downloads. If an icon requires a login, you may see the default icon instead.
* The reader rejects unusually complex feeds that could cause it to run out of memory. It also checks email links for unexpected fields and removes hidden characters that could disguise a file's extension.
* Added a [privacy overview](README.md#privacy) explaining what stays on your computer, what websites can see and how to turn off automatic image loading and update checks.

### Windows, Linux and macOS

* **Windows.** Fixed missed rapid clicks on the tray icon and problems restoring a minimized window. You can now suppress notifications during full-screen games and videos on secondary monitors too.
* **Windows and Linux.** Improved display scaling at settings such as 125% and 150% in Qt 5 builds. The reader stays accessible when the system tray is unavailable.
* **Portable installations and AppImages.** Fixed missing notification sounds and article styles after moving the reader. Custom sounds and styles inside a Windows portable folder move with it. Clear the article stylesheet field to return to the built-in style, or leave the sound field empty for silence.
* **Linux.** Shortcuts and subscription links now reach the running AppImage. Improved desktop search and added Simplified Chinese descriptions.
* **macOS.** Clicking the Dock icon restores a hidden window. Subscription links open in **Add Feed**. Fixed application menu entries, keyboard shortcut symbols and oversized toolbar buttons in Dark and OLED.
* Updated translations, corrected credits in **About** and included license notices with all desktop packages.

Version 0.95.16 beta (2026-12-25)
### New features and improvements
* Added a **Tray icon style** selector in **Options → System Tray** with **Color** (*Automatic*, *Light*, *Dark*) and **Monochrome** (*Automatic*, *Light*, *Dark*, *Transparent*) variants so the system tray icon stays readable on light, mid-grey, and dark panels.
* Added an animated perimeter indicator on the system tray icon while feeds are being fetched, and refreshed the numeric unread/new count tray icon to match the redesigned application artwork across tray sizes.
* Added a dedicated icon for **Delete All Articles**, making the action available in **Customize Toolbar** as well as showing its icon in the **News** menu, article context menu, and **Options → Shortcuts**.
* Added a dedicated, theme-friendly icon for **Stop Updating Feeds** instead of reusing the generic close (`×`) icon.
* Localized application theme names in **View → Application Theme** and **Options → Appearance** from `Name[locale]` QSS metadata, with locale fallback and support for external themes.

### Bug fixes
* Fixed incoming new-article popups and notification sounds splitting across fast and slow feeds during a refresh: eligible arrivals are now delivered as one batch once the feed update finishes (including sound-only alerts), deferred while an existing popup is open, skipped if empty, and played immediately rather than waiting behind a previous audio clip.

Version 0.95.15 beta (2026-12-20)
### New features and improvements
* Windows builds now use official signed Qt 6.12.1 MinGW binaries (verified with SHA-256 checksums and Authenticode signatures) instead of MSYS2-built Qt packages, eliminating a large number of extra DLLs and making the Windows distribution significantly lighter.
* **Help → About → Information** now asynchronously scans the live SQLite database (including in-memory mode) to show database storage usage and the five largest feeds by payload.
* Unified Next/Previous Unread navigation to follow feed tree and article display order in both directions, wrap once before revisiting the starting feed, handle deferred feed switches, and preserve selection when no unread destination exists. Removed the obsolete Next-only behavior option.
* Reduced routine SQLite and INI disk writes: feed check timestamps are batched in memory and flushed on exit or session save, feed and label reading positions are kept in session memory, unused feed-level publication dates are no longer stored, unchanged INI values are not rewritten, and automatic article column fitting no longer dirties saved layouts.
* Improved automatic backups: settings-only changes no longer trigger redundant database backups (current settings are still bundled with each backup), pending subscription and exit backups are coalesced into a single pass, retention order now uses embedded creation timestamps rather than filesystem mtimes, and database fingerprinting avoids per-cell allocations.
* Improved SQLite, UI, network, and startup performance: added indexes for feed URL and filter lookups while dropping the redundant `news(feedId)` index, reused forward-only SQLite row buffers, cached article column indices and upscaled feed/label icons, avoided repeated status parsing and `QMovie` creation for single-frame GIFs, stopped idle network/download timers, skipped busy throttled hosts during HTTP dispatch, reused startup language/theme discovery, and kept the debug log file handle open between writes.
* Added synchronous in-memory database saving on OS session shutdown (with logout cancellation if saving fails) and explicit INI settings sync on exit.
* Rejected databases and pending replacements whose schema version is newer than supported by the running build, and made Add Feed subscription finalization (properties, ordering, and credentials) transactional.
* The article search field now expands into unused toolbar space (up to 400 logical pixels).
* Registered `x-scheme-handler/feed` in the Linux `.desktop` entry, refreshed AppStream metadata, and passed command-line/IPC subscription URLs directly into the Add Feed wizard without overwriting the clipboard.
* Cleanup wizard now remembers selected feeds only for the current session and refreshes the active folder even after partial cleanup.
* Removed the irreversible **Sort by Name** action from the feed tree and removed the obsolete HTTP disk cache.

### Bug fixes
* Fixed multi-selection drag-and-drop in the feed tree to move selected feeds and folders as one ordered block in a single transaction while rejecting drops inside moved subtrees.
* Fixed split feed selection highlighting and hover selection visibility on Windows Qt 6 with the System theme, and ensured full-row repaints in the article list.
* Fixed feed XML parsing to attempt normal parsing before repairing malformed markup (protecting CDATA, comments, and processing instructions), unified OPML decoding, resolved RSS/Atom links against `xml:base`, accepted single-digit hours and additional timezone abbreviations, interpreted stored UTC and legacy `lastBuildDate` timestamps consistently, and fixed automatic duplicate removal for dateless RSS articles.
* Fixed malformed article filters aborting entire feed update transactions by validating conditions and regular expressions before execution.
* Fixed potential shutdown deadlocks during network authentication by replacing blocking queued calls with an interruptible semaphore and unifying worker teardown on the owning thread.
* Isolated explicit per-feed authentication from the shared credential store, allowed correcting rejected passwords without auto-resubmitting them, and encoded literal `%` and `:` characters in feed credentials.
* Unified cookie validation and serialized size limits across network acceptance, import, and Netscape persistence so malformed server cookies cannot break the saved cookie file; synchronized global User-Agent access and rejected ASCII control characters in User-Agent values.
* Fixed download filename derivation to wait for the final HTTP response after redirects, decode RFC 5987 UTF-8 and quoted-pair filenames, sanitize paths consistently, and guard the download dialog across shutdown.
* Fixed notification popup dismissal races and unread article tracking, disabled browser actions for invalid links, and only marked articles read when launching the external browser succeeds.
* Fixed SQLite backups timing out on large databases or slow storage by counting only consecutive lock contention toward the timeout.
* Escaped article media metadata and restricted newline-to-`<br>` conversion to plain-text media descriptions; forced plain-text rendering for remote server names, auth realms, feed statuses, and HTML feed descriptions in dialogs.
* Fixed newspaper mode favicons (rendering from the cached model pixmap), heading icon vertical alignment, loading newspaper content into the newly opened tab, and duplicate **Create Backup** shortcut registration.
* Fixed feed tree filtering to apply filters and search criteria together per descendant, fixed proxy-to-source index mapping for folder expansion and tooltips, and fixed Page Up, Page Down, and End navigation in expanded folders.
* Fixed article list resize shortcuts in Top and Left layouts, included alternate URLs in link searches, deferred article filter re-application until pending read-state updates complete, and captured the article's feed ID before restoring from Trash.
* Fixed synchronizing open label tabs after editing or deleting labels, preserving custom label icons when loading or cancelling, and clearing label color preview brushes on reset.
* Fixed Add Feed overwriting URL edits on window reactivation (and skipped unsupported JSON Feed discovery probes), validated manual proxy ports and restored proxy type selection, normalized macOS arrow key shortcuts, quoted Windows autostart paths, unified file-manager integration (`SHOpenFolderAndSelectItems` on Windows), restricted the fullscreen raise workaround to X11, and retranslated status bar/tray counters from numeric values.
* Hardened the bundled SQLite driver (`SQLITE_TRANSIENT` for string/blob bindings, proper connection cleanup, storage-class binding, and UTF-16 length handling), guarded UI selections and column indices across tabs and dialogs, and avoided redundant favicon discovery requests on HTTP errors.

Version 0.95.14 beta (2026-12-17)
### New features and improvements
* Right-click an image in an article and choose **Save Image As...** to save the original image, including any animation, without downloading it again.
* Reduced the work NotQuiteRSS does when loading articles with lots of images.
* When an image is also a link, the right-click menu now lets you choose between opening the image itself and following the link. Email addresses have their own menu options too.
* Choose **Classic** for the original icons or **Modern** for the redesigned ones. The new default, **Automatic**, uses the original icons at small sizes to keep them sharp and switches to the redesigned icons at larger sizes. Restart NotQuiteRSS after changing the icon style.
* **Fonts & Colors** is now called **Appearance**. Its new General tab brings together the application theme, icon style and the option to show the same RSS icon for every feed.
* Press Esc once to clear a feed or article search. Press it again to hide the feed search box or return to the article list. Esc also clears the keyboard shortcut search before closing Options.
* In **Help → About → Information**, click a file or folder to open it. Clicking the database path shows its location in your file manager.
* Sharing icons now follow your chosen icon style. VK has been removed from the Share menu.

### Bug fixes
* Saving an article or a page of articles now uses the format you select and adds the correct file extension (.html or .txt). You’ll be asked before an existing file is replaced.
* If a download fails or you cancel it, any existing file with the same name is left intact.
* Clearing a search restores the feed or article you had selected. If you started with no article selected, the list stays that way.
* Fixed a problem that could give a feed the wrong website icon. NotQuiteRSS also checks downloaded icons for invalid or excessively large images.
* If an error interrupts Mark All as Read for all feeds or a category, NotQuiteRSS now undoes the changes. NotQuiteRSS also reports problems restoring the last deleted article.
* Restored missing borders in dialogs, made links in the About window easier to read on dark backgrounds and improved icon alignment in menus.
* Checkboxes and radio buttons now keep solid borders when you move between them with the keyboard.

### Upgrading
* If you assigned keyboard shortcuts or added toolbar buttons for individual sharing services, set them up again after updating.
* If you added your own sharing services, name each icon after its section in configuration.ini. For example, [example] uses example.png or example.svg. The old icon and action settings are ignored.

Version 0.95.13 beta (2026-12-15)
### New features and improvements
* Redesigned most application icons to make them sharper and better suited to high-resolution displays.
* You can now choose any toolbar icon size between 16 and 64 pixels, independently for each toolbar. Changes are previewed instantly.
* Feed and category icons now automatically increase in size when you select a larger font.
* Switching between feeds and tabs is now smoother.
* Searching through articles is more responsive, especially when typing quickly or working with large collections.
* Improved performance when checking for duplicate articles across feeds.
* You can now switch between Options pages by holding down the mouse button and dragging across the list of categories.
* Reduced unnecessary disk writes when switching feeds, minimizing to the system tray and closing the application.

### Bug fixes
* Fixed automatic article filters undoing manual changes to previously downloaded articles. For example, articles you deliberately marked as unread could be marked as read again after a feed update.
* Fixed automatic filters potentially triggering repeated notifications and sounds for old articles.
* Fixed deleting a label potentially breaking article filters that used it.
* Fixed several issues when creating, editing, deleting and rearranging article filters.
* Fixed notification popups allowing protected starred or labeled articles to be deleted.
* Fixed notification popups incorrectly indicating that an article had been deleted when deletion failed.
* Prevented actions such as **Delete All** and **Mark All as Read** from affecting unintended articles while search results are still being updated.
* Fixed problems displaying articles in folders containing a very large number of feeds.
* Fixed the application sometimes forgetting its window size and position when closed from the system tray.
* Fixed changes to the article list layout not always being included in backups.
* Fixed opening and saving feed properties potentially changing the article list column layout.
* Fixed toolbar customization not being applied correctly to all open article tabs.
* Improved protection against losing existing files when exporting subscriptions or saving articles fails, for example when the disk is full.
* Improved reliability when saving settings, updating feeds and making changes to multiple articles at once.
* Addressed various other minor issues.

Version 0.95.12 beta (2026-12-10)
* NEW FEATURE: Add an option under "Feeds" -> "Filter Feeds": "Hide Disabled Feeds," which will hide disabled feeds and entire feed folders if all of their feeds are disabled.
* NEW FEATURE: Add the Chinese localization.
* CHANGE: Feeds are now updated automatically every 30 minutes for new users. Existing installations are untouched.
* CHANGE: Switch to a disk backend with WAL. This is generally a better option than keeping the DB in RAM and dumping it periodically. Existing installations are untouched.
* CHANGE: Tooltips (hints) have been added to the "Clean Up" tab in the Options -> Feeds menu.
* CHANGE: Replace PayPal with Ko-Fi, as the latter doesn't require an account.
* BUG FIX: Fixed a one-second delay when starting minimized to the systray when using the splash screen.
* Bug fix: Addressed minor issues.

Version 0.95.11 alpha (2026-11-26)
* NEW FEATURE: Add a search bar to Options (with keyword synonyms and a live Search Results view; press Escape to clear the search before closing).
* NEW FEATURE: Show permanent Total unread, Total, and auto-updated Feeds counts on the right side of the status bar, while keeping the current selection's Unread and All counts on the left.
* NEW FEATURE: Add a right-click context menu to the Feeds and News toolbars to open Customize Toolbar or hide the toolbar.
* NEW FEATURE: Warn inline in Options -> Feeds -> Clean Up when raising the maximum article retention age above the current limit, since older articles still in feeds may reappear as unread.
* CHANGE: Refactor the Options pages.
* CHANGE: Refactor Feed Properties, Bulk configure feeds, Add Feed, Add Folder, Clean Up, News Filters, Filter Rules, Labels, Customize Toolbar, Website cookies, and About.
* CHANGE: Refactor and consolidate feed downloading and retries, Atom/RSS feed parsing, article filters, feed/folder counter updates, article cleanup rules, saved credentials, and bulk article actions.
* CHANGE: Keep an active incoming-article notification popup visible while new updates arrive, accumulating them into a queued notification shown after the popup closes.
* BUG FIX: Fix article title, author, and Feed Properties homepage links keeping &amp; instead of & when opened in an external browser or copied.
* BUG FIX: Fix "Find by Link" in the feeds search box hiding matching feeds inside folders.
* BUG FIX: Fix the "Show Feeds With Errors" filter displaying healthy feeds alongside feeds with warnings.
* BUG FIX: Fix Clean Up deleting unread articles when "Delete read articles" and "Purge database" were enabled without "Never delete unread articles" or age/count limits.
* BUG FIX: Fix an off-by-one position shift when dragging feeds or folders downward in the feeds list.
* BUG FIX: Fix dismissing an incoming-article notification popup from the system tray icon leaving queued feeds to reappear on a later update with no new articles.
* BUG FIX: Fix the Feed Properties dialog jumping in size after opening and clipping the bottom row of its date picker calendar.
* BUG FIX: Fix lost row highlight and phantom top-row focus when reordering items in Customize Toolbar, Feed Properties -> Columns, and Options -> Labels.
* BUG FIX: Fix a missing folder icon when creating a new folder in the Add Feed wizard, and seed the color picker with the existing color in Labels and Filter Rules.
* BUG FIX: Prevent failed feed counter recalculations and bulk article actions (mark read, star, label, delete, restore) from committing partial changes or leaving stale counts in the UI.
* BUG FIX: Fix a 1-second startup stall when showing the splash screen on Qt 6.11, and restore translation coverage across Options pages.

Version 0.95.10 BETA (2026-11-22)
* NEW FEATURE: "Reset all" individually for both Fonts and Colors in Options.
* NEW FEATURE: Live font previews and color swatches with color hex values the Fonts & Colors dialog.
* NEW FEATURE: Enable the import of cookies using Unix seconds with a decimal fraction.
* BUG FIX: Fix the crash that occurs when you click on the notifications preview button (this was caused by trying to make the Options dialog open faster).
* BUG FIX: Address multiple minor issues.

Version 0.95.9 BETA (2026-11-21)
* NEW FEATURE: Feed Properties now shows the last update attempt, the last successful update, and a countdown to the next scheduled check.
* NEW FEATURE: Add a Supporters tab under Help -> About to thank donators. The Version tab also offers the Donate button if it was included in your build, even when hidden in the main window.
* CHANGE: Make it easier to see where a feed will land when you drag it to a new position for dark themes.
* BUG FIX: Fix the "Parameter count mismatch" error when adding feeds in the Linux AppImage and on some other installations.
* BUG FIX: Stop the Add Feed progress indicator when feed discovery takes over, and show "Select all" once there are results to select.
* BUG FIX: Give the network time to reconnect after waking from sleep before starting scheduled feed updates.
* BUG FIX: Prevent failed database upgrades from leaving the article library partly upgraded.
* BUG FIX: Fix notification sounds that can cut off early and a possible crash when a sound fails to load.
* BUG FIX: Address multiple minor issues.

Version 0.95.8 BETA (2026-11-18)
* CHANGE: Color the text in the Bulk Update Favicons dialog.
* CHANGE: Improve the Bulk Update Favicons dialog.
* CHANGE: Attempt to improve the quality of images processed with the Lanczos filter.
* CHANGE: Improve XML code page detection.
* CHANGE: Improve the text of the buttons for the Add Feed wizard dialog.
* CHANGE: Switch to a Qt6 build by default. Not sure if we should keep Qt5 because it's becoming increasingly difficult to compile.
* NEW FEATURE: Add a donation button that can be disabled completely at compile time.
* BUG FIX: Address invisible checkboxes in the OLED theme.
* BUG FIX: Address multiple minor issues.

Version 0.95.7 ALPHA (2026-11-15)
* NEW FEATURE: Add a bulk favicon update action under Tools -> Bulk configure feeds, complete with connection status, timeout handling, and automatic unchecking of finished feeds.
* NEW FEATURE: Add a shutdown cleanup preview in Options -> Feeds -> Clean Up so you can see what will be removed before it runs.
* NEW FEATURE: Add smooth image scaling (with an optional high-quality scaling mode) in the article viewer, plus configurable image preloading for Newspaper mode.
* CHANGE: Improve overall speed and responsiveness when browsing feeds, scrolling in Newspaper mode, resizing article images, and opening the Options dialog.
* CHANGE: Polish the visual appearance across themes, including rounded tabs, subtle gradients and dividers, and clearer scrollbars and controls in Dark and OLED themes.
* CHANGE: Improve website feed discovery with better progress feedback, preserved publisher feed names, smoother wizard handoff, and a compatibility workaround for GSMArena.com.
* CHANGE: Improve Atom and RSS feed parsing to prefer full content over summaries, respect text formatting, and handle feeds with extra trailing data.
* CHANGE: Improve privacy and security by keeping saved login credentials scoped to their intended sites and hiding sensitive URL details in diagnostic logs.
* CHANGE: Update Russian translations, documentation, and perform internal code cleanup.
* BUG FIX: Fix article timezone parsing and date display.
* BUG FIX: Fix hidden columns reappearing in the feeds list after a refresh.
* BUG FIX: Fix news search and article filters when searching for text containing special wildcard characters.
* BUG FIX: Make feed and folder deletion safer and protect the database during pending replacements.
* BUG FIX: Fix the "Find Feed" action not responding.

Version 0.95.6 BETA (2026-10-18)
* CHANGE: Addressing technical debt (Qt/C++ modernization)
* NEW FEATURE: Restore optional focus return after opening article links

Version 0.95.5 BETA (2026-10-11)
* CHANGE: Improve OPML import validation and feedback. Report how many feeds were imported or skipped as duplicates, and handle import errors more reliably.
* CHANGE: Improve automatic backups to detect settings changes even when the feeds database has not changed.
* CHANGE: Improve feed and favicon downloading with response size limits, safer redirects, and more reliable request and timeout handling.
* CHANGE: Improve performance when processing malformed ampersands in feeds and OPML files.
* CHANGE: Pause animated images in hidden article views and resume them when visible again, reducing unnecessary processing.
* CHANGE: Improve macOS packaging to include the required Qt plugins and verify dependencies before signing.
* CHANGE: Improve Windows build performance and resolve compiler warnings.
* BUG FIX: Play only one notification sound per feed update cycle, even when additional feeds join an ongoing update.
* BUG FIX: Restore the complete license text in the About dialog.
* BUG FIX: Correct the "News doesn't contain" article filter to match articles only when neither the title nor the description contains the search term.
* BUG FIX: Prevent unrelated articles from being marked as read when their titles contain SQL wildcard characters.
* BUG FIX: Correct duplicate detection for RSS articles without GUIDs or links by comparing both publication dates and titles.
* BUG FIX: Prevent feed and favicon requests sharing the same URL from interfering with each other.

Version 0.95.4 BETA (2026-10-07)
* NEW FEATURE: Catch up on overdue feed updates one minute after startup when "Update feeds on startup" is disabled. Respect individual feed schedules and disabled feeds.
* CHANGE: Improve performance when checking for duplicate articles, cleaning up old articles, and copying the database.
* CHANGE: Use the configured User-Agent and website overrides for images, downloads, and application update checks.
* CHANGE: Require TLS 1.2 or newer for HTTPS connections.
* CHANGE: Make troubleshooting logs less noisy and show what triggered automatic backups.
* BUG FIX: Report failures when saving the in-memory database and offer retry or recovery options if saving on exit fails.
* BUG FIX: Prevent failed article cleanup from leaving partially completed changes.
* BUG FIX: Improve shutdown reliability and save normally when Linux or macOS asks the app to terminate.
* BUG FIX: Correct article times around daylight-saving time changes.
* BUG FIX: Improve website icon detection.
* BUG FIX: Show readable feed errors in Feed Properties.
* BUG FIX: Fix a database error when switching article tabs.
* BUG FIX: Handle feed links sent to the running app while the Add Feed dialog is open.
* CHANGE: Update Russian translations and documentation.

Version 0.95.3 BETA (2026-10-02)
* CHANGE: Better HiDPI icons.
* CHANGE: Reworked cookies management - check [website cookies](docs/COOKIES.md).
* BUG FIX: Feed sorting now shows English/Latin feeds at the top.
* BUG FIX: Fix missing translations.

Version 0.95.2 BETA (2026-09-29)
* BUG FIX: App could crash on startup under certain conditions.
* BUG FIX: An attempt to fix malfunctioning cursors for the app's AppImage Linux version.

Version 0.95.1 BETA (2026-09-28)
* CHANGE: Restore the option to be able to force update individual disabled feeds (to better mimic the behaviour of QuiteRSS).
* CHANGE: Update the application icon set (to improve HiDPI support).
* CHANGE: Extended and improved the progress bar.
* BUG FIX: Applying a filter in "Article Filters" required two clicks instead of one.
* BUG FIX: Fixing crashes when the app has modal dialogs open and it's closed from the systray.
* CHANGE: Made the Linux AppImage slightly smaller by improving ZSTD compression.

Version 0.95.0 BETA, use with caution! (2026-09-27)

* NEW FEATURE: Choose whether each feed follows the global update schedule, uses its own schedule, or does not update automatically.
* NEW FEATURE: Change settings for several feeds at once from the Tools menu.
* NEW FEATURE: Disabled feeds are marked with a red X. Folders show the marker when all their feeds are disabled.
* NEW FEATURE: Article filters can apply to all feeds, including feeds added in the future.
* NEW FEATURE: Show or hide the feeds pane from the View menu.
* NEW FEATURE: Add an option to keep the window visible on all workspaces under X11. Wayland users will have to ask their compositor whether it feels like offering the same feature.
* NEW FEATURE: Produce a Linux AppImage.
* NEW FEATURE: Explicitly warn about using a prerelease version.
* CHANGE: Odd-numbered releases are beta versions for testing; even-numbered releases are stable versions. This release includes substantial changes. Back up your feeds and settings before upgrading, and please report any problems.
* CHANGE: New subscriptions prefer HTTPS. The app asks before using an HTTP address you entered explicitly.
* CHANGE: Feed updates keep the app responsive. In testing with about 60 feeds, the latest improvements also made startup and shutdown roughly three times faster.
* BUG FIX: Fix an update that could get stuck when a feed requires authentication; cancelling feed requests now works more reliably.
* BUG FIX: Fix feed dragging near the top and bottom of the list on Qt 6.
* BUG FIX: Prevent crashes when exiting from the tray while an Article Filters window is open.
* BUG FIX: Fix article spacing and restore the separation between the heading and content, bringing the layout closer to QuiteRSS.
* BUG FIX: Improve handling of database errors during feed updates.
* BUG FIX: Prevent modal filter windows from being hidden while the main window remains blocked.
* CHANGE: Prepare the application for translations.

Version 0.93.0 (2026-09-20)
* NEW FEATURE: Add User-Agent configuration in Settings
* NEW FEATURE: Per website user-agent overrides and GET/POST requirements (e.g. for Reddit) - check overrides.ini.sample
* CHANGE: A mammoth theming/styling rework - your theme will be reset on a first start
* BUG FIX: Grammar fixes 
* BUG FIX: The OLED theme is hopefully fixed for good now 
* BUG FIX: Multiple minor fixes and dropping redundant files

Version 0.92.1 (2026-09-17)
* NEW FEATURE: Add an OLED-friendly theme (currently bugged, a fix is incoming)
* CHANGE: Update the user-agent (will be made fully configurable later on)
* CHANGE: Make Windows builds more reproducible

Version 0.92.0 (2026-09-14)
* NEW FEATURE: Detect and properly warn about Cloudflare and Anubis challenge protections.
* NEW FEATURE: Produce MacOS build artifacts (package)
* CHANGE: Store Windows INI settings in the roaming profile
* CHANGE: Silently skip notification sounds when no audio backend is available
* CHANGE: Enforce TLS certificate validation. Remove the SSL modal dialog for SSL exceptions. Report any issues with SSL certificates.
* BUG FIX: Hopefully a fix for a class of SQLite errors that resulted in the app crashing.
* BUG FIX: Fix Settings page unecessary scrolling
* BUG FIX: Fix RTL article alignment in QTextDocument
* BUG FIX: Fix RTL article list without mirroring the entire view

Version 0.91.0 (2026-09-12)

* NEW FEATURE: Check GitHub Releases for updates and display release notes.
* NEW FEATURE: Add configurable scheduled, exit, subscription and pre-upgrade backups, including database snapshots and settings copies, retention and optional starred-or-labelled-only snapshots.
* NEW FEATURE: Show persistent feed-error details and animated warning indicators; clear warnings after successful retrieval and hide them for disabled feeds.
* NEW FEATURE: Discover application styles and translations at runtime, with external style and language metadata.
* NEW FEATURE: Add independent console/file logging controls, command-line help and log-location opening.
* CHANGED: Rebrand as NotQuiteRSS and centralize application identity, version, URLs and paths in project.json.
* CHANGED: Use new configuration, data and resource paths without automatic migration; existing users must copy their data and settings manually.
* CHANGED: Centralize assets under resources/ and unify Linux, Windows and macOS resource deployment, including Windows package verification.
* CHANGED: Add FLAC, MP3 and All Files options to notification sound pickers.
* CHANGED: Remove the legacy About History tab and bundled QuiteRSS histories; link to Releases and the original project from About.
* CHANGED: Keep only NotQuiteRSS release notes in CHANGELOG.
* BUG FIX: Correct settings access during database preparation and simplify backup completion feedback with a Show button.
* BUG FIX: Correct Windows application-style deployment.

Version 0.90.2 (2026-09-10)

* CHANGED: Multiple behind-the-scenes improvements (part 1) - may result in new bugs :-(
* CHANGED: Restore custom external browser support and log opened resources to the console
* NEW FEATURE: Add full Qt6 support (now the default for Windows CI)
* NEW FEATURE: Drop QtMultimedia dependency and switch to miniaudio

Version 0.90.1 (2026-09-08)

* Fix unwanted in-memory database saves when moving to the tray.
* Fix application menu behavior based on the news article state.
* Fix unbounded cleanup history with publication-age retention; the feeds database (feeds.db) is now properly cleaned up on exit and respects your article retention settings.

Version 0.90.0 (2026-09-06)

* Transforms into a pure Qt5 application.
* Removes browser behavior, browser tabs/navigation/preferences and ad blocking.
* Replaces `QtWebKit` with `QTextBrowser`/`QTextDocument` (articles can still be read in the app!).
* Articles display sanitized feed-provided content; web links open externally.
* Retains reader tabs, newspaper mode, search within articles, selection/copy, zoom, printing/export, and article actions.
* Implements controlled image fetching, TLS certificate verification, supported-format negotiation and optional image diagnostics.
* Requires the installed Qt5 `QtSingleApplication` instead of the bundled copy.
* Updates Linux CI to use a Fedora 44 container and packaged dependencies.
* Updates Windows CI to actually work.
* Removes the bundled `3rdparty/qtsingleapplication` directory.
* Drops the `3rdparty/sqlite` directory, without changing its build rules.
* Fixes Windows and macOS builds (now that we've dropped built-in SQLite).
* Removes FTP support and drops `3rdparty/qftp`.
* Replaces `QzRegExp` uses with `QRegularExpression`/`QRegularExpressionMatch`, and drops `3rdparty/qupzilla`.
* Applies certain functional patches made after QuiteRSS version 0.19.4.
* Sharing methods are now dynamic and moved to an INI file, `social-networks.ini`.
* Adds Link Time Optimization (LTO) by default for all targets.
* Fixes all compilation warnings.
