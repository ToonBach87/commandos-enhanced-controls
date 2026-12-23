#!/usr/bin/env bash
# Automated tests (no game window needed):
#  1. native unit tests: SHA-256 vectors, supported-exe hash, decision logic, wheel accumulation
#  2. Wine forwarding test: proxy loads from the app dir, forwards winmm (timer, waveOut, mci, ordinal)
#  3. compatibility guard: in a non-Commandos exe the proxy logs UNSUPPORTED and stays passive
#  4. export table of the proxy matches mod/src/winmm_exports.txt
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PY="${CEC_PYTHON:-$ROOT/tools/vendor/venv/bin/python}"; [[ -x "$PY" ]] || PY=python3   # project venv if present, else python3
OUT="$ROOT/builds"; T="$OUT/test"
export WINEPREFIX="$ROOT/prefixes/cec-test" WINEDEBUG=-all
fail=0
step() { printf '\n== %s\n' "$*"; }

step "native unit tests"
if [[ -f "$ROOT/game/original/comandos.exe" ]]; then "$T/test_native" "$ROOT/game/original/comandos.exe" "$OUT/winmm.dll" || fail=1
else echo "SKIP exe hash checks: put your own GOG comandos.exe in game/original/ to run them"; "$T/test_native" || fail=1; fi

step "code verification hashes (D164): match the original exe, no game code in the DLL"
"$PY" -I "$ROOT/mod/tests/test_code_hashes.py" "$OUT/winmm.dll" | tail -1 || fail=1
"$PY" -I "$ROOT/mod/tests/test_code_hashes.py" "$OUT/winmm.dll" >/dev/null || { echo "FAIL code hashes"; fail=1; }

step "cec.ini example matches the setting names (D163)"
"$PY" -I "$ROOT/mod/tests/test_config_example.py" | tail -1
"$PY" -I "$ROOT/mod/tests/test_config_example.py" >/dev/null || { echo "FAIL cec.ini example"; fail=1; }
"$PY" -I "$ROOT/mod/tests/test_release_docs.py" | tail -1
"$PY" -I "$ROOT/mod/tests/test_release_docs.py" >/dev/null || { echo "FAIL release documents"; fail=1; }

step "Wine forwarding test (default load order, no DLL override)"
rm -f "$T/cec_mod.log"
( cd "$T" && WINEDLLOVERRIDES="" wine test_forward.exe ) 2>&1 | tr -d '\r' || fail=1
wineserver -w
step "compatibility guard (proxy log of the test exe)"
tr -d '\r' < "$T/cec_mod.log" 2>/dev/null || echo "(no cec_mod.log)"
grep -q "UNSUPPORTED: mod disabled, forwarding only" "$T/cec_mod.log" 2>/dev/null \
    && echo "ok   unsupported exe detected, mod disabled" || { echo "FAIL guard"; fail=1; }
grep -q "forwarding: real winmm loaded from" "$T/cec_mod.log" 2>/dev/null \
    && echo "ok   real winmm resolved lazily" || { echo "FAIL real winmm not resolved"; fail=1; }

step "export table matches the original list"
if ! "$PY" -c "import pefile" 2>/dev/null; then echo "SKIP export table check: needs the Python package pefile (pip install pefile)"; else
"$PY" -I - "$OUT/winmm.dll" "$ROOT/mod/src/winmm_exports.txt" <<'EOF' || fail=1
import sys, pefile
pe = pefile.PE(sys.argv[1])
got = {(s.ordinal, s.name.decode() if s.name else '-') for s in pe.DIRECTORY_ENTRY_EXPORT.symbols}
want = set()
for l in open(sys.argv[2]):
    l = l.strip()
    if l and not l.startswith('#'):
        o, n = l.split(); want.add((int(o), n))
imps = sorted({e.dll.decode().lower() for e in pe.DIRECTORY_ENTRY_IMPORT})
print('proxy imports:', ', '.join(imps))
print('exports:', len(got), 'expected:', len(want), 'missing:', sorted(want - got)[:5], 'extra:', sorted(got - want)[:5])
sys.exit(0 if got == want else 1)
EOF
fi
echo
[[ $fail == 0 ]] && echo "ALL AUTOMATED TESTS PASSED" || echo "SOME TESTS FAILED"
exit $fail
