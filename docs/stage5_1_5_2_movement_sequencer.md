# Stage 5.1–5.2: movement arrival detection and the move-and-perform sequencer

Status:
- **Approved 2026-12-18** after the user's manual validation (3/3; D88). Committed on `stage-5.1`, local tags `stage-5.1-complete` and `stage-5.2-complete` (D89). Authorisation of 2026-12-18; D82–D87.
- Branch `stage-5.1`, based on `stage-4.6-complete` (`893941d`).
- Exe SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`.

Names of functions, fields and states are **analyst-assigned** unless they are RTTI class names (`ClassAUGoto`, `ClassAUManejaSegnuelo`) or the game's own strings (`IT_SEGNUELO`, `CUR_HERRAMIENTA`, …). Evidence details: research notes G.13 (static) and F.17 (runtime).

## 1. Summary
- **H-1 is on by default** (`CEC_CURSOR_H1=0` disables it). K1 and the pointer re-evaluation stay default.
- **Stage 5.1: arrival of an ordinary Move order can be detected reliably with the existing DLL architecture.**
  - No new hook or patch is needed.
  - The definition uses only the game's own state:
    1. the arrived flag of the unit's `ClassAUGoto` order is seen at logic step *a*;
    2. the order is seen finished at step *a+1*;
    3. every logic step of the order was observed.
  - Every other ending is classified as not arrived: failed, cancelled, replaced, missed, lost or late.
- **Stage 5.2: a reusable sequencer was implemented**, with an off-by-default experimental decoy proof of concept (`CEC_SEQ_DECOY=1`).
  - The player's Move click is passed on unchanged.
  - The sequencer binds to that click's Move order and waits for a confirmed arrival.
  - It then revalidates and invokes the game's own decoy action (`OnCommand(5, 0x25)`, the path of Q) once, and verifies that a decoy was placed.
  - There is no player-facing control. A registered window message arms the sequencer, for tests and developers only.
- **Stage 5.3 preparation** (investigation only):
  - the original knapsack art for the decoy and the shovel was located in `WARGAME.DIR`, and its RLE image and RGB565 palette format decoded;
  - a cursor architecture is proposed in §9.

## 2. Default changes (§3 of the authorisation)
| Feature | Default | Disable | Log line |
|---|---|---|---|
| H-1 cursor presentation (runtime patch of the call at `0x5EC062`) | **on** (was off in 4.6) | `CEC_CURSOR_H1=0` | `H-1 cursor presentation on (default) …`, then `H-1 installed: …`; at exit `H-1 removed (…): original rel32 … restored and verified` |
| K1 idle knife disarm | on (since 4.6) | `CEC_IDLE_DISARM=0` | unchanged |
| Knife pointer re-evaluation | on (since 4.6) | `CEC_HOVER_REFRESH=0` | unchanged |
| Movement observer log | off | `CEC_MOVE_DIAG=1` enables | `move #n: …` |
| Decoy sequencer experiment | **off** | `CEC_SEQ_DECOY=1` enables | `CEC_SEQ_DECOY=1: move-and-perform sequencer EXPERIMENT …` |

H-1's compatibility checks are unchanged:
- the code bytes around the call;
- the original rel32 and its target;
- removal with verification at window destruction and at DLL detach.

If any check fails, H-1 is not installed and the reason is logged. The statistics line now distinguishes `installed`, `removed` and `not installed`.

## 3. Stage 5.1 findings: the Move order's lifetime

### 3.1 Creation and identity
- A Move is the unit's **`ClassAUGoto`** order (vtable `0x6DD1B4`).
  - Each unit has one such object, **reused for every move**: its address never changes.
  - A new order is recognised by the transition into *phase 2* (`+0x160 = 2`) with *arrived* `+0x164 = 0` and *moving* `+0x28 = 1`.
  - The unit's active order pointer is `unit+0x33C`.
- The observer therefore numbers **instances** (`move #n`), not objects.
  - An instance is bound to the engine, the commando's panel and the unit (mission lifetime).
  - It is also bound to the input the game had applied when it started.
