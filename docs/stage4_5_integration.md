# Stage 4.5: integration, cursor presentation, experimental idle knife disarm (K1), future architecture

Status: **approved as a development milestone (2026-12-18, D72)** after the user's manual validation (§14). Committed on `stage-4.5`, local tag `stage-4.5-complete` (D73). Stage 5 not started.
- Exe: `comandos.exe` SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` (the only supported exe).
- Names of functions and fields are analyst-assigned unless they are RTTI or string-table names. Decompiler output is not source code.
- Static evidence: `research/reverse_engineering/G_frame_selection_cursor.md` G.11. Runtime evidence: `research/reverse_engineering/F_runtime_validation.md` F.15.

## 1. Stage 4.4 completion (§1 of the authorisation)
- **Manual result recorded** as given: 36 passed, 0 failed, 0 skipped, 1 untested.
  - The untested check ("after completing an attack, the knife remains armed until manually cleared", K0) is **not** recorded as a pass.
  - It is now covered automatically (§8, K0 suite: completed stab, knife stays armed, the player's right-click clears it) and is in the manual checklist (§13).
- **Latest manual log** preserved as `logs/manual_stage44_20261218_cec_mod.log` (read-only, git-ignored) and analysed (4.4 report §13). One diagnostic false positive was found and fixed here (D70).
- **First-run regression failures (five), reviewed:** all were harness effects or one expectation change (D59). Each was investigated and is documented in 4.4 report §11.
- **Final regression on the approved DLL** (`a97028ea…`, logs `logs/s44f_*`): everything passed except two checks, both investigated rather than re-run until they passed (4.4 report §11.1):
  - 4.3-rule mode, click 200 ms after the hover: the game itself did not see the sentry under the aim point (its own cursor mask was "ground" four frames later; the click created no order). Harness aim, strongly supported.
    - Reproduced in its own session with full logs: 3 × 8 trials, 200 ms correct each time.
    - The reproduction also showed the known `EARLY` false positive on the session's first click (fixed, D70).
  - Performance, 24 calls for 20 changes: exactly one extra call per harness resend (a late, out-of-order pointer move the DLL correctly followed). The check now allows only that; validated 3/3.
- **Exe hashes:** original baseline, working copy and Heroic installation all `349fab97…0dd7`. No mod files in the Heroic installation.
- **File review:** no proprietary assets, generated binaries, private logs or databases tracked or staged. `logs/`, `builds/`, `game/`, `prefixes/` and `analysis/` are git-ignored.
- **Done:**
  - commit `1722648` "Stage 4.4: player-intent model, per-enemy wheel memory, motion rule (approved)" on `stage-4.4`;
  - local tag `stage-4.4-complete`;
  - approved DLL kept read-only as `builds/approved/winmm_stage4.4_a97028ea.dll`;
  - branch `stage-4.5` created from the tag (D65).
  - Nothing pushed or published.

## 2. Stage 4.5 branch and files
Build `0.4.5-stage4.5-test`. DLL SHA-256 prefix `5b47bf01a0eef9fb`, 105 472 bytes, deployed to `game/working/` (test copy only).

| File | Change |
|---|---|
| `mod/src/cec_context.c/.h` | K1 decision model `cec_k1_decide` (pure, unit-tested), reasons, origin enum |
| `mod/src/cec_internal.c/.h` | K1 functions: code verification of `FUN_005DFF80`, the knife vtable `0x6DC40C` and its Cancel `0x41F080`; `cec_int_knife_order` (identifies the armed knife's order); `cec_int_disarm_knife` (guarded call) |
| `mod/src/cec_main.c` | version; `CEC_IDLE_DISARM` switch; K1 origin tracking, evaluation, verification and logging; presented-cursor tracking (CP-0) and `seen=` click rating; `EARLY` fix (D70); clicks on the top bar (portraits, client y < 45) are not rated (they execute no item; found in the K1 suite, a false `SEEN-MISMATCH`); stats line |
| `mod/tests/test_native.c` | 26 K1 decision checks (269 total) |
| `mod/tests/stage45_k1.py` | new: in-game K1 and K0 scenarios (§10) |
| `mod/tests/stage44_timing.py` | `seen` mode: the DLL's presented cursor against screen captures |
| `mod/tests/stage43_context.py` | perf check: extra calls allowed only for harness resends (4.4 §11.1) |
| `docs/stage4_5_integration.md` | this report |
| `docs/decisions.md` (D65–D71), `docs/roadmap.md`, `docs/handover.md`, `docs/controls_design.md`, `docs/toolchain.md`, `CLAUDE.md` | updated |
| `research/reverse_engineering/G_frame_selection_cursor.md` (G.11), `F_runtime_validation.md` (F.15) | new sections |

## 3. Final Stage 4.4 regression
See §1 and 4.4 report §11.1.

## 4. Cursor presentation: what is calculated, drawn and presented (§3)

Static evidence: G.11.1. Runtime: F.15.

### 4.1 Four states, three of them readable by the DLL without code changes

| State | Where | When it changes |
|---|---|---|
| **Calculated** (cursor record, target mask) | `*(0x7B3638)`, `engine+0x78` | frame N: *ResolveCursor* `0x5EB270`, at the end of the interface update |
| **Pushed to the display layer** (the image the game draws) | render manager `*(0x7B7304)+0x1C` = the record's sprite (`record+0x70`); display object `*(0x7B72E8)+0x38` | frame N+1: *AnimateCursor* `0x5EC3A0` runs **before** the resolution in the same update (`0x5EC04A` vs `0x5EC062`) and pushes the then-current record |
| **Drawn** to the display surface | display object, software cursor with a save-under buffer | at once, inside the push (`FUN_00637230` → `FUN_00636FC0`). The pointer's position is redrawn inside the message drain (`FUN_0062C140` → `FUN_00637770`) |
| **Presented** on the monitor | Wine / the compositor / the monitor | Wine: a few ms after the draw (F.15). The monitor's own latency is invisible to any software |

- **Why the shape lags (now explained statically):** the interface update pushes the *previous* frame's record and only then resolves the new one. That is the second render of F.13.
- **Original keys:** the same lag applies to them; it is the engine's order.

### 4.2 Can the DLL know which cursor the player saw at a click?
- **Yes, up to a short boundary.** The DLL tracks the pushed record (`manager+0x1C − 0x70`) at every message and keeps a short history: which record went on the display, and the latest time before which it cannot have been pushed (the last message of the previous drain).
- A click's input time (`GetMessageTime`) is matched against that history:
  - **seen** = the record on the display at that time;
  - **boundary** = within 15 ms after the earliest possible push, where the two cannot be told apart.
- Read-only, no code change. Each click line now has `seen=… SEEN-CONSISTENT|SEEN-MISMATCH`.
- Validation against screen captures: §4.4.
- **What it cannot know:**
  - the exact moment inside the frame when the image was pushed (bounded by the drain boundary);
  - the monitor's latency.
- **"Calculated" is not "seen":** the 4.3/4.4 `cursor drawn=` field (the record) is not what the player sees; `seen=` is.

### 4.3 Is a reliable solution possible without intercepting, delaying, suppressing or replaying clicks?

| Option | What | Reliability | Needs approval |
|---|---|---|---|
| **CP-0 (implemented, read-only)** | presented-cursor diagnostics: every click rated against the cursor on the display | measures the race exactly; does not prevent it | no (diagnostic) |
| **Present early with original functions** | after an automatic change, call *ResolveCursor* and a forced *AnimateCursor* from the DLL | **rejected:** *ResolveCursor* replays the panel's UI command list through `FUN_005E9A30`, which also updates tooltips and panel buttons and increments counters; its wrapper `0x5EBDD0` rebuilds the interface buttons. Calling it out of place would repeat UI side effects. *SetGameCursor* with a DLL-predicted id could contradict the game's own resolution | — |
| **CP-2 state-based rollback** | at a left-button message, if the presented cursor (state, not elapsed time) belongs to the selection **before** the DLL's own last automatic change, and no newer player input exists: undo that change with the approved `OnCommand`/`Deselect`, then pass the click on unchanged | removes 4.4's guesswork: it acts only when the presented image is known to be the old one. Still blind inside the boundary (≤15 ms), where it would do nothing | **yes:** an internal call triggered by a click; still a rollback |
| **H-1 narrowly scoped hook (proposal)** | push the newly resolved cursor in the same frame (details below) | closes the window almost completely: the new shape is drawn before the render that follows the change. Residual: the few ms between the DLL's change and that frame's interface update | **yes:** a runtime code patch |

### 4.4 Measured (F.15)
- **Against screen captures** (F.15.1, 19 clicks around soldier ↔ terrain transitions):
  - 10 agreed with the captured screen;
  - 1 disagreed, and the DLL had rated it `boundary`;
  - 8 were not comparable (sprite not in the captured patch yet, or a mid-sweep click).
- **The race is measured as the player saw it:** a click 80 ms after reaching a soldier executed the knife while the screen still showed the arrow. CP-0 rates it `SEEN-MISMATCH`, whereas the 4.4 record-based field already said "knife".
- **Boundary width:** the one disagreement fell inside the 15 ms window, which supports the window. Outside it, no disagreement was observed.
- **Interface:** over the top bar the display shows the arrow while the record keeps the item, so portrait clicks are not rated. Found in the K1 suite and fixed.
- **Limitations:** small sample; Wine only; the right and bottom interface areas are not excluded (not established); presentation after Wine and the monitor are invisible.

### 4.5 Recommended architecture
1. **Keep CP-0 always on** (read-only, cheap): it reports what the player saw.
2. **If the residual race is to be closed: H-1.** It is the only option that makes the shown cursor and the executed action agree *by construction*. It needs no click handling, and it removes the same lag for the original keys too.
3. **CP-2** only as a no-hook fallback, if hooks stay excluded. Its decisions rest on observed state, not time, but it remains a rollback.
4. Neither is implemented. Both need the user's approval.

### 4.6 H-1 hook proposal (not installed)

| Item | Detail |
|---|---|
| Location | `0x5EC062` in `FUN_005EBF00` (*InterfaceCtl update*, called once per game frame): `e8 e4 db e1 ff` = `call 0x409C4B` (incremental-link thunk → `FUN_005EBDD0`, the ResolveCursor wrapper). Exe SHA-256 `349fab97…0dd7` only |
| Original purpose | resolve this frame's cursor record and mask from the panel (`0x5EB270`), then interface-button bookkeeping (`0x5E72D0`, `0x5E8620`) |
| Hook | replace the call's rel32 so it calls a DLL trampoline (`__fastcall`, `ECX` = InterfaceCtl, same as the original thiscall). The trampoline: (1) calls `0x409C4B` with the same `ECX`; (2) if the resolved record `*(0x7B3638)` differs from the pushed one (`*(0x7B7304)+0x1C − 0x70`), calls the game's own *AnimateCursor* `0x5EC3A0(ctl+0x388, 1)` (cdecl, 2 args), which pushes the new image at once (the same call the engine makes on mode changes, `FUN_00596F70`); (3) returns |
| Effect | the cursor shape appears in the same frame as its record (one frame earlier than today), for every cursor change, including original keys and right-clicks. No gameplay state is touched; the cursor animation's frame timer restarts on a change (as on mode changes) |
| Thread and timing | runs on the game thread inside the frame, where the original call runs; no locking |
| Installation | from the game thread at the first subclassed message, after the exe hash and the 5 original bytes are verified: `VirtualProtect` (RWX for 5 bytes), write the rel32, restore the protection, `FlushInstructionCache` |
| Restoration | on window destruction and on DLL unload: write the original 5 bytes back (verified first) |
| Compatibility guards | exe hash; original bytes at `0x5EC062`; thunk `0x409C4B` = `jmp 0x5EBDD0`; `0x5EC3A0` code bytes; switch `CEC_CURSOR_HOOK=1`, off by default until approved for normal play |
| Performance | one comparison per frame; one extra push only when the cursor changed |
| Failure behaviour | any verification failure: no patch, today's behaviour, logged. A crash risk exists only if the bytes were wrong, and they are verified |
| Wine / GE-Proton / Windows | the same x86 code patch on all three. Windows: `VirtualProtect` on the exe's own code section is permitted (no relocations, no CFG in this exe). Native Windows untested (and not claimed) |
| Click interception | **not required** |
| Residual | the pointer can still be moved and a click made between the DLL's change (end of a message pass) and that frame's interface update (a few ms). CP-0 reports any such click as `boundary` |

## 5. K1: the original functions, states and their relationships (§4, documented before implementing)

### 5.1 Knife order completion states (F.14, G.10.2; `ClassAUAcuchillar`, unit `+0x33C`)

| Phase `+0x160` | Other fields | Meaning | Idle? |
|---|---|---|---|
| 0 | — | cancelled (player's right-click in state 4, or K1). The panel disarms 4 → 2 itself | — (already ending) |
| 1 | target `+0x174` = 0 | the attack ended: stab completed, or the target was lost or died | **yes** |
| 2 | arrived `+0x168` = 1 | walk to a ground point arrived; the knife stays armed indefinitely (original) | **yes** |
| 2 | arrived 0 | walking, waiting, blocked, or stopped short of an unreachable point. The path handle `+0x40` does **not** tell these apart (D69) | no |
| 3 | target set | approaching a soldier (can stand still for a while, e.g. on GE-Proton for 1 s, 4.4 §11) | no |
| 5 | — | stab animation | no |
| other | — | unknown | no |

### 5.2 Armed item, selected item, active order and intended action
- **Armed item** (panel `+0xDB4` state 4, `+0xDB8` …): the weapon whose order is the unit's active order (`*(*(panel+0xF80)+0x14)` = unit `+0x33C`).
- **Selected item** (state 3 or 5): what the next click will execute. In state 5 it is selected *over* the armed item.
- **Active order:** the armed item's action object. Its phase says whether it still has a purpose.
- **Intended action:** what the player means the next click to do. Over open terrain with an idle armed knife, the original game still executes the knife's walk-to-point on a click (D54); K1 changes the intended action to Move by ending the idle order.
- K1 acts **only** when the armed item's order is idle **and** nothing is selected over it (state 4).

### 5.3 The original function: `FUN_005DFF80` (G.11.2)
- The panel's right-click handler, vtable slot 24. Thiscall, `ECX` = panel, no arguments.
- **State 4:** the armed order's *CanInterrupt* (`vtbl+0x28`; knife: `0x41EDA0`, returns 1), then *Cancel* (`vtbl+0x34`; knife: `0x41F080`).
- **Effects of the knife's Cancel:**
  - the "weapon sheathed" message (`MSGA_ARMA_ENFUNDADA`);
  - target and phase set to 0;
  - the sheathe animation;
  - stop of the unit's movement component (a no-op for a standing unit).
- The panel then disarms 4 → 2 itself in its own frame check (F.9). This is exactly what the player's right-click in state 4 does.
- **What the DLL does:** calls the function; it writes no gameplay field and synthesises no input. Every disarm is followed by a check that the game's own 4 → 2 happened (warning after 1 s).
- **Thread:** game thread, from `WM_TIMER` at the end of the message pass, like the 4.3 automatic calls. **Lifetime:** panel and order are re-read every evaluation, never cached across frames.
- **Rejected:**
  - `FUN_005DE440` (*ArmDefaultGoto*): cancel plus Move armed, which would start a walk;
  - simulated right-clicks;
  - writes to the phase or panel state.

## 6. K1: implementation and exact conditions (§4–§6)
- **Switch:** `CEC_IDLE_DISARM=1`. Default off: K0, the original behaviour.
- K1 is also off when:
  - the contextual selection is off (`CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`);
  - the code bytes of `FUN_005DFF80`, the knife vtable slots or `0x41F080` do not verify (logged).

**K1 calls `FUN_005DFF80` only when all of these hold in the same evaluation:**
1. Green Beret selected; panel state **4** with the **knife** armed; nothing selected over it (state 5 refuses: "the player's choice").
2. The unit's active order is the armed knife's order: vtable `0x6DC40C` and `*(*(panel+0xF80)+0x14)` is the order.
3. The order is **positively idle**:
   - (a) phase 2 **and** the arrived flag = 1 (a completed armed move);
   - or (b) phase 1 **and** target 0. Phase 1 counts as "attack completed" if the DLL saw phase 5 (the stab) for this order, and as "target lost" otherwise.
   - Never phase 0, 3 or 5, phase 2 without the arrived flag, or an unknown phase.
4. The idle state was already seen in an earlier frame (not the first frame of a phase change).
5. **Origin:**
   - **automatic:** the click that started the order executed a knife the context selected (owner auto); always eligible;
   - **explicit:** key, knapsack or wheel, or a re-click with the armed knife of an explicit order; eligible only after a completed stab (its purpose was consumed);
   - **unknown:** an order the DLL did not see a click for, e.g. after a commando change, a load, or the order being replaced; treated as explicit.
6. The **pointer is over open terrain** (target class `ground`, the context's Move-by-default class). Over soldiers, bodies, objects, commandos, interface or menus: no.
7. No player choice or right-click lock is active (`g_ctx.lock`, the same locks that hold the 4.3/4.4 context back).
8. No newer click is waiting to be applied (a click since the order's start that the game has not yet applied).
9. All 4.3 automatic-call guards:
   - game thread, single-player gameplay (`engine+0x108 == 0`, `engine+0xF4 == 0`, `engine+0x110 != 1`);
   - panel unit = the engine's selected commando; window focus; no button held;
   - the game's input queue empty;
   - and the context made no change in this evaluation.

**Logged:**
- each refusal reason once per change, with phase, arrived, path, target, stab seen, origin and pointer class;
- each disarm with the idle reason, the origin, the function called, and the order phase/state/armed/selection before → after;
- the game's 4 → 2 confirmation;
- counts in the stats line. No repetitive logging.

## 7. K0 and K1 compared

| Situation | K0 (default, original) | K1 (`CEC_IDLE_DISARM=1`) |
|---|---|---|
| Automatic knife walk to a ground point (click in the transition window), arrived, pointer on open ground | knife stays armed; next ground click = another knife walk | knife cleared after arrival (≈ 50–100 ms); arrow; next ground click = Move |
| Completed stab (automatic or explicit knife), pointer on open ground | knife stays armed until the player right-clicks | cleared after the stab, once phase 1 is seen |
| Completed stab, pointer on a soldier | armed | armed until the pointer reaches open ground |
| Explicit knife walk to a ground point, arrived | armed | **armed** (the explicit choice has not been consumed) |
| Approach, stab animation, walking, stopped short, unreachable point | armed | armed (never cleared) |
| Pistol selected over the idle knife (state 5) / player's right-click back to the knife (state 4, lock) | armed | armed |
| Commando change, load, restart, then back | armed | armed (origin unknown → explicit) |
| Paused, menus, focus lost, network game | armed | nothing is evaluated |

## 8. Tests and regression
Build `5b47bf01…` (final). Environment: wine-staging 11.22 (`prefixes/cec-test`), private display `:73`. Regression: scratchpad `regress45.sh s45 all`. Logs: `logs/s45_*`; development runs `logs/s45_k1_full*`, `logs/s45seen_*`; context re-runs `logs/s45p_*` (git-ignored).

### 8.1 New Stage 4.5 tests

| Suite | Result |
|---|---|
| K1 decision model (unit, `test_native`) | 26 new checks; 269/269 in total |
| **K1 in-game** (`CEC_IDLE_DISARM=1`), 9 scenarios | **20/20**. Unreachable point; automatic knife walk (cleared only after the arrival flag, ≈ 100 ms later); pointer on the commando at arrival; explicit knife walk (kept); wheel to the pistol during the walk, then right-click (kept); pause; commando change (kept: origin unknown); state 2 (no K1 activity); completed automatic stab (cleared 101 ms after the stab; nothing cleared during the approach or the animation). Every disarm call was confirmed by the game's own 4 → 2 (4/4) |
| **K0 in-game** (default), 4 scenarios | **7/7**. Knife walks (automatic and explicit) stay armed after arrival; **completed stab: the knife stays armed until the player's right-click, which clears it** (the check left untested in 4.4); no K1 activity |
| Presented cursor vs screen captures (`stage44_timing.py seen`) | 2 runs: 26 agree, 1 disagree (rated `boundary`), 18 not comparable (§4.4) |
| GE-Proton 11-9: K1 (`auto`, `explicit`) / K0 (`k0-auto`) | 7/7 / 3/3; K1 code verified under Proton |

### 8.2 Full regression (earlier stages)

| Suite | Result |
|---|---|
| Native unit tests / forwarding / exports | 269/269 / 15/15 / 189 of 189 |
| Stage 3 suite: original hot keys / original functions without context / context on / context + diagnostics | 65/65 each |
| 4.1 target diagnostics / 4.2 experiments | 21/21 / 28/28 |
| 4.3 context checks (default) | 48/49 in the regression; **harness parse error**, see below; re-run **49/49** (`logs/s45p_context*`) |
| 4.3 context checks, 4.3 rule (`CEC_CTX_MOTION=0`) | 48/49 in the regression; same parse error; re-run **49/49** (`logs/s45p_rule43*`) |
| 4.4 intent / memory off | 26/26 / 2/2 |
| 4.4 timing measurement | completed |
| Performance (no diagnostics) | 3/3: 20 calls for 20 changes, move → change mean 43 ms, max 96 ms, deciding evaluation incl. call mean 299 µs |
| Feature disabled (`CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`) | 2/2 each; K1 is off in all three |
| GE-Proton 11-9: Stage 3 suite / context hover / 4.4 memory | 65/65 / 8/8 / 10/10 |

**Harness failures, skips and changed expectations (kept apart from gameplay results):**
- **Parse error (both context runs):**
  - the mask-consistency check looked for the substring `MISMATCH` in the click line. The new 4.5 field `seen=… SEEN-MISMATCH` contains it, so clicks whose record-based verdict was `consistent` or `EARLY` were counted as record mismatches;
  - fixed to match the verdict field exactly (`| MISMATCH`, `| EARLY`); both sessions re-run.
  - **Genuine observation in the same data:** in the default run, a click 150 ms after the hover was `consistent` by the 4.4 time rule, but CP-0 showed the arrow still on the display. The presented-cursor rating catches a late shape that the time rule missed.
- **K1 test geography:** the K1/K0 tests were re-based on the ambush corner after the probing lost the mission twice near the right sentry (F.15.2). This changes the harness only.
- **Skipped or not automated:**
  - a climbable wall: none found near the test area, so climbing stays a manual check;
  - a target dying by another cause: only the decision model is unit-tested.
- **Harness resends:** 1–2 per session (stalled helper launches). None affected a result.
- **Development runs, not counted as results:** the first K1 runs failed for harness reasons: stale aim at a turning sentry, unreachable destinations, log marks taken too late, a stray click on the interface bar. All are corrected in the test; none was a K1 decision error.

### 8.3 Can K1 clear an active order?
- **No case was observed in which it did.** In every scenario with an active order, no disarm call was made:
  - approach (phase 3); stab animation (phase 5);
  - walk in progress (phase 2, arrived 0, path set);
  - walk towards an unreachable point (phase 2, arrived 0, path 0, *while moving*);
  - state 5; player lock.
- The decision rejects these states before any other condition. The unit tests cover each phase (0, 1, 2, 3, 5, unknown) with the arrived, path, target, stab, origin, terrain, lock and stability inputs, including a phase-1 order with a target still set (refused as unknown). Resetting the stab memory for a new order is done by the order tracking in `cec_main.c` (a new order address or a new walk/approach), which the in-game tests exercise but the unit tests do not.

## 9. Contextual action architecture: readiness for the remaining Green Beret abilities (§7, read-only)

### 9.1 What the current model can already carry
- **Target classes:** `cec_target.c` already classifies the following, from the game's own pick and lists (4.1):
  - living enemy, dead enemy (body: VISIBLES + compartment rule), ground, friendly commando, object, interface.
- **Decision and ownership:** `cec_context.c` (owners auto/wheel/player, locks, per-target memory) is independent of the items. It only asks "which original call makes X the intended next action" (`cec_plan_to`).
- **Climbing:**
  - Already preserved: a wall is not a context with a default, so an automatic knife is undone over it (state 2). The game then shows its own `CUR_PIOLET` and climbs on click.
  - Verified in the 4.4 manual validation. Automated: K1 never acts in state 2, where the native cursor appears (§8). No climbable wall could be located automatically, so climbing stays a manual check (§13).
- **Bodies:**
  - "Hand by default" over an eligible body needs no item selection: in state 2 the game's own cursor over a body is the hand (`ClassAUCoger`, Goto-derived), and a click approaches and picks up.
  - The context only has to leave state 2 (undo an automatic knife), which is what it already does for "other classes".
  - Small change: a body class with default **Move/none** instead of "no default". The body-eligibility rule (4.1) is reused.

### 9.2 What needs redesign: Move as a member of a terrain cycle
- **The wheel today:** it cycles the commando's *item list* [Knife, Pistol] (`cec_logic.c`); Move is "no item". A terrain cycle [Move, Decoy] or [Move, Shovel, Decoy] needs a **context-specific cycle** whose entries can be:
  1. **MOVE**:
     - state 2: nothing to do;
     - state 3: reached through `Deselect`;
     - state 5 over Goto: through `Deselect`;
     - state 4 with an armed weapon: **not reachable** without a cancel (D54). Only a positively idle knife can be cleared (K1). Otherwise the entry is unavailable.
  2. **SELECTABLE ITEM**: knife, pistol: `OnCommand(5, type)`, as now.
  3. **PENDING ACTION** (new): decoy and shovel. Selecting them in the game **performs them at once** (`BEMPIEZAACTIVA = 1`, F.3/G.11.3). So the wheel cannot select them as the intended next action without executing them at the commando's feet. A wheel entry for them can only be a **mod-side pending intent**:
     - shown by a cursor (Unknown: whether an original cursor record can show "place here" without an item; otherwise an overlay would be needed, which is not authorised);
     - executed on the next click by the Stage 5 move-and-perform sequencer.
- **Consequence:**
  - The wheel needs a context-specific cycle builder: (target class, terrain type) → entries {MOVE, item, pending}, with availability per entry from the panel slots (`DISPONIBLE`) and the rules.
  - The wheel position must be kept per context, the way the 4.4 per-target memory keeps it per enemy.
  - The decision model needs one new owner case: a **pending action** belongs to the player (wheel) until it is consumed by a click or cleared by a right-click. It must never execute by hover.
- **Snow:**
  - Whether the ground under the pointer is snow is **Unknown**: no terrain-material lookup has been traced. Candidates to investigate:
    - the map's terrain attribute layer used by the hide action's availability test;
    - the shovel slot's own `DISPONIBLE` flag, if it reflects the commando's position only, which would not be enough for a remote point.
  - This is the first static-analysis prerequisite for the snow cycle.
- **Effort:**
  - The change is contained: the cycle builder, a pending-action state and its cursor are new; ownership, guards, memory and the target classes are reused.
  - The 4.3/4.4 contracts stay unchanged: never act by hover, never override explicit choices, respect right-clicks.

### 9.3 Special states requiring investigation (not started)

| State | Why it matters | First question |
|---|---|---|
| Carrying a body | the hand/body context changes, other items unavailable | unit flags `+0x338` (0x8/0x10 are skipped by the guards today) |
| Putting down a body | the drop is an order of its own | which action and cursor the game uses |
| Buried in snow / emerging | the commando is hidden; most actions unavailable | `ClassAUCamuflarse` states and `DISPONIBLE` |
| Retrieving the decoy | the decoy element becomes a target class | the decoy element (`ClassAcSegnuelo`, FL_VIS_SENUELO) is not pickable (F.10): how the original retrieval is triggered |
| Decoy on/off | slots `0x26`/`0x27` become available after placement | they also act on selection (Hypothesis) |
| Climbing | native; must stay untouched | none: preserved |

## 10. Stage 5 preparation: move-and-perform (decoy first), proposed architecture (§8; not implemented)

### 10.1 Reusable findings
- **Click path:** `OnWorldLeftClick` `0x5EB880` → `MSGA_ACTUASOBREPUNTO`; in state 2 → *ArmDefaultGoto* `0x5DE440` (C, E, G).
  - Its timing is known: a click is applied in the frame after its drain (F.8, G.1).
- **Arrival evidence:**
  - Goto: `ClassAUGoto` finishes on arrival (`+0x2C`: phase 0) and the panel disarms 4 → 2 in the same frame (F.9).
  - Knife-type orders: the arrived flag `+0x168` (F.14).
  - The arrival callback `+0x50` is shared by the Goto-derived base `0x41E4E0` (G.10.2).
- **Equipment:** the decoy is slot type `0x25` (`ACCION` 0x33), hot key `Q`, `DISPONIBLE` = usable now (F.3). Triggered by `OnCommand(5, 0x25)` (Option E) or by its hot key.
- **Guards:** single player, selected commando, focus, input-queue ordering, code verification (4.3/4.5).
- **Order identity and lifetime:** the address + id + kind pattern and the element-list sweep (4.4).

### 10.2 Does the engine already chain "go, then place"?
- No user action for placing objects walks first (trap, bomb, decoy are plain `ClassAcUsuario` actions, E).
- `MSG_EMPILAACCIONES` (9, "stack actions") and `MSG_FINMOVETO` (8) exist, but their use for allies is Unknown. Validation plan:
  - trace the receivers of message 9 in the unit's message handler;
  - trace the senders of message 8 at the end of `ClassAUGoto`.
- If the engine queues actions for allies, Stage 5 could use it instead of a mod-side sequencer. Until then the plan assumes a sequencer.

### 10.3 Proposed sequencer (mod-side state machine; Option E functions only)
1. **Intent:** the player chooses "Decoy" in the terrain cycle (a pending action, §9.2) and clicks a ground point P.
   - Revalidate: Green Beret selected, decoy slot available (`DISPONIBLE`), P is ground.
   - The click itself is passed on **unchanged**: in state 2 it is the original Move click, so the game starts its own Goto to P. Nothing is intercepted.
   - The sequencer records: P, the Goto order object (address + vtable `ClassAUGoto`), the commando, the frame.
2. **Moving:** each frame, check that the same Goto order is still the unit's active order and not cancelled.
   - **Discard on:** any newer player input (click, key, knapsack, wheel, right-click); another order object; a commando change; mode ≠ 0; load/restart; death.
3. **Arrival:** the Goto finished by arrival (`ClassAUGoto` phase 0 *without* a right-click/cancel seen, unit within the arrival radius of P), and not by an unreachable stop.
   - **Prerequisite:** the Goto equivalent of the knife's arrived flag, to tell arrival from a stop short of an unreachable P. Candidates:
     - the base movement flags `+0x2C` bit 1/4/8 → `+0x50` callback;
     - `MSG_FINMOVETO`.
   - Without positive arrival evidence: **no placement**, and the pending intent is dropped.
4. **Perform:** revalidate the decoy's availability and the placement rules, then call `OnCommand(5, 0x25)` once.
   - The game places the decoy at the commando's feet, by its own rules.
   - The DLL never places anything itself and never writes game state.
5. **Result:** verify the decoy element appeared (element list). Clear the intent in every case.

### 10.4 Rules and risks
- **Never deploy** after a cancelled, replaced or failed movement. Never deploy if the decoy became unavailable. One attempt only.
- **Unreachable P:** the Goto stops short, there is no arrival evidence, so nothing is placed. The player sees the commando standing.
- **Cursor during the pending intent:** needs a decision (an original cursor, if one exists, or an overlay; overlays are not authorised).
- **Approval needed:**
  - a new automatic trigger class: an internal call made **after** a player click, on arrival;
  - the arrival evidence once established.
- Nothing in it intercepts or replays clicks.

### 10.5 Recommended sequence to complete the Green Beret (§17 of the brief)
1. 4.5 validation: K1 decision (keep K0 or make K1 default), cursor-safety decision (CP-0/CP-2/H-1).
2. **Static prerequisites:**
   - Goto arrival evidence;
   - `MSG_EMPILAACCIONES`/`MSG_FINMOVETO` use for allies;
   - snow/terrain material lookup;
   - whether an original "place" cursor exists;
   - the carry-body and buried states.
3. Bodies: hand by default over an eligible body. This is the smallest change: no item, an original mechanic.
4. The context-specific wheel cycle with Move as an entry (terrain: [Move, Decoy]), the pending-action owner, and its cursor decision.
5. Stage 5 sequencer for the decoy (move, arrive, place); then the shovel on snow, reusing the sequencer.
6. Special states (carry, bury, decoy retrieval/on/off), each with its own tests.
7. Only then: other commandos, reusing the cycle builder and the sequencer.

## 11. Remaining limitations
- **Click race (unchanged from 4.4):** a click made before the new cursor shape is on screen still executes the new selection. CP-0 now reports such clicks against the image that was on the display (`SEEN-MISMATCH`), not against the record. Closing the race needs H-1 or CP-2 (approval).
- **Presented ≠ perceived:** CP-0 knows which image the game put on the display and when (within the drain boundary). Wine's presentation (a few ms) and the monitor's latency are outside any software's view; inside the 15 ms boundary the rating is `boundary`, not a verdict.
- **K1 origin is inferred from the DLL's own observation of the click** that started the order. Orders the DLL did not see start (commando change, load, an order replaced without a click, e.g. by the game) are treated as explicit and never cleared, except after a completed stab.
- **"Target died by another cause"** (phase 1 without a stab) is handled by the decision model and unit-tested, but was not reproduced in-game. It would need a second commando to kill the knife's target during the approach, which the harness cannot stage safely in Mission 1.
- **Climbing** was not automated (no climbable wall found near the test area; a pointer scan is too slow). K1 cannot act in state 2, where the climbing cursor appears. Manual check §13 items 4 and 19.
- **K1 acts only for the Green Beret's knife.** The pistol has no idle-after-shot state of the same kind; other commandos are out of scope.
- **Mission 1 geography limits the harness:** the K1 scenarios run at one spot (the ambush corner) with one patrol. Walking towards the right sentry's area loses the mission.
- **Not verified:** native Windows; network games (excluded by the guards, as in 4.3).

## 12. Hooks or changes requiring approval
1. **H-1 cursor-push hook** (§4.6): a runtime code patch of 5 bytes at `0x5EC062`.
2. **CP-2 state-based rollback** (§4.3): an internal call triggered by a click.
3. **K1 as the default**, if the manual validation supports it. Until then K0 stays the default.
4. **Stage 5:** a new automatic trigger class (an internal call on arrival after a player click). Needs Goto arrival evidence first (§10.3).
5. **Static investigations** for the remaining Green Beret abilities (§9.2/§9.3, §10.5 step 2), all read-only.

## 13. Manual validation checklist
Please keep `game/working/cec_mod.log` after each session (it is overwritten at the next start).

**Launch:**
- The 4.5 test DLL is already deployed in `game/working/` (`mod/deploy_test.sh install` re-deploys it).
- **K0 session (default, original knife behaviour):** `tools/scripts/run_test.sh`
- **K1 session (experiment):** `CEC_IDLE_DISARM=1 tools/scripts/run_test.sh`
  - The log's first lines must contain `CEC_IDLE_DISARM=1: experiment K1` and `K1 idle knife disarm (…): code verified`.
- To go back to the approved 4.4 DLL: copy `builds/approved/winmm_stage4.4_a97028ea.dll` to `game/working/winmm.dll`.

**Mission 1 note:** the ambush corner is the inside corner of the lower wall foundation (where you waited for the patrol in Stage 3.2). Walking towards the right sentry's area from the Green Beret's side gets him seen.

### 13.1 K0 session (default)
1. **4.4 regression, short:** knife over soldiers, arrow over ground, wheel knife ↔ pistol, X/G/knapsack, per-soldier memory (pistol on A, leave, return → pistol), right-click on a soldier → arrow. All as in 4.4.
2. **Carried over from 4.4 (untested there):** ambush the patrol from the corner and complete a knife attack. Afterwards, with the pointer on open ground, **the knife stays armed** until you right-click (original behaviour). Then right-click → arrow.
3. Knife walk to a ground point (X, then click on ground), arrival: the knife stays armed (original).
4. Climbing: in movement mode (arrow), point at a climbable wall → the native climbing cursor; click → he climbs. Nothing automatic happens.
5. Save, load, restart, ESC menu, Alt-Tab, another commando and back: as in 4.4.
6. Click diagnostics (optional): after the session, the click lines show `seen=…`. Report any `SEEN-MISMATCH` you remember noticing on screen.

### 13.2 K1 session (`CEC_IDLE_DISARM=1`)
7. **Completed automatic attack:** from the corner, point at the patrol (knife appears automatically), double-click him when he turns away. After the stab, move the pointer to open ground → the knife is cleared (arrow) within about a tenth of a second. Log: `K1: knife order idle: attack completed … FUN_005dff80 called` followed by `K1: the game disarmed the knife: state 4->2`.
8. **Completed explicit attack:** the same with X pressed first: also cleared over open ground after the stab (the explicit choice was used up by the attack).
9. **Attack ends with the pointer on a soldier or the commando:** the knife stays until you move onto open ground.
10. **Approach must not be cleared:** knife-click a far soldier, then move the pointer to open ground while the Green Beret approaches → the knife stays armed and the approach continues. Right-click to cancel as usual.
11. **Stab animation must not be cleared:** during the stab, the pointer on open ground → the stab completes normally.
12. **Explicit knife walk:** X, click on open ground, arrival → **the knife stays armed** (explicit choice not consumed). Right-click clears it as usual.
13. **Automatic knife walk** (hard to do on purpose: click on ground within ~50 ms of leaving a soldier, while the knife is still shown): after arrival over open ground the knife is cleared.
14. **Wheel during an order:** knife walk under way, wheel to the pistol (state 5) → nothing is cleared; right-click back to the knife → stays armed (your choice).
15. **Newer commands win:** after an attack, with the pointer still on a soldier:
    - press G → the pistol is selected over the knife (state 5); K1 does nothing while it is selected;
    - or knife-click another soldier → a new approach, never cleared while it runs.
    - (A ground click with the still-armed automatic knife is the knife's walk-to-point; it inherits the automatic origin and is cleared after arrival over open ground.)
16. **Pause (P), ESC menu, Alt-Tab** with an idle knife → nothing changes while paused or unfocused; after resuming, the knife is cleared only once the pointer is on open ground.
17. **Another commando and back** with an idle knife → the knife stays armed (origin unknown: treated as your choice).
18. **Save/load, restart** → normal start, nothing armed or cleared unexpectedly.
19. **Climbing** (as 4): unchanged.
20. **Target dies by another cause** (if you can arrange it, e.g. another commando shoots the soldier your knife is approaching): the knife order ends without a stab (phase 1). With an automatic knife it is cleared over open ground; with an explicit knife it stays armed. Not reproduced automatically (§11).
21. **Overall:** does K1 feel right? Should it become the default, stay optional, or be dropped?

## 14. Manual validation result (2026-12-18, D72)
**Launch mix-up, recorded so it is not misread:** the first manual session was started with `tools/scripts/run_test.sh` alone, i.e. without `CEC_IDLE_DISARM=1`. That session ran K0 (the log has no `CEC_IDLE_DISARM=1` line and `K1: 0 disarms, 0 refusals`). Its results matched K0 and are **not** K1 failures. The second session was started correctly with `CEC_IDLE_DISARM=1 tools/scripts/run_test.sh`.

**Results of the K1 session (user's report):**
| Check | Result |
|---|---|
| Knife attack on an enemy, pointer over terrain during the approach: the attack continues | PASS |
| After the kill, pointer over terrain: the knife changes to the normal movement cursor | PASS |
| Click on terrain: the Green Beret moves normally without a right-click | PASS |

User observation (verbatim): "All works well, just sometimes when hovering over an enemy the knife isn't animated but just a still image. Other times it is animated." Investigated in Stage 4.6.

**Logs (read-only copies, git-ignored):**
- `logs/manual_stage45_20261218_k1_cec_mod.log`: the K1 session (9.6 min).
  - 3 K1 disarms, all three after a completed stab (`attack completed (stab seen, phase 1)`), each confirmed by the game (`state 4->2`) 49–50 ms later.
  - 15 refusals, all correct: 11 × approach (phase 3, pointer on an enemy or ground), 2 × stab in progress (phase 5), 1 × state 5 (the player wheeled to the pistol during the approach), 1 × order already cancelled (phase 0, the player's right-click).
  - 33 clicks, none rated inconsistent; one presented-cursor boundary (an arrow click, consistent).
  - 44 automatic calls, 0 refused; evaluation mean 194 µs.
- `logs/manual_stage45_20261218_k0launch_cec_mod.log`: the session started without the switch (K0, 3.9 min).
  - After the stab the knife stayed armed (state 4, `ClassAUAcuchillar`), as K0 should.
  - One click was rated `MISMATCH`/`SEEN-MISMATCH`: the click on the ESC menu's exit button at 233.046 s, 20 ms before the game window closed. The engine mode had already returned to 0 when the click message arrived, so it was rated as a world click. This is a diagnostic false positive with no effect on play; the 4.6 build stops rating clicks made while the menu was displayed (D76).
