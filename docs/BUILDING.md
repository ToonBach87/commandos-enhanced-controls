# Building, testing and extending CEC

CEC is a proxy `winmm.dll`: the game loads it instead of the system `winmm.dll`. CEC forwards every winmm call to the real DLL, verifies the game executable, and adds the control features through the game's own functions. The development platform is Linux; the DLL runs on Windows and under Wine/Proton.

## 1. Requirements
| Purpose | Needed |
|---|---|
| Build the DLL | `i686-w64-mingw32-gcc` (MinGW-w64, 32-bit; Fedora: `mingw32-gcc`), `gcc`, `python3` (standard library only) |
| Offline tests | the above, plus `wine` (the forwarding test runs a small Windows program). Optional: the Python package `pefile` (export-table check) |
| In-game tests | `wine` (developed with wine-staging 11.22; GE-Proton 11-9 also tested), `Xephyr` (a private nested X display, so tests never touch your desktop or mouse), the X libraries `libX11`/`libXtst`, `ffmpeg` (timing tests only) |
| Player guide PDF | Firefox (headless, a throwaway profile) |
| Reverse-engineering helpers | Ghidra (scripts in `tools/ghidra_scripts/`), Python packages `pefile` and `capstone` |

Python: the scripts use `CEC_PYTHON` if set, else `python3` if it exists, else `python3`.

## 2. Your own game copy
The repository contains no game files. Copy your own GOG installation of *Commandos: Behind Enemy Lines*:
- `game/original/`: an untouched copy (read-only reference; the offline tests check the exe hash and the code hashes against it);
- `game/working/`: the copy the tests run and install CEC into.

The supported `comandos.exe` has SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` (`research/findings/game_file_manifest.sha256` lists every file of that installation). Both folders are git-ignored; never commit game files, game code bytes or artwork.

## 3. Build and offline tests
```sh
mod/build.sh          # builds/winmm.dll and the native test programs
mod/run_tests.sh      # unit tests, forwarding and unsupported-exe tests under Wine, config and document checks
```
`run_tests.sh` creates the Wine prefix `prefixes/cec-test` on first use. Without `game/original/comandos.exe` the exe and code-hash checks are skipped (it says so). Close any test game first: the script waits for the Wine server.

The build is deterministic (`--no-insert-timestamp`): the same sources and compiler give the same DLL hash. Release DLLs are published with their SHA-256 and compiler version.

## 4. Running the game with CEC
```sh
mod/deploy_test.sh install     # copies builds/winmm.dll (and cec.ini if none) into game/working only
tools/scripts/run_test.sh      # starts game/working in a Wine virtual desktop, prefix prefixes/cec-test
mod/deploy_test.sh remove
```
Another Wine build: `CEC_WINE=<path to wine> CEC_PREFIX=<name>` (GE-Proton also needs `CEC_DLLOVERRIDES=winmm=n,b`). The DLL writes `game/working/cec_mod.log`.

Settings come from environment variables `CEC_<NAME>` first, then `cec.ini` beside the DLL, then the built-in default (`mod/src/cec_cfg.c` lists them; `mod/config/cec.ini` documents them). Diagnostics such as `CEC_TARGET_DIAG=1`, `CEC_MOVE_DIAG=1` and `CEC_DEBUG=1` add detail to the log; `CEC_TEST_HOOKS=1` enables test-only switches.

## 5. Automated in-game tests
The in-game suites drive the real game under Wine on a private display:
```sh
tools/scripts/test_display.sh start                                   # Xephyr on :73
DISPLAY=:73 CEC_TEST_HOOKS=1 CEC_TARGET_DIAG=1 CEC_MOVE_DIAG=1 python3 -I mod/tests/ingame_session.py --stay [--mission N]
DISPLAY=:73 python3 -I mod/tests/stage7_pan.py basic moving            # then any suite and its groups
```
- `ingame_session.py` starts the game, enters a mission (by the game's own password menu) and leaves it running.
- Each feature has a suite (`mod/tests/stage*.py`; the header of each file says which session and mission it needs). They read game state through `tools/scripts/cec_state.py` (read-only) and send input with `mod/tools/cec_sendkey` (inside Wine) or real X input (`mod/tests/xtest.py`).
- `mod/tests/stage81_config.py` starts the game repeatedly with different `cec.ini` files and environment variables and judges the startup log.
- Only one game instance at a time; stop it before `mod/run_tests.sh`.

## 6. How the code is organised
| File | Role |
|---|---|
| `mod/src/proxy.c`, `gen_proxy.py`, `winmm_exports.txt` | the forwarding layer (generated exports) |
| `mod/src/cec_main.c` | start-up, configuration, the window-procedure subclass, the timer, feature wiring |
| `cec_game.c`, `cec_target.c` | read-only game-state access (every read checked) and target detection under the pointer |
| `cec_logic.c`, `cec_context.c` | pure decision logic: action lists, wheel cycling, contextual selection (unit-tested in `test_native.c`) |
| `cec_internal.c` | guarded calls of the game's own selection functions |
| `cec_move.c`, `cec_seq.c` | movement observation and the move-and-perform sequencer |
| `cec_h1.c`, `cec_h2.c`, `cec_art.c` | the two cursor hooks and the equipment cursors (composed at runtime from the game's own art files) |
| `cec_pan.c` | camera panning decisions (pure logic; the raw input and camera calls are in `cec_main.c`) |
| `cec_experiment.c` | Stage 4.2 experiments, disabled by default (test hooks only) |
| `cec_cfg.c` | setting names, key names and their rules |

Every hook site and every game function CEC calls is verified at start-up by the SHA-256 of its code bytes (`cec_code_ok`); on any mismatch the feature stays off. `mod/tests/test_code_hashes.py` checks these hashes against your `game/original/comandos.exe` and that the DLL contains no copy of game code.

Design and behaviour are documented per feature in `docs/` (see `docs/README.md`); the game's internals in `research/reverse_engineering/`.

## 7. Conventions
- **Controls only.** Missions, enemies, combat and balance stay as they are. CEC uses the game's own functions and rules; it does not write gameplay state.
- **No game content in the repository:** no game files, no copied code bytes (use hashes), no extracted artwork, no bulk decompiler output.
- **Reverse-engineering findings** record the exe hash and the addresses, the callers and callees, what was observed versus interpreted, and a confidence label (Confirmed / Strongly supported / Hypothesis / Unknown). Names invented during analysis are marked as such; decompiler output is not source code.
- New behaviour comes with tests: unit tests for pure logic in `test_native.c`, an in-game suite for game behaviour.

## 8. Release package
`tools/scripts/build_release.sh` builds `builds/release/Commandos_Enhanced_Controls_<version>.zip` from a release DLL checked by hash (set `SHA` and `DLL` at the top of the script), `mod/config/cec.ini` and the documents in `release/`. `CEC_REPO_URL=https://github.com/<owner>/<repo>` fills in the project address.
