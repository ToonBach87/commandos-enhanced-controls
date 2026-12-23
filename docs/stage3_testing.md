# Stage 3 testing

## 0. Stage 3.1 corrective pass (2026-12-16)
### 0.1 The user's manual test results for Stage 3 (`0.3.0-stage3`, `feb7c6ee…`)
**24 passed, 5 failed. Stage 3 not approved.** Failed:

| # | Failed check | Cause found (details: `docs/stage3_wheel_cycling.md` §7, F.8) |
|---|---|---|
| F1 | From movement mode, wheel up selects Knife | One physical detent arrived as 1 or 2 notches (KDE `ScrollFactor=1.5`, Wine merging); each notch was a step |
| F2 | From movement mode, wheel down selects Pistol | Same |
| F3 | Scrolling back towards Knife does not cancel the ongoing attack | Nothing was cancelled (the knife action and target persisted); scrolling *towards* the knife did nothing because of the original state-5 rule; so this check could not pass as written |
| F4 | Scrolling immediately after a keyboard shortcut feels responsive | Fixed 150 ms settle delay (150–200 ms measured) |
| F5 | Scrolling immediately after a mouse click feels responsive | Same |

The user's observation, verbatim: "Sometimes after clicking with the knife, then while he walks to where you clicked, if you scroll, it seems to get stuck and not scroll or only scroll occasionally. Also scrolling up selects the gun and not the knife, scrolling down selects the knife."

What the user's `cec_mod.log` showed: wheel deltas of 120, 240, 360 and 720; for successive detents 120, 240, 120. After "knife armed + wheel down → pistol" (state 5), every further wheel event was `skip:no-change` with `eligible=[CUCHILLO:0 PISTOLA:1]`, until a right-click. Every key the mod sent was applied by the game within 49–100 ms. No rejection, no stuck pending, no cancellation.

### 0.2 Stage 3.1 results
| Item | Detail |
|---|---|
| DLL under test | `builds/winmm.dll`, SHA-256 `11db0f2a45281a09…`, version `0.3.1-stage3.1` (reproducible: same hash on rebuild) |
| Environment | wine-staging 11.22, `prefixes/cec-test`; game on the private Xephyr display `:73` (`tools/scripts/test_display.sh`); DLL started with `CEC_TEST_HOOKS=1` |
| Raw evidence | `logs/stage31_*.txt` (git-ignored) |

**Unit tests and simulation** (`builds/test/test_native`): 97/97 (99/99 inside `run_tests.sh`, which adds two exe-hash checks).
- Detent normalisation: same input time, 8 ms window, new detent after 30 ms, reversal, merged 240/360/720, partial deltas, high-resolution 4×30. KDE `ScrollFactor` 1.5 patterns (1,2,1,2,1 notches): one step per detent. First detent from movement mode: up → KNIFE, down → PISTOL, both for 1 and 2 notches.
- Pending resolution: in flight, confirmed, rejected at once, state-5 refusal = rejected, panel changed, timeout.
- Pass-accurate pipeline simulation: immediate application; 3 detents in one pass; G/right-click then wheel; wheel then G; w,w,X,w; G,wheel,X (wheel dropped, never applied late); state 5; right-click recovery; action completion; explicit cancellation; forced rejection and recovery. **New regression cases** for the bug below: G + clock tick + 3 detents in one pass; mouse moves before the wheel in the next pass.

**In-game suite** (`mod/tests/ingame_wheel_test.py`, 65 checks):

