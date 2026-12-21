<p align="center">
  <img src="README/logo.png" alt="Священный Коран" width="160"/>
</p>

<h1 align="center">Священный Коран</h1>

<p align="center">
  Офлайн-читалка Священного Корана для Windows XP SP3 и новее.<br>
  Нативный Win32 / Common Controls v6 · C++17 · 32-бит · статическая сборка.
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="Лицензия: GPL v3"/></a>
  <a href="https://www.windows.com/"><img src="https://img.shields.io/badge/Windows-XP%2B-0078D6?logo=windows&amp;logoColor=white" alt="Windows XP+"/></a>
  <a href="https://en.cppreference.com/w/cpp/17"><img src="https://img.shields.io/badge/C%2B%2B-17-00599C?logo=c%2B%2B&amp;logoColor=white" alt="C++17"/></a>
  <a href="https://learn.microsoft.com/windows/win32/api/_winmsg/"><img src="https://img.shields.io/badge/UI-Win32%20%2F%20Common%20Controls-6E6E6E" alt="Win32"/></a>
  <a href="https://github.com/ikhlasulov/quran-offline/releases"><img src="https://img.shields.io/github/v/release/ikhlasulov/quran-offline?label=release" alt="Последний релиз"/></a>
</p>

<p align="center">
  <a href="README.md">English</a> · <a href="README.ru.md">Русский</a>
</p>

## Обзор

**Священный Коран** — бесплатное нативное приложение для Windows для чтения
Священного Корана без подключения к сети. Все 114 сур и 6236 аятов вшиты в
исполняемый файл: арабский оригинал, транслитерация и четыре русских текста
(Эльмир Кулиев, Абу Адель, толкование ас-Саади со сносками и тафсир Ибн
Касира).

Интерфейс построен только на стандартных системных элементах эпохи
Windows XP–11, следует системной теме, цветам и шрифтам. Арабский текст аятов
отображается системным шрифтом `Tahoma`; встроенные и сторонние шрифты не
используются. Приложение работает без интернета и не собирает данные.

<p align="center">
  <img src="README/main.png" alt="Священный Коран — чтение" width="900"/>
</p>

## Возможности

- **Все 114 сур / 6236 аятов** вшиты в exe как zlib-сжатые `RCDATA`-ресурсы;
  внешние файлы данных и сеть не нужны.
- **Четыре русских текста**: Эльмир Кулиев, Абу Адель, толкование ас-Саади со
  сносками `[n]` и тафсир Ибн Касира.
- **Слои чтения**: арабский, перевод и транслитерация включаются независимо
  в любой комбинации; хотя бы один слой всегда остаётся включённым.
  Размер арабского текста 18–40 pt, перевода — 9–16 pt.
- **Арабская вёрстка**: читалка сама переносит строки аята и сохраняет
  одинаковую базовую линию и межстрочный интервал для всех строк, включая
  длинные аяты вроде 2:282.
- **Коранические знаки**: символы, отсутствующие в `Tahoma`, заменяются
  читаемыми эквивалентами в арабском тексте; в транслитерации знаки паузы
  опускаются, чтобы латинская строка оставалась чистой. Салават показан как
  «мир ему и благословение Аллаха».
- **Боковая панель навигации**: фильтр сур по номеру или названию со
  счётчиком, быстрый переход к суре/аяту, случайный аят, кнопки
  предыдущей/следующей суры и примеры поисковых запросов — всё на стандартных
  системных контролах.
- **Поиск** по одному переводу или сразу по всем четырём: без учёта регистра,
  `ё` = `е`, несколько слов объединяются по И в любом порядке. Сниппет
  (±40 символов) показывает совпадение в `«…»`. Двойной клик или Enter по
  результату открывает аят в читалке и подсвечивает все вхождения запроса
  системными цветами выделения.
- **Перейти к аяту** (`Ctrl+G`) с выбором суры и проверкой диапазона аятов.
- **Настройки** и последняя позиция чтения атомарно сохраняются в
  `%APPDATA%\HolyQuran\settings.json`. Переменная окружения
  `HOLY_QURAN_DATA_DIR` переопределяет каталог для portable-режима и тестов.
- **Нативный интерфейс**: меню, текстовые кнопки, `SysTabControl32`,
  `SysListView32`, строка состояния и диалоги из ресурсов. Используются
  системные цвета, системный шрифт и системная тема, без собственной
  отрисовки, owner-draw контролов и HTML/WebView-движка.
- **Приватность**: без телеметрии, аккаунтов и сетевых запросов.

## Скриншоты

| Чтение | Поиск |
|---|---|
| ![Чтение](README/main.png) | ![Поиск](README/search.png) |

| Подсветка результата | ас-Саади со сносками |
|---|---|
| ![Подсветка](README/highlight.png) | ![ас-Саади](README/saadi.png) |

| Настройки | Перейти к аяту |
|---|---|
| ![Настройки](README/settings.png) | ![Перейти к аяту](README/goto.png) |

<p align="center">
  <img src="README/about-translations.png" alt="О переводах"/>
</p>

## Запуск

### Установщик

