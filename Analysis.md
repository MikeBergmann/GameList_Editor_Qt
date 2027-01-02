# Analysis

I started with a clone of https://github.com/andresdelcampo/GameList_Editor from Mar 22, 2025 (commit 8ea4f48).

Some stuff to make my life easier:
- I'll keep some of the names as they are in the original code. E.g., widget names. Makes the logic port a mechanical 1:1 map: `Edt_Name.Text` → `ui->Edt_Name->text()`.
- Split logic, GUI, and scraper.

## Platform swaps

| Delphi | Qt6 |
|---|---|
| `U_gnugettext.pas` | deleted, no replacement — see English-only decision |
| `Xml.XMLDoc` + `msxmldom` | `QDomDocument` |
| `TNetHTTPClient`, `IdURI` | `QNetworkAccessManager` |
| `TIniFile` | `QSettings` |
| `TThread` + `Synchronize` (`U_DownloadThread.pas`) | signals/slots |

## Gamelist

The original code loaded and saved `gamelist.xml` several times through one shared TXMLDocument. Additionally, Widgets held the state (e.g., by holding raw TGame* pointers) that should have been in a model. I redesigned this as Gamelist, the data layer for one emulator system’s `gamelist.xml`.

The QDomDocument decision: I’m designing it to hold my gamelists, which are typically a few dozen of homebrew and legally available ROM-based games per system. Not tens of thousands and definitely not a full MAME set. So QDomDocument is fine here. Additionally, Qt dropped SAX with Qt6, and the nearest available replacement in Qt6 is QXmlStreamReader/QXmlStreamWriter, which I’m not getting warm with. Given we want to access a random game by index and edit/save that one node, QDomDocument should be the correct choice.

Another advantage of QDomDocument is that each edit changes the element in place and leaves all other elements untouched. A stream writer would have to know every element to write the file back. The disadvantage is that each save rewrites and therefore re-indents the whole file, but this is something that your frontend will do anyway. 

The design is fast for my dozens of games, but if you have a large library and maybe use the Android build (which may have a real SD card), please check performance.

Regarding media links: I resolve media links to the actual path on disk instead of relying on the link. This is done because:

- Linux is case-sensitive, and game lists often come from Windows, which has a case-insensitive filesystem.
- I support ES-DE game lists, which don’t rely on `<image>` links. It finds media by convention, as `downloaded_media/<system>/<type>/<romname>.<ext>`. This allows me to implement a better resolver.
- Link existing media already re-links an empty or dead link to a file named after the ROM. Rewriting a link whose case is wrong from the resolved path (on click) is still planned.

Other Design decisions:

- `removeImage` / `removeVideo` delete the file only if no other game resolves to the same file. Several games can share one picture.
- New media goes into the folder of the first game that has any (`imageFolder()` / `videoFolder()`), named after the game. Images are always re-encoded to PNG. Videos are copied as they are.
- Every action that touches files saves by itself and leaves memory, DOM and files as they were if that save fails.

## LaunchBox for Android

A LaunchBox library is the third layout next to legacy and ES-DE. `SystemEntry::layout` says which one a system has. What differs is described by one `GamelistFormat` per layout (element names, field table, value conversion), so `Gamelist` loads, edits, and saves all of them with the same code.

LaunchBox has no published description of these files that I know of. Everything here comes from my own library (LaunchBox for Android 1.23) and from trying it on the device.

| gamelist.xml | LaunchBox | Note |
|---|---|---|
| `path` | `ApplicationPath` | Absolute, as the device sees it |
| `name` | `Title` | |
| `desc` | `Notes` | |
| `genre` | `Genre` | Several are separated by `; ` |
| `releasedate` | `ReleaseDate` | No partly known date, so a year becomes its first day |
| `players` | `MaxPlayers` | A number: `1-4` becomes `4` |
| `rating` | `StarRatingFloat` | 0 to 5 stars, 0 is unrated. `Rating` is the age rating |
| `favorite`, `hidden` | `Favorite`, `Hide` | |
| `kidgame` | none | The field is not offered |
| `image`, `video` | `Android...Path` plus flags | Relative to the LaunchBox folder |

Decisions:

