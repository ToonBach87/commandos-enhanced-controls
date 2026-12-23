#!/usr/bin/env bash
# Reproducible build of the Commandos Enhanced Controls proxy winmm.dll and its test programs.
# Requires: i686-w64-mingw32-gcc (Fedora: mingw32-gcc), python3, gcc (native tests).
# Outputs (git-ignored): builds/winmm.dll, builds/gen/*, builds/test/*, builds/tools/*
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$ROOT/mod/src"; OUT="$ROOT/builds"; GEN="$OUT/gen"
CC="${CEC_CC:-i686-w64-mingw32-gcc}"
mkdir -p "$GEN" "$OUT/test" "$OUT/tools"

CFLAGS=(-std=gnu11 -O2 -Wall -Wextra -Werror -fno-strict-aliasing -D_WIN32_WINNT=0x0601 -DWINVER=0x0601)
# static libgcc: the DLL depends only on kernel32, user32 and msvcrt (present on every Windows/Wine)
# reproducible: no timestamp, and a fixed preferred image base (ld's automatic base is derived from the output path;
# 0x6B600000 is the base the release builds have always had, so the 0.9.0-beta.1 DLL is byte-identical; D177)
LDFLAGS=(-shared -static-libgcc -s -Wl,--no-insert-timestamp -Wl,--enable-stdcall-fixup -Wl,--nxcompat -Wl,--dynamicbase
         -Wl,--file-alignment,512 -Wl,--subsystem,windows -Wl,--image-base,0x6B600000)

python3 "$SRC/gen_proxy.py" "$SRC/winmm_exports.txt" "$GEN"
"$CC" "${CFLAGS[@]}" -I"$SRC" -o "$OUT/winmm.dll" \
    "$SRC/cec_main.c" "$SRC/proxy.c" "$SRC/cec_log.c" "$SRC/cec_game.c" "$SRC/cec_logic.c" "$SRC/cec_target.c" "$SRC/cec_experiment.c" "$SRC/cec_internal.c" "$SRC/cec_context.c" "$SRC/cec_h1.c" "$SRC/cec_h2.c" "$SRC/cec_art.c" "$SRC/cec_seq.c" "$SRC/cec_move.c" "$SRC/cec_pan.c" "$SRC/cec_cfg.c" "$SRC/sha256.c" \
    "$GEN/winmm_names.c" "$GEN/winmm_stubs.S" "$GEN/winmm.def" "${LDFLAGS[@]}" -luser32 -lkernel32
echo "built $OUT/winmm.dll ($(stat -c %s "$OUT/winmm.dll") bytes) sha256 $(sha256sum "$OUT/winmm.dll" | cut -c1-16)…"

# test programs
"$CC" -std=gnu11 -O1 -Wall -o "$OUT/test/test_forward.exe" "$ROOT/mod/tests/test_forward.c" -lwinmm
cp "$OUT/winmm.dll" "$OUT/test/winmm.dll"
"$CC" -std=gnu11 -O1 -Wall -mwindows -o "$OUT/tools/cec_sendkey.exe" "$ROOT/mod/tools/cec_sendkey.c" -luser32
"$CC" -std=gnu11 -O1 -Wall -mwindows -o "$OUT/tools/cec_snap.exe" "$ROOT/mod/tools/cec_snap.c" -lgdi32 -luser32
gcc -std=gnu11 -O1 -Wall -Wextra -o "$OUT/test/test_native" "$ROOT/mod/tests/test_native.c" "$SRC/sha256.c" "$SRC/cec_logic.c" "$SRC/cec_context.c" "$SRC/cec_seq.c" "$SRC/cec_art.c" "$SRC/cec_pan.c" "$SRC/cec_cfg.c"
gcc -std=gnu11 -O1 -Wall -Wextra -o "$OUT/tools/cec_artpreview" "$ROOT/mod/tools/cec_artpreview.c" "$SRC/cec_art.c"
echo "built test programs in $OUT/test and $OUT/tools"
