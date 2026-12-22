#!/usr/bin/env bash
# Run core tests and a GUI smoke test under a locally available 32-bit Wine
# (system package or portable Kron4ek Wine). No container images required.
set -euo pipefail

cd "$(dirname "$0")"

command -v wine >/dev/null 2>&1 || {
    echo "wine not found in PATH (set PATH to a portable Wine build)." >&2
    exit 1
}
command -v xvfb-run >/dev/null 2>&1 || {
    echo "xvfb-run not found." >&2
    exit 1
}

make build/test_quran.exe dist/TheNobleQuran.exe >/dev/null

TMPROOT="$(mktemp -d)"
trap 'rm -rf "$TMPROOT"' EXIT
export WINEPREFIX="${WINEPREFIX:-$TMPROOT/prefix}"
export WINEDEBUG="${WINEDEBUG:--all}"
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:-mscoree,mshtml=}"
export WINEDLLPATH="${WINEDLLPATH:-}"
if [ ! -d "$WINEPREFIX" ]; then
    xvfb-run -a wineboot --init >/dev/null 2>&1 || true
    wineserver -w || true
fi
# Desktop Integration -> No Theme: classic Win32 colours and controls instead
# of the built-in Wine Light theme (same registry changes as winecfg).
cat > "$TMPROOT/no-theme.reg" <<'REG'
Windows Registry Editor Version 5.00

[HKEY_CURRENT_USER\Control Panel\Colors]
"ActiveBorder"="212 208 200"
"ActiveTitle"="10 36 106"
"AppWorkSpace"="128 128 128"
"Background"="58 110 165"
"ButtonAlternateFace"="181 181 181"
"ButtonDkShadow"="64 64 64"
"ButtonFace"="212 208 200"
"ButtonHilight"="255 255 255"
"ButtonLight"="212 208 200"
"ButtonShadow"="128 128 128"
"ButtonText"="0 0 0"
"GradientActiveTitle"="166 202 240"
"GradientInactiveTitle"="192 192 192"
"GrayText"="128 128 128"
"Hilight"="10 36 106"
"HilightText"="255 255 255"
"HotTrackingColor"="0 0 200"
"InactiveBorder"="212 208 200"
"InactiveTitle"="128 128 128"
"InactiveTitleText"="212 208 200"
"InfoText"="0 0 0"
"InfoWindow"="255 255 225"
"Menu"="212 208 200"
"MenuBar"="212 208 200"
"MenuHilight"="10 36 106"
"MenuText"="0 0 0"
"Scrollbar"="212 208 200"
"TitleText"="255 255 255"
"Window"="255 255 255"
"WindowFrame"="0 0 0"
"WindowText"="0 0 0"

[HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\ThemeManager]
"ThemeActive"="0"
"ColorName"=-
"DllName"=-
"LoadedBefore"=-
"SizeName"=-
REG
xvfb-run -a wine reg import "$TMPROOT/no-theme.reg" >/dev/null 2>&1 || true

echo "== unit tests =="
(cd build && xvfb-run -a wine test_quran.exe)

if ! command -v xdotool >/dev/null 2>&1; then
    echo "xdotool not found; skipping GUI smoke test."
    exit 0
fi

echo "== app smoke =="
mkdir -p tests/out
DATA="$TMPROOT/data"
mkdir -p "$DATA"
export HOLY_QURAN_DATA_DIR="Z:$(echo "$DATA" | sed 's#/#\\\\#g')"
xvfb-run -a -s "-screen 0 1280x900x24" bash -lc '
    set -e
    shot() {
        xdotool mousemove 1250 880 2>/dev/null || true
        sleep 0.15
        if command -v import >/dev/null 2>&1; then
            import -window root "$1" 2>/dev/null || true
        elif command -v ffmpeg >/dev/null 2>&1; then
            ffmpeg -loglevel error -f x11grab -video_size 1280x900 \
                -i "$DISPLAY" -frames:v 1 -y "$1" 2>/dev/null || true
        fi
    }
    key() { xdotool key --delay 60 "$1" 2>/dev/null || true; }
    text() { xdotool type --window "$WID" --delay 20 "$1" 2>/dev/null || true; }
    wine dist/TheNobleQuran.exe &
    APP_PID=$!
    for i in $(seq 1 40); do
        sleep 0.5
        if xdotool search --name "The Noble Quran" >/dev/null 2>&1; then break; fi
    done
    sleep 2
    shot tests/out/app.png
    WID=$(xdotool search --name "The Noble Quran" | head -n 1 || true)
    if [ -n "$WID" ]; then
        xdotool windowfocus --sync "$WID" 2>/dev/null || xdotool windowactivate --sync "$WID" 2>/dev/null || true
        # Search tab: empty state with SysLink examples.
        key ctrl+f
        sleep 0.6
        shot tests/out/search_empty.png
        # Search results.
        text "Аллах"
        key Return
        sleep 4
        shot tests/out/search.png
        # Open the first result to show the highlighted fragment.
        xdotool mousemove 60 196 click --repeat 2 --delay 100 1
        sleep 1.2
        shot tests/out/highlight.png
        key ctrl+f
        sleep 0.5
        # No results.
        key ctrl+a
        text "zzzzqqqq"
        key Return
        sleep 3
        shot tests/out/search_none.png
        # Goto dialog.
        key ctrl+g
        sleep 0.8
        shot tests/out/goto.png
        key Escape
        sleep 0.5
        # Settings dialog via menu: Вид -> Настройки…
        xdotool mousemove 198 39 click 1
        sleep 0.4
        xdotool mousemove 205 153 click 1
        sleep 0.8
        shot tests/out/settings.png
        key Escape
        sleep 0.5
        # About translations: Справка -> О переводах
        xdotool mousemove 231 39 click 1
        sleep 0.4
        xdotool mousemove 245 57 click 1
        sleep 0.8
        shot tests/out/about_translations.png
        key Escape
        sleep 0.5
        # About dialog.
        key F1
        sleep 0.8
        shot tests/out/about.png
        key Return
        sleep 0.4
        # Reading tab with the as-Saadi translation for README.
        xdotool mousemove 30 68 click 1
        sleep 0.6
        xdotool mousemove 130 39 click 1
        sleep 0.4
        xdotool mousemove 160 88 click 1
        sleep 1.2
        shot tests/out/saadi.png
        xdotool mousemove 130 39 click 1
        sleep 0.4
        xdotool mousemove 160 57 click 1
        sleep 0.6
    fi
    kill $APP_PID 2>/dev/null || true
    sleep 1
'
wineserver -k 2>/dev/null || true
echo "Screenshots: tests/out/"