- **Only known fields are written.** A `<Game>` has about 120 fields. All others stay as they are (only `DateModified` is set as well), which is where `QDomDocument` pays off again. An unchanged library is saved byte for byte.
- **Paths stay the device's.** On a copy on the PC, a mapping per library (`setPathMapping`) says where the device's ROM folder is. It is applied when reading and reversed when writing, so the file never gets a PC path.
- **The system is named after the file,** because a platform name may hold a `/` (`TI 99/4A`).
- **The thumbnail link points to the full picture.** I do not create a small version. LaunchBox shows it fine, it only has to load a bigger file.
- **Genres are converted to LaunchBox's names** when scraping or syncing into it, because it has pictures only for those. A genre without a counterpart is kept as it is when the game is new, and never replaces one LaunchBox knows.

In a sync:

- Systems pair by folder name, then by `SystemKind`, then by LaunchBox platform name. The name comes first, otherwise a folder mapped by hand (`sfc` to SNES) could take the partner away from `snes`.
- LaunchBox has one platform for several systems (`mame` and `fba` are both Arcade). Only one of them is synced, the other is reported. Merging them would mix two ROM sets.
- Two values count as equal if they differ only by what one side cannot store. Otherwise `1-4` players would be lost on the way back, and every sync would find changes.
- Regions stay out between LaunchBox and the others: `us` and `North America` need a mapping table first.

In a network sync the snapshot carries the layout and the device's ROM folder. An older receiver cannot read a LaunchBox library, so the client states its version in the query (`/systems?version=2`) and the server refuses the old ones with a readable message. `/systems` answers with a plain JSON array, which has no place for a version, and older servers ignore the query.

## Regarding build and test

The tests use their own `main()` and default to the offscreen  (so CI needs no X server). Tests should never touch the real config, so I redirect `QSettings` to a temporary directory. Platform-specific tests (e.g., case-sensitive filesystem)  skip themselves on the respective OS.

In CI, a Linux job (sanitize in `ci.yml`) runs the tests with Debug and ASan / UBSan. Because Qt and fontconfig report leaks that I cannot fix, leak detection is off. The sanitizers cannot run on MinGW (so Linux-only), and it only sees code the tests execute (e.g., the network side of the scraper is not covered).

I do not use Clazy. I think its bug checks, which target lambdas that outlive their object, are less helpful in Qt code in which every connect uses `this` as context and captures by value. Clazy's performance advice does not matter for a gamelist editor, I think. Additionally, it needs a Clang build with the plugin.

Regarding code coverage. My rule is: Non-trivial logic leaves a test behind. So, some areas are tested less intensively than others. E.g., the widget code is only smoke-tested, the scraper’s network path cannot run in CI, and platform-specific branches run only on the corresponding runner. A coverage percentage says nothing about this, and may only invite writing tests to reach high coverage scores. 

## Deviations from the Delphi original

The logic is a 1:1 port, except where I think the original was wrong or didn't fit Linux. Most of these are also marked in the code comments.

| Area | Delphi | Here | Why |
|---|---|---|---|
| Gamelist without any `<game>` | System dropped silently, document left active, hourglass stuck | `load()` fails with a message | Seems like a bug |
| Load / save | One shared `TXMLDocument`, reloaded several times | Parsed once, held open, one `<game>` handle per `Game` | Re-Design |
| Missing `<path>`, `<name>`, ... child | Unguarded `FindNode(...).Text` raised | Reads as empty | Seems like a bug |
| Media folder when no game has media | Empty, scraped art landed in the ROM folder | `./media/images/`, `./media/videos/` | EmulationStation's own layout |
| "Same folder" filter | `AnsiSameText`, case-insensitive | Case-sensitive compare after `resolvePath` | Two folders differing only in case are different on Linux |
| Path building | Hardcoded backslashes | `QDir`, forward slashes | Linux |
| Saving the file | Re-indented only after adding a node | Re-indents the whole document, via `QSaveFile` | Re-Design |
| Removing media | May delete the file because it compared only the links  | Deleted only if no other game uses it based on real path | Possible Data loss |
| Empty field on the master of a sync | n/a (no sync) | The target keeps its value | The target may be the better kept list, and nothing tells a cleared field from one never filled in |
| Media in a sync | n/a (no sync) | Copied byte for byte; re-encoded to PNG only when the target (ES-DE) cannot read the format | "Always PNG" would turn every jpg and webp cover into a bigger file and make a second sync see every cover as changed |

## Later

- Secrets: The `QSettings` keys `SSPwd` and `ProxyPwd` (kept from the Delphi ini) store the ScreenScraper and proxy passwords in plain text.