- Replacement by a new click on the same object is detected by four signals:
  - an applied left click;
  - a destination change while moving;
  - a re-issue after the arrived flag;
  - another order object (knife, decoy, …).

### 3.2 Requested vs accepted destination
- **Requested point:** the world point under the game's own cursor (`engine+0xBC` element, `+8/+0xC`).
  - It is valid only when the game's applied pointer (`0x7B7328+0x124`, client − 2) equals the click position. Otherwise it is "unknown".
- **Accepted point:** the order's destination `+0x30/+0x34` at the start, **after the game's own adjustment**:
  - `FUN_00570D60` tests the point;
  - `FUN_00570EA0` replaces a blocked point.
  - Example: a click at (1271.0, 3467.7) on a building edge became (1257.3, 3489.4), 25.7 units away.
- The destination is **overwritten with the unit's position at the stop** (`0x41DC60`). It must be read at the start, not at the end.

### 3.3 Exact verified conditions
Runtime sequence for a successful move (every observed move, F.17):

| Logic step | Order state |
|---|---|
| start | phase 2, arrived 0, moving 1, destination = accepted point |
| a − 1 | path request state `+0xA4` = 2 (complete) |
| **a** | the base step calls the arrival callback: **arrived = 1**, moving 0, destination := unit position (0.2–2.5 units from the accepted point) |
| **a + 1** | the Goto step sees phase 2 + arrived: voice 2, **finished** (phase 0); `unit+0x33C` cleared; the panel returns 4 → 2 in the same step |

The other endings:

| Ending | Game state | Observer outcome |
|---|---|---|
| Unreachable / path failure | path state 0, handle 0; the unit walked ~1.5 s, then flags `0x20` and finished in the same step; **arrived never set** | `failed` |
| Blocked | flag bit 2, finished in the same step, arrived never set (static) | `failed` |
| Right-click cancel (state 4) | finished without arrived, after a right click was applied | `cancelled` |
| New ground click | same object, new destination / new phase-2 start after an applied left click | `replaced` |
| Knife or other order | `unit+0x33C` becomes another object | `replaced` |
| Pause, menu, loading, restart | engine mode ≠ 0, or panel/unit/engine changed | `lost` |
| Death | `unit+0x228 & 0x1000` | `lost` |
| Arrival inside unobserved steps | the logic-step counter advanced by more than one between observations | `missed` |
| Finish first seen later than a+1 | — | `arrived-late` (not confirmed) |

**Arrival** = arrived seen at step *a* **and** the order seen finished at step *a+1* **and** no unobserved step during the instance. As the authorisation requires, the following are never treated as arrival:
- a stationary commando;
- an empty path or path handle;
- the disappearance of the order;
- proximity to the destination.

The sequencer additionally requires the unit to be within 8 units of the accepted destination when the flag was seen. Measured: 0.2–2.5 units.

### 3.4 Observation reliability
- The game runs **at most one logic step per main-loop iteration**, after the Win32 message drain in which the DLL runs (`EngineTick 0x59BF40`).
- `engine+0x60` counts logic steps and is frozen in pause, menus and loading.
- The DLL processes each step value once, at the first message of a drain. If the counter has advanced by more than 1, steps were not observed: the instance is marked and can never be confirmed.
- Results:
  - In all in-game runs on wine-staging 11.22, every logic step of every Move order was observed (§8), except the steps deliberately hidden by the test hook.
  - The hidden steps were detected every time.
  - A window that receives no message during a frame (theoretically possible if no input, timer or paint arrives) would produce a gap. The DLL's own 15 ms context timer (`WM_TIMER`, default on) makes this unlikely, and the gap detection makes it safe.
- Different frame timings: the rule depends on logic-step adjacency, not on time.
  - Paused and resumed walks are handled: lost, and the remaining walk is a new instance.
  - So are double-click runs (shorter step count).
- Wine runners: wine-staging 11.22 and GE-Proton 11-9 (§8). Native Windows: **untested**.

