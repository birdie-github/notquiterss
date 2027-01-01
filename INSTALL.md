# Building NotQuiteRSS

[Linux](#linux-fedora-44) · [Windows x64](#windows-x64-qt-6-mingw) · [Legacy Windows x86](#windows-legacy-cpu-ci-package-qt5-32-bit-x86) · [macOS](#macos-homebrew-native-architecture)

## Build dependencies

Translation catalogs are external runtime files. Keep `NotQuiteRSS_*.ts` in
resources/external/translations/ before running qmake to build them with the matching Qt lrelease tool.
Precompiled .qm files can also be installed or added by users without rebuilding.
See [the translation guide](resources/external/translations/README.md) for discovery paths, optional metadata and installation.

- C++17-capable GCC or Clang and make (Windows x64: MSYS2 MINGW64 GCC)
- SQLite 3.36.0 or newer with the memdb VFS, including development headers and sqlite3.pc
- libxml2 development headers and libxml-2.0.pc
- pkg-config (pkgconf is supported)
- Qt 6.2+ (default) or Qt 5.15.x development packages and matching qmake
- Qt modules: Core, Gui, Widgets, PrintSupport, Network, Sql, Xml, Svg
- Qt's QSQLITE plugin for standalone tests that use it (optional for the reader)
- Qt 6 additionally requires Core5Compat for the existing QTextCodec decoders
- QtSingleApplication for the selected Qt: headers, library and qtsingleapplication.prf
- miniaudio 0.11.26 headers (pinned by the helper below; no shared library)

## Selecting Qt 5 or Qt 6

The application defaults to Qt 6. Invoke qmake from the matching Qt installation:

```bash
qmake-qt5 ../app.pro USE_QT=5 CONFIG+=release CONFIG-=debug_and_release
qmake6 ../app.pro CONFIG+=release CONFIG-=debug_and_release
```

USE_QT accepts only 5 or 6; a mismatch with qmake's Qt is an error.
It cannot switch the libraries used by an already selected qmake executable.

Pass CONFIG+=no_donate_button to qmake to build without the donation button
and its Options setting.
Use separate application build directories and QtSingleApplication work directories
for each Qt/toolchain. Prepare the dependency with the SAME qmake as the application.
The Linux recipe below selects Qt 5. Standard Windows and macOS builds use
Qt 6. The separate Windows x86/SSE2 workflow builds Qt 5 for older CPUs.

On Linux, install the equivalent Qt 6 development packages, including
Core5Compat, and use the helper if no matching QtSingleApplication feature
is packaged. The Homebrew recipe below uses Qt 6.
Executable names vary by distribution; an absolute path to qmake is also valid.

Both builds read/write UTF-8 INI values so non-ASCII settings survive switching
between them. Existing Qt 5-generated INI files remain readable. To return to
an older, unpatched Qt 5 build after running Qt 6, use a settings backup: older
builds without an explicit UTF-8 INI codec may misread non-ASCII values.

## Notification audio

Qt Multimedia is not used. Miniaudio provides native output through WASAPI on
Windows, Core Audio on macOS, and PulseAudio/ALSA on Linux. PipeWire systems can
use their PulseAudio-compatible server. A working audio service/device and the
corresponding runtime client library are still required; codec plugins are not.
The null (silent) backend is disabled so output failures are reported.

The explicit helper downloads only miniaudio.h and LICENSE from upstream commit
877ea4a7c2601c7b0f2a44e83dfac42e6470fea6 (0.11.26), verifies their SHA-256 hashes,
and installs them outside the source tree. It does not build or install packages:

```bash
python3 scripts/prepare-miniaudio.py --prefix "$HOME/miniaudio-snapshot"
export MINIAUDIO_INCLUDE_DIR="$HOME/miniaudio-snapshot/include"
```

For an offline preparation, add --source-dir /path/to/miniaudio-0.11.26 with
the upstream miniaudio.h and LICENSE files; the same hashes are checked.
Alternatively, point MINIAUDIO_INCLUDE_DIR at compatible 0.11.25+ headers from
the 0.11.x series. Version 0.12 requires a separate integration review.
The header implementation is compiled once in SoundPlayer; do not also link
a miniaudio library. There are no downloads during application qmake/make.
On Windows use a native C:/... include path, as in the recipe below.

The normal WAV sound picker and saved sound paths are unchanged. Built-in
WAV/FLAC/MP3 decoding is available; manually configured AAC, Ogg/Vorbis or other
files formerly supported by a Qt backend are not supported. The legacy hidden
Settings/useMediaPlayer key is ignored; all sounds use the same FIFO queue,
including configurations that previously launched an external "play" command.
Errors are logged with the filename and backend result. Repeated failures are
suppressed in the UI until playback starts successfully again.

Audio initialization and file loading run off the UI thread. The output device
and miniaudio threads are released after an idle tail, and worker teardown is
joined on application destruction. Closing to the tray does not stop the player.
Linux links dl/pthread/m; macOS links the system CoreFoundation/CoreAudio/
AudioToolbox frameworks directly. Miniaudio adds no runtime DLL to deploy on
Windows. Its MIT-0/Unlicense text and source provenance are installed by the
helper under share/licenses/miniaudio; include these in distribution notices.

## Returning focus after opening article links

Article View -> Articles offers "Return focus to NotQuiteRSS after opening a
link" (off by default). After a successful browser handoff from the active reader,
it requests focus once after one second. Rapid openings restart the same timer.
Email, sharing and application-information links do not request focus. Hiding,
minimizing or closing the reader cancels the pending request.

Focus restoration is best-effort and may be refused by the desktop. Native
Wayland sessions show a one-time warning when the checkbox is enabled; its
acknowledgement is remembered even if Options is subsequently canceled. Merely
loading saved settings does not show the warning. Window activation never
restores a hidden or minimized reader or interrupts an open application dialog.

On Windows, if ordinary foreground activation fails, this option briefly joins
the foreground window's input queue to request activation, then detaches it.
This follows the approach used by Qt's stronger Windows activation mode without
requiring private Qt headers. A short responsiveness probe skips unresponsive
foreground windows, but cannot guarantee that they remain responsive afterward.
The workaround can affect keyboard state and is used only for this opt-in action.

## Article age retention

With shutdown cleanup and its maximum-age option enabled, ordinary RSS/Atom
updates ignore entries older than the publication-age cutoff. The first
successful fetch of a new feed is exempt; emptying an existing feed is not.
On shutdown, expired dated articles are physically removed, including old
duplicate records. Existing unread/starred/labeled protections still apply
to articles that have not already been cleaned up.

Count-based cleanup keeps duplicate records until they expire by age. Entries
without a usable publisher date retain receipt-age cleanup and duplicate
records. Legacy synthetic receipt timestamps are treated conservatively as
undated. The manual cleanup wizard retains its independent receipt-age rules.
Changing the age window later cannot restore already removed articles, but a
subsequent feed update can import entries allowed by the new window.

## Article sharing data

The installed application reads social-networks/configuration.ini and icons
from the same social-networks directory under its resource root. On Linux with
PREFIX=/usr this is /usr/share/NotQuiteRSS/social-networks/. The shared qmake
resource stage installs both the configuration and all service icons.

Only when the installed INI file does not exist, the application reads
~/.config/NotQuiteRSS/social-networks/configuration.ini on Linux (the equivalent
social-networks subdirectory beside the application INI on other platforms). The
user definition is then used in full; installed and user definitions are never
merged. Startup diagnostics use the [article-sharing] prefix in debug.log when
file logging is enabled. Launch with --debug to also print diagnostics to stderr.

The [services] order list sets the menu order. Use unique section names made
of ASCII letters, digits, underscores and hyphens. Names differing only in case
count as duplicates. The name "services" is reserved. Each service needs name
and url. Set enabled=false to hide a service. URL templates support {url}
and {title}, which are percent-encoded. The section name determines the
action ID (for example, [facebook] becomes share.facebook). Keep section
names stable to preserve shortcuts and toolbar buttons.

Place optional icons beside configuration.ini. For [example], use example.png
for Classic and example.svg for Modern, matching the section's spelling and
case. Automatic chooses by display size. A single file works in every style.
With neither file, the service still appears as text. The old icon key is
ignored. Rename existing custom icons to match their section names.

## SQLite and libxml2

SQLite and libxml2 are required external libraries on EVERY platform. qmake
uses pkg-config for include paths, library paths and transitive link flags.
Set PKG_CONFIG_PATH to the directories containing sqlite3.pc and libxml-2.0.pc
for a non-default installation. On Windows use native paths with forward
slashes (C:/...) and the native MINGW64 pkg-config for x64 builds.
Do not mix architectures, MSVC/MinGW, or MSYS2 environments in one build.

SQLitex in 3rdparty/sqlitex remains the application's custom Qt SQL driver.
It and the direct SQLite backup calls link to the same external SQLite engine.
Do not substitute Qt's QSQLITE plugin for SQLitex. Use a normal thread-safe
SQLite build with UTF-16, declared column types and the backup API enabled.
The old `SQLITE_OMIT_*` defines applied only to the deleted engine sources;
application compiler flags cannot configure a prebuilt SQLite library.

## QtSingleApplication

QtSingleApplication must be installed before application qmake runs. Fedora
supplies the library AND qmake feature. Where a suitable package is unavailable,
the explicit helper below builds a static QtSingleApplication library against
your installed shared Qt and installs headers and qtsingleapplication.prf.
It fetches only qtproject/qt-solutions commit:
`777e95ba69952f11eaec0adfb0cb987fabcdecb3`
Sources, temporary build files and installed outputs stay under --work-dir,
which must be OUTSIDE the application source tree. The helper requires Python 3
and Git. It is never invoked by application qmake/make and performs no package
installation. A successful repeated run reuses the verified source checkout;
a partial/modified checkout requires a fresh work directory.

Use a separate work directory for each compiler/Qt installation/architecture.
The helper defaults to release; pass --config debug to prepare the debug archive
as well. Request only configurations supplied by your Qt package. Rebuild both
archives after changing the toolchain. QMAKEFEATURES must point at the installed
features directory, not the upstream .pri file. A .pri that adds source files
is not an installed-library feature. SYSTEMQTSA is no longer needed.

## Linux (Fedora 44)

```bash
sudo dnf install python3 gcc-c++ make pkgconf-pkg-config qt5-qtbase-devel \
  qt5-qtsvg-devel qt5-qttools-devel qtsingleapplication-qt5-devel \
  sqlite-devel libxml2-devel qt5-qtimageformats
python3 scripts/prepare-miniaudio.py --prefix "$HOME/miniaudio-snapshot"
export MINIAUDIO_INCLUDE_DIR="$HOME/miniaudio-snapshot/include"
mkdir _build
cd _build
qmake-qt5 ../app.pro USE_QT=5 CONFIG+=release CONFIG-=debug_and_release PREFIX=/usr
make -j2
sudo make install
```

Other Linux distributions need the equivalent development packages and Qt 5
QtSingleApplication feature. qmake may be named qmake or qmake-qt5. For Clang on Linux,
install clang and lld, then pass -spec linux-clang and QMAKE_LFLAGS+=-fuse-ld=lld
to qmake so compiler-specific LTO flags match the compiler and linker.

## Windows x64 (Qt 6, MinGW)

To use a CI build, open the Windows workflow in GitHub Actions, select a
successful run and download `NotQuiteRSS-Windows-<commit SHA>` under Artifacts.
Extract the entire archive and run notquiterss.exe from the extracted folder.
Artifacts are kept for 14 days. See [README.md](README.md) for Windows and CPU requirements.

The standard workflow ([windows.yml](.github/workflows/windows.yml)) runs on windows-2022.
It combines the official Qt 6.12.1 MinGW x64 binaries with GCC and non-Qt
dependencies from MSYS2 MINGW64. This keeps the package smaller and preserves
Qt's signatures. Use MINGW64 because this Qt build links against MSVCRT.
Do not mix in UCRT64, MSVC or a second Qt installation.

### Local build

Install MSYS2 from https://www.msys2.org/ and update it with pacman -Syu,
following any restart instructions. In the MINGW64 shell, install:

```bash
pacman -S --needed git \
  mingw-w64-x86_64-gcc mingw-w64-x86_64-make \
  mingw-w64-x86_64-python mingw-w64-x86_64-pkgconf \
  mingw-w64-x86_64-sqlite mingw-w64-x86_64-libxml2 \
  mingw-w64-x86_64-openssl mingw-w64-x86_64-ntldd
```

For the same Qt SDK as CI, open PowerShell 7 with curl.exe and 7z on PATH.
Choose a fresh temporary directory and create it:

```powershell
$env:RUNNER_TEMP = 'C:\nqr-build'
New-Item -ItemType Directory -Path $env:RUNNER_TEMP
```

Run the PowerShell block from the workflow step "Install signed Qt 6.12.1
for MinGW x64" in that session. It downloads qtbase, qt5compat, qtimageformats,
qtsvg, qttools and qttranslations, checks each archive against its pinned
SHA-256 hash before extraction and writes qt-sdk/bin/qt.conf. Keep the archive
URLs and checksums together in the workflow when updating Qt.

Back in MINGW64, start in the source directory. Adjust work if you chose a
different directory. Check that qmake6 comes from the extracted SDK and
reports 6.12.1. Use a clean _build directory.

```bash
work=/c/nqr-build
export PATH="$work/qt-sdk/bin:$PATH"
export PKG_CONFIG_PATH="$(cygpath -m /mingw64/lib/pkgconfig)"
which qmake6
qmake6 -query QT_VERSION
dep_work="$(cygpath -m "$work/app-deps")"
python3 scripts/prepare-qtsingleapplication.py \
  --work-dir "$dep_work" --qmake qmake6 --make mingw32-make
export QMAKEFEATURES="$dep_work/install/features"
python3 scripts/prepare-miniaudio.py --prefix "$dep_work/miniaudio"
export MINIAUDIO_INCLUDE_DIR="$dep_work/miniaudio/include"
mkdir _build
cd _build
export MAKE=mingw32-make
qmake6 ../app.pro USE_QT=6 CONFIG+=release CONFIG-=debug_and_release \
  CONFIG+=lto LTO_JOBS="$(nproc)"
mingw32-make -j"$(nproc)"
mingw32-make install
python3 ../scripts/stage-resources.py --source .. --build-dir release \
  --verify-windows release/target
./release/target/notquiterss.exe
```

### Packaging and verification

The local build above uses DLLs on PATH. To run outside the build environment,
follow the workflow's deployment and signature verification steps. From _build
in the same MINGW64 shell, start with:

```bash
DEPLOY_DIR=release/target
windeployqt --no-patchqt --release --compiler-runtime --no-translations \
  --no-opengl-sw --verbose 1 "$DEPLOY_DIR/notquiterss.exe"
python3 ../scripts/deploy-qt-translations.py --source .. \
  --resources "$DEPLOY_DIR/resources" \
  --qt-translations "$(qmake6 -query QT_INSTALL_TRANSLATIONS)"
```

Keep --no-patchqt to preserve Qt's signed binaries. The translation helper
installs Qt's own catalogs separately from the application translations.
Finish the "Deploy with windeployqt" step by running its dependency collection
loop. It scans every staged EXE and DLL with ntldd -R and copies missing
runtime libraries from /mingw64/bin. Then stage the notices before creating
either the ZIP or the installer, still in _build:

```bash
python3 ../scripts/stage-licenses.py --deps "$dep_work" \
  --qt-version "$(qmake6 -query QT_VERSION)" --dest "$DEPLOY_DIR/resources/licenses" \
  --windows "$DEPLOY_DIR" "$(cygpath -m /mingw64)"
```

From the source directory in the original PowerShell session, run the
"Verify deployed Qt signatures" block. It checks for required Qt libraries,
the Windows platform plugin and the Schannel TLS backend, then verifies
Authenticode signatures on deployed Qt libraries and plugins against
The Qt Company Oy. This check does not sign the application itself.
Test the complete _build/release/target directory on a PC without Qt or MSYS2.

## Windows legacy CPU CI package (Qt5, 32-bit x86)

Manually dispatch the "Windows legacy CPUs (Qt 5, x86/SSE2)" workflow from
GitHub Actions. It uses the MSYS2 MINGW32 compiler with 64-bit host build tools.
It builds Qt 5.15.18, OpenSSL 3.5 LTS, SQLite 3.55.0 and libxml2 from source.
All four libraries, the application and QtSingleApplication use
-march=pentium4 -mtune=generic. The
package requires SSE2 and also runs on 64-bit Windows with
32-bit application support. CPU compatibility does not establish compatibility
with obsolete Windows releases; those need testing on the actual target OS.

Qt includes SVG/image-format plugins and widget translations. Packaging adds
32-bit runtime dependencies and rejects any 64-bit EXE/DLL. The source-built Qt
installation is cached against the workflow, build script and installed toolchain
packages. libxml2 is linked statically, and the workflow packages the same
OpenSSL major version that Qt was built against. Qt and the application use
the same 32-bit SQLite DLL,
built from the checksum-verified amalgamation with Windows 7 API targets.
The workflow checks the SQLite version, thread safety, memdb and WAL support.
Python runs only on the 64-bit build host. The iconv and compiler runtime
DLLs come from MSYS2 packages. Test their CPU and OS requirements on
the target PC.

## macOS (Homebrew, native architecture)

Install Xcode Command Line Tools and Homebrew (https://brew.sh/) first.

```bash
brew install qt sqlite libxml2 pkgconf python
```

From the application source directory:

```bash
export PATH="$(brew --prefix qt)/bin:$PATH"
export PKG_CONFIG_PATH="$(brew --prefix sqlite)/lib/pkgconfig:$(brew --prefix libxml2)/lib/pkgconfig"
dep_work="$HOME/app-deps-macos"
python3 scripts/prepare-qtsingleapplication.py --work-dir "$dep_work"
export QMAKEFEATURES="$dep_work/install/features"
python3 scripts/prepare-miniaudio.py --prefix "$dep_work/miniaudio"
export MINIAUDIO_INCLUDE_DIR="$dep_work/miniaudio/include"
mkdir _build
cd _build
qmake ../app.pro USE_QT=6 CONFIG+=release CONFIG-=debug_and_release
make -j2
open release/target/NotQuiteRSS.app
```

This recipe uses Homebrew Qt 6.
The explicit pkg-config paths select
Homebrew SQLite/libxml2 rather than SDK libraries. Use one native Homebrew
architecture consistently; this recipe does not produce a universal binary.

## macOS CI package

The macos job builds a native Apple Silicon (arm64) Qt 6 application on macos-15,
deploys Qt/plugins and linked dylibs with macdeployqt, applies an ad-hoc code
signature, and uploads a compressed DMG as a GitHub Actions artifact (14 days).
Download it from the workflow run's Artifacts section and extract the DMG.
The package is not universal and does not support Intel Macs. Its macOS minimum
is constrained by the Homebrew libraries bundled by that run; older macOS
versions are not validated by CI.

No signing secrets are required. These beta packages are not Developer ID signed
or notarized, so Gatekeeper may require approval through Privacy & Security.
The job checks for the required Cocoa plugin, remaining absolute non-system
library dependencies, signature validity and DMG integrity. It does not launch
the application or publish a GitHub Release. Test a downloaded package on a Mac
without Homebrew/Qt, including HTTPS feeds, images, sound and database access.

## Configuration and deployment notes

If qmake reports a missing dependency, verify in the SAME build environment:

```bash
qmake -query QT_VERSION
pkg-config --modversion sqlite3 libxml-2.0
pkg-config --cflags --libs sqlite3 libxml-2.0
pkg-config --atleast-version=3.36.0 sqlite3
```

Also check QMAKEFEATURES and that its qtsingleapplication.prf refers to installed
headers/libraries. An existing packaged feature may be used instead of the
helper. Match the Qt version, compiler, architecture and debug/release ABI.
No application configuration/build step downloads dependencies.

Local builds may rely on libraries in the development environment. For
redistribution, use the matching windeployqt/macdeployqt
on release/target/notquiterss.exe or release/target/NotQuiteRSS.app, then inspect and
deploy non-Qt dependencies as well (SQLite, libxml2 and their dependencies,
OpenSSL/TLS backend, compiler runtime where needed). Deployment tools alone
must not be assumed to collect every non-Qt library. macOS bundles need their
non-system dylib paths fixed and signing performed after all files are copied.
Include the licenses of deployed dependencies, including the helper's installed
share/licenses/qtsingleapplication directory. Packaged shared QtSingleApplication
builds also require that shared library; the helper's static build does not.

The release workflows run scripts/stage-licenses.py before packaging or
signing. Both Windows builds use `resources/licenses` by default. The AppImage
uses `usr/share/NotQuiteRSS/licenses` and macOS uses `Contents/Resources/licenses`.
The common libxml2 notices come from Copyright,
dict.c and list.c in libxml2 2.15.4. Review them when changing versions.
Check the runtime DLL list when adding Windows dependencies. The helper
covers the known MinGW runtimes. Distribute corresponding sources as required
by the licenses of the versions you ship.

Keep the Qt platform plugin and image-format
plugins, including WebP. Linux packages should depend on the selected Qt's
image-format package (qt5-qtimageformats for Qt 5 on Fedora), or its distribution
equivalent at runtime. Without WebP support the reader does
not advertise WebP but cannot display images available only in that format.
Provide the matching TLS runtime and a usable certificate trust store; verify
HTTPS feeds and article images on the target machine. Do not disable certificate
verification to work around deployment mistakes.

After a build, check database creation/reopening, in-memory database save/restore,
Unicode sorting and REGEXP, a second-instance launch, HTTPS feeds and images,
notifications and printing/export. Windows/macOS builds still
need these runtime checks; compilation alone cannot establish them.

## Application styles

The normal install/bundle targets deploy the style directory on every platform.
For runtime discovery, QSS metadata, paths and testing, see [the theme guide](resources/external/themes/README.md).
