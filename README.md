<p align="center">
  <img src="README/logo.png" alt="The Noble Quran" width="160"/>
</p>

<h1 align="center">The Noble Quran</h1>

<p align="center">
  Offline reader of the Noble Quran for Windows XP SP3 and later.<br>
  Native Win32 / Common Controls v6 · C++17 · 32-bit · static build.
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPL v3"/></a>
  <a href="https://www.windows.com/"><img src="https://img.shields.io/badge/Windows-XP%2B-0078D6?logo=windows&amp;logoColor=white" alt="Windows XP+"/></a>
  <a href="https://en.cppreference.com/w/cpp/17"><img src="https://img.shields.io/badge/C%2B%2B-17-00599C?logo=c%2B%2B&amp;logoColor=white" alt="C++17"/></a>
  <a href="https://learn.microsoft.com/windows/win32/api/_winmsg/"><img src="https://img.shields.io/badge/UI-Win32%20%2F%20Common%20Controls-6E6E6E" alt="Win32"/></a>
  <a href="https://github.com/ikhlasulov/quran-offline/releases"><img src="https://img.shields.io/github/v/release/ikhlasulov/quran-offline?label=release" alt="Latest release"/></a>
</p>

<p align="center">
  <a href="README.md">English</a> · <a href="README.ru.md">Русский</a>
</p>

## Overview

**The Noble Quran** is a free, native Windows application for reading the
Quran offline. All 114 suras and 6,236 ayahs are embedded in the executable:
the Arabic original, transliteration and four Russian texts (Elmir Kuliev,
Abu Adel, as-Saadi tafsir with footnotes and Ibn Kathir tafsir).

The interface uses only standard system controls of the Windows XP–11 era and
follows the system theme, colours and fonts. Arabic ayah text is rendered with
the system `Tahoma` font; no custom or embedded fonts are used. The application
works without a network connection and does not collect any data.

<p align="center">
  <img src="README/main.png" alt="The Noble Quran — reading view" width="900"/>
</p>

## Features

- **All 114 suras / 6,236 ayahs** embedded as zlib-compressed `RCDATA`
  resources; no external data files or network access.
- **Lazy loading**: only the sura index is read at startup; a sura is split
  into 20-ayah chunks and only the first chunk plus the enabled layers and
  selected translation are loaded initially. Further chunks are appended on
  demand as you scroll, keeping startup fast and memory usage low.
- **Four Russian texts**: Elmir Kuliev, Abu Adel, as-Saadi tafsir with linked
  footnotes `[n]`, and Ibn Kathir tafsir. The embedded translation metadata is
  data-driven (key, language, title, author, description), so additional
  translations can be packed and listed by adding them to the metadata.
- **Interface language**: Russian (default) and English, switched in Settings
  (`Язык` / `Language`). The whole interface — menus, dialogs, labels,
  placeholders, status bar and messages — updates immediately. Quran content
  itself stays in its source language.
- **Reading layers**: Arabic, translation and transliteration can be enabled
  independently in any combination; at least one layer always stays on.
  Arabic size 18–40 pt, translation size 9–16 pt.
- **Arabic layout**: the reader wraps ayah lines itself and keeps a uniform
  baseline and line spacing for every wrapped line, including long ayahs such
  as 2:282.
- **Quranic signs**: characters missing from `Tahoma` are replaced with
  readable equivalents in Arabic text; in transliteration pause signs are
  omitted so the Latin line stays clean. The salawat sign is shown as «мир ему
  и благословение Аллаха».
- **Navigation sidebar**: `Суры` heading, sura filter by number or name with
  a live `Показано: N из M` counter and a two-column sura list (number,
  title); the reading pane has the sura header with previous/next buttons,
  translation selector and rich-text reader. Quick jump lives in the menu
  (`Правка → Перейти к аяту…`, `Ctrl+G`).
- **Search** across one translation or all four: case-insensitive, `ё` = `е`,
  multiple words combined with AND in any order. Snippets (±40 characters)
  show the match in `«…»`. Double-clicking or pressing Enter on a result opens
  the ayah in the reader and highlights every query word using the system
  highlight colours. Before the first search the results area shows a short
  hint and a standard `SysLink` with three clickable query examples; the
  result count is shown only in the status bar.
- **Go to ayah** (`Ctrl+G`) with sura list and ayah range validation.
- **Settings** (including interface language) and the last reading position
  are saved atomically to
  `%APPDATA%\TheNobleQuran\settings.json`. The environment variable
  `HOLY_QURAN_DATA_DIR` overrides the directory for portable or test runs.
- **Native interface**: menu, `SysTabControl32` on the dialog face colour,
  `SysListView32`, `SysLink`, RichEdit, status bar and resource dialogs
  (including a read-only `EDIT` in “About translations”). System colours,
  system font and system theme are used; there are no button bars under the
  menu, no white page panels, no custom drawing, owner-draw controls or
  HTML/WebView engine.
- **Privacy**: no telemetry, no account and no network access.

## Screenshots

| Reading | Search |
|---|---|
| ![Reading](README/main.png) | ![Search](README/search.png) |

| Search result highlight | As-Saadi with footnotes |
|---|---|
| ![Highlight](README/highlight.png) | ![As-Saadi](README/saadi.png) |

| Settings | Go to ayah |
|---|---|
| ![Settings](README/settings.png) | ![Go to ayah](README/goto.png) |

<p align="center">
  <img src="README/about-translations.png" alt="About translations"/>
</p>

## Installation

### Installer