### 3.5 Remaining uncertainty
- The blocked-by-unit ending (flag bit 2) is static only. It was not provoked at runtime because no blocking unit was available safely in mission 1.
  - Its outcome is `failed` either way: the arrived flag is set only by the arrival callback.
- Element approaches (Move onto an object): the destination is the element's position. They were not used by the sequencer (a ground click is required).
- `MSG_FINMOVETO` (8) and `MSG_EMPILAACCIONES` (9) are not traced. They are not needed by the rule.
- Multiplayer: not exercised. The sequencer uses the 4.3 guards, which exclude network games.

## 4. Stage 5.2: the sequencer

### 4.1 Architecture
- Pure logic lives in `mod/src/cec_seq.c/.h`: the tracker `cec_mv_*` and the sequencer `cec_seq_*`. It has no game reads or Windows calls and is unit-tested offline (`test_native`, `sim5` simulator).
- Game reads and the equipment call live in `mod/src/cec_move.c/.h`.
- `cec_main.c` wires them:
  - one observation per logic step at the first message of a drain;
  - the player's input counted as it is passed on unchanged;
  - the action invoked only at the end of a message pass (the context timer `WM_TIMER`), like the 4.3 automatic calls.
- The sequencer core is **item-agnostic**: it knows only an item number.
- The item-specific parts are three functions in `cec_move.c`, called by `seq_perform`/`move_tick` in `cec_main.c`:
  - *check* (`cec_move_decoy_check`: is the item usable now);
  - *perform* (`cec_move_decoy_perform`: invoke the original action once, report whether the game accepted it);
  - *result* (`cec_move_decoy_result`: did the expected state appear).
- Only the decoy implements them. Shovel, trap or explosives would add their own three functions and a dispatch on the item number. The state machine, binding and safety rules stay unchanged.

### 4.2 States and transitions
| State | Entered when | Leaves to | Ends (no action) when |
|---|---|---|---|
| IDLE | — | PENDING on `cec_seq_arm` | — |
| PENDING | armed for the Green Beret: gameplay, panel state 2, no order, item usable (DLL state only; nothing in the game changes) | CLICKED on the player's left button with a known requested point | any other input (right/middle button, key, wheel); a left click with an unknown requested point; commando/mission change; the cancel message |
| CLICKED | the destination click was passed on | MOVING when the game has applied the click, a new Move instance appears within 10 steps with exactly that applied click count, and its accepted destination is within 2 units of the requested point | no order within 10 steps; destination adjusted (> 2 units); any input other than one double-click continuation (same place ±4 px, within the double-click time) |
| MOVING | bound to one tracker instance | CONFIRMED when that instance ends **arrived** and the unit was within 8 units of the destination at the flag | instance failed, cancelled, replaced (a double-click run to the same destination rebinds once), missed, arrived-late or lost; no movement within 40 steps; stationary 20 steps while not arrived; any input |
| CONFIRMED | positive arrival | VERIFY after one invocation | expiry (10 steps); identity change; the unit more than 8 units from the accepted destination; revalidation failed (guards, panel not 2, an order exists, item no longer usable) |
| VERIFY | `OnCommand(5, 0x25)` invoked once (`attempted`, never repeated) | IDLE with success (decoy placed) or failure | no result within 100 steps; the game rejected the action |

- Every end logs `sequencer: ended in state <S>: <reason> - decoy NOT deployed` or `… decoy placed …`.
- There is **no retry** and no automatic right-click or cancel. The player's input is never intercepted, delayed, suppressed or replayed.

### 4.3 Binding to the order
- A sequence binds to the **one instance** started by its click, identified by four things:
  - the tracker instance number;
  - the applied left-click count (which includes the destination click, or both clicks of a double-click);
  - the engine, panel and unit;
  - the accepted destination.
- Because the Goto object is reused, a later order on the same object is a **new instance**. Its outcome is never attributed to the bound one: the binding is to the instance number.

