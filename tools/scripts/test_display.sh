#!/usr/bin/env bash
# Private nested X display for automated in-game tests (Xephyr, from the distribution package
# xorg-x11-server-Xephyr). The game runs inside it with DISPLAY=:73, so test helpers can move that
# display's pointer and take screenshots without touching the user's desktop or real mouse.
# Moving the host mouse across the Xephyr window still moves the nested pointer: tests re-warp it
# and verify the camera before walk checks.
#
#   tools/scripts/test_display.sh start|stop|status|shot <file.png>
#   then: DISPLAY=:73 CEC_TEST_HOOKS=1 tools/vendor/venv/bin/python -I mod/tests/ingame_session.py --stay
set -euo pipefail
D="${CEC_TEST_DISPLAY:-:73}"
PIDF="${XDG_RUNTIME_DIR:-/tmp}/cec_xephyr${D#:}.pid"
case "${1:-status}" in
start)
    if [ -f "$PIDF" ] && kill -0 "$(cat "$PIDF")" 2>/dev/null; then echo "running: $D (pid $(cat "$PIDF"))"; exit 0; fi
    command -v Xephyr >/dev/null || { echo "Xephyr not installed (package xorg-x11-server-Xephyr; ask the user)"; exit 1; }
    Xephyr "$D" -screen 1024x768 -ac -br -noreset -title "CEC test display" >/dev/null 2>&1 &
    echo $! > "$PIDF"; sleep 1
    echo "started: $D (pid $!)";;
stop)
    if [ -f "$PIDF" ]; then kill "$(cat "$PIDF")" 2>/dev/null || true; rm -f "$PIDF"; echo stopped; else echo "not started by this script"; fi;;
status)
    if [ -f "$PIDF" ] && kill -0 "$(cat "$PIDF")" 2>/dev/null; then echo "running: $D (pid $(cat "$PIDF"))"; else echo "not running"; fi;;
shot)
    import -display "$D" -window root -crop 640x480+0+0 "${2:?file.png}" && echo "saved $2";;
*) echo "usage: $0 start|stop|status|shot <file.png>"; exit 2;;
esac
