# Stage 8.1: technical cleanup and release readiness (approved 2026-12-22, D166; tag `stage-8.1-complete`)

- **Current test DLL `0.8.0-stage8.1-test2`**, `builds/winmm_stage8.1_test2_a1bb6e7f.dll` (SHA-256 `a1bb6e7fd6721fee…`), with `cec.ini` (example) deployed in `game/working`. Test1 (`df9212de`, D161–D162) was approved on 2026-12-22, and the release refinements (§1a) followed. Stage 7's approved DLL `e1503137` is kept in `builds/`.
- Decisions D161–D165. Exe SHA-256 `349fab97…` verified in `game/working`, `game/original` and the Heroic install (Stage 7 closure).
- Level 1–2 per area: offline tests plus targeted tests for each change; no full regression (reserved for the release candidate).

## 1. Changes
| # | Finding | Change | Tests |
|---|---|---|---|
| 1 | **Panning cursor depended on the decoy feature.** H-2 was installed only with `CEC_DECOY_CONTEXT` on and at least one equipment cursor composed from the game's art. So `CEC_DECOY_CONTEXT=0`, or unreadable art, silently removed the move-camera cursor. | H-2 is also installed for the move-camera cursor alone: same site, same verification, no item cursors (D161). | `CEC_DECOY_CONTEXT=0`: stage7 `basic cursor credraw` 31/31 on both runners. The 5.3 off sessions (decoy off, H-2 off, missing art, truncated art) all pass: the decoy stays off, and H-2 is present only for the move-camera cursor (or absent with `CEC_CURSOR_H2=0`). |
| 2 | **Panning depended on the contextual selection.** Its tick ran only inside the contextual timer, so `CEC_CONTEXT=0` or `CEC_INTERNAL=0` turned panning off, although its wheel suspension, click hold-back and lifecycle checks do not use the context. | The timer also runs for panning alone; panning is decided by its own settings (D162). | `CEC_CONTEXT=0`: `basic release cursor clicks` 38/38. `CEC_INTERNAL=0` (hot-key wheel): `basic release` 18/18. |
| 3 | Older suites' startup checks accepted only 0.5/0.6 versions: the release-candidate regression would fail on version strings | 5.6, 5.7, 6.1–6.3 and 7 checks accept any later version (test code only) | regex check against 0.5.6 … 0.8.0 |
| 4 | No player documentation; the README still said "Stage 4.3 in progress" | `docs/user_guide.md` (requirements, install/remove, controls, settings, limitations, troubleshooting); README status updated | review |

Default build: stage7 `basic cursor credraw clicks` 41/41; 5.3 decoy 47/47 and the H-2 palette refusal session; offline 589/589, 15/15.

## 1a. Release refinements (test2, approved for implementation 2026-12-22)
| # | Item | Implementation | Tests |
|---|---|---|---|
| D163 | **Optional `cec.ini`** beside the DLL | Read at startup. Precedence: environment `CEC_<NAME>` > `cec.ini` > built-in default; no file needed. `[Settings]` holds the 30 player settings and `[Diagnostics]` the 4 diagnostics; test hooks, experiments and developer tools stay environment-only. Values are trimmed, inline `;`/`#` comments stripped, names and values case-insensitive; on/off values accept 1/0, on/off, true/false, yes/no. Invalid values fall back to the default with a log line. Unknown names and sections are reported. Every value used is logged with its source. Example `mod/config/cec.ini`: everything commented out, self-explanatory (key-name reference, free, refused and cautioned keys, examples), Windows line endings. | `stage81_config.py` (real game start, startup log): no file, the example, values/case/whitespace/typos/diagnostics, environment precedence, invalid and refused values, key conflict, alias, DISABLE. `test_config_example.py`: the example matches the parser. `test_native` `test_cfg`: cleaning, booleans, 22 key names, 10 invalid names, classification. |
| D163 | **Key names and conflicts** | Shared parser for `COMBAT_KEY` and `PAN_KEY`: LCTRL RCTRL CTRL LSHIFT RSHIFT SHIFT LALT RALT ALT SPACE TAB CAPSLOCK, A–Z, 0–9, F1–F12, MOUSE4/MOUSE5 (XBUTTON1/2), or a VK number. Classification from the game's own key handling (G.22.4) and the mod's rules (details below). A refused key falls back to Space / Left Ctrl with the reason; the same key twice makes panning use Left Ctrl (before: panning was switched off). | as above |
| D164 | **Code verification by SHA-256** | The 48 embedded copies of game code (766 bytes in 48 ranges: H-1, H-2, internal calls, K1, group commands, camera setter, movement observer, decoy/shovel/trap/bomb code, sector lookup, experiment E1) are replaced by `cec_code_ok(va, n, sha256)`: same addresses and lengths, same fail-closed use (read failure or any difference = off). Before rewriting, every range was checked against `game/original/comandos.exe` (0 mismatches). The exe SHA-256 check, the static check and the vtable/slot checks are unchanged. | `test_code_hashes.py` (in `run_tests.sh`): each hash = the original exe's range; no 8-byte window of any range ≥ 8 bytes is in the DLL; no byte-compare helper remains. Of the former 48 patterns, only the 6-byte `mov eax,1; ret` occurs in the new DLL: our own compiled code contains that common sequence 4 times. Fail-closed: `CEC_TEST_CODE_MISMATCH=1` (test hook) → every check fails → no hook, no internal call, no panning, no contextual equipment; the game runs. |
| D165 | **`GROUND_EQUIPMENT`** replaces `DECOY_CONTEXT` | The old name stays as an alias; the new name wins whenever it is given (whichever source each comes from). Log, example and guide use the new name. | `stage81_config.py alias` |
| — | Log cap | 20,000 → 100,000 lines (about 15 MB), with a closing notice line, so a full mission fits | — |
| — | Playthrough logs | `tools/scripts/play_mission.sh <N> [--proton]` keeps each run's log, `cec.ini` and DLL hash in `logs/playthrough/mission<N>_<time>/` | syntax check |
| — | Deployment | `mod/deploy_test.sh install` also places the example `cec.ini` if there is none (an edited one is never overwritten); `remove` deletes it only if unedited | used by every test run |