## 5. Experimental decoy mechanism (§6)
- **Enable:** start the game with `CEC_SEQ_DECOY=1`. The startup line says `move-and-perform sequencer EXPERIMENT`.
- **Arm:** send the registered window message `CEC_SEQ_ARM_DECOY` with wParam 1 to the game window. wParam 0 cancels.
  - From the repo: `mod/wine_tool.sh cec_sendkey.exe seq 0 m:CEC_SEQ_ARM_DECOY,1`.
  - There is no key, wheel entry or cursor: this is a developer proof of concept only. No player-facing selection mode exists, so no visible indication is required (§6 last sentence).
- **Disable:** omit `CEC_SEQ_DECOY` (the default). The message is then not even registered and the sequencer code never runs.
- **Prerequisites checked at arming and again before the call:**
  - single-player gameplay (mode 0, `engine+0xF4 == 0`, flag110);
  - the Green Beret's panel (`COMANDO`), panel state 2, no order;
  - slot 0x25 `IT_SEGNUELO` present and DISPONIBLE, ACCION 0x33, BEMPIEZAACTIVA 1, PARAM empty;
  - the on/off slots 0x26/0x27 not DISPONIBLE (no decoy out);
  - the 4.3 internal-call guards (`cec_int_guard`, automatic: focus, empty input queues, no button held, panel unit = `engine+0x64`);
  - code bytes of the decoy action's activate, step and finished functions and its vtable slots, verified at start-up.
- **Call:** `OnCommand 0x5EB370 (ctl, 5, 0x25, 0)`: fastcall-compatible, synchronous, on the game thread, at the end of a message pass.
  - This is the same path as the original Q key and the knapsack click: SelectItemSlot 2→3 → BEMPIEZAACTIVA → ArmSelectedAction (ACCION 0x33) → panel 4.
  - Side effects are the game's own:
    - the panel arms the decoy action;
    - the action turns the commando (phase 4) and drops the decoy (phase 5);
    - slot 0x25 is disabled and the on/off slot enabled;
    - the order finishes and the panel returns to 2.
- **Accepted** iff, right after the call, the unit's order is `ClassAUManejaSegnuelo` (vtable `0x6DD82C`) in phase 4 (drop).
  - Phase 2 would mean picking up a lying decoy. That cannot occur here, because arming requires that no decoy is out.
- **Verified** iff, within 100 steps, slot 0x25 is no longer DISPONIBLE, an on/off slot is, and a not-held decoy entry with a world position exists.
  - Its distances to the destination and to the commando are logged (measured ≈ 21 units beside the commando, as with Q).
- **Never deployed after** (each covered by §8 tests or by the state machine):
  - right-click cancel; a replacement move or a knife order;
  - unreachable or failed movement; a stall (temporary obstruction: 20 steps stationary without arrival ends the sequence);
  - loss of the order or a missed or ambiguous arrival (gap, late finish);
  - pause, menu, restart, load or exit; death; another commando selected;
  - an interface click; the decoy no longer usable; any extra input.
- **Original behaviour preserved:** without `CEC_SEQ_DECOY=1` nothing is registered.
  - With it, nothing happens until the message arms the sequencer.
  - The original Q and knapsack click work as before (tested).

## 6. Safety summary
- No click is intercepted, delayed, suppressed or replayed. The player's Move click is passed on unchanged and executed by the game's own movement and pathfinding.
- The only game call is the original `OnCommand(5, 0x25)`, made once per sequence, after positive arrival and revalidation, under the 4.3 guards. There are no direct game-state writes.
- No new runtime code patch or hook. H-1 is the only patch, as approved.
- Sequences cannot outlive the commando, the panel, the mission (engine) or the window (`WM_NCDESTROY` cancels and logs).

