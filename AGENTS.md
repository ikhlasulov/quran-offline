# Инструкция для ИИ-агентов

Тулчейн и скрипты сборки лежат в соседнем каталоге **`../dev-garage`**
(полный путь: `/var/home/ikhlasulov/Userland/Текст/Проекты/Программирование/dev-garage`).
Не ищите компилятор и Wine в `/tmp/opencode`.

- MinGW-w64, make, Xvfb, xdotool, ffmpeg, zip — в toolbox-контейнере `salaat-dev`;
  скрипты гаража сами перезапускаются в нём.
- Portable Wine — `../dev-garage/wine/bin/wine`.
- Inno Setup 5.5.9 (`ISCC.exe`) — в общем префиксе
  `../dev-garage/wineprefix/drive_c/Inno/ISCC.exe`.
- Инструкция: `../dev-garage/README.md`.

Основные команды:

```bash
../dev-garage/scripts/build.sh .
../dev-garage/scripts/test.sh .
../dev-garage/scripts/smoke.sh .
../dev-garage/scripts/installer.sh .
../dev-garage/scripts/zip.sh .
../dev-garage/scripts/make-release.sh .
../dev-garage/scripts/gui.sh .
```


## Интерфейс (после редизайна)

Полные правила — в `IMPORTANT.md`. Кратко:

- Структура: меню → `SysTabControl32` («Чтение», «Поиск») на сером
  `COLOR_BTNFACE` → страницы; белая поверхность запрещена, `m_pagePanel` нет.
  Тулбара под меню и версии в статусбаре нет.
- «Чтение»: слева панель «Суры» (полужирный заголовок, `Фильтр:` + EDIT,
  счётчик `Показано: N из M`, `SysListView32` с колонками `№` right и
  `Сура`), справа шапка суры + две одинаковые кнопки перехода, `Перевод:` +
  COMBOBOX и `RichEdit`. Строки слоёв «Вид: [ ] …» на странице нет.
- «Поиск»: одна колонка — запрос, область поиска, короткая справка; до
  поиска серое пустое состояние с `SysLink`-примерами, с результатами —
  полноширинный `SysListView32`; счётчик и состояние — в статусбаре.
- Заголовок окна: `<сура> — The Noble Quran`; заголовочный шрифт
  `m_titleFont` не используется, только `lfMessageFont` и `FW_BOLD`.
- Язык интерфейса: русский по умолчанию и английский; строка «Язык:» /
  «Language:» в «Настройках», все строки через `tr()` из `src/localize.h`.
- Запрещены тулбар/полоса кнопок, быстрый переход в сайдбаре, белые
  панели, `RGB()`, `BS_OWNERDRAW`/`WM_DRAWITEM`/`NM_CUSTOMDRAW`.
- Smoke-тест (`test-wine.sh`) запускает Wine в режиме winecfg →
  Desktop Integration → No Theme (классическая палитра), чтобы скриншоты
  соответствовали системному виду Windows.

## Общая база

Модули `json`, `atomic_file`, `text_util` (и `search_text` в quran/isnad)
лежат в `third_party/win32-common/src` и синхронизируются из соседнего
репозитория `../win32-common` командой `python3 ../win32-common/tools/sync_common.py`.
Не редактируйте копии внутри `third_party/win32-common` вручную.
Версия приложения берётся из `VERSION`; `tools/gen_version.py` генерирует
`build/gen/version.h`, `version.rc`, `version.iss` и манифест.