**Key classification (D163):**

| Class | Keys |
|---|---|
| Free | Space, Caps Lock, MOUSE4/MOUSE5, N, V, Y, Z |
| Refused | the game's letters (A B C D E F G H I J K L M O P Q R S T U W X), 1–6, Tab, Shift; Ctrl for the Combat Modifier; Alt for panning; left/right/middle mouse by number |
| Allowed with a caution | Alt for the Combat Modifier (the game's camera-tracking mode takes clicks while Alt is held), F1–F12 and 0/7/8/9 (the game's use is not verified) |

**Test2 results** (DLL `a1bb6e7f`; Level 2: offline, focused configuration and verification cases, representative gameplay on both runners; the full historical regression is for Stage 8.3):

| Area | wine-staging 11.22 | GE-Proton 11-9 |
|---|---|---|
| Offline: native units (incl. `test_cfg`), code hashes, example consistency, forwarding, unsupported-exe guard, exports | 643/643, 49/49, 7/7, 15/15, guard ok | — |
| `stage81_config.py`: no file, example, values, environment precedence, invalid/refused keys, alias, DISABLE, hash verification and fail-closed | 21/21 | 20/20 (no DISABLE case) |
| Stage 7 panning: `basic cursor credraw clicks` (+ `combat` on wine) | 49/49 | 41/41 |
| 5.3 decoy + off sessions (decoy off, H-2 off, missing art, truncated art, palette refusal) | 47/47, all pass | — |
| 5.7 (mission 1), 6.1 (mission 4), 6.4 mission 1 | 31/31, 36/36, 17/17 | 31/31, 36/36, 17/17 |
| 6.4 mission 13 (`combat group deploy zodiac`) | 34/35 | 34/35 |
| Code verification failures in any session log | none | none |

The one failure in 6.4 mission 13 is a test-scenario artefact, not an 8.1 regression. The check is "over the deployed boat, the cursor is the game's own use". It always passed with the full group list. With this shorter list, the Marine starts elsewhere and the Zodiac is placed at [1910, 3605], where the hover shows the arrow. The approved Stage 7 DLL `e1503137` gives the identical result: same point, same failure. To be rechecked with the full list in the Stage 8.3 regression (retained, D166).

**Closure check (D166):** `test_key_fallback` (`test_native`, 650/650). It tries all 65,536 combinations of requested Combat Modifier and pan keys, and the fallbacks never produce a refused or conflicting binding. The DLL is unchanged (rebuilt byte-identical, `a1bb6e7f`).

