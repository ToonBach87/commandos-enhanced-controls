#!/usr/bin/env bash
# Install / remove the proxy in the project's *working copy* of the game only.
#   mod/deploy_test.sh install   copy builds/winmm.dll -> game/working/winmm.dll, and the cec.ini example if there
#                                is no cec.ini yet (an edited cec.ini is never overwritten)
#   mod/deploy_test.sh remove    delete game/working/winmm.dll (+ cec_mod*.log; cec.ini only if unedited)
#   mod/deploy_test.sh status
# It refuses to touch any other directory (never the Heroic install or game/original).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEST="$ROOT/game/working"
[[ -f "$DEST/comandos.exe" ]] || { echo "game/working/comandos.exe missing" >&2; exit 1; }
case "${1:-status}" in
  install)
    cp "$ROOT/builds/winmm.dll" "$DEST/winmm.dll"
    [[ -f "$DEST/cec.ini" ]] || cp "$ROOT/mod/config/cec.ini" "$DEST/cec.ini"
    echo "installed: $DEST/winmm.dll ($(sha256sum "$DEST/winmm.dll" | cut -c1-16)…), cec.ini $(cmp -s "$DEST/cec.ini" "$ROOT/mod/config/cec.ini" && echo '(the example)' || echo '(edited, kept)')";;
  remove)
    rm -f "$DEST/winmm.dll" "$DEST/cec_mod.log" "$DEST/cec_mod.prev.log"
    if cmp -s "$DEST/cec.ini" "$ROOT/mod/config/cec.ini"; then rm -f "$DEST/cec.ini"; fi
    echo "removed proxy and logs from $DEST$([[ -f "$DEST/cec.ini" ]] && echo ' (edited cec.ini kept)')";;
  status)
    if [[ -f "$DEST/winmm.dll" ]]; then echo "proxy present: $(sha256sum "$DEST/winmm.dll")"; else echo "proxy not installed"; fi
    sha256sum "$DEST/comandos.exe";;
  *) echo "usage: $0 install|remove|status" >&2; exit 2;;
esac