| Group | Checks |
|---|---|
| A cycling (posted) | both directions from movement mode, wrap both ways |
| H hardware path (`SendInput`, like a physical wheel) | from movement mode, one detent up as 1, 2, 3 notches → **KNIFE**; down → **PISTOL**; 5 detents up (1,2,1,2,1 notches) → K,P,K,P,K; 3 detents down (2,1,2) → P,K,P |
| B message sizes | one message of 2 or 3 notches = one step; 2 notches at the same instant = one key; half notches; reversal |
| C rapid | 5 detents 15 ms apart → exactly 5 alternating keys; net steps with direction changes; 8 detents; never executes |
| D modifiers | Shift/Ctrl + wheel ignored |
| E sync/ordering | after G / X / knapsack / right-click; races within 20 ms (G→wheel, right-click→wheel, wheel→G, w,w,X,w); **G then 3 fast detents**; **right-click then 3 fast detents** |
| L responsiveness | key→wheel and click→wheel: wheel step at most 1 game frame after the input; wheel alone: handed over in the same message pass |
| F1 knife walk (ground) | wheel down → pistol over the armed knife, action and internal state unchanged, walk continues; wheel up in state 5 → nothing sent, `skip:armed-item-not-selectable`; right-click → knife; wheel → pistol, walk continues; after arrival the wheel follows the game state |
| F2 knife attack on a living enemy (`pat_cond0_0001`) | knife armed against the soldier (internal state 3, target set), walking; wheel down → state 5, action/state/target unchanged; walk continues; wheel up → nothing (as original X); **forced refused selection reported within one pass, no timeout; next wheel step works**; explicit cancellation (2 right-clicks) → movement mode, wheel works |
| F3 plain move | wheel up during the walk → knife over the Goto, walk continues; after arrival knife selected (state 3), wheel → pistol |
| G other | other commando: nothing; reselect works; ESC menu: nothing; DLL log without WARNING; no rejection except the deliberate one |

