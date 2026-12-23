#!/usr/bin/env bash
# Stage 8.2 gameplay validation: start the working copy of the game for one mission on your own desktop and, when the
# game is closed, keep that run's log in its own folder:
#   logs/playthrough/mission<N>_<date>_<time>/  cec_mod.log, cec.ini (as used), run.txt (DLL hash, runner, times)
# Usage:  tools/scripts/play_mission.sh <mission number, e.g. 1, 3 or 13> [--proton]
#   --proton   GE-Proton 11-9 in the prefix cec-proton (default: system wine-staging in cec-test)
# Uses only game/working and the project prefixes (never the Heroic install or prefix). Close the game (Quit) after
# each mission so that every mission gets its own log.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PY="${CEC_PYTHON:-$ROOT/tools/vendor/venv/bin/python}"; [[ -x "$PY" ]] || PY=python3   # project venv if present, else python3
M="${1:-}"; [[ "$M" =~ ^[0-9]+$ ]] || { echo "usage: $0 <mission number> [--proton]" >&2; exit 2; }
W="$ROOT/game/working"
[[ -f "$W/winmm.dll" ]] || { echo "the mod is not installed in game/working (mod/deploy_test.sh install)" >&2; exit 1; }
if pgrep -f 'game.working.comandos.exe' >/dev/null; then echo "a game instance is already running; close it first" >&2; exit 1; fi
if [[ "${DISPLAY:-}" == ":73" ]]; then echo "DISPLAY is the private test display; run this from your own desktop" >&2; exit 1; fi
RUNNER=wine-staging
if [[ "${2:-}" == "--proton" ]]; then
  GE="${CEC_PROTON_FILES:-$HOME/.local/share/Steam/compatibilitytools.d/GE-Proton11-9-x86_64/files}"   # GE-Proton's files/ folder
  export CEC_PREFIX=cec-proton CEC_WINE="$GE/bin/wine" CEC_DLLOVERRIDES="winmm=n,b"
  export LD_LIBRARY_PATH="$GE/lib/x86_64-linux-gnu:$GE/lib/i386-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
  export WINEDLLPATH="$GE/lib/vkd3d:$GE/lib/wine" PATH="$GE/bin:$PATH"
  RUNNER=GE-Proton
fi
case "$M" in
  1) HOW="Main menu: NEW GAME (mission 1 is the first campaign mission; no password).";;
  *) CODE="$("$PY" -I "$ROOT/mod/tests/mission_codes.py" "$M" 2>/dev/null | awk '{print $2}')"
     HOW="Main menu: NEW GAME -> PASSWORD, enter $CODE (mission $M).";;
esac
OUT="$ROOT/logs/playthrough/mission${M}_$(date +%Y%m%d_%H%M%S)"
mkdir -p "$OUT"
START="$(date '+%F %T')"
echo "Mission $M on $RUNNER. $HOW"
echo "Play normally. When you have finished, quit the game; the log is then saved to:"
echo "  $OUT"
set +e
"$ROOT/tools/scripts/run_test.sh"
set -e
WINEPREFIX="$ROOT/prefixes/${CEC_PREFIX:-cec-test}" "$(dirname "$(command -v "${CEC_WINE:-wine}")")/wineserver" -w 2>/dev/null || true
cp "$W/cec_mod.log" "$OUT/" 2>/dev/null || echo "(no cec_mod.log was written)" >&2
[[ -f "$W/cec.ini" ]] && cp "$W/cec.ini" "$OUT/"
{ echo "mission $M, runner $RUNNER"; echo "started $START, ended $(date '+%F %T')"
  echo "winmm.dll sha256 $(sha256sum "$W/winmm.dll" | cut -d' ' -f1)"; } > "$OUT/run.txt"
echo "Saved: $OUT ($(wc -l < "$OUT/cec_mod.log" 2>/dev/null || echo 0) log lines)"
