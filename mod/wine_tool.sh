#!/usr/bin/env bash
# Run a CEC test helper (builds/tools/*.exe) inside the game's Wine virtual desktop "CEC" of the
# test prefix, wait for it to finish and print its output. Example:
#   mod/wine_tool.sh cec_sendkey.exe post X
#   mod/wine_tool.sh cec_snap.exe 'Z:\tmp\shot.bmp'
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export WINEPREFIX="$ROOT/prefixes/${CEC_PREFIX:-cec-test}" WINEDEBUG=-all
WINE="${CEC_WINE:-wine}"   # same Wine build as the game (run_test.sh)
# helpers only (environment, not the prefix): if a helper ever crashes, do not start winedbg, which
# would keep the caller's output pipe open and hang the test (seen once in Stage 3)
export WINEDLLOVERRIDES="winedbg.exe=d"
tool="$1"; shift
out="$(mktemp -p "${TMPDIR:-/tmp}" cec_tool.XXXXXX)"
export CEC_TOOL_OUT="Z:$(printf '%s' "$out" | sed 's#/#\\#g')"
# timeout: a Wine launcher that never returns must not hang automated tests (seen once in Stage 3)
timeout 30 "$WINE" explorer /desktop=CEC,1024x768 "$ROOT/builds/tools/$tool" "$@" 2>/dev/null || echo "wine_tool: launcher exited with status $? (timeout=124)" >&2
# the explorer launcher can return before the helper process exists: first wait (max 5 s) until it has started
# or produced output, then until it has finished (max 10 s). A helper that never starts is reported on stderr
# (seen in 4.3.4: one launch in a few hundred was lost; the caller may retry, since nothing was sent)
started=0
for _ in $(seq 1 50); do { pgrep -f "builds/tools/$tool|builds\\\\tools\\\\$tool" >/dev/null || [[ -s "$out" ]]; } && { started=1; break; }; sleep 0.1; done
[[ $started == 1 ]] || echo "wine_tool: helper $tool did not start within 5 s" >&2
for _ in $(seq 1 100); do pgrep -f "builds/tools/$tool|builds\\\\tools\\\\$tool" >/dev/null || break; sleep 0.1; done
sleep 0.2
tr -d '\r' < "$out"; rm -f "$out"