## 7. Files changed (uncommitted)
| File | Change |
|---|---|
| `mod/src/cec_seq.c/.h` | **new**: movement tracker + sequencer (pure logic) |
| `mod/src/cec_move.c/.h` | **new**: game reads (Goto observation, requested point), code verification, decoy check/perform/result |
| `mod/src/cec_main.c` | H-1 default; movement observer and sequencer wiring; arming and test messages; statistics; version `0.5.2-stage5.2-test` |
| `mod/src/cec_h1.c/.h` | installed/removed state for the statistics; log wording (no longer "experiment") |
| `mod/build.sh` | new sources in the DLL and the offline tests |
| `mod/tests/test_native.c` | Stage 5 offline tests (tracker and sequencer, simulator `sim5`) |
| `mod/tests/stage51_move.py` | **new** in-game suite (`observe`, `negative`, `positive`) |
| `mod/tests/stage46_cursor.py` | `h1` mode follows the new default |
| docs | this report; G.13; F.17; D82–D87; toolchain, handover, roadmap, CLAUDE.md |

## 8. Test results
Final build: `winmm.dll` sha256 `27a3651b49ca6e2a…` (133 632 bytes, version `0.5.2-stage5.2-test`).
- Deployed in `game/working/`; a copy is kept as `builds/winmm_stage5.2_test_27a3651b.dll` (git-ignored).
- Logs: `logs/s5final_*` (git-ignored).

### 8.1 Stage 5 suites
| Suite | Result |
|---|---|
| Offline (`mod/run_tests.sh`): `test_native` incl. Stage 5 tracker/sequencer tests, exports | 361/361, 15/15, exports 189/189 |
| `stage51_move.py` (observe + negative + positive), wine-staging 11.22 | **33/33** |
| `stage51_move.py observe positive`, GE-Proton 11-9 (isolated prefix `cec-proton`) | **22/22** |

Coverage:

| Case (§8 of the authorisation) | Observer (5.1) | Sequencer (5.2) |
|---|---|---|
| Successful arrival: short, long (~295 units), run | arrived, 0 steps unobserved | decoy deployed once, after confirmed arrival; held during the whole walk (71 samples) |
| Cancellation (right-click) | cancelled | ended, no call |
| Replacement (new ground click; knife order) | replaced; the new click is a new instance | ended, no call |
| Unreachable destination | failed, flag never seen | ended, no call |
| Temporary stops (pause and resume) | lost; the remainder is a new instance | ended, no call |
| Adjusted destination | requested ≠ accepted reported (25.7 units) | ended in CLICKED, no call |
| Missed arrival (test hook hides 200 steps) | missed | ended, no call |
| Equipment availability | — | arming refused with the decoy out; original Q unchanged |
| Duplicate activation | — | exactly one `OnCommand(5, 0x25)` per sequence; a later Move does nothing |
| Mission lifecycle (restart during the walk) | lost | ended, no call; decoy held after the restart |
| Other commando, interface click while pending | — | ended, no call |

Observation reliability over the whole runs:
- wine-staging: 30 Move orders and 8 238 logic steps observed.
- GE-Proton: 17 orders and 4 470 steps.
- The only unobserved steps were the test hook's (199 per use). No natural gap occurred.

### 8.2 Full regression (final build, H-1 default on)
| Suite | wine-staging 11.22 | GE-Proton 11-9 |
|---|---|---|
| Stage 3 in-game (hot keys; internal no context; context on; context + diagnostics; H-1 off) | 64/64 (1 skipped), 65/65, 65/65, 65/65, 65/65; all quit cleanly | 65/65 (context on) |
| 4.1 target diagnostics | 21/21 (twice) | — |
| 4.2 experiments | 27/28 and 27/28: **harness**, see below | — |
| 4.3 context | 49/49; with the 4.3 timing rule 49/49; perf 3/3 | hover 8/8 |
| 4.4 intent / memory off | 26/26, 2/2 | 10/10 |
| Feature disabled (`CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`) | 2/2 each | — |
| 4.5 K1 / K0 | 19/19, 8/8 | 8/8, 4/4 |
| 4.5 presented cursor vs screen capture | pass (14 agree, 1 disagree rated boundary) | — |
| 4.6 cursor refresh / norefresh / native | 5/5, 3/3, 1/1 | 5/5 |
| H-1 default on: cursor latency | 4/4; automatic n=29 and manual n=16, all 0 ms | 4/4; n=21 and n=12, all 0 ms |
| H-1 off (`CEC_CURSOR_H1=0`): latency baseline | 3/3; automatic median 51.6 ms, manual median 98.6 ms (the original lag); log says off, no patch | — |
| H-1 removal | `H-1 removed … restored and verified` in every H-1 session that quit through the game's menu (5/5); killed test sessions leave nothing (in-memory patch) | likewise |
| DLL WARNING/FATAL | none | none |

