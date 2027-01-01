# Help translate NotQuiteRSS

Found a typo or an awkward phrase? [Open an issue](https://github.com/birdie-github/notquiterss/issues/new)
and tell us your language, where you saw the text, what it says now and what
you'd change it to. A screenshot helps. You can do this even for English.

## Translate without Git or programming

You can translate as much or as little as you like. All you need is one file
and [Qt Linguist](https://doc.qt.io/qt-6/linguist-translators.html), a free
desktop translation editor. On Linux, look for Qt Linguist in your software
manager. On Windows or macOS, you can install it with Qt's desktop tools.

1. **Download a file.** If your language is [already listed](./), start with
   its latest file so you keep everyone else's work. Here are direct links for
   [Italian][it], [Russian][ru] and [Simplified Chinese][zh]. For a new
   language, download the [blank English template][en]. If you see XML in
   your browser, use **Save Page As** and keep the `.ts` extension.
2. **For a new language**, rename your copy of `NotQuiteRSS_en.ts`, for
   example to `NotQuiteRSS_de.ts` for German or `NotQuiteRSS_pt_BR.ts` for
   Brazilian Portuguese. Use the [language code](https://www.loc.gov/standards/iso639-2/php/code_list.php)
   (two letters where available) and add a region if needed. Open the file in
   Qt Linguist and choose **Edit → Translation File Settings**. Leave the
   source language as English and set the target language and region.
   Renaming the file alone won't change the plural forms.
3. **Translate.** Select a group on the left, then a message. Type in the
   translation field, mark it as done and move to the next one. Leave anything
   you're unsure about unfinished. Check Linguist's warnings and save your
   work. [Trying it in the app](#try-your-translation-optional) is optional.
4. **Send us the editable `.ts` file.** Compress it into a ZIP file and
   drag the ZIP into a [new GitHub issue](https://github.com/birdie-github/notquiterss/issues/new).
   Give it a title like “German translation”. If you use Git, you can instead
   submit a pull request with the uncompressed `.ts` file in this directory.
   Either way, tell us how you'd like to be credited. Include contact details
   only if you want them displayed publicly.

[en]: https://raw.githubusercontent.com/birdie-github/notquiterss/master/resources/external/translations/NotQuiteRSS_en.ts
[it]: https://raw.githubusercontent.com/birdie-github/notquiterss/master/resources/external/translations/NotQuiteRSS_it.ts
[ru]: https://raw.githubusercontent.com/birdie-github/notquiterss/master/resources/external/translations/NotQuiteRSS_ru.ts
[zh]: https://raw.githubusercontent.com/birdie-github/notquiterss/master/resources/external/translations/NotQuiteRSS_zh_CN.ts

## What to watch for

Please consult the [original QuiteRSS translations](https://github.com/QuiteRSS/quiterss/tree/master/lang),
especially your language and, if you read Russian, `quiterss_ru.ts`. The
original developers were Russian speakers and some of the English wording
was awkward or incorrect. Older translations can clarify the intent, but
features have changed. Check what the current control actually does and
use natural wording in your language. If in doubt, ask in an issue.

* **Article and news** often mean the same thing. “Starred news” refers to
  starred articles. A feed can contain blog posts or podcasts, so use a
  term that fits those too. **Newspaper** is a layout showing several
  articles together.
* **New** means recently received. An article can stop being new while
  still **unread**. A **star** marks a favorite and a **label** is a tag
  you assign. A folder groups feeds, while a category such as Unread shows
  matching articles across feeds.
* **Delete** can move an article to Deleted. Distinguish that from removing
  it permanently during cleanup. **Update** can mean fetching articles
  from a feed or installing a newer version of the application.
* Edit only the translation. Keep placeholders like `%1`, `%2` and `%n`
  even if you change their order. Fill in each plural form. Preserve HTML
  tags, links, intentional line breaks and spaces at the ends of fragments.
  In menu items, `&` marks a keyboard shortcut. Move it to a suitable letter
  and avoid duplicates in the same menu. Keep `&&` for a literal ampersand.

## Try your translation (optional)

In Qt Linguist, choose **File → Release** to create a `.qm` file. Copy it
to the writable folder below (create it if needed), then select your language
in the application and restart. Keep the `.ts` file for editing and submission.

Place `NotQuiteRSS_<locale>.qm` in either:

* The installed resource directory's `translations/` subdirectory: normally
  `/usr/share/NotQuiteRSS/translations` (or `/usr/local/share/NotQuiteRSS/translations`) on Linux,
  `resources/translations` beside notquiterss.exe on Windows, or `Contents/Resources/translations` in the
  macOS application bundle.
* The application's writable data directory's `translations/` subdirectory. This is
  `QStandardPaths::GenericDataLocation` plus the application name
  (`NotQuiteRSS`): normally
  `~/.local/share/NotQuiteRSS/translations` on Linux,
  `%LOCALAPPDATA%/NotQuiteRSS/translations` on Windows, and
  `~/Library/Application Support/NotQuiteRSS/translations` on macOS.
  In portable mode, the writable directory is `translations/` beside the
  executable.

The writable directory wins when both contain the same locale. Invalid QM
files are skipped with a log warning; an invalid override does not hide a
working installed translation. Only `NotQuiteRSS_*.qm` files enter the language
list, so Qt's `qtbase_*.qm` files are not advertised as application languages.

Reopen Settings to discover newly added files, select the language, and apply
it. Restart after applying if an existing window still contains old text;
this change does not add live retranslation of existing widgets.
No application rebuild is needed. If the selected file disappears, the next
load falls back to English. Startup automatically selects an available language
from the system's preferred UI languages when no language has been saved.

Locale identifiers use a language code with optional script and region, for
example `ru`, `pt_BR`, or `sr_Latn_RS`. Hyphenated filenames are also accepted.
The native language name and locale code are displayed when metadata is absent.
Unknown language codes display their identifier instead of an unrelated name.

## Optional metadata

`languages.ini` is UTF-8 and uses one group per locale:

```ini
[ru]
name=Русский
author=Translator name
contact=translator@example.org
emoji=🇷🇺
```

The installed INI holds the existing translator credits. A user INI in the
writable `translations/` directory overrides individual keys. Omitted keys
inherit the installed values, and empty values clear them. A metadata entry
without a QM file does not register a language (except built-in English).

All fields are optional. There is no translation-version field. `emoji` is
ordinary Unicode text, not an image path. Existing country associations are
retained where possible, but languages need not have flags: omit the key or
set `emoji=`. Rendering depends on Qt, the OS and installed fonts; unsupported
flags may appear as letters or missing glyphs. Language names remain visible.

## Maintainer notes

To reuse older translations, first save a copy of the current template with
the correct target language in Qt Linguist. From this directory, run:

```sh
python3 forward_ts_translations.py quiterss_de.ts blank_de.ts NotQuiteRSS_de.ts
```

Use a fresh destination and review the results, especially approximate
matches and text whose meaning has changed.

### Update the translation catalogs

Run this command from the repository root with Qt's Linguist tools on your PATH.

```sh
lupdate src 3rdparty/sqlitex -no-obsolete -locations none -ts resources/external/translations/NotQuiteRSS_*.ts
```

On Windows, run `tsupdate.bat` in this directory. It reads the project file
and uses the same options.

Keep `-locations none` so moving code or changing line numbers leaves the
catalogs untouched. This omits source navigation in Qt Linguist. If you need
it while translating, use `-locations absolute` locally and run the command
above again before committing. The compiled translations are unaffected.

## Build and install

Add `.ts` files into this directory, then rerun qmake. `resources/resources.pri` discovers
`NotQuiteRSS_*.ts`, uses the selected Qt installation's `lrelease`, and installs
its generated QM files with `languages.ini`. No language list needs editing
in C++ or qmake. Precompiled QM files without corresponding TS files can also
be shipped. Nothing is embedded in the application resources.

Keep `NotQuiteRSS_en.ts` in the update command. It is a blank template.
English is built in, so the build skips this file when compiling and staging
translations. Commit editable TS files only. CI generates QMs.

For a user translation, Qt Linguist's Release action or the matching Qt
`lrelease` tool converts the editable TS source into a runtime QM file:

```
lrelease NotQuiteRSS_ru.ts -qm NotQuiteRSS_ru.qm
```

Linux/Windows installation uses `make install` (or `mingw32-make install`);
macOS copies these files into the application bundle during the build.

## Qt widget translations

Both Windows workflows pass `--no-translations` to `windeployqt`. Windows and
macOS CI use `scripts/deploy-qt-translations.py` to copy matching
`qtbase_<locale>.qm` files from the build's Qt installation. The script tries
less specific locales when needed, for example `pt` for `pt_BR`. It installs
the catalogs in `resources/qt-translations/` on Windows and
`Contents/Resources/qt-translations/` on macOS.

For a non-English language, the reader checks these directories in order:

1. The writable data directory's `translations/` subdirectory.
2. The installed resource root's `translations/` subdirectory.
3. The installed resource root's `qt-translations/` subdirectory.
4. Qt's own translation directory (`QLibraryInfo::TranslationsPath`).

In each directory the reader tries `qtbase_<locale>.qm` first, then
`qt_<locale>.qm`. The first successful load wins. Use catalogs matching
the application's Qt major version.

## Targeted verification

* Build/install once with Qt5 and once with Qt6 after restoring a TS file.
  Check that `languages.ini` and its QM file reach the platform's resource
  directory, and that the language loads on startup.
* With no application QM files, Settings must offer English only.
* Add a user QM without metadata while the application runs. Reopen Settings;
  it must appear with its locale code and be selectable.
* Add a user `languages.ini` entry overriding only the name and emoji. Check
  that installed author/contact fields are retained and `emoji=` removes the flag.
* Override an installed QM with a valid user QM, then an invalid user QM.
  Confirm user precedence in the first case and installed fallback in the second.
* Switch back to English, then restart. Remove a selected QM and restart;
  English must be used when no installed copy remains.
* Check a regional locale, a right-to-left language, and native-script names.
  Emoji rendering may differ across platforms; names must remain readable.
