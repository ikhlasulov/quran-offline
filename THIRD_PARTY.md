# Third-party components and data attribution

## miniz 3.0.2

Zlib-compatible inflate/deflate library by RAD Game Tools / Valve Software and
Rich Geldreich. Used for decompressing embedded zlib `RCDATA` resources.

- Sources: `src/third_party/miniz/` (`miniz.c`, `miniz_tinfl.c`,
  `miniz_tdef.c` and headers).
- License: MIT — see `src/third_party/miniz/LICENSE`.

## Quran texts and translations

Source: <https://quran-online.ru/>.

- Arabic original and transliteration;
- Elmir Kuliev translation;
- Abu Adel translation;
- as-Saadi tafsir with footnotes;
- Ibn Kathir tafsir.

The texts, translations and tafsirs belong to their respective authors and
publishers; they are included for offline reading with attribution to the
source website. Translation descriptions shown in the «О переводах» dialog
come from the public pages of quran-online.ru.

## Application icon

The application icon is based on the
[Tango icon theme](https://commons.wikimedia.org/wiki/Tango_icons) (Tango
Desktop Project).

## System components

The application links only Windows system libraries (`COMCTL32`, `GDI32`,
`KERNEL32`, `SHELL32`, `USER32`, `msvcrt`) and uses the system RichEdit
control (`Msftedit.dll` with fallback to `Riched20.dll`). No other third-party
runtime libraries are bundled.