**4.2 experiment failures (harness, not mod):**
- Run 1, `VIGI_COM1: game call == stored pick == DLL re-evaluation`: the sentry had moved and the sampled "fresh point" lay outside it. All four picks still agreed (`-`).
  - The same flake occurred in Stage 4.3 and 4.2 regressions.
- Rerun, `running knife order + pistol`: the test message `CEC_TEST_INTERNAL_SELECT,1` was not delivered within the check's 0.3 s. The DLL log has no E3 line for it, so the Wine helper stalled; no call was made.
- Each check passed in the other run. Both experiments run with automatic selection off, and the Stage 5 code is read-only there.

### 8.3 Changed expectations and harness fixes during the stage
- `stage46_cursor.py h1` follows the new default (H-1 expected installed unless `CEC_CURSOR_H1=0`).
- Harness fixes in the new suite (no mod change):
  - walks long enough for mid-walk events;
  - second clicks precomputed;
  - the camera centred **before** arming (its arrow keys correctly end a pending action);
  - the end-line matcher ignoring `bound to move #`;
  - stricter checks that each negative scenario really reached the bound state.
- Mod change from testing: the input that ends a sequence is now logged (`sequencer: ending input: message …`).

### 8.4 Untested
- Native Windows.
- Multiplayer (excluded by the guards).
- A unit physically blocking the path (static: `failed`; the stall rule would end a sequence).
- Death during a sequence (identity rule; covered offline only).
- Save/load during a sequence (covered by the lifecycle rule; restart tested).
- Very low frame rates.

## 8b. Manual validation (user, 2026-12-18)
Session with `CEC_SEQ_DECOY=1 CEC_MOVE_DIAG=1` and the test DLL `27a3651b…` (H-1 default).
- Log preserved as `logs/manual_stage52_20261218_cec_mod.log` (sha256 `f1e2d7a4…`, git-ignored).

