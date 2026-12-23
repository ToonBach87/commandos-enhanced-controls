#!/usr/bin/env bash
# Build the public beta package in builds/release/ (git-ignored), Stage 8.3 (D167 §4):
#   Commandos_Enhanced_Controls_<version>.zip = winmm.dll (checked by hash and version string), cec.ini (mod/config),
#   CEC Player Guide.pdf (release/player_guide.html, rendered by headless Firefox), CEC_Player_Guide.md,
#   RELEASE_NOTES.md, README.txt and LICENSE.txt (Windows line endings). The documents name the project address and
#   the DLL hash themselves (checked by test_release_docs.py against SHA below; D178).
# Contains no game files, art, tools or developer documents.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PY="${CEC_PYTHON:-$ROOT/tools/vendor/venv/bin/python}"; [[ -x "$PY" ]] || PY=python3   # project venv if present, else python3
# the release DLL: 0.9.0-beta.1, approved (D179)
SHA=2e02c73aed0a13f8b88854f86fa6af5b01ce113f17a9d163efb51c413ee812a9
DLL="$ROOT/builds/approved/winmm_0.9.0-beta.1_2e02c73a.dll"
VER="$(sed -n 's/^#define CEC_VERSION "\(.*\)"$/\1/p' "$ROOT/mod/src/cec_main.c")"
OUT="$ROOT/builds/release"
[[ "$(sha256sum "$DLL" | cut -d' ' -f1)" == "$SHA" ]] || { echo "the release DLL does not match its hash" >&2; exit 1; }
grep -aq "$VER" "$DLL" || { echo "the release DLL does not carry version $VER" >&2; exit 1; }
"$PY" -I "$ROOT/mod/tests/test_release_docs.py" >/dev/null || { echo "release documents inconsistent (test_release_docs.py)" >&2; exit 1; }
"$PY" -I "$ROOT/mod/tests/test_config_example.py" >/dev/null || { echo "cec.ini inconsistent (test_config_example.py)" >&2; exit 1; }
mkdir -p "$OUT"
STAGE="$(mktemp -d)"; trap 'rm -rf "$STAGE"' EXIT
crlf() { sed 's/\r$//; s/$/\r/' "$1" > "$2"; }
"$PY" -I "$ROOT/tools/scripts/render_pdf.py" "$ROOT/release/player_guide.html" "$OUT/CEC Player Guide.pdf"
cp "$DLL" "$STAGE/winmm.dll"
cp "$ROOT/mod/config/cec.ini" "$STAGE/cec.ini"
cp "$OUT/CEC Player Guide.pdf" "$STAGE/"
crlf "$ROOT/release/player_guide.md" "$STAGE/CEC_Player_Guide.md"
crlf "$ROOT/release/RELEASE_NOTES.md" "$STAGE/RELEASE_NOTES.md"
crlf "$ROOT/release/README.txt" "$STAGE/README.txt"
crlf "$ROOT/LICENSE" "$STAGE/LICENSE.txt"
! grep -q '{{' "$STAGE"/*.md "$STAGE"/*.txt || { echo "unfilled placeholder in a package document" >&2; exit 1; }
ZIP="$OUT/Commandos_Enhanced_Controls_$VER.zip"
rm -f "$ZIP"
FILES=(winmm.dll cec.ini "CEC Player Guide.pdf" CEC_Player_Guide.md RELEASE_NOTES.md README.txt LICENSE.txt)
(cd "$STAGE" && TZ=UTC touch -t 202612230000 ./* && zip -X -q -9 "$ZIP" "${FILES[@]}")
(cd "$OUT" && sha256sum "$(basename "$ZIP")" > "$(basename "$ZIP").sha256")
echo "built $ZIP"; unzip -l "$ZIP"; cat "$ZIP.sha256"
