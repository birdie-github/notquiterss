# Application resources

All source assets live here. `project.json` defines runtime directory names;
`resources.pri` and `scripts/stage-resources.py` provide the common deployment.

- `embedded/html/`: embedded article templates.
- `embedded/icons/`: UI artwork, embedded through `app.qrc`.
- `embedded/language-fonts.json` supplies the opt-in suggestions and preview
  samples in Appearance → Fonts by language. Each lowercase language tag
  maps to a `sample` and an ordered list of `families`. The first installed
  family is offered. Users choose which suggestions to add, and existing
  rules are preserved. The file is embedded through `app.qrc`.
- `embedded/styles/`: mandatory System QSS, indicator CSS and article CSS.
  These files are embedded only. Qt resource aliases remain unchanged.
- `embedded/themes/`: `base.css`, `controls.css` and one INI file per bundled
  fixed theme. `scripts/generate-themes.py` generates the QSS files and
  `themes.qrc` in the build directory. The application embeds the generated
  Light and Dark themes as fallbacks.
- `external/icons/`: native `.ico`/`.icns` and desktop application icons.
  The same source PNGs are also referenced by QRC where needed. Linux desktop
  icons install into the standard hicolor directories.
  This source directory is excluded from runtime resource staging: no duplicate
  PNGs, native icon sources, generator script or source SVGs are deployed there.
  Windows embeds its `.ico` through the generated resource file; macOS uses its
  `.icns` through the native application bundle rule.
- `external/themes/`: the [theme authoring guide](external/themes/README.md)
  and any additional QSS files and assets. Staging installs them alongside
  the generated themes in `styles/`. The guide becomes `styles/README.md`.
- `external/sounds/`: notification sounds.
- `external/social-networks/`: `configuration.ini` and service icons together.
- `external/overrides.ini.sample`: annotated sample, never loaded automatically.
- `external/translations/`: language metadata and catalogs. `NotQuiteRSS_*.ts` is compiled
  with the selected Qt's lrelease; prebuilt `.qm` files are accepted too.
  Translation sources, build helpers and documentation are not deployed.

Installed external roots:

| Platform | Root |
| --- | --- |
| Linux | `<PREFIX>/share/NotQuiteRSS/` |
| Windows (including portable builds) | `resources/` beside `notquiterss.exe` |
| macOS | `NotQuiteRSS.app/Contents/Resources/` |

Each root contains `styles/`, `sounds/`, `social-networks/`,
`translations/`, and `overrides.ini.sample`. No `external/` or `embedded/`
intermediate directory is installed.
HTML and UI images need no external copies because they remain in the executable.
Windows and macOS CI use `scripts/deploy-qt-translations.py` to copy matching
Qt widget catalogs into `qt-translations/` under the installed resource root.
The [translation guide](external/translations/README.md) lists the search order.

On Linux the user sharing configuration is now
`~/.config/NotQuiteRSS/social-networks/configuration.ini`, with icons in that same
folder. Installed configuration still takes precedence, as before. User-added
application translations use `~/.local/share/NotQuiteRSS/translations/`.
No search or migration of the previous paths is performed. Existing user-selected
sound filenames and other explicit preference paths are not rewritten.

## Build and deployment

Run qmake again after adding/removing resource files or translation sources.
The selected debug/release build directory contains a `resources/` stage, with
translation compiler output separately under `qm/`. One build dependency updates
that stage after compiling catalogs. Removed stage files are pruned; source files
are never changed by staging. Use a clean install/package destination when
changing the layout: installation does not remove old files from your system.

All platform install/bundle rules consume the same stage. Windows CI runs the
normal install target and checks every external resource against the stage and
source. There is no Windows list of individual styles, sounds or sharing icons.
The staging script combines external files, compiled translations and generated
themes. It does not copy the `embedded/` source tree. Additional files under
`external/themes/`, including nested images, need no CI changes.
Installed themes with IDs `light` and `dark` override the embedded fallbacks.

Python-only checks (no Qt build or application launch):

```
python3 tests/projectmetadata/test_generator.py
python3 tests/resources/test_resources.py
```

After building with Qt5/Qt6, check a clean installation/artifact: application and
article styles, notification playback, sharing menus/icons, application and Qt
translations, About/UI images, newspaper/article templates, Linux desktop icons,
and macOS/Windows native icons. Verify Windows away from the source checkout.