| Check | Result | Log evidence |
|---|---|---|
| Normal play (move, knife, pistol) as in 4.6 | PASS | 18 automatic calls, 0 refused; 15 clicks; H-1 installed at 0.048 s, removed and verified at exit; no WARNING/FATAL |
| Decoy proof of concept: walk, then deploy only after arrival | PASS | move #11 bound (0.00 from the requested point); arrival confirmed at step 3312; `OnCommand(5, 0x25)` once; decoy placed by step 3314, 22.2 units from the destination, 20.8 from the commando |
| Right-click during the walk: no decoy | PASS (no deployment) | That arming (349.8 s) had already been ended by a camera key (`WM_KEYDOWN` VK_DOWN, 352.1 s) before the destination click. The right-click then cancelled an ordinary move (#12, `cancelled`). The armed right-click case is covered by the automated suite (§8.1) |

Also observed: two of the three armings were ended by the Down-arrow camera key. This is the conservative any-key rule (§8a), and it is the reason for the camera-key review authorised for Stage 5.3–5.4.
- Movement statistics: 12 orders; 0 logic steps not observed.

## 8a. Limitations
- **Any input ends a pending or running sequence**, including camera-scroll keys, the pause key and the wheel. This is conservative; for 5.3 the camera keys may deserve to be neutral.
- Only ground Move clicks whose destination is not adjusted by the game (within 2 units) are accepted. A click on a building edge is rejected rather than reinterpreted.
- A double-click run is accepted, but only as one continuation at the same place within the system double-click time.
- The decoy is dropped where the game's own action puts it: about 21 units beside the commando, in the first free direction. The sequencer does not choose the spot.
- The proof of concept is armed only by a window message. There is no player-facing control and no pending cursor (Stage 5.3).
- Arrival detection relies on at least one window message per frame. The gap detection makes a missing message safe (no action), not invisible.

## 9. Proposed Stage 5.3 cursor and pending-selection architecture (not implemented)
### 9.1 Requirements carried forward
- Terrain wheel cycles: normal terrain **Move → Decoy**; snow **Move → Shovel → Decoy**.
- Scrolling only previews and selects a *pending* action; it never activates anything.
- Native climbing is untouched.
- A pending action must be visible (§6 of the authorisation) and must not change the game's panel: the panel stays in Move (state 2), so the click remains an ordinary Move click.

### 9.2 Cursor art (addendum: reuse the original knapsack art)
- **Location:**
  - `DATOS\RECURSOS\BMPS\SYSTEM\OPCIONES\SENUELO.WAD` (decoy, `SENUEL.RLE` 73×101 + outline `M_SENUEL.RLE` + palette `P_SENUEL.PAL`);
  - `…\OPCIONES\CAMUFLAR.WAD` (shovel, `PALA.RLE` 81×80 + `M_PALA.RLE` + `P_PALA.PAL`).
  - Both are inside the user's `WARGAME.DIR`.
  - The knapsack loads them per slot with `FUN_005E9FD0` (`"%s%s%s.WAD"`, the slot's item name).
- **Format:**
  - 8-bit palette indices, RLE (`FF k` transparent run, `FE k`/`k` literal runs);
  - header height before width;
  - binary transparency (no alpha).
  - Decoding is confirmed for the cursor and knapsack images.
  - The palette is a 256 × RGB565 entry `P_<item>.PAL` (data right after a 13-byte name field).
  - Rendered with it, the decoy (a wooden radio-like box with a loop antenna) and the shovel (with its camouflage cloth) look correct (scratchpad renders only; nothing extracted is kept in the repo).
  - Open: whether the second literal pixel class is a translucent shadow.
- **Suitability:**
  - The art is 73–101 px; game cursors are 16–44 px (e.g. `CUR_HERRAMIENTA` 29×32, hotspot (0,16)). The art needs a downscale to ~32 px.
  - The outline masks (`M_*`) give clean silhouettes and could serve as a dark outline for contrast on terrain.
- **Composition:** a small arrow pointer (the game's own `C_FLECHA.RLE`, hotspot (0,0)) at the hotspot, with the item art beside it (below right). The click point stays the arrow tip, exactly as for Move.
- **Loading:**
  - At runtime, from the user's installed `WARGAME.DIR`, read-only, via the archive directory (0x2C-byte entries) and the RLE decoder.
  - Nothing extracted is distributed.
  - The same path works for other commandos' items (`OPCIONES\<item>.WAD` names are the slot names), so the scheme extends naturally.
- **Fallback:** if the archive or the entry is missing or different, no pending cursor and no pending mode (the feature stays off).

### 9.3 Integration point (needs approval in 5.3)
- The cursor image is presented by the game's render manager. A custom image needs either:
  - **P-1** (D78): substitute an existing cursor record at the H-1 site, with the record-only setter `0x5EC2A0`. This shows a native image, e.g. `CUR_HERRAMIENTA`, not the knapsack art. It needs no new patch, only use of the approved H-1 site.
  - **P-2:** draw the composed knapsack image. This needs a new draw hook after the game's cursor blit, or a cursor image registered in the game's image registry (`engine+0xCC`, name lookup `FUN_00623F70`). Either is a new runtime modification and **requires separate approval**.
- Recommendation: start 5.3 with P-1 for the logic (pending state, wheel cycle, visible indication with native images), then decide P-2 for the knapsack art.

### 9.4 Pending selection flow (5.3)
1. The wheel over terrain cycles the pending entry: Move ↔ Decoy (snow: Move → Shovel → Decoy). Panel state stays 2; the cursor shows the pending item.
2. The left click is passed on as the ordinary Move.
3. The sequencer of §4 binds, waits for confirmed arrival, revalidates, and invokes the item's original action once.
4. Any other input, a failure, or a lifecycle change ends the pending action. The cursor returns to Move.

The sequencer and its safety rules need no change for this; only the arming source changes.
