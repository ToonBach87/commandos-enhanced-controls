#!/usr/bin/env bash
# Launch the *working copy* of Commandos BEL in the project's dedicated test prefix.
# Never touches the Heroic prefix or the original installation.
#   tools/scripts/run_test.sh            -> 1024x768 Wine virtual desktop (windowed, safe)
#   tools/scripts/run_test.sh --native   -> no virtual desktop (game may switch display mode)
#   CEC_WINEDEBUG=+loaddll tools/scripts/run_test.sh   -> extra Wine logging
#   CEC_WINE=<path to wine> CEC_PREFIX=<name under prefixes/> -> another Wine build in its own prefix,
#     e.g. GE-Proton's wine: CEC_WINE=~/.local/share/Steam/compatibilitytools.d/GE-Proton11-9-x86_64/files/bin/wine
#     CEC_PREFIX=cec-proton (see docs/stage3_testing.md)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
export WINEPREFIX="$ROOT/prefixes/${CEC_PREFIX:-cec-test}"
export WINEDLLOVERRIDES="mscoree,mshtml=${CEC_DLLOVERRIDES:+;$CEC_DLLOVERRIDES}"
export WINEDEBUG="${CEC_WINEDEBUG:--all}"
WINE="${CEC_WINE:-wine}"   # system wine-staging 11.22 by default
WINESERVER="$(dirname "$(command -v "$WINE")")/wineserver"; [[ -x "$WINESERVER" ]] || WINESERVER=wineserver
GAME_WIN='Z:'"$(printf '%s' "$ROOT/game/working/comandos.exe" | sed 's#/#\\#g')"
mkdir -p "$ROOT/logs"
if [[ ! -d "$WINEPREFIX/drive_c/windows/syswow64" ]]; then
  echo "Test prefix missing; creating it at $WINEPREFIX" >&2
  "$WINE" wineboot -i && "$WINESERVER" -w
  DIRINS='Z:'"$(printf '%s' "$ROOT/game/working/" | sed 's#/#\\#g')"
  "$WINE" reg add 'HKLM\Software\Pyro\Commandos\1.0' /v DirIns /t REG_SZ /d "$DIRINS" /f /reg:32
  "$WINE" reg add 'HKLM\Software\Pyro\Commandos\1.0' /v Type /t REG_DWORD /d 3 /f /reg:32
fi
# Private test display (Xephyr :73, tools/scripts/test_display.sh): refuse to start if it is not running, and hide
# the Wayland socket, so Wine can never fall back to the user's own desktop when the nested X server is gone.
if [[ "${DISPLAY:-}" == ":73" ]]; then
  [[ -S /tmp/.X11-unix/X73 ]] || { echo "private test display :73 is not running (tools/scripts/test_display.sh start)" >&2; exit 1; }
  unset WAYLAND_DISPLAY
fi
cd "$ROOT/game/working"
LOG="$ROOT/logs/run_$(date +%Y%m%d_%H%M%S).log"
if [[ "${1:-}" == "--native" ]]; then
  exec "$WINE" "$GAME_WIN" >"$LOG" 2>&1
else
  exec "$WINE" explorer /desktop=CEC,1024x768 "$GAME_WIN" >"$LOG" 2>&1
fi