| Run | Build | Result |
|---|---|---|
| 1st build (frame-counter sync) | `da43151d…` | 64/65: **"G then 3 fast detents" FAILED** → root cause: the 20 Hz frame counter ticks mid-pass (F.8); fixed (queue-based sync) |
| 1, 2 | `11db0f2a…` | 65/65; 64/65 (F2 setup check sampled the game's transitional action state 1 right after the click: test fixed to judge the state just before the wheel) |
| 3 | `11db0f2a…` | 54/58, 7 skipped: the Green Beret was **shot by a patrol** at the far west walk point during F3 (game event, 6 s after the last wheel input; mission-failed sequence followed). Run 4 started from the dead state (invalid). Test now detects this and aborts; walk point moved nearer |
| 5, 6 (fresh mission) | `11db0f2a…` | 58/58 each, 7 F2 checks skipped (patrol outside the view at that moment; test now waits up to 40 s for it) |
| **7** | `11db0f2a…` | **65/65** |

**Responsiveness** (0.3 ms sampler, time and game clock ticks from the player's input taking effect to the wheel step taking effect):

| Sequence | Stage 3 (`feb7c6ee…`, fixed 150 ms window) | Stage 3.1 (`11db0f2a…`) |
|---|---|---|
| key G, then wheel 20 ms later | 198.0, 198.1, 150.3 ms (3–4 frames) | 48.6–50.4 ms, always 1 frame (15 samples) |
| right-click, then wheel 20 ms later | 195.4, 195.1, 195.0, 150.3, 197.4 ms | 44.5–47.3 ms, always 1 frame (15 samples) |
| wheel without preceding input | same pass | same pass (unchanged) |

One frame is the minimum possible: the game applies the player's key or click at the end of the pass in which it arrived; the wheel step is computed from that result and goes into the very next pass.

**Regression** (`mod/run_tests.sh`, game closed): native 99/99, Wine forwarding 15/15, unsupported-exe guard, exports 189/189: **ALL PASSED**. `game/original` and `game/working` `comandos.exe`: both `349fab97…0dd7`. Loader/forwarding code unchanged since the Stage 3 removal test.

### 0.3 Manual retest checklist (Stage 3.1)
`mod/deploy_test.sh status` should show `11db0f2a…`. Start with `tools/scripts/run_test.sh`, select the Green Beret, keep the mouse inside the game window. Your KDE scroll factor (1.5) needs no change.

| # | Check | Expected |
|---|---|---|
| 1 | Nothing selected, one wheel notch **up** (try 5 times, right-click between) | Knife every time |
| 2 | Nothing selected, one notch **down** (5 times) | Pistol every time |
| 3 | Slowly scroll up notch by notch | Knife, Pistol, Knife, Pistol… one change per notch, none skipped |
| 4 | Same downwards, and fast spins both ways | One change per notch when slow; ends on a sensible item when fast; nothing executed |
| 5 | Press G, scroll up immediately | Knife, without a noticeable delay |
| 6 | Right-click, scroll down immediately | Pistol, without a noticeable delay |
| 7 | Knapsack knife click, scroll immediately | Pistol, without a noticeable delay |
| 8 | Knife: left-click a distant soldier; while he walks, scroll down | Pistol cursor; he **keeps walking to the soldier** |
| 9 | Same state, keep scrolling either way | Nothing changes (as the original X: from "pistol over armed knife" only right-click goes back). Not stuck afterwards |
| 10 | Right-click | Back to the armed knife; he still goes for the soldier |
| 11 | Scroll again | Pistol again; walk continues |
| 12 | Let the stab complete (or right-click twice to cancel), then scroll | ~~Normal cycling from the current state~~ **Corrected in Stage 3.2 (§0.4):** after a stab the knife stays armed (original engine rule). With the pistol chosen during the run, the wheel stays on the pistol; one right-click → knife, two → normal pointer and normal cycling |
| 13 | Plain move (nothing selected), scroll up during the walk | Knife selected, he keeps walking; on arrival the knife stays selected |
| 14 | Other commando / ESC menu / Shift or Ctrl + scroll / Alt-Tab away | Nothing happens; works again afterwards |
| 15 | Restart mission, load a save, scroll | Works |
| 16 | Audio, quitting | As before |

If something goes wrong, send `game/working/cec_mod.log`. For more detail, start with `CEC_DEBUG=1 tools/scripts/run_test.sh` (one line per wheel message).


| Item | Detail |
|---|---|
| DLL under test | `builds/winmm.dll`, SHA-256 `feb7c6ee12e20bb7…`, version `0.3.0-stage3` |
| Date | 2026-12-16 |
| Environments | wine-staging 11.22 in `prefixes/cec-test`; GE-Proton11-9's Wine in the isolated `prefixes/cec-proton` (§4) |
| Raw evidence | `logs/stage3_*.txt`, git-ignored |

### 0.4 Stage 3.2 armed-action investigation (2026-12-17)
**Final manual validation accepted by the user (2026-12-17): 25 successful tests and one incorrect test expectation, now explained and corrected. Stage 3 approved (D36).**

Full report: `docs/stage32_armed_action_investigation.md`. Runtime evidence: F.9 in `research/reverse_engineering/F_runtime_validation.md`.

**The user's Stage 3.1 retest:** 25 of 26 passed. The responsiveness and wheel-direction corrections are accepted. Failed: item 12, "Allow the knife attack to finish — normal cycling resumes". The user's observation is quoted verbatim in the report (§1). Session log: `logs/stage32_user_retest_session.log`.

**Cause:** the check's expectation was wrong.
- The knife order never ends by itself: after arrival, after an unreachable target and after a successful stab, the knife stays armed until cancelled.
- With the pistol chosen during the run, the panel stays "pistol over armed knife" (state 5). There the original X, G and both knapsack clicks do nothing; one right-click returns to the knife; a second right-click cancels and disarms.
- Measured identically with original keys, with the wheel, and with the mod disabled (`CEC_DISABLE=1`). An ordinary move does clear on arrival (5 → 3, pistol kept).
- No mod defect; the DLL is unchanged.

**Regression after the Stage 3.2 test-tool change** (`cec_sendkey` `seq` token `d:x,y`; DLL `11db0f2a…` unchanged):

| Suite | Result | Log |
|---|---|---|
| `mod/run_tests.sh` (native logic, forwarding, exports) | ALL PASSED | `logs/stage32_run_tests.txt` |
| In-game suite (`mod/tests/ingame_session.py`, Xephyr `:73`) | 65/65 in-game checks passed; game quit through its own menu; clean DLL shutdown | `logs/stage32_ingame_regression.txt` |
| **Final pre-commit regression (Stage 3 approval, 2026-12-17)**: `mod/run_tests.sh` + in-game suite | ALL PASSED; 65/65 + clean quit and shutdown. Exe `349fab97…0dd7` (original = working), DLL `11db0f2a45281a09…` (built = deployed) | `logs/stage3_final_run_tests.txt`, `logs/stage3_final_ingame.txt` |

## 1. Stage 3 (`0.3.0`) record below. Unit tests (`mod/run_tests.sh` → `builds/test/test_native`): 57/57
- **Generic cycle `cec_cycle`:**
  - lists of 0, 1, 2, 3 and 5 entries;
  - forward and backward, with wrap-around in both directions;
  - entry from movement mode at the first (up) or last (down) entry;
  - unavailable entries skipped both ways, including at the ends;
  - single entry already selected → nothing; whole turns → nothing; multi-step and huge step counts.
- **Planning against game state (Green Beret):**
  - from movement mode: up → knife, down → pistol;
  - wrap from the knife and from the pistol, either direction;
  - after an original G, wheel up → knife;
  - an item outside the list (decoy) is treated as movement mode;
  - knife unavailable; only the pistol available and selected; nothing available; items missing.
- **Armed states:**
  - knife armed → pistol;
  - pistol over an armed knife (state 5) → nothing;
  - plain move armed → like movement mode;
  - pistol armed → knife.
- **Pending (in-flight) key** treated as the current selection.
- **Gates:** other commandos, no panel, menu, panel state, unit flags 0x10 and 0x8.
- **Registry:** the Green Beret's list is [X knife, G pistol].
- **Retained from Stage 2:** SHA-256 vectors, supported/unsupported exe hash, wheel-delta accumulation.

## 2. In-game tests (`mod/tests/ingame_wheel_test.py`, 46 checks)
| Group | Checks |
|---|---|
| A cycling | movement + up → knife; knife + up → pistol; pistol + up → knife (wrap); knife + down → pistol (wrap); pistol + down → knife; movement + down → pistol |
| B notches | one message of 3 notches → 3 steps; 2 notches = full turn, nothing sent; half notch waits; second half completes; direction reversal drops the partial remainder |
| C rapid | 5 notches 15 ms apart → odd steps, **exactly one key per notch, no duplicates**; burst with direction changes → net steps; 8-notch burst → unchanged; scrolling never arms or executes |
| D modifiers | Shift + wheel and Ctrl + wheel ignored |
| E sync | after original G / X / knapsack clicks / right-click the next wheel step starts from the game's state. **Races within 20 ms:** G→wheel, right-click→wheel, wheel→G, wheel,wheel,X,wheel |
| F armed | knife armed by a click while walking: wheel down → pistol over it (state 5), action object and internal state unchanged, walk continues; state 5 + wheel up → nothing; right-click → armed knife; wheel up → pistol; plain move: wheel up → knife (state 5), walk continues, after arrival knife selected (state 3) |
| G other | Marine selected: wheel does nothing; back to the Green Beret works; ESC menu: nothing sent, selection unchanged; menu closes back to gameplay; DLL log without WARNING |

Results with the final DLL:

| Run | Result |
|---|---|
| Fresh session (camera stable) | 46/46 (`logs/stage3_ingame_run5.txt`) |
| After **mission restart** through the game menu | 46/46 (`logs/stage3_ingame_final_after_restart.txt`) |
| After **loading a save** through the game menu | 46/46 (`logs/stage3_ingame_final_after_load.txt`) |
| End-to-end `mod/tests/ingame_session.py`: launch → menus → mission → all checks → quit via menu → clean exit | 41/41 + 6 walk checks skipped (pointer outside the window); quit and clean shutdown PASS (`logs/stage3_session_final.txt`) |
| Real pointer outside the window | 41/41 + 6 skipped (`logs/stage3_ingame_pointer_outside.txt`) |

- **Expected changes vs Stage 2** (header of `ingame_wheel_test.py`): "repeated up/down keeps the item" became cycling with wrap; "rapid alternation ends on the last direction" became "ends on the net number of steps".
- **Bug found and fixed by the tests:** with *posted* hot keys, a batch "wheel, wheel, X, wheel" applied the mod's key after the player's X (45/46, two runs). Hot keys now go straight to the game's window procedure, and the check passes in every run since.
- **Walk checks and the pointer:**
  - The game edge-scrolls from the *real* pointer. When the host pointer sits outside the game window (here: on another monitor), the camera drifts and screen click targets stop being walkable.
  - The test checks the pointer first and **skips** the six walk checks in that case, with the reason printed. It does not count them as passes.
  - With a stable camera they pass (three runs above).
  - The armed-knife selection rules are still checked without a walk.

## 3. Regression (Stage 2 suites, final DLL)
| Suite | Result |
|---|---|
| `mod/run_tests.sh`: native 57/57, Wine forwarding 15/15 (timeGetTime, timers, waveOut Miles path, MCI, ordinal 2 PlaySound), unsupported-exe guard, export table 189/189 | **ALL PASSED** |
| Reproducible build | same hash on rebuild (`feb7c6ee…`) |
| Removal: `mod/deploy_test.sh remove` → builtin `WINMM.dll`, no `cec_mod.log`, game runs | pass |
| Executable hashes: `game/original` and `game/working` `comandos.exe` | both `349fab97…0dd7` |

## 4. Compatibility: GE-Proton11-9 (the runner Heroic uses for this game)
**Method.** GE-Proton11-9's own Wine build (`files/bin/wine`, "wine-11.0 (Staging)") was used in a new isolated prefix `prefixes/cec-proton` (git-ignored; Heroic's prefix untouched):
- Proton's library environment was reproduced: `LD_LIBRARY_PATH` set to its libraries, and its `vkd3d` DLLs copied into the isolated prefix, as the `proton` script does.
- The game ran in a 1024×768 virtual desktop.

The `proton` launcher script itself (Steam runtime, DXVK/d7vk setup, protonfixes) was not run. It sets no `winmm` override; there is no protonfix for this GOG game; Heroic's game config has no environment overrides.

| Result | Evidence |
|---|---|
| **Default load order: the proxy is NOT loaded.** Wine reports the game-folder `WINMM.dll` as `builtin`; no `cec_mod.log` is written; the game runs unmodified | `+loaddll`; differs from wine-staging 11.22, which loads it as `native` |
| With **`WINEDLLOVERRIDES="winmm=n,b"`** (this game's process only): proxy loads `native`, the system winmm is loaded behind it, exe SUPPORTED, subclass OK | `+loaddll`, `cec_mod.log` |
| Full end-to-end session under GE-Proton's Wine | 41/41 in-game checks + 6 walk checks skipped (pointer at the window corner); quit via menu, clean shutdown; no page faults; no DLL warnings (`logs/stage3_geproton_session.txt`) |

**Consequence for Heroic users (not applied; Heroic config is off limits):** the game needs the environment variable `WINEDLLOVERRIDES=winmm=n,b`, set in Heroic → game settings → Advanced → Environment variables. This is to be documented in the install guide of a release.

**Windows:** untested (no Windows environment available). No Windows compatibility is claimed.

## 5. Manual gameplay checklist for Stage 3 (superseded by §0.3)
`mod/deploy_test.sh status` should show `feb7c6ee…`. Start with `tools/scripts/run_test.sh`, select the Green Beret, and **keep the mouse inside the game window**.

| # | Check | Expected |
|---|---|---|
| 1 | Nothing selected, wheel **up** | Knife (knife cursor) |
| 2 | Wheel up again, and again | Pistol, then Knife again (wraps) |
| 3 | Wheel **down** repeatedly | Pistol ↔ Knife the other way round |
| 4 | Right-click, then wheel **down** | Pistol (last action) |
| 5 | Press G, then wheel up | Knife (follows your key) |
| 6 | Click the knife in the knapsack, then wheel down | Pistol |
| 7 | Spin the wheel fast in both directions | Ends on a sensible item; no flicker of a third state; nothing executed |
| 8 | Press G and scroll immediately at the same time | Result follows the order you did them in |
| 9 | Knife selected, click a far point: he walks; wheel down while he walks | Pistol cursor; **he keeps walking**; nothing is cancelled |
| 10 | Same state, wheel up | Nothing (original X does nothing here either); right-click returns to the knife |
| 11 | Click a point with nothing selected (he walks), wheel up | Knife selected, he keeps walking; on arrival the knife stays selected |
| 12 | Knife/pistol: attack an enemy normally with a left-click | Works as before |
| 13 | Select another commando, scroll | Nothing happens |
| 14 | Restart mission, load a save, scroll | Works |
| 15 | ESC menu, scroll | Nothing |
| 16 | Shift/Ctrl + scroll | Nothing |
| 17 | Alt-Tab away, scroll in another window, come back | No effect while away; works after |
| 18 | Audio, quitting the game | As before |
| 19 | **Decision (§4 of `docs/stage3_wheel_cycling.md`):** in check 10, should wheel-up go back to the armed knife (option B) or stay as the original game (A)? | Your call |