## 2. Audit results (no change needed)
| Area | Finding |
|---|---|
| **Configuration defaults** | Every player feature is on by default. Diagnostics (`CEC_DEBUG`, `CEC_TARGET_DIAG`, `CEC_MOVE_DIAG`, `CEC_TIMING_DIAG`), experiments (`CEC_GRACE_MS`, `CEC_EXPERIMENT_PICK`), developer tools (`CEC_SEQ_DECOY`) and test hooks (`CEC_TEST_*`, only with `CEC_TEST_HOOKS=1`) are off. Every feature has an off switch. Recommended release defaults = the current defaults. |
| **Unsupported executable** | SHA-256 of `comandos.exe` at start; any other exe → forwarding only (`test_forward` covers it). A static check and per-function code-byte checks follow; H-1, H-2, the camera setter and the internal calls each switch off on a mismatch. |
| **Graceful failure** | Missing art → only the items that need it are not offered; a missing palette match → H-2 refuses at the first draw; no game window → retried. The patches are restored at window destroy and DLL detach. |
| **Logging** | One file `cec_mod.log` beside the DLL (previous run kept as `.prev.log`), hard cap 20,000 lines (raised to 100,000 in test2). Default volume about 1 line/s in active play (mainly state, context and click lines), so the cap allows hours. Writes are synchronous but small. |
| **Performance** | One 15 ms timer for the context/panning, one 100 ms monitor; the hover evaluation measured about 0.2 ms mean (4.1 diagnostics). No measurable effect reported in any test or manual session. |
| **Dependencies** | The DLL imports only `KERNEL32`, `USER32` and `msvcrt` (present on every Windows). The real `winmm.dll` is loaded from the system directory. |
| **Distribution contents** | A release needs only `winmm.dll` plus the guide. Cursor art is read from the player's own `WARGAME.DIR` at runtime; no game art, data or executable is included. `.gitignore` excludes exe/dll/game data/prefixes/databases. |
| **Install / uninstall** | Copy / delete one file (two with `cec.ini`, test2); nothing else on disk is changed except the two log files. Wine: no override needed with wine-staging; Proton needs `WINEDLLOVERRIDES=winmm=n,b`. |
| **TODOs** | None in the sources. |

## 3. Issues for review (not changed)
1. ~~Configuration only through environment variables~~: `cec.ini` (D163, test2).
2. ~~Game code bytes inside the DLL~~: SHA-256 hashes (D164, test2). Two small items remain by necessity: the original 4-byte call displacements H-1 and H-2 write back when they are removed (restoring the game's code needs them), and the 6-byte `mov eax,1; ret` pattern, which is generic machine code (see §1a).
3. **No licence file.** MIT is proposed; pending the user's explicit approval (no LICENSE added).
4. ~~`CEC_DECOY_CONTEXT` is the master switch~~: `GROUND_EQUIPMENT` with the old name as an alias (D165, test2).
5. **Build provenance.** The build uses the system MinGW cross-compiler (`i686-w64-mingw32-gcc`, `mod/build.sh`, no timestamps). A rebuild on this machine gives a byte-identical DLL. A rebuild elsewhere was not tried; for the release candidate, publish the compiler version with the hash.

## 4. Known limitations and validation gaps (retained)
- **Native Windows not tested** (only wine-staging 11.22 and GE-Proton 11-9 on Linux).
- **Not validated:** raw-input panning on other compositors, and network games (features off by design).
- **Panning (Stage 7):**
  - no move-camera cursor in the pointer fallback or without H-2;
  - the move-camera cursor relies on the game recomposing the world view beyond the cursor box (observed, not traced).
- Equipment-specific limits from earlier stages: pliers on W, no contextual dropping or emerging, decoy on/off on I, remote detonation on A, the rifle without a hot key, instantaneous abilities on their keys.
- **Unexplained, non-reproduced test failures:**
  - 5.3 (Stage 7 test2 run): edge scroll without camera motion, and a pending decoy over a commando;
  - Stage 7 pointer mode: one −66 for −48 step;
  - harness failures from 6.5 (Stage 3 F2, perf resends, two GE-Proton harness cases).
- No mission was played start to finish with the complete mod (Stage 8.2).

## 5. Stage 8.2 playthroughs
Instructions, passwords and log handling: `docs/stage8_2_playthroughs.md`. Mission 1: NEW GAME. Mission 3: password **DQIG1**. Mission 13: password **ZLC8K**.

| Mission | Commandos | Exercises |
|---|---|---|
| **1** (first campaign mission, snow) | Green Beret, Marine, Driver | Hover knife/pistol, wheel, decoy and shovel move-and-perform, bodies and the Hand, K1, panning, Combat Modifier, groups |
| **3** | Green Beret, Marine, Sapper, Spy | The Spy's syringe and pistol, the Sapper's grenade and ground equipment (what he carries there), first aid if someone is wounded, Hand pickups, groups of four |
| **13** (water) | Green Beret, Sniper, Marine, Sapper, Driver | The Sniper's rifle, the Marine's Zodiac and harpoon, the Driver's SMG, Group Combat Mode with five, panning across a large map |

Not covered by these three: the remote bomb (mission 6) and the disguised Spy's insignia (missions 9, 11, 12, 17). Both were validated by the automated suites in 6.1–6.3.
