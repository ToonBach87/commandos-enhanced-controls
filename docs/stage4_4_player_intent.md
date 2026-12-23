# Stage 4.4: player intent, contextual transitions and cursor consistency (Green Beret)

Status: **approved as a development milestone (D62, 2026-12-18)** after the user's manual validation: 36 passed, 0 failed, 0 skipped, 1 untested (§13). Tag `stage-4.4-complete`.

- Supported exe: `comandos.exe` SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` only.
- Base: Stage 4.3 (D55, tag `stage-4.3-complete`, commit `4f0856e`; approved DLL kept read-only as `builds/approved/winmm_stage4.3_5e7555b1.dll`).
- Static evidence: `research/reverse_engineering/G_frame_selection_cursor.md` G.10. Runtime evidence: `F_runtime_validation.md` F.13, F.14.
- Names of game functions and fields are analyst-assigned unless they are RTTI names.
- Restrictions kept: Option E only (the approved guarded `OnCommand 0x5EB370` / `Deselect 0x5DFDE0`). No exe change, no code patches or hooks, no direct game-state writes, no synthetic right-clicks, no automatic cancellation or disarming, clicks never intercepted, delayed, suppressed or replayed, Green Beret and single player only.

## 1. What changed for the player

| Situation | Stage 4.3 | Stage 4.4 |
|---|---|---|
| Pointer moved quickly from a soldier onto terrain | the knife stayed until the pointer rested, then ~1 frame more (the user's failed check) | Move is selected one game frame after the pointer leaves the silhouette, even while the pointer keeps moving; for normal-speed moves the arrow is already shown when the pointer arrives |
| Terrain onto a soldier | knife one frame after the pointer reaches him | unchanged (one frame) |
| Wheel choice on a soldier (e.g. Pistol), pointer briefly leaves him, comes back | the choice was lost: knife again | **the choice is restored for that soldier** |
| Another soldier after that | knife | knife (the pistol is remembered only for the soldier it was chosen on) |
| Terrain after a wheel choice on a soldier | Move | Move (an attack item is never kept over terrain to preserve a choice) |
| Keys, knapsack, wheel over terrain, right-click | player's choice kept / right-click respected | unchanged; a right-click on a soldier also forgets his remembered choice |

Hovering and scrolling still never execute, cancel, redirect or interrupt anything.

## 2. Cursor-delay investigation (§3)

Full measurements: F.13. Instruments:
- `CEC_TIMING_DIAG=1`: read-only `tm:` lines on one wall clock (moves, buttons, frame boundaries, target changes, decisions, cursor-record changes);
- a 100 fps capture of the private display without the X pointer, classified against reference patches (`mod/tests/stage44_timing.py`).

### 2.1 The transition, stage by stage (enemy → terrain)

| Step | Where it happens | Stage 4.3 | Stage 4.4 |
|---|---|---|---|
| Physical movement | Windows messages; Wine delivers them in one batch per message pass | — | — |
| Game applies the pointer position | end of the frame (input queue) | next frame | next frame |
| New target context detected | DLL, end of the next message pass | only once the pointer rested (+1 frame) | **next pass, while the pointer still moves** |
| Contextual decision + internal selection change | same moment (≈ 0.3 ms) | rest + ~47 ms | crossing + 51–58 ms |
| Cursor record update | the game's cursor resolution in that frame | +1 frame | +1 frame |
| Cursor shape on screen | the game draws the shape one frame after the record | +1 frame | +1 frame |
| Click processing | the click executes the panel selection when the game applies its input queue | — | — |

**The delay had two sources:**
1. **The mod (Stage 4.3): the main source, fixed.** It waited for an empty game input queue, so it decided only after the pointer had rested. In the manual 4.3 log, 93 of 108 automatic changes came 48–51 ms after the *last* pointer move, never during motion.
2. **The game's own pipeline: inherent, unchanged.** About one frame passes from a position to its decision, and the shape is drawn one frame after the cursor record. The original hot keys show the same latency: X → knife on screen 58–111 ms after the frame that applied the key.

### 2.2 Measured (from the frame in which the pointer crossed the soldier's rectangle)

| Rule | Sweep length | Decision | Arrow on screen at the end point |
|---|---|---|---|
| 4.3 | 55 ms | 99–100 ms | 158–201 ms (knife shown there first) |
| 4.3 | 350 ms | 344–347 ms | 404–405 ms: **knife over terrain ~100 ms after arrival** |
| 4.4 | 52–55 ms | 53–54 ms | 104–154 ms (knife there first for one or two frames) |
| 4.4 | 102–148 ms | 53–54 ms | 107–113 ms: arrow already there on arrival |
| 4.4 | 300–348 ms | 51–55 ms | **arrow when the pointer arrives** |

### 2.3 Clicks during the transition
- **Enemy → terrain (4.4):**
  - click within ~20 ms of arrival: the knife's walk to the point, with the knife on screen (the last moves and the click arrive in one batch; the guard keeps the change from happening under a queued click);
  - **50 ms:** Move, but the captured frame still shows the knife (flagged `EARLY`);
  - from 100 ms: Move with the arrow.
  - For comparison, under 4.3 the knife walk executed up to 50 ms after arrival.
- **Terrain → enemy (both rules):** a click 50–150 ms after arrival executes the **knife on the soldier while the arrow is still on screen** (6 of 14 clicks; decision 48–98 ms before the click). From ~150–200 ms the screen agrees.
- One click came 1 ms after an automatic change in the same message pass (`MISMATCH`).
- **Deliberate persistence vs stale state:** every held selection is logged with its reason (wheel choice, player lock, armed choice). None of the measured transitions was held deliberately: the 4.3 delay was the empty-queue rule, not stale state.
- **Conclusion:** the remaining inconsistency is a window of about two renders after any selection change, during which the old shape is still visible. It is not specific to the mod: the original X key followed by a click shows it too. Closing it needs the click-safety mechanism of §7 (approval required).

### 2.4 Diagnostics corrected
- `EARLY` (read-only) now marks a click made before the new shape can have been on screen: input time earlier than the first message of the second frame after the change.
- Against the captured frames it caught every click that saw the old shape, with one conservative boundary case, and missed none.

## 3. Player-intent model (§4) — `mod/src/cec_context.c`, unit-tested

Unchanged from 4.3, and kept:
- **Knife:** the default over a living soldier.
- **Move:** the default over terrain. Exception: an armed weapon makes Move unreachable without a cancel (§8).
- **Keys and knapsack:** the player's choice, never overridden until consumed.
- **Right-click:** respected; it locks automatic selection until the player moves on.
- **Wheel choices:** not overridden while the pointer stays on the target.
- **Hover and scroll:** never act.

New: **target-specific wheel memory.**
- **When it is stored:** a wheel step made on a living soldier, landing on an item other than the soldier's default, is remembered *for that soldier*. Wheeling back to the default forgets it.
- **When it is restored:** when the pointer comes back to that soldier, through the same guarded `OnCommand`. The restored selection is automatic: terrain still gives Move, another soldier still gives the knife.
- **What is not remembered:**
  - a wheel choice over terrain or another class (an explicit choice, kept as the player's until consumed, as in 4.3.4);
  - keys and knapsack choices.
  So a contextual wheel choice is distinct from an explicit manual equipment choice.
- **Nothing is remembered "for every enemy":** the default stays the knife.
- **Scenario from the authorisation**, run in-game (`stage44_intent.py memory/loss`):
  1. hover A: knife;
  2. wheel: pistol;
  3. leave A's silhouette: terrain, Move;
  4. back to A: pistol restored;
  5. soldier B: knife;
  6. camera away and back to A: pistol.

## 4. Hysteresis experiments (§5)

`CEC_GRACE_MS=n` (experiment switch, default 0): after the pointer leaves a living soldier, an automatic change away from his selection waits n ms (re-evaluated every frame); returning in time changes nothing. Results (one session per value, `logs/s44_grace_*`):

| Grace | Leaving a soldier (12 × 10 ms sweep): decision after the crossing | Move on screen at the end point | 3 excursions off the soldier and back (pistol remembered): automatic calls (= cursor changes) for 30 / 60 / 100 / 150 / 250 ms excursions | Click on terrain 50 / 100 / 150 ms after arriving there executes | Calls / grace holds in the session |
|---|---|---|---|---|---|
| **0** | 54–58 ms | 108–112 ms | 4 / 6 / 6 / 4 / 6 (final: pistol every time) | **Move / Move / Move** | 43 / 0 |
| 50 | 104–149 ms | 156–260 ms | 0 / 0 / 6 / 6 / 6 | knife walk / Move / Move | 36 / 35 |
| 100 | 196–199 ms | 253–307 ms | 0 / 0 / 0 / 6 / 6 | knife walk ×3 | 26 / 49 |
| 150 | 244–248 ms | 300–353 ms | 2 / 0 / 0 / 0 / 6 | knife walk ×3 | 22 / 57 |
| 200 | 297–299 ms | 355–406 ms | 3 / 0 / 0 / 0 / 4 (one 30 ms series ended on Move) | knife walk ×2 (one trial skipped) | 27 / 82 |

"Executes" = the item named by the DLL's click line (`will execute=`) at the click; the knife walk is the knife's act-on-point walk to the terrain point.

**Effects on the scenarios of §5:**
- **Rapid enemy/terrain moves:** every grace delays the move to Move by the grace plus up to one frame. Move reaches the screen 50–300 ms later than with 0.
- **Clicks during the grace:** a click on terrain then executes the knife's walk, with the knife on screen. That is exactly the "attack action retained over terrain" the authorisation asks to avoid.
- **Brief silhouette loss:** a grace absorbs excursions shorter than itself (no cursor flicker). With 0, an excursion costs two automatic calls, and with the memory the remembered choice comes back every time (5/5 series ended on the pistol).
- **Overlapping soldiers, moving soldiers under a still pointer, camera scrolling:** these change the target between two soldiers or under a still pointer. The grace applies only when leaving a soldier for something else, so it only delays the undo when a soldier walks out from under the pointer. Nothing improves.
- **Explicit wheel and right-click:** unaffected (the wheel path does not consult the grace; a right-click lock decides before it).
- **Rapid clicking:** see the click column.

**Recommendation: 0 ms (no hysteresis) plus the target memory (D58).**
- The memory gives the intent preservation (the soldier's choice comes back) without delaying any transition and without keeping an attack item over terrain.
- The only cost of 0 is a one-to-two-frame cursor flicker on a brief slip off a silhouette.
- If the user finds that flicker distracting, the smallest alternative is a 50 ms grace. It absorbed excursions up to 60 ms, but delayed Move by ~50–90 ms and executed the knife walk for a click 50 ms after leaving.

## 5. Target identity and lifetime (§6)

- **Identity:** element address + the game's element id (`+0x4`) + kind (vtable class). A new object at a recycled address does not match. Stored values are only compared; a stored address is never dereferenced unless the game's own element list (`*(0x7B72F0)+0x1E0`) still contains it (`cec_elem_present`).
- **Application:** only to the live target under the pointer, i.e. the game's own pick (unfiltered rule, frontmost). A hidden or absent soldier is never selected for, logged or otherwise exposed through the memory.
- **Cleared when:**

| Event | Mechanism |
|---|---|
| target dies | lifetime sweep every second: `FL_MUERTO` (`+0x228 & 0x1000`) |
| target unavailable, removed or replaced | sweep: not in the element list, or id/kind changed |
| selected commando changes | panel unit or `engine+0x64` changed; another panel phase |
| mission restart, save load | new panel object (context reset) and loading/menu mode |
| gameplay ends (menu, loading, videos) | engine mode other than 0 (play) or 4 (pause) |
| player clears the choice | right-click on that soldier; wheel back to the default |

- **Capacity:** 8 entries; the least recently used is replaced.
- **Tests:**
  - unit tests: reuse, capacity, unavailability, every clearing path;
  - in-game: restart, load, commando switch, right-click, and the sweep with a non-existent element and with A's address under another id (test hook `CEC_TEST_MEMORY_BOGUS`, `CEC_TEST_HOOKS=1` only).

## 6. Click safety (§7): full proposal, **not implemented**

### 6.1 The problem (measured, §2.3)
After any selection change made at the end of message pass N, the game resolves the new cursor record in frame N but draws the new shape only in frame N+1. A click made in about the next 100 ms executes the new selection while the old shape is visible.
- Automatic changes: worst in the terrain → enemy direction (Move shown, knife executed on the soldier).
- Rarely, a click in the same pass right after the change (`MISMATCH`).

### 6.2 Safer scheduling instead? (investigated)
- **Already the earliest safe point:** changes are made at the end of the message pass, after the game applied the position and before it resolves the cursor. Any later point (after the render) would need a code hook.
- **Deciding for the newest, not-yet-applied position** would gain one frame (~50 ms). It would not close the two-render window that follows every change, and it needs a predictive target read. Not done.
- **Delaying automatic changes (dwell time):** makes every transition slower, and the window still follows the change. Rejected.
- **Asymmetric deferral** (only automatic *attack* selections wait until the pointer rests) narrows but does not close the window. It is the smallest partial alternative.
- **Conclusion:** without hooks, scheduling cannot make the visible cursor agree with the executed action. A click-time mechanism is needed.

### 6.3 Proposed mechanism CS-1 "visibility rollback"

| Aspect | Design |
|---|---|
| Detection of the window | the corrected `EARLY` rule: the click's input time (`GetMessageTime`) precedes the first message of the second frame after the last automatic change (frame counter `engine+0x34`); plus the same-pass case. Validated against screen captures (§2.4) |
| How the presented cursor is established | from the change history: in the window the old shape is on screen (the selection before the automatic change). The DLL keeps that previous selection (item or Move) with the change |
| Action | at `WM_LBUTTONDOWN`/`WM_LBUTTONDBLCLK`, **before** passing the message on, undo the automatic change with the same guarded original functions (`OnCommand(previous item)` or `Deselect`), then pass the message on **unchanged and immediately**. The game applies the click with the selection that was on screen |
| Intercept / delay / suppress / replay | none. The message is not held, altered, dropped, duplicated or synthesised. **New:** an internal call triggered by a click (4.3 made automatic calls only in `WM_TIMER` with no button waiting). That is why approval is needed |
| Code modification / game-state writes | none / none (the two approved functions only, under the existing guards except "no button waiting") |
| Clicked target and position | unchanged: the click carries its own coordinates; the game picks the target when it applies the click, as always |
| Camera and moving targets | unchanged: the restored item decides only the action type. If the arrow was on screen, the click is Move with the original game's rules even if a soldier is now under it |
| Double-clicks | rollback at the first button-down only; the double-click then runs with the same restored selection |
| Newer inputs | no rollback if any player key, knapsack, wheel or right-click input arrived after the automatic change (the player's input decided the selection) |
| Worst-case latency | none added to the click; one internal call (~10–50 µs) |
| Failure and recovery | if a guard refuses, the click executes the current selection (today's behaviour), logged; the player can always right-click as in the original game. A rollback that the game did not apply is logged as such |
| Residual risk | the shape lag is two renders ± one frame of jitter. At the boundary (~100–150 ms) the click may already have seen the new shape, so a rollback could execute the *old* action with the new shape visible (1 of 8 boundary clicks in the measurements). Mitigation: use the measured rule with no extra margin; validate manually |

**Options for approval:**
- **CS-1a (recommended):** symmetric rollback in an experimental switch (`CEC_CLICK_ROLLBACK=1`, default off), evaluated by the user, then default on.
- **CS-1b:** rollback only when the executed action would be an attack (knife or pistol) while Move was on screen ("never start an attack the player could not see"). Smaller, but leaves enemy → terrain (Move executed under a knife shape).
- **CS-0:** keep the read-only diagnostics (current).

## 7. Armed knife and automatic disarm (§8), investigation only

Static evidence: G.10.2. Runtime: F.14 (`mod/tests/stage44_knife.py`, read-only sampling every 20 ms, `logs/s44_knife_samples.txt`), plus the Stage 3.2 results (F.9).

### 7.1 Order states and how to tell them apart (knife action `+0x160` phase, `+0x168` arrived, `+0x174` target)

| Situation | Evidence | Confidence |
|---|---|---|
| Walking to a ground point | phase 2, arrived 0, path handle `+0x40` ≠ 0 | Confirmed (runtime) |
| Walking to (approaching) a soldier | phase 3, target set, arrived 0 | Confirmed (runtime) |
| Arrived at the ground point | phase 2, **arrived 1**, path handle 0; walk 2.2 s, run (double-click) 0.95 s for the same distance | Confirmed (runtime, 2 cases) |
| Unreachable point | phase 2, arrived **0**, path handle 0, the commando walks towards it and then stands still | Confirmed (runtime, 1 case). Indistinguishable from a temporary stop, so **not** a safe idle signal |
| Waiting / temporarily stationary (blocked, a stop during the walk) | arrived stays 0 | Strongly supported (static: only the arrival callback sets it); not reproduced |
| Attack animation | phase 5 | Confirmed (F.9) |
| Attack completed | phase 5 → **1**, target cleared | Confirmed (F.9) |
| Target died by another cause during the approach | phase 3 → **1** through `FUN_0041ed10` when the target has `FL_MUERTO` | Static only (G.10.2); not reproduced |
| Explicit cancel (2nd right-click in state 4) | phase 0 → the game itself disarms next frame (4 → 2) | Confirmed (F.9, and the sentry scenario here) |

- **Idle states identifiable without movement heuristics:** phase 1, and phase 2 with arrived = 1.
- Lack of movement is never used.
- A knife walk to a point moves at the same speed as a plain Move (2.23 s vs 2.19 s to the same point). The commando does not draw the knife for a point (`MSGA_ARMA_DESENFUNDADA` is sent only for an element). So the knife's act-on-point **is functionally a move**. What differs:
  - the cursor (knife instead of arrow);
  - the knife staying armed afterwards;
  - the click on a soldier then being an attack.

### 7.2 Is there an original function that gives movement intent without cancelling?
- **No.**
  - Movement is only the panel's embedded Goto slot `+0xDC4`.
  - `FUN_005de440` arms it only after `CanInterrupt` + cancel (G.9.3).
  - `OnCommand`/`SelectItemSlot` cannot reach it.
  - The panel has no "movement selected over an armed item" state.
- The nearest original behaviour is the knife's act-on-point walk itself (above).

### 7.3 Options (none enabled)

| Option | What | Functions / state changes | Risks |
|---|---|---|---|
| K0 (current) | keep the original behaviour: over terrain the armed knife stays, a ground click is the knife's walk | — | knife cursor over terrain after a knife order (the 4.3 limitation) |
| K1 | **auto-disarm only a provably idle knife** (phase 1, or phase 2 with arrived = 1), only when the pointer is over terrain, only when nothing is selected over it (state 4), only if the knife was armed by a click made with an **automatic** selection (never one the player chose with X, knapsack or wheel), never in a network game | the panel's own right-click handler `FUN_005dff80` in state 4 (= what the player's right-click does: `CanInterrupt` `+0x28`, cancel `+0x34`: `MSGA_ARMA_ENFUNDADA`, phase 0); the game then disarms (4 → 2) itself. New internal function: code bytes to be verified like the others | a sheathe message and animation the player did not request; a misjudged state would cancel a live order: excluded by the two states above, but the target-died path is static only; the player loses the armed knife for the next click on a soldier (the automatic knife comes back on hover) |
| K2 | as K1 but `FUN_005de440` (cancel + arm the Goto slot) so that Move is armed directly | as K1 plus the Goto slot armed (state 4 with Goto) | Goto armed differs from state 2 (a ground click then re-targets the Goto); less studied |
| K3 | cursor-only (show the arrow over terrain while the knife stays armed) | needs a cursor hook | not allowed (no hooks), and the cursor would then disagree with the action (knife walk) |

**Recommendation:** K0 in 4.4. If the user wants the movement cursor back after knife orders, approve K1 as an experiment switch (default off), and validate it manually first. K2 and K3 are not recommended.

## 8. Performance (§9)

Measured in the intent session (context on, target diagnostics on, 4082 evaluations; DLL statistics line):

| Part | Mean | Max |
|---|---|---|
| whole evaluation per frame | 236 µs | 1092 µs |
| of which the target read | 233 µs | 1091 µs |
| VirtualQuery calls per target read | 149 | — |
| elements scanned per read | 106 | — |

- **Where the time goes:** almost all of it is the target read. Every guarded memory read (`cec_read`) first asks `VirtualQuery` whether the address is readable; under Wine that is a server round trip of ~1.5 µs.
- **Cost:** ~0.5% of a 50 ms frame on average, ~2% at worst. The user reported no performance problems in 4.3, and 4.4 adds one element-list scan per second (the memory sweep).
- **Possible optimisation (not done):** a per-read cache of the last verified memory region. Safe only within one read, because the game thread is inside our window procedure. Expected to remove most `VirtualQuery` calls.
- **Not justified by the measurements:** there is no visible effect, and it touches the safety layer of every read. Kept as an option for when other commandos multiply the reads (Stage 5).

## 9. Switches (environment, read at start)

| Switch | Effect |
|---|---|
| `CEC_CTX_MOTION=0` | Stage 4.3 timing rule (decide only once the pointer rests) |
| `CEC_CTX_MEMORY=0` | no target-specific wheel memory (Stage 4.3 behaviour) |
| `CEC_GRACE_MS=n` | hysteresis experiment, default 0 (off) |
| `CEC_TIMING_DIAG=1` | read-only timing lines (`tm:`) |
| existing | `CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`, `CEC_TARGET_DIAG=1`, `CEC_DEBUG=1`, `CEC_TEST_HOOKS=1` |

## 10. Files changed

- `mod/src/cec_main.c`:
  - the motion rule (decide for the applied position while only moves are pending);
  - memory lifetime (sweep, clearing);
  - the grace experiment;
  - timing diagnostics;
  - the corrected `EARLY` rule;
  - read-cost statistics;
  - test hook `CEC_TEST_MEMORY_BOGUS` (only with `CEC_TEST_HOOKS=1`);
  - version `0.4.4-stage4.4-test`.
- `mod/src/cec_context.c/.h`: target identity, per-target wheel memory, right-click forgetting.
- `mod/src/cec_internal.c/.h`: the guard accepts "only pointer moves pending" for automatic calls.
- `mod/src/cec_target.c/.h`: `cec_elem_present` (element still in the game's list with the same id/kind; dead flag).
- `mod/src/cec_game.c/.h`: `VirtualQuery` call counter.
- `mod/tests/test_native.c`: memory and identity unit tests (243 checks in all).
- New tests:
  - `mod/tests/stage44_intent.py`: memory, loss, right-click, keys, commando, sweep, restart/load, memory off;
  - `mod/tests/stage44_timing.py`: screen-capture timing, clicks, hysteresis;
  - `mod/tests/stage44_knife.py`: knife order-state sampling.
- Docs:
  - this report; `docs/decisions.md` D56–D61;
  - `research/reverse_engineering/F_runtime_validation.md` F.13–F.14 and `G_frame_selection_cursor.md` G.10;
  - `docs/roadmap.md`, `docs/handover.md`, `docs/toolchain.md`, `CLAUDE.md`.

## 11. Automated tests and regression

Build `0.4.4-stage4.4-test`, DLL SHA-256 prefix `a97028ea84b2cd92`.
- Environment: wine-staging 11.22 (`prefixes/cec-test`), private display `:73`.
- Regression script: scratchpad `regress44.sh s44 all`, failing parts re-run as `s44r`.
- Logs: `logs/s44_*`, `logs/s44r_*` (git-ignored).

| Suite | Result |
|---|---|
| Native unit tests (`test_native`, incl. 28 new memory/identity checks) | 243/243 |
| Forwarding / exports | 15/15; 189/189 exports |
| Stage 3 suite, original hot keys (`CEC_INTERNAL=0`) | 65/65 |
| Stage 3 suite, wheel through the original functions (`CEC_CONTEXT=0`) | 65/65 |
| Stage 3 suite, context on (default) | 65/65 |
| Stage 3 suite, context on + target diagnostics | first run 59/65: the harness could not find the walking patrol for F2 (`aim at None`, Python exception in the test thread; no mod call involved); re-run 64/64 + 1 skipped (a check designed to be skipped on the private display) |
| 4.1 target diagnostics / 4.2 experiments | 21/21 / 28/28 |
| 4.3 context checks (default 4.4 rule) | 49/49 |
| 4.3 context checks with the 4.3 rule (`CEC_CTX_MOTION=0`) | first run 48/49 → test expectation corrected (below), re-run 49/49 |
| 4.4 intent checks | first run 25/26 (the aim missed the walking soldier B, no selection for him) → test made to try the next soldier; re-run 26/26 |
| 4.4 memory off (`CEC_CTX_MEMORY=0`) | 2/2 |
| 4.4 timing measurement | completed (figures in §2; consistent with F.13) |
| Performance (no diagnostics) | first run 2/3: 22 calls for 20 changes, during two harness resends: a stalled helper delivered its move to the soldier late, so the pointer really returned there (one correct extra pair). Re-run 3/3 (20 calls for 20 changes, move → change mean 46 ms, max 97 ms) |
| Feature disabled: `CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1` | 2/2 each; the log states each mode |
| GE-Proton 11-9 (isolated `prefixes/cec-proton`, `WINEDLLOVERRIDES=winmm=n,b`) | exe SUPPORTED, internal functions code-verified; context hover 8/8; 4.4 memory 10/10; Stage 3 suite first run 64/65, re-run 65/65 |
| Knife order sampling | §7.1 |
| Exe hashes (original, working, Heroic) | all `349fab97…0dd7`; no mod files in the Heroic installation |

**Test changes:**
- **`stage43_context.py` (click timing):** the ≥150 ms check now requires the knife to execute on the soldier from 150 ms, and a `consistent` rating from 200 ms.
  - This follows from D59: with the 4.3 timing rule the change comes one frame later, so the corrected `EARLY` correctly flags a click 150 ms after the hover.
- **`stage44_intent.py`:** B tries the next walking soldier when the aim misses; it still fails if none is reached, or if a reached soldier gets anything other than the knife.

**One-off Proton observation (first run):**
- During the knife approach to the walking patrol (F2), the Green Beret did not move for the 1 s the check watched.
- The order was intact the whole time: state 5, knife action phase 3, same target, no mod call.
- It passed on the re-run. It is an example of the "temporarily stationary" approach state (§7.1): lack of movement did not mean the order had finished.

### 11.1 Final regression on the approved build (2026-12-18, after the manual validation)
Same DLL (`a97028ea…`), whole regression run once more (`regress44.sh s44f all`, logs `logs/s44f_*`). Two failures, each investigated from its logs, not re-run until it passed.

| Suite | Result |
|---|---|
| Native unit tests / forwarding / exports | 243/243 / 15/15 / 189 of 189 |
| Stage 3 suite: original hot keys / original functions without context / context on / context + diagnostics | 65/65 each |
| 4.1 target diagnostics / 4.2 experiments | 21/21 / 28/28 |
| 4.3 context checks (default 4.4 rule) | 49/49 |
| 4.4 intent / memory off | 26/26 / 2/2 |
| 4.3 context checks with the 4.3 rule (`CEC_CTX_MOTION=0`, not the default) | **48/49** (failure A) |
| 4.4 timing measurement | completed |
| Performance (no diagnostics) | **2/3** (failure B) |
| Feature disabled (`CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`) | 2/2 each |
| GE-Proton 11-9: Stage 3 suite / context hover / 4.4 memory | 65/65 / 8/8 / 10/10 |

**Failure A (4.3-rule mode, click 200 ms after the hover):**
- What happened:
  - no automatic change before the click;
  - the click line showed the ground cursor (`CUR_ARROW`, mask `0x4`) 200 ms (4 frames) after the pointer reached the aim point;
  - the click created no order.
- The game resolves the mask itself. Mask `0x4` four frames after the move means **the game did not see the sentry under the pointer either**. The DLL rated the click `consistent` and made no call, so the DLL and the game agreed.
- In the same run, the state-2 clicks at 0–40 ms also created no order. In every later repetition they started the original Goto. The aim point was therefore not on the sentry's sprite in that run (the sentry turns, and his sprite changes with his facing).
- Classified as **harness aim, Hypothesis (strongly supported)**. The DLL log of that session was not preserved (the regression script did not copy it; now fixed).
- The section was then reproduced in its own session with full logs (`logs/s44g_rule43_*`), 3 runs × 8 delays:
  - 200 ms: knife executed and rated `consistent` each time;
  - 100/150 ms: `EARLY`, as designed (D59).
- **A second, separate finding from the reproduction:** the very first click of the fresh session (0 ms row) was rated `EARLY` with no automatic change ever made. This is the known diagnostic false positive from the manual log (§13). The 4.4 check compares against an automatic-change time of 0. It does not affect behaviour: no call was made and the click executed the original Goto. It is fixed in 4.5 (an automatic change must have happened).

**Failure B (performance): 24 calls for 20 changes, with 4 harness resends.**
- Each of the 4 extra calls came from a resend:
  - a deselect logged 2–4 ms after a pointer move, followed by the reselect about 45 ms later;
  - that is, a stalled helper's move arrived late and the pointer really visited the ground point.
- The DLL reacted correctly to input that actually arrived. The check now allows at most one extra call per resend made during the measurement (`stage43_context.py`, documented in the test). Calls beyond that still fail.
- The revised check was run once (`logs/s44g_perf*`): 20 calls for 20 changes, 0 resends; pointer move → change mean 46 ms, max 97 ms; 3/3.

**Hashes and files:**
- Exe SHA-256 (original baseline, working copy, Heroic installation) all `349fab97a81f…0dd7`; no mod files in the Heroic installation.
- Tracked and untracked files reviewed: no proprietary assets, generated binaries, private logs or reverse-engineering databases are staged. `logs/`, `builds/`, `game/`, `prefixes/` and `analysis/` are git-ignored.

**Not verified:** native Windows, network games.

## 12. Remaining limitations and decisions requiring approval

**Limitations:**
1. **Cursor-shape window (§2.3, §6):** about two renders after any selection change, a click executes the new selection while the old shape is visible. It is narrowed (the mod no longer waits for the pointer to rest) but not closed. The diagnostics flag it.
2. **Very fast flicks** (< ~50 ms across a soldier and onto terrain) still show the knife for one or two frames at the end point. This is the game's own frame and drawing latency.
3. **Brief silhouette slips** with a remembered choice cause a one-to-two-frame cursor flicker. No hysteresis by default (D58).
4. **Armed knife over terrain:** unchanged (D54); a ground click is the knife's walk.
5. **Unreachable knife walks** cannot be told apart from a temporary stop. The target-died-during-approach path is static only.
6. Network games, other commandos, native Windows: untested or excluded as before.

**Decisions for the user:**
- **A. Click safety:** approve CS-1a (symmetric visibility rollback, experiment switch), CS-1b (attack-only), or keep CS-0 (diagnostics only). §6.
- **B. Armed knife:** keep K0, or approve the K1 experiment (disarm a provably idle knife over terrain). §7.
- **C. Hysteresis:** confirm 0 ms (recommended) or ask for 50 ms. §4.
- **D.** Whether the target memory should also cover other target classes later (e.g. bodies, when the full contextual system is authorised).

## 13. Manual validation checklist (Green Beret, Mission 1)

**Result (user, 2026-12-18): 36 passed, 0 failed, 0 skipped, 1 untested. Approved as a development milestone (D62).**
- **Untested, not a pass:** "After completing attack, knife remains armed until manually cleared (expected K0 behaviour)". It is carried into the Stage 4.5 automated and manual validation.
- **Passed, among others:**
  - normal and rapid enemy → terrain transitions, including the scenario that failed in 4.3;
  - per-soldier memory, with independent choices for several soldiers, and clearing;
  - original keys and knapsack; preservation of ongoing knife orders;
  - rapid transitions followed by clicks, and scrolling followed by a click;
  - the native climbing cursor; other commandos;
  - save/load and restart; ESC menu and Alt-Tab;
  - responsiveness and performance; normal exit.
- The user's checklist had 37 entries (the list below plus their own additions). No additional problems were reported.
- **Manual log:** `logs/manual_stage44_20261218_cec_mod.log` (latest session only, 10.4 min; read-only copy, git-ignored).
  - 0 warnings; 6608 evaluations (mean 196 µs, max 576 µs); 169 automatic calls, none refused.
  - 17 remembered choices restored, for two soldiers (VIGI_COM0, VIGI_COM1). Cleared by right-click 2×, by restart/load 2×, by a commando switch 1×.
  - 92 left clicks: 91 consistent, 0 `MISMATCH`, 1 `EARLY`.
  - Median time from the last pointer move to an automatic change: 1 ms (decisions during motion, D56).
  - **Diagnostic false positive found:** the single `EARLY` was the first click of the session, on the top bar (98,22), before any automatic change had happened ("389920022 ms after an automatic change"). The read-only diagnostic treats "no change yet" as "change not yet drawn". Effect on play: none. Fixed in Stage 4.5; the validated 4.4 DLL is committed unchanged.

Checklist as given to the user:

Install: `mod/deploy_test.sh install` (the 4.4 test DLL is deployed in `game/working/`). Start with `tools/scripts/run_test.sh`. The log is `game/working/cec_mod.log`; please keep it after the session.

Regression of the approved 4.3 behaviour (short):
1. Wheel cycling (knife ↔ pistol, one detent = one step), keys X/G, knapsack: as in 4.3.
2. Pointer on a living soldier → knife; open ground → arrow; friendly commando, hut, truck, barrel, body → nothing automatic; interface/menus → nothing.
3. Player's G, then soldier / ground → stays pistol until a click or right-click.
4. Right-click on a soldier → arrow, not re-selected until you move on.
5. Plain walk, pointer over a soldier → knife while walking; back on ground → arrow; the walk continues.

Cursor transitions (§2, the failed 4.3 check):

6. Quickly move from a soldier onto open ground (a normal, continuous movement): the arrow should appear while the pointer is still moving or as it arrives, without the brief knife you saw in 4.3.
7. Same, then click on the ground at your normal speed: the Green Beret walks (Move). Note whether the cursor you saw matched.
8. Very fast flick-and-click from a soldier onto ground (within about a tenth of a second): you may get the knife's walk to the point (the knife was still shown), or Move while the knife was still shown. Note what you saw and what happened (known window, §6).
9. Quickly onto a soldier and click immediately: note whether the arrow was still shown when the knife attack started (known window, §6; please report how often you notice it).
10. Terrain → soldier at normal speed: the knife appears about as quickly as in 4.3.

Target-specific wheel memory (§3, §5):

11. On sentry A: wheel to pistol. Move off him onto ground → arrow; back onto A → pistol again.
12. Then another soldier B → knife (not the pistol); back to A → pistol.
13. On A with the pistol: briefly slip off his silhouette and back → pistol at the end (the cursor may flicker for a frame).
14. On A: wheel back to the knife; leave and return → knife (forgotten).
15. On A with the pistol remembered: right-click on A → arrow; leave and return → knife (forgotten).
16. Remembered pistol on A, scroll the map away and back → A still restores the pistol.
17. Remembered pistol on A, then: switch to another commando and back / save and load / restart → A gives the knife (memory cleared).
18. Wheel to the pistol on open ground → stays pistol over soldiers and ground until you click (an explicit choice, as in 4.3); it is not remembered for any soldier.
19. Press X (or knapsack) over ground with a pistol remembered for A, then point at A → stays knife (your key wins).
20. Remembered pistol on A, A walks away under a still pointer and another soldier comes under it → no pistol for the other soldier.

Switches:

21. `CEC_CTX_MOTION=0` → the 4.3 timing (knife stays until the pointer rests); `CEC_CTX_MEMORY=0` → no memory (step 11 gives the knife). `CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1` as before.
22. Overall responsiveness and performance: note anything that feels slower than 4.3.

## 14. Recommended Stage 4.5 plan (not started)

Proposed scope for 4.5 (subject to the user's decisions above; nothing is started):
1. **If approved, CS-1 visibility rollback:**
   - behind `CEC_CLICK_ROLLBACK=1`;
   - in-game tests: the timing harness, with clicks at 0–200 ms in both directions; the executed action must match the captured cursor;
   - then a manual evaluation.
2. **If approved, the K1 armed-knife experiment:**
   - disarm only in the provably idle states, using the panel's own right-click handler;
   - tests covering every state of §7.1;
   - also reproduce the target-died-during-approach path at runtime (e.g. a soldier killed by another commando).
3. **Optional, only if measured useful:** the per-read region cache for the target read.
4. **Prepare for Stage 5** (other commandos), without implementing it:
   - list each commando's default contextual actions and the per-target memory classes;
   - this includes the future Green Beret system of `docs/controls_design.md` §5 (body, decoy, shovel, climbing), which needs its own authorisation.
