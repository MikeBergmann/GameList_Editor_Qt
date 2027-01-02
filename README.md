# GameList_Editor_Qt

[![CI (Linux)](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci.yml/badge.svg)](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci.yml)
[![CI (Windows)](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci-windows.yml/badge.svg)](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci-windows.yml)
[![CI (macOS)](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci-macos.yml/badge.svg)](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci-macos.yml)
[![CI Android](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci-android.yml/badge.svg)](https://github.com/MikeBergmann/GameList_Editor_Qt/actions/workflows/ci-android.yml)

[![Quality gate status](https://sonarcloud.io/api/project_badges/measure?project=MikeBergmann_GameList_Editor_Qt&metric=alert_status)](https://sonarcloud.io/summary/new_code?id=MikeBergmann_GameList_Editor_Qt)
[![Maintainability Rating](https://sonarcloud.io/api/project_badges/measure?project=MikeBergmann_GameList_Editor_Qt&metric=sqale_rating)](https://sonarcloud.io/summary/new_code?id=MikeBergmann_GameList_Editor_Qt)
[![Reliability Rating](https://sonarcloud.io/api/project_badges/measure?project=MikeBergmann_GameList_Editor_Qt&metric=reliability_rating)](https://sonarcloud.io/summary/new_code?id=MikeBergmann_GameList_Editor_Qt)

**Qt6 Port of GameList Editor Delphi**

<a href="./screenshot.png">
  <img src="./screenshot.png" alt="Screenshot of GameList_Editor_Qt" width="800">
</a>

<p>
  <img src="./Screenshot_Android_P.jpg" alt="Android, portrait: editing a game" height="600">
  <img src="./Screenshot_Android_L.jpg" alt="Android, landscape: editing a game" width="600">
</p>

(Cover of Yokai Ninja is AI-generated)

## The Why

There are a lot of great ROMs for vintage computers/consoles and their emulators on itch.io.

To manage these ROMs, I used [GameList Editor](https://github.com/andresdelcampo/GameList_Editor) as my 'the' tool for editing/scraping my gamelist.xml.

I want to add some features, but unfortunately, it is written in Delphi (which I don't have a dev toolchain for).

So this repo contains my C++/Qt6 port of the GPLv3 `andresdelcampo/GameList_Editor` (itself a fork of `NeeeeB/GameList_Editor`).

## How it differs from other tools

In short: this is an editor to refine a collection you already have, and to keep it in sync between your devices. It is not a tool to scrape thousands of games in one go.

Details about the other tools come from their own descriptions, as of January 2027. If I got something wrong, please open an issue.

### The original GameList Editor

[GameList Editor](https://github.com/andresdelcampo/GameList_Editor) is where this port comes from, so editing, filtering, and batch editing will look familiar.

- **New here:** My tool runs natively on Linux and Android, not only on Windows. It also opens ES-DE and LaunchBox for Android libraries, syncs to another folder or over the network, scrapes from LaunchBox as a second source, and has clean-up actions such as linking, renaming, and shrinking media.
- **Only in the original:** SSH access to a Raspberry Pi, a translated user interface, and themes.

### Gamelist Manager

[Gamelist Manager](https://github.com/RobG66/Gamelist-Manager) by RobG66 is an actively developed desktop application for Windows and Linux, made for Batocera, RetroBat, and ES-DE.

- **It is the better choice for:** scraping many games at once from ScreenScraper, EmuMovies, and ArcadeDB with more than 15 media types, find and replace across all fields, editing images, comparing your set with DAT files, and controlling a Batocera machine remotely.
- **What I do differently:** I have an Android app, so you can edit directly on the handheld with touch or gamepad. LaunchBox for Android libraries are supported, and you can sync between ES, ES-DE, and LaunchBox, with a review before anything is written.

### Mass scrapers

[Skraper](https://www.skraper.net/), [Skyscraper](https://github.com/Gemba/skyscraper), and [ARRM](https://www.jujuvincebros.fr/arrm-website/index-en.html) fetch texts and media for whole systems and create the `gamelist.xml` from that. ARRM is also a full gamelist manager.

My editor scrapes **one game at a time**. You see the result, can correct it or pick another match, and choose what to save. That is too slow for a new collection, but it fits homebrew, hacks, and wrong matches, where an automatic run often fails.

They go well together: let a mass scraper do the first run, then fix the rest here.

## First Step

- Target: Linux Mint 22.1 (Ubuntu 24.04), Windows 11, Android 13+, MacOS 15 (untested). See [Building](#building).
- Testing: Google Test
- Out of scope:
  - SSH / Pi remote control
  - Translations: the UI is English-only
  - Theming: default Qt widget style only (the Android app uses Qt Quick's Material style)

## Building

![AI generated](https://img.shields.io/badge/build%20instructions-AI%20generated-orange)

> [!NOTE]
> These build instructions are AI-generated from the source code, the CI workflows, and my private build helper scripts. They have not been tried on fresh systems. If something is wrong or missing, please drop me a line (open an issue).

### Requirements for all platforms

- Qt 6.4 or newer: Core, Gui, Widgets, Xml, Network, Multimedia, MultimediaWidgets
- CMake 3.21 or newer, Ninja, a C++17 compiler
- zlib
- GoogleTest (optional): CMake downloads v1.14.0 if it is not installed, which needs network access at configure time
- Clone with git, including tags. The app's version information comes from `git describe` and will be `unknown` without it.
- Scraping needs your own screenscraper.fr developer credentials; see [screenscraper.fr credentials](#screenscraperfr-credentials). Without them, screenscraper scraping is disabled.

### Linux (Ubuntu 24.04 / Mint 22, Qt 6.4)

```
sudo apt install build-essential cmake ninja-build git \
     qt6-base-dev qt6-multimedia-dev zlib1g-dev libgtest-dev

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/GameListEditor
```

On other distributions, install the equivalent Qt 6 base and multimedia development packages, zlib, and GCC or Clang. The tests run headless (`QT_QPA_PLATFORM=offscreen`).

### Windows (Qt's MinGW kit)

The MinGW kit is the tested setup; MSVC is not covered.

1. Install [Git for Windows](https://git-scm.com/download/win).
2. Install Qt with the [Qt Online Installer](https://www.qt.io/download-qt-installer). Select, for your Qt version (6.8 or newer is what CI uses): **MinGW 64-bit**, **Qt Multimedia**, and under Developer and Designer Tools, MinGW (the matching compiler) and **Ninja**.
3. zlib comes with the MinGW toolchain, and GoogleTest is downloaded by CMake.

In a Command Prompt in the repository (adjust the Qt location and versions to your install):

```
set PATH=C:\Qt\Tools\CMake_64\bin;C:\Qt\Tools\Ninja;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\6.8.3\mingw_64\bin;%PATH%
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/mingw_64
cmake --build build
build\tests.exe
```

- The MinGW and Qt `bin` directories must be on `PATH`, or the exe cannot find its DLLs.
- To run the exe without Qt on `PATH`, copy `GameListEditor.exe` to a separate folder (e.g. `dist\`, not next to `tests.exe`) and run `windeployqt dist\GameListEditor.exe`.
- Do not mix in another GCC (MSYS2, Chocolatey): its ABI does not match Qt's MinGW kit.

### macOS

CI builds and tests it, but nobody has run the app there. Unfortunately, my Mac no longer runs macOS, so there won't be an app bundle to download until someone volunteers to test.

```
xcode-select --install
brew install cmake ninja qt

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

If CMake does not find Qt, add `-DCMAKE_PREFIX_PATH=$(brew --prefix qt)`, or `-DCMAKE_PREFIX_PATH=/path/to/Qt/6.8.3/macos` for a Qt from the Qt installer (include the Qt Multimedia module). zlib comes from the macOS SDK.

### Android (APK)

Prerequisites:

- Qt 6.8 or newer with the **Android arm64-v8a** kit and Qt Multimedia, plus the matching **desktop Qt** kit (needed for `moc`, `rcc` and `qmlcachegen`)
- JDK 17
- Android SDK with the command-line tools, and the NDK your Qt version is built against (Qt 6.8: NDK 26.1.10909125)
- [KDAB `android_openssl`](https://github.com/KDAB/android_openssl) cloned into the SDK root (scraping needs it):
  `git clone --depth 1 https://github.com/KDAB/android_openssl.git <SDK_ROOT>/android_openssl`
- Network access: the last build step runs Gradle, which downloads its dependencies

```
cmake -S . -B build-android -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_TOOLCHAIN_FILE=<Qt>/6.8.3/android_arm64_v8a/lib/cmake/Qt6/qt.toolchain.cmake \
  -DQT_HOST_PATH=<Qt>/6.8.3/gcc_64 \
  -DANDROID_SDK_ROOT=<SDK_ROOT> \
  -DANDROID_NDK_ROOT=<SDK_ROOT>/ndk/26.1.10909125
cmake --build build-android
```

- On Windows set `JAVA_HOME` and `ANDROID_SDK_ROOT`, and use the `mingw_64` kit as `QT_HOST_PATH`.
- The debug APK is `build-android/android-build/GameListEditor.apk`. It is debug-signed and installable.
- There are no desktop tests in this build.
- A release APK needs your own keystore, passed through `QT_ANDROID_KEYSTORE_*` environment variables.

## Current Status

### Implemented

- [x] Loading and systems
- [x] Browsing, searching, and filtering the game list
- [x] Edit a game
- [x] Scrape using screenscraper.fr and LaunchBoxDB
- [x] Manually adding new games
- [x] Linking existing media and renaming linked media after their ROM (both with a review before anything changes)
- [x] Shrinking large pictures: re-encodes linked pictures over a chosen size.
- [x] Video playback
- [x] Windows build
- [x] Actions → System: delete orphans, delete duplicates (first entry of a ROM stays), export the list to a txt file (what the list currently shows)
- [x] Actions → Selection: add to or remove from Favorites and Hidden, and the Advanced name editor (trim, case, prefix/suffix on every selected game)
- [x] ES-DE folders (see [ES-DE](#es-de))
- [x] LaunchBox for Android libraries (see [LaunchBox for Android](#launchbox-for-android))
- [x] Sync to another folder: ES-DE, LaunchBox, or legacy, in either direction (see [Sync](#sync))
- [x] Sync from another device over the local network, desktop and Android (see [Network sync](#network-sync))
- [x] Android version, early (see below)

## Scraping from LaunchBox

This is about LaunchBox as a source of game data, for any kind of folder. To edit a LaunchBox library, see [LaunchBox for Android](#launchbox-for-android).

Scraping from LaunchBox works offline against a LaunchBox metadata dump. Pick LaunchBox as the source and press **Refresh LaunchBox DB** once to download it into the app's cache (several hundred MB unpacked); pressing it again only downloads when the dump has changed. The first scrape for each platform builds an index, which takes a while. Unlike screenscraper.fr it gives no video and has no CRC lookup.

## ES-DE

Choose the ES-DE folder (the one holding `gamelists` and `settings`) instead of a ROM folder:

```
ES-DE/
├── settings/es_settings.xml
├── gamelists/nes/gamelist.xml
└── downloaded_media/nes/{covers,videos,screenshots,...}
ROMs/nes/
```

The title bar then reads "GameList Editor Qt - ES-DE". Choosing a ROM folder gives the usual view.

The ROM folder used is `ROMDirectory` from `es_settings.xml`, else the `ROMs` folder beside the ES-DE folder. 

Current limitation: A scraped picture is saved as the cover, no matter which type you pick.

## LaunchBox for Android

Choose the LaunchBox folder (the one holding `Data` and `Images`) instead of a ROM folder, either on the device or a copy of it on your PC:

```
LaunchBox/
├── Data/Platforms/Nintendo Game Boy.xml
├── Images/Nintendo Game Boy/...
└── Videos/Nintendo Game Boy/...
```

The title bar then reads "GameList Editor Qt - LaunchBox". Each platform file is one system. Editing, filtering, scraping, and both kinds of sync work as for the other layouts.

> [!IMPORTANT]
> Close LaunchBox before you edit or sync its library: use **Force stop** in the Android system settings; leaving the app is not enough. LaunchBox rewrites its platform files and would overwrite your changes.

Two more entries under Actions help LaunchBox find its own media. Both show a review first:

- **Link to LaunchBox database** connects games to LaunchBox's database, so that LaunchBox can download logos and other media by itself. Uncertain matches are not ticked.
- **Use LaunchBox genres** turns genres such as "Plattform" into LaunchBox's own names, because it has category pictures only for those. Scraping and syncing into LaunchBox do the same.

What is different:

- ROM paths are absolute and belong to the device (`/storage/.../ROMs/gb/Game.gb`). When you work on a copy, the desktop app asks once, at the first sync or share, where that folder is on your PC.
- New media is named after the game's title, like LaunchBox does, so Rename media does nothing here.
- There is no Kid Game field.
- The Android and Windows platforms are not listed because they have no ROMs.

Current limitations:

- LaunchBox for Windows is not supported.
- I tried it with LaunchBox 1.23 on a Retroid Pocket 5 only. I did not test how it behaves with LaunchBox's cloud sync, so keep a copy of `Data/Platforms` if you use that.

## Sync

### Folder Sync

Actions → Sync to other folder... copies the open folder into another folder, one way. Either side can be ES-DE, LaunchBox, or a legacy layout. Two-way merge is not planned: I don’t want to design rules for which side wins per field, and I assume the library is the user’s only copy, so I do not want to delete.

Systems pair by folder name, or by type (`megadrive` and `genesis` are two types and are not paired). A progress bar shows the analysis (cancel at any time). A review lists each system's counts, problems, and how many games only the target has; a Details button per system lists every game and what would change before anything is written. An absolute `<path>` (RetroPie) or a folder ROM cannot be matched safely, so I list it as a problem (I do not guess).

Only fields that describe the game are copied. Favorite, hidden, kid game, play count, etc. belong to a device and are untouched. A field that is empty on the master keeps its value on the target, so clearing a field is not synced.

Media is copied byte for byte, not converted, because a second sync would see every converted cover as changed. Only when the target is ES-DE and cannot read the picture's format is the cover converted to PNG, and only if the target has no cover yet.

Pitfalls:

- Stop EmulationStation or LaunchBox on the target first: they rewrite their game lists.
- LaunchBox has one platform where EmulationStation may have several systems (`mame` and `fba` are both Arcade). Only one of them is synced; the other is listed as a problem.
- Regions are not synced between LaunchBox and the other layouts, and neither are the additional versions of a LaunchBox game.
- Folder ROMs (ScummVM and the like) are not synced: they are listed, and their ROM folder is not copied. Fields and media of a folder ROM that the target already lists are still updated.
- Android over MTP is not a file path on Windows: use a card reader, a share, a local copy, or [Network sync](#network-sync). ES-DE on Android often keeps app data in internal storage and ROMs on the SD card; both must be reachable from the PC.
- Screenshots, marquees, and other ES-DE media types aren't synced yet.

### Network Sync

If you don't have access to the source and target folders on the same machine, you can use Network Sync to perform the same one-way sync between two devices. For example, between two Android Phones or between your Linux machine and your Android Gaming Handheld. The sending side opens a server that the receiver pulls from. Only the receiver can change its files.

**Send**, on the device with the library you want to share:

Linux/Windows Desktop: open the folder, then Actions → Share this library... The window shows the IP address, the port, and a 6-digit pairing code.

Android: Network (on the systems page) → Send: Share this library. The screen stays on while sharing.

**Recieve**, on the device to copy to:

Linux/Windows Desktop: Actions → Sync from another device... It syncs into the currently open library, or prompts you to choose a folder if no library is open.

Android: open a libary, then Network → Receive: sync from the other device.

You may pick the sending device from the list of devices found on the network, or type its address and port, then enter the pairing code.

As in the folder sync you have the option to review. Nothing is written before you confirm.

Some technical notes:

- Sharing devices are found by UDP broadcast on port 47820. This only works on the local subnet, and some routers and guest Wi-Fi may block it. In this case please type the address/port manually. The share itself listens on a free port that changes each time. Your desktop firewall may ask to allow the app.
- Each share needs a new pairing code. After 10 wrong codes sharing stops; share again for a new code.
- **No encryption:** the code and the files cross the network are not encrypted in any way. The transport is plain HTTP, so please use it only on network you trust.
- Keep the sending side open and do not edit its library while the other side syncs. Close LaunchBox on both devices if its library takes part.
- To receive from a LaunchBox library, both devices need a version that supports it. An older receiver shows a message asking for an update.

## Android

A touch and gamepad front end for phones and handhelds. It has been tried on a Retroid Pocket 5 (Android 13) and a Samsung Galaxy A72 (Android 14). It is an early version. CI builds a debug APK and keeps it as a workflow artifact (`GameListEditor-apk`, no scraping credentials). Release APKs are signed and published by hand, or build it yourself.

- **Same core:** it uses the same `gle_core` and `gle_scraper` as the desktop app, with a new Qt Quick (QML) front end on top. The Widgets UI is not built on Android.
- **Works today:** browse systems and games, search and filter, edit and save a game, change or remove its picture and video, play the video, previous/next game, scrape from screenscraper.fr or LaunchBox, and the review-based Actions: add missing ROMs, link and rename media, shrink large pictures, delete orphans and duplicates, clean up gamelist backups, and export the games list.
- **Help and About:** Help is on the systems page, About at the end of Settings.
- **Network sync:** send and receive under Network on the systems page, see [Network sync](#network-sync).
- **Not yet:** Sync to another folder, case conversion, region removal and the advanced name editor.
- **Gamepad:** the D-pad moves the focus, A activates, B goes back, L1/R1 switch to the previous/next game. Touch works as well.
- **LaunchBox libraries:** pick the LaunchBox folder, see [LaunchBox for Android](#launchbox-for-android).
- **LaunchBox scraping:** works as described in [Scraping from LaunchBox](#scraping-from-launchbox). Building a platform's index takes about 45 seconds on the Retroid Pocket 5 and **1 to 2 minutes on the Galaxy A72**. The index is kept until you scrape another platform or the dump changes. Android may clear the cache when it is short of space, which means downloading and indexing again. I did not measure Memory on weak phones.
- **Export:** the games list is written to `<system folder>/<system>.txt`.
- **Pictures:** a scraped picture larger than 2048 px on its longest side is scaled down before it is shown or saved, to spare a phone's memory.
- **Storage:** plain file paths with the "All files access" permission, so it is sideloaded, not on Google Play. The app asks for the permission on first start. It needs Android 13 or newer.
- **Build:** see [Android (APK)](#android-apk) above. The developer credentials work as for the desktop build.
- **Install:** download the APK, allow "Install unknown apps" for the browser or file manager you opened it with, and install. On first start grant "All files access". Updates install over the old version as long as both are release builds; switching between a debug and a release build needs an uninstall first.
- Stop EmulationStation (or ES-DE) first, it rewrites its gamelists on exit. The same goes for LaunchBox.

Known limitations:

- Some long actions (rename and link media, delete orphans and duplicates, the ROM scans) run on the UI thread. On a big library Android may report the app as not responding.
- Unsaved edits are lost if Android kills the app while it is in the background.
- A scrape cannot be cancelled once started.

## Features to add

- [ ] Scrape every picture type into its own ES-DE media folder
- [ ] Auto-Fix invalid media links
- [ ] Normalize media further, e.g. format
- [ ] Remove unused media
- [ ] Sync folder ROMs (ScummVM, etc.); adding them under Add missing ROMs works

## screenscraper.fr credentials

Scraping needs two separate sets of credentials:

- **Developer credentials** (`devid` / `devpassword`) identify *this application* to the API and grant its request allowance. They are **not** in the repository, and every build that wants to scrape needs its own. Register at [screenscraper.fr](https://www.screenscraper.fr) and ask for developer access, then pass them at configure time:
  
  ```
  cmake -B build -DGLE_SS_DEVID=yourid -DGLE_SS_DEVPWD=yourpassword
  ```
  or export `GLE_SS_DEVID` / `GLE_SS_DEVPWD` before running cmake. Without them the app builds and runs, but scraping reports "no developer credentials". They are baked into the binary, so don't distribute a build made with your own credentials unless you intend to share them.
- **User credentials** (`SSUser` / `SSPwd`) are your personal screenscraper.fr account, entered in the app and stored in your ini.

## Third-party components

GameList Editor Qt is licensed under the GPLv3 (see [LICENSE](LICENSE)). The Windows installer additionally ships:

- [Qt 6](https://www.qt.io/) (Core, Gui, Widgets, Network, Xml, Multimedia, MultimediaWidgets), LGPLv3. Source: <https://download.qt.io/official_releases/qt/>. Qt is shipped as separate DLLs, so you can replace them with your own build.
- [FFmpeg](https://ffmpeg.org/) as bundled with Qt Multimedia, LGPLv2.1+.
- The MinGW-w64 / GCC runtime (GPL with the GCC Runtime Library Exception, winpthreads under an MIT-style license).
- [zlib](https://zlib.net/), zlib license.

The license texts are installed next to the program in `licenses\`. The installer itself is built with [Inno Setup](https://jrsoftware.org/isinfo.php).

Console and brand logos are trademarks of their respective owners and are used for identification only. Game metadata comes from [screenscraper.fr](https://www.screenscraper.fr), whose terms apply.

## AI usage

Yes, I used and will use AI. In my opinion, AI is a great tool for every developer to speed up their work and keep learning, especially if you have no colleagues, as in side projects like this.

Most of the code, the code comments, and all unit tests and test data in this repo were generated by AI. What I do: the design and architecture, the decisions, steering the AI step by step, and reviewing, editing, and testing the result.

In detail, I used AI for:

- Writing new code, based on my design and instructions.
- Generating all the unit tests and test data. Doing that manually is just tedious and nothing I do for fun in a side project.
- Converting resource tables from Delphi to C++/Qt6.
- Helping me analyze the Delphi codebase, because the last time I programmed with Delphi was in 1996.
- Doing code review and refactoring, in the absence of a human reviewer.
- Translating the original French comments to English.
- Checking the grammar and spelling of my texts, because I'm not a native English speaker.

This list is not final, and I will probably find more ways to use AI as I go along. Nevertheless, I will not use AI without steering and reviewing the result. I do this for fun and want to learn and understand.

If you find something that looks wrong or unnecessary, please open an issue. Reviews are welcome.