Скачайте `HolyQuran-1.0.3-setup.exe` со страницы
[Releases](https://github.com/ikhlasulov/quran-offline/releases) и запустите.
Стандартный мастер установит приложение для всех пользователей:

- на 64-битной Windows — в `C:\Program Files (x86)\Holy Quran`;
- на 32-битной Windows — в `C:\Program Files\Holy Quran`.

Создаётся ярлык в меню «Пуск»; ярлык на рабочем столе — по желанию. В папке
установки находятся `HolyQuran.exe` и стандартный деинсталлятор
(`unins000.exe` / `unins000.dat`). Удалить приложение можно через «Установка и
удаление программ» / «Программы и компоненты».

### Portable-архив

Скачайте `HolyQuran-1.0.3-win32.zip` со страницы
[Releases](https://github.com/ikhlasulov/quran-offline/releases), распакуйте в
любую папку и запустите `HolyQuran.exe`:

```text
HolyQuran-1.0.3-win32\
  HolyQuran.exe
  LICENSE
  THIRD_PARTY.md
```

Исполняемый файл статически связан с runtime MinGW и не требует
дополнительных библиотек на Windows XP и новее (32- и 64-битной Windows).

Настройки хранятся в `%APPDATA%\HolyQuran`. Каталог можно переопределить
переменной окружения `HOLY_QURAN_DATA_DIR`.

## Горячие клавиши

| Клавиша | Действие |
|---|---|
| `Ctrl+G` | Перейти к аяту |
| `Ctrl+F` | Открыть вкладку «Поиск» и установить фокус в поле запроса |
| `F1` | О программе |
| `Tab` / `Shift+Tab` | Перемещение фокуса между контролами |
| `Enter` | В поле запроса: запустить поиск; в фильтре сур или полях быстрого перехода: открыть первую найденную суру / указанный аят; в списке результатов: открыть выбранный результат |
| Двойной клик | Открыть результат поиска или суру |

## Сборка

Требования: MinGW-w64 (`i686-w64-mingw32-g++`, `i686-w64-mingw32-gcc`,
`i686-w64-mingw32-windres`), GNU Make, Python 3 с `beautifulsoup4`, `lxml` и
`requests` для инструментов подготовки данных, а также Wine с `xvfb-run` и
`xdotool` для GUI smoke-теста.

```bash
git clone https://github.com/ikhlasulov/quran-offline.git
cd quran-offline

# Инструменты данных нужны только для пересборки встроенных ресурсов.
python3 tools/crawl.py
python3 tools/build_data.py
python3 tools/pack_data.py

./build.sh
```

`build.sh` создаёт:

```text
dist/HolyQuran.exe      — 32-битное GUI-приложение
build/test_quran.exe    — консольный тест ядра
```

Установщик собирается в Inno Setup 5.5.9 Unicode (совместим с Windows XP+)
из `installer/HolyQuran.iss`:

```text
ISCC.exe installer\HolyQuran.iss
```

Он создаёт `dist/HolyQuran-1.0.3-setup.exe`.

## Тесты

```bash
make test
(cd build && wine test_quran.exe)
./test-wine.sh
```

Ожидаемый результат: `390683 passed, 0 failed`. `./test-wine.sh` также
запускает приложение в Wine/Xvfb и сохраняет `tests/out/app.png` и
`tests/out/search.png`.

## Данные

- `%APPDATA%\HolyQuran\settings.json` — слои чтения, перевод, размеры
  шрифтов, сноски и последняя позиция чтения.
- `HOLY_QURAN_DATA_DIR` — необязательный каталог для portable-режима и
  тестов.
- Файлы записываются атомарно: временный файл, `FlushFileBuffers`, затем
  `MoveFileEx(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`.

Тексты вшиты в исполняемый файл; приложение их не изменяет и не читает
настройки других программ.

## Структура проекта

```text
src/
  main.cpp           точка входа, single-instance mutex, загрузка RichEdit
  mainwindow.*       главное окно Win32, читалка, навигация и поиск
  dialogs.*          диалоги из ресурсов
  render.*           построение документа, перенос арабских строк, санитайзер
  quran.*            загрузка встроенных сур и переводов
  search.*           поисковый индекс и сопоставление запросов
  settings.*         settings.json
  json.*             минимальный JSON-парсер/сериализатор
  util.*             UTF-8/UTF-16, пути, атомарная запись файлов
  app.rc, app.manifest, resource.h
  third_party/miniz/ zlib-совместимый декомпрессор
data/                нормализованные суры, переводы и отчёты
build/gen/           сгенерированные id ресурсов и сжатые ресурсы
tests/               test_quran.cpp, test-wine.sh
installer/           скрипт установщика Inno Setup
README/              логотип и скриншоты интерфейса
tools/               краулер, сборщик данных, упаковщик ресурсов, иконка
```

## Благодарности

- **Тексты и переводы Корана**: [quran-online.ru](https://quran-online.ru/) —
  арабский оригинал, транслитерация, Эльмир Кулиев, Абу Адель, толкование
  ас-Саади и тафсир Ибн Касира. Тексты принадлежат их авторам и издателям.
- **Сжатие**: [miniz](https://github.com/richgel999/miniz) 3.0.2 (MIT).
- **Иконка приложения**: на основе [набора иконок Tango](https://commons.wikimedia.org/wiki/Tango_icons) (Tango Desktop
  Project).
- **Интерфейс**: системные элементы Windows, системные шрифты и системная
  тема.

Подробности — в [THIRD_PARTY.md](THIRD_PARTY.md).

## Лицензия

Copyright (C) 2026 Ikhlasulov.

Священный Коран — свободное программное обеспечение: вы можете
распространять и изменять его на условиях **GNU General Public License,
версии 3 или любой более поздней**. Полный текст — в [LICENSE](LICENSE).
Сторонние компоненты описаны в [THIRD_PARTY.md](THIRD_PARTY.md).

## Автор

**Ikhlasulov** — [github.com/ikhlasulov](https://github.com/ikhlasulov)

Сообщения об ошибках и предложения приветствуются.