Download `TheNobleQuran-1.0.14-setup.exe` from
[Releases](https://github.com/ikhlasulov/quran-offline/releases) and run it.
The standard wizard installs the application for all users:

- on 64-bit Windows — to `C:\Program Files (x86)\The Noble Quran`;
- on 32-bit Windows — to `C:\Program Files\The Noble Quran`.

A Start Menu shortcut is created; a desktop shortcut is optional. The
installation folder contains `TheNobleQuran.exe` and the standard uninstaller
(`unins000.exe` / `unins000.dat`). The application can be removed later from
«Add or Remove Programs» / «Programs and Features».

### Portable archive

Download `TheNobleQuran-1.0.14-win32.zip` from
[Releases](https://github.com/ikhlasulov/quran-offline/releases), extract it to
any folder and run `TheNobleQuran.exe`:

```text
TheNobleQuran-1.0.14-win32\
  TheNobleQuran.exe
  LICENSE
  THIRD_PARTY.md
```

The executable is statically linked with the MinGW runtime and needs no
additional runtime libraries on Windows XP or later (32-bit and 64-bit
Windows).

Settings are stored in `%APPDATA%\TheNobleQuran`. Override the folder with the
`HOLY_QURAN_DATA_DIR` environment variable.

## Keyboard shortcuts

| Key | Action |
|---|---|
| `Ctrl+G` | Go to ayah |
| `Ctrl+F` | Show the Search tab and focus the query field |
| `F1` | About the program |
| `Tab` / `Shift+Tab` | Move focus between controls |
| `Enter` | In the query field: start search; in the sura filter: open the first match; in the results list: open the selected result; on a `SysLink` example: run that example search |
| Double-click | Open a search result or a sura |

## Building from source

Requirements: MinGW-w64 (`i686-w64-mingw32-g++`, `i686-w64-mingw32-gcc`,
`i686-w64-mingw32-windres`), GNU Make, Python 3 with `beautifulsoup4`, `lxml`
and `requests` for the data tools, and optionally Wine with `xvfb-run` and
`xdotool` for the GUI smoke test.

```bash
git clone https://github.com/ikhlasulov/quran-offline.git
cd quran-offline

# Data tools are only needed when regenerating the embedded resources.
python3 tools/crawl.py
python3 tools/build_data.py
python3 tools/pack_data.py

./build.sh
```

`build.sh` produces:

```text
dist/TheNobleQuran.exe      — 32-bit GUI application
build/test_quran.exe    — core test runner
```

The installer is built with Inno Setup 5.5.9 Unicode (Windows XP+ compatible)
from `installer/TheNobleQuran.iss`:

```text
ISCC.exe installer\TheNobleQuran.iss
```

It produces `dist/TheNobleQuran-1.0.14-setup.exe`.

## Testing

```bash
make test
(cd build && wine test_quran.exe)
./test-wine.sh
```

Expected result: `390940 passed, 0 failed`. `./test-wine.sh` also launches the
application in Wine/Xvfb (with the classic Wine appearance: winecfg → Desktop
Integration → No Theme) and writes `tests/out/` screenshots: reading, search
empty state, search results, no results, highlight, settings, go-to, about
translations, about and the as-Saadi view.

## Data

- `%APPDATA%\TheNobleQuran\settings.json` — interface language, reading
  layers, translation, font sizes, footnotes and the last reading position.
- `HOLY_QURAN_DATA_DIR` — optional override for portable or test runs.
- Files are written atomically: a temporary file, `FlushFileBuffers`, then
  `MoveFileEx(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`.

The texts are embedded in the executable; the application never modifies them
and never reads another application's settings.

## Project structure

```text
src/
  main.cpp           entry point, single-instance mutex, RichEdit loading
  mainwindow.*       Win32 main window, reader, navigation and search UI
  dialogs.*          resource dialogs
  render.*           document construction, Arabic wrapping and sanitizer
  quran.*            embedded sura/translation loading
  search.*           search index and query matching
  settings.*         settings.json
  localize.*         Russian/English UI string helper
  json.*             minimal JSON parser/serializer
  util.*             UTF-8/UTF-16, paths, atomic file writing
  app.rc, app.manifest, resource.h
  third_party/miniz/ zlib-compatible decompressor
data/                normalized suras, translations and reports
build/gen/           generated resource ids and compressed resources
tests/               test_quran.cpp, test-wine.sh
installer/           Inno Setup script for the Windows installer
README/              logo and interface screenshots
tools/               crawler, data builder, resource packer, icon builder
```

## Credits

- **Quran texts and translations**: [quran-online.ru](https://quran-online.ru/)
  — Arabic original, transliteration, Elmir Kuliev, Abu Adel, as-Saadi tafsir
  and Ibn Kathir tafsir. The texts belong to their respective authors and
  publishers.
- **Compression**: [miniz](https://github.com/richgel999/miniz) 3.0.2
  (MIT).
- **Application icon**: based on the [Tango icon theme](https://commons.wikimedia.org/wiki/Tango_icons) (Tango Desktop
  Project).
- **Interface**: Windows system controls, system fonts and the system theme.

See [THIRD_PARTY.md](THIRD_PARTY.md) for details.

## License

Copyright (C) 2026 Ikhlasulov.

The Noble Quran is free software: you can redistribute it and/or modify it
under the terms of the **GNU General Public License, version 3 or later**.
See [LICENSE](LICENSE) for the full text. Third-party components are described
in [THIRD_PARTY.md](THIRD_PARTY.md).

## Author

**Ikhlasulov** — [github.com/ikhlasulov](https://github.com/ikhlasulov)

Bug reports and contributions are welcome.
