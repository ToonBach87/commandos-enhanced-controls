# Stage 5.6: contextual body pickup for the Green Beret

Status:
- **Approved and closed 2026-12-20** (D118): manual validation 3/3, carrying refinement 3/3 (§14), body-wheel correction D117 (§15). Tag `stage-5.6-complete`. Branch `stage-5.6` (from `stage-5.5-complete`, `56e9b4e`). Not committed or tagged.
- Exe SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`.
- Decisions D112–D116. Evidence: research notes G.16 (static) and F.20 (runtime).

Names of functions, fields and states are **analyst-assigned**, except RTTI class names (`ClassAUCoger`, `ClassAUGarfio`, `ClassAUAcuchillar`, `ClassAUGoto`, `ClassAcMuerte`) and the game's own strings (`MSG_SOY_UN_MUERTO`, `LLEVARMUERTO`, `CUR_COGER`, `PERRO`, …). Decompiler output is not source code.

## 0. Stage 5.5 closure (§2)
- Commit `56e9b4e` on `stage-5.5` ("Stage 5.5: contextual shovel and move-and-bury for the Green Beret (approved)"); local tag `stage-5.5-complete`; nothing pushed.
- Manual log preserved: `logs/manual_stage55_20261219_cec_mod.log` (git-ignored, sha256 `87f2017e…0b1c`, 157 lines, no WARNING/FATAL).
- Approved DLL: `builds/approved/winmm_stage5.5_ffd2ae9e.dll` (git-ignored).
- Exe hashes (original, working copy, Heroic) all `349fab97…`. The Heroic install has no mod files; there is no art in git.
- Equipment cursor standard recorded as D110. Mouse camera panning recorded as D111 and in the roadmap (§11).
- Branch `stage-5.6` created from that commit.

## 1. Summary
- **Contextual Hand, default on.** For the Green Beret: hovering a body the game's own Hand would pick up selects the Hand.
  - The game then shows its own `CUR_COGER` (original art and hotspot).
  - Hovering never picks anything up. The left-click is the original pickup: an untouched click, the game's own approach and pathfinding.
  - Leaving the body undoes the DLL's own Hand, back to Move.
- **Eligibility** = the game's own body finder `FUN_00598360` (reproduced read-only) plus the conservative visibility rule (D112). Hidden, carried, friendly or covered bodies keep the original behaviour.
- **After a stab:** the Hand appears over the new corpse only once the knife order has finished (the K1 verdict). It is selected on top of the knife (4 → 5) without cancelling anything (D113).
- **Carrying guard (always on):** while he carries a body, the DLL selects nothing automatically (D114), and the wheel selects nothing either (D116, §14). This fixes the confirmed 4.3–5.5 behaviour where hovering a living enemy, or turning the wheel, while carrying selected the knife or pistol, so the next click dropped the body.
- **Dropping:** the original right-click, unchanged. No contextual dropping was implemented. The provisional Move → Drop Body → Move design is not recommended in its current form (§7, D115).
- No new hooks, no game-state writes, no click interception and no new cancellations.

## 2. Body detection and eligibility (§5)
### 2.1 The game's rule (Confirmed, G.16.1–G.16.2)
- The Hand's target test (`ClassAUCoger` slot `+0x3C`, `0x4245A0`) accepts a point when the commando can carry bodies (`unit+0x304 & 0x20`) and `FUN_00598360` returns a body there.
- `FUN_00598360` scans the engine's body list (`+0x14C8`). A hit is a body whose map rectangle contains the point; the frontmost wins (largest world y).
- The list is filled at death (`ClassAcMuerte`), except dogs ("PERRO") and units in deep water. It is saved and loaded with the game.
- The finder checks **neither visibility nor carrying nor buildings.**

### 2.2 The DLL's rule (D112; `cec_hand_body_ok`, unit-tested)
The Hand is offered only if all of these hold:
1. the game's finder result at the live map point exists, and it is **the same element** the 4.2 conservative rule accepts: dead, in VISIBLES (`+0x38 & 0x10`), outside buildings (`+0x138 == 0`);
2. it is an enemy soldier's body (kind 1), not carried (`+0x134 == 0`);
3. no living element is under the pointer (target class `enemy-dead`);
4. the commando can carry, and the Hand's knapsack button is enabled.

If the game's frontmost body is ineligible (for example hidden), nothing is offered, even if an eligible body lies behind it.

### 2.3 Investigated cases
| Case | Finding | Behaviour |
|---|---|---|
| Original Hand detection | The target test above; `CUR_COGER` / `CUR_NCOGER` (F.20.2) | Reproduced; grid test: the DLL offered the Hand at exactly the points where the game's own Hand showed `CUR_COGER` (§9) |
| Identity and lifetime | Element address + id; a body stays in the list until the mission ends; restart → empty list (F.20.1, suite `life`) | Per-evaluation read, no caching |
| Selection rectangle | Body rectangle 27×32 (standing 24×43), map coordinates, half-open | Same containment test as the game |
| Visibility / fog of war | The finder ignores it; the DLL requires VISIBLES | Never exposes hidden bodies (static rule; no hidden body in Mission 1 to test at runtime) |
| Obscured by scenery | Not represented in the finder; VISIBLES is the game's own visibility set | Untested at runtime |
| Living enemy over a body | The live pick wins (target class `enemy-alive`) | Knife, as before |
| Commando over a body | The pick is the commando | No Hand (F.20.2, suite `drop`) |
| Multiple overlapping bodies | The frontmost in the game's list must be the DLL's frontmost eligible one | Unit-tested; one body only in Mission 1 |
| Inside buildings / inaccessible | `+0x138 != 0` excluded; unreachable ground: the game's own approach decides (as the original click) | Static |
| Already carried | `+0x134` = the carrier; out of VISIBLES | Never offered (unit test); the carrying guard also blocks everything |
| Killed by another commando | Bodies enter the list at death regardless of the killer (`ClassAcMuerte`) | Same rule (not tested: only the Green Beret's ambush is automated) |
| Removed / relocated under a still pointer | Picks refresh on mouse events; the DLL re-reads every evaluation, including after its own changes (4.6 refresh) | A drop or pickup under a still pointer is re-evaluated at the next pass |
| Other dead characters | Dogs are never in the list; friendly commandos' bodies are (F.20.6) | Only enemy soldiers (kind 1) |

## 3. Contextual Hand selection (§6)
- Path: the existing guarded `OnCommand(5, 0xF, 0)` / `Deselect`. The H key and the knapsack button send the same `MSGW_COMMAND(0x47, 0x50000|0xF)`.
- The Hand is the action list's `body_default`, **not part of the wheel cycle** (Knife ↔ Pistol unchanged; terrain cycles unchanged).
- What is preserved:
  - **Explicit choices:** keys, knapsack and wheel stay the player's choice (owner/lock rules); a player's pistol over a body is kept (suite).
  - **Per-enemy memory and native climbing:** untouched (no change to those paths).
  - **Pending decoy or shovel:** it ends over a body (not open ground) and is never restored on return (suite `pending`).
- The first in-game attempt was refused by the DLL's own select wrapper ("item 0xf not available"), because it accepted only wheel items. It now also accepts the list's body default (F.20.7).

## 4. Knife-to-Hand transitions (§6)
- Approach (knife phase 3) and stab (phase 5): no selection (`armed-order-not-finished`), and K1 does not clear the knife.
- When the knife order is positively finished (the K1 verdict: stab completed, phase 1), the Hand is selected over the armed knife (4 → 5). This cancels nothing: the knife stays armed underneath.
  - A click on the body replaces the knife order with the original pickup.
  - Moving to ground undoes the Hand (5 → 4), and K1 then clears the knife as in 4.6.
- The Hand is never selected over an armed pistol or other explicit weapon, during a player lock, or while the Hand itself is armed (walking to the body).
- No automatic disarming was added, and no automatic right-click.

## 5. Original pickup behaviour (§4, §7; F.20.3)
H (or the knapsack Hand), then a click on the body:
1. `ClassAUCoger`: a walk to the body (native approach, about 48 units/s), then a turn, then `MSG_SOY_UN_MUERTO`.
2. The commando's own handler cancels his current order and starts `ClassAUGarfio`:
   - phase 2: lifting, animation "LLEVARMUERTO";
   - phase 3: carrying.
3. The body's `+0x134` = the commando's `+0x130` (positive pickup identification). The body leaves VISIBLES.
4. The panel ends in state 4 with the embedded carry slot (action 0x37) armed.

## 6. Carrying (§7; F.20.5, G.16.3)
- **Identity:** order `ClassAUGarfio` at `unit+0x33C`; body `+0x170`; phase 3. The armed state is the carry slot, armed type 0.
- **Inventory:** all knapsack buttons stay enabled (unlike when dug in). The cursor is `CUR_ARROW`.
- **Speed:** walking while carrying ≈ 2/3 of normal (≈ 32 units/s). A ground click walks with the body.
- **Any new order drops the body first** (`0x560100` cancels the carry order). This covers X, G, H, the decoy or shovel followed by a click, and a hit (`MSGA_IMPACTO`, static only).
- Original X while carrying, then a ground click: the knife order replaces the carry and the body is dropped (suite `xcarry`).
- **Carrying guard (D114, D116):** no automatic selection or deselection while carrying, logged as `carrying-a-body`; every wheel step ignored, logged as `ignored - carrying a body`. The original keys and knapsack are untouched. Disabled buttons are never bypassed: while carrying none are disabled, and the Hand also requires its button enabled.
- **Living enemy while carrying:** no knife (suite `carry`; 5.5 selected it).
- **Another body while carrying:** no Hand (guard). Not tested at runtime: only one body.
- **Climbing:** not tested (no climbable wall at the ambush site).
- **Switching commandos while carrying:** no automatic call for the other commando. Back on the Green Beret, still carrying and still guarded (suite `carry`).
- **Interruption:** right-click drops (§7).
- **Death while carrying:** not tested.
- **Mission restart while carrying:** clean (suite `life`).
- **Save/load:** not automated (Ctrl+S / Ctrl+L are polled modifier keys, `MSG_GRABASCRIPT`/`MSG_CARGASCRIPT`; posted or sent input did not save); untested.

## 7. Dropping (§8; G.16.4, F.20.4) and the recommended design
### 7.1 Original
- The only player drop control is the **right-click while carrying**. It drops at once, beside the commando where he stands (radius sum + 1 ≈ 21 units), trying 8 directions.
- If no direction fits, **nothing is dropped** and he keeps carrying.
- There is no drop item, no drop cursor and no destination drop.
- A new order or a hit also drops (Cancel).

### 7.2 Provisional design Move → Drop Body → Move (not implemented)
- The sequencer cannot support it as approved:
  - **(a)** The 5.1 arrival observer binds only `ClassAUGoto`. The carry walk stays inside `ClassAUGarfio` and needs a new, separately validated arrival rule; the confirmed-arrival standard must not be weakened.
  - **(b)** Performing the drop means cancelling the carry order: the panel right-click handler `FUN_005DFF80` (CanInterrupt + Cancel). That is automatic cancellation, which is not approved.
  - **(c)** A refused placement (no free direction) leaves him carrying; this needs a defined outcome.
  - **(d)** A wheel step while carrying is today the explicit knife (original X); a Drop entry would change the wheel there.
- **Recommendation (D115):** keep the original right-click drop.
- If a contextual drop is wanted later, the least invasive form is an explicit "drop here" on the wheel that performs the same right-click handler immediately (no movement). It needs approval for the internal cancel call. A destination drop would additionally need (a) and (c).

## 8. Reuse of the Hand architecture (§9; not implemented)
- **Decoy retrieval:** the same `ClassAUCoger` lifts the decoy (`elem+0x238 & unit+0x308` bit 4 → `MSG_SOY_UN_SEGNUELO`).
  - Eligibility is the game's `0x424520` test on the live pick, and the cursor is `CUR_COGER` as for bodies.
  - The 4.3 classification already identifies the decoy (`decoy` class). The same `body_default` path could offer the Hand there, with the carrying guard unchanged.
  - Not implemented (user §12).
- **Other pickups:** bombs (bit 1) and the Zodiac (bit 2) go through the same test and messages. Which commandos have which `+0x308` bits must be read per commando.
- **Other commandos:** `+0x304` bit 0x20 decides who can carry bodies. The finder and eligibility code are commando-independent; each commando needs its own action list.

## 9. Test results
### 9.1 Offline
`mod/run_tests.sh`: 451/451 native checks, 15/15 export checks. New: Hand eligibility (7 rule checks), context decisions over bodies and transitions, the armed-knife rule, the carrying guard.

### 9.2 Stage 5.6 suite (`mod/tests/stage56_body.py`, session `CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1`)
**38/38 on wine-staging and 38/38 on GE-Proton** (regression r56); also 38/38 in the run before it. `hand_off` (`CEC_HAND_CONTEXT=0`): 7/7.

| Group | What is checked |
|---|---|
| stab | Knife ambush on VIGI_COM0: nothing selected and nothing cleared during the approach (phase 3) and the stab (phase 5). After the stab, the Hand over the armed knife, **4 → 5, same knife order object**, only at phase 1. `CUR_COGER`. Click → `ClassAUCoger` approach → carried; "carry: PICKED UP"; no automatic call after the click |
| carry | Knapsack buttons stay enabled. Living enemy while carrying → no automatic knife, logged `carrying-a-body`. Wheel up = explicit knife, the body stays carried without a click. Ground click walks with the body (same carry order). Other commando (LANCHERO) selected → no automatic call; back on the Green Beret → still carrying and guarded |
| drop | Right-click → body beside him (21.0 units), visible, no order, Move; the DLL reports the end. The commando covering part of the body → no Hand at those points |
| hover | Move + body → Hand (within one evaluation), `CUR_COGER`, eligibility line from the finder. 2 s on the body: no order, nothing picked up, he did not move. Ground → Move; back → Hand. The player's pistol (G) over the body is kept |
| edges | Grid of ~110 points over and around the body rectangle (4-unit steps, ±6 beyond the edges). Pass 1: the game's own Hand (H) cursor at each point; pass 2: the DLL's decision in Move. **0 points where the DLL offered the Hand and the game would not; 0 points where the game would and the DLL did not** |
| pending | A pending decoy ends over the body (then the Hand); back on ground the decoy is not restored |
| xcarry | X while carrying, then a ground click: the knife order replaces the carry and the body is dropped (original) |
| life | Mission restart while carrying: Green Beret in Move, no order, empty body list; the DLL saw the carry end; the guard is not stuck |
| hand_off | Startup reports the Hand off. Hovering the body selects nothing. Original H → `CUR_COGER` (after a pointer move, 4.6); H + click picks up. The carrying guard still holds; original right-click drop |

Harness notes:
- **Ambush pointer timing.** The stab lasts ≈ 0.8 s; a Wine helper launch to move the pointer takes ≈ 1 s. The suite moves the private display's pointer directly through `libX11` (`mod/tests/xwarp.py`, 16–51 ms).
- The earlier runs' stab failures were this harness timing (§F.20.7), not the DLL.

### 9.3 Full regression (scratchpad `regress56.sh r56 all`, logs `logs/r56_*`; reruns `logs/r56re_*`)
- **Offline:** 451/451, 15/15, exports 189/189.
- **wine-staging:**

| Suite | Result |
|---|---|
| Stage 3 suite: hot keys / internal / context diag / H-1 off | 65/65 each |
| Stage 3 suite, context on | 64/65; **rerun 65/65** |
| 4.1 target diagnostics | 21/21 |
| 4.2 experiments | 27/28; **rerun (deselect) 8/8** |
| 4.3 context | 48/49 (known, below) |
| 4.3 with the 4.3 timing rule | 48/49; **rerun 49/49** |
| 4.4 intent / memory off | 26/26, 2/2 |
| Performance | 2/3 (known, below) |
| Feature-disabled sessions (`CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`) | pass |
| K1 / K0 | 19/19, 6/6 |
| Presented cursor (seen), timing | pass |
| 4.6 cursor refresh / H-1 / norefresh / native / H-1 off | 5/5, 4/4, 3/3, 1/1, 3/3 |
| 5.1/5.2 | 33/33 |
| 5.3/5.4 decoy | 46/47; **rerun 47/47** |
| 5.3 dctx0 / h2off / noart / trunc / badlut | pass |
| 5.5 shovel | 72/72 |
| 5.5 noart / shovel_off | pass |
| 5.6 | 38/38; hand_off 7/7 |

- **GE-Proton 11-9 (isolated `cec-proton`):** context 65/65, hover 8/8, intent 10/10, K1 8/8, K0 4/4, cursor 5/5, H-1 4/4, 5.1/5.2 22/22, 5.3 47/47, 5.5 72/72, **5.6 38/38**.

**Failures classified as harness, none as the mod:**

| Failure | Cause | Evidence |
|---|---|---|
| Stage 3 context_on F2 "walk continues after the wheel" | The commando never started the knife approach after the harness re-aimed at a moving soldier (knife phase 3, no path) | Same failure in s43x/s43y/s43z/s44 (also with the DLL's automatic features off); rerun 65/65 |
| 4.2 E2 "refused in state 3" | The test message never reached the DLL (no log line at all; the panel stayed in state 3) | Rerun 8/8 |
| 4.3 "click after ≥ 150 ms … from 200 ms consistent" | At 200 ms the walking target had left the pointer (game cursor `CUR_ARROW`, panel 2) | Known since 5.3 (r55, s53a, s433; 5.5 report §9.2) |
| 4.3 rule43 "knapsack knife, then click" | The knapsack click was not delivered (no selection in the log; 11 s helper stall) | Rerun 49/49 |
| Performance "one call per change" | 24 calls / 20 changes / 3 counted resends: the extra calls each follow a real, late pointer move by 1–3 ms (out-of-order helper moves) | Same in s44/s44f |
| 5.3 "pointer onto an object (COMANDO)" | A late helper move put the pointer back on the top band before the wheel step, so the wheel was the Knife/Pistol wheel there | Rerun 47/47 |

### 9.4 Untested / limits of the tests

- Save/load (no automation).
- Hidden or covered bodies, several overlapping bodies, bodies killed by other commandos, bodies in buildings: none occur at the automated ambush site. These are covered by the unit-tested rule only.
- Climbing while carrying; death while carrying.
- A refused drop in-game: none found in Mission 1's safe area (§14.3). Covered by the decompilation and the unit tests.

## 10. Files changed
- `mod/src/cec_target.c/.h`: read-only reproduction of the body finder (`t->hand`, `carrier` field).
- `mod/src/cec_logic.c/.h`: `cec_hand_body_ok`, `cec_carry_active`, `CEC_SKIP_CARRYING`, `body_default`, view fields `hand_target`/`armed_done`/`carrying`.
- `mod/src/cec_context.c/.h`: Hand decision, `armed-order-not-finished`, `carrying-a-body`.
- `mod/src/cec_internal.c/.h`: `cec_int_item_enabled`, `cec_int_carry_order`, `cec_int_carrying` (fills `cec_view.carrying`); the select wrapper accepts the body default.
- `mod/src/cec_main.c`: version `0.5.6-stage5.6-test2` (D116: the wheel guard in `wheel_apply`), `CEC_HAND_CONTEXT=0`, Hand eligibility logging, carry tracking (`carry:` lines), the K1-verdict readiness check, the Hand finder in target diagnostics, `hand stats`.
- `mod/tests/test_native.c`: `hand_tests`, `carry_wheel_tests` (D116). `mod/tests/stage56_body.py` (suite), `mod/tests/probe56.py` (probe). `mod/tools/cec_sendkey.c`: `C:X`/`S:X` tokens (Ctrl+key).
- Docs: this report, G.16, F.20, D112–D115, handover, roadmap, toolchain, CLAUDE.md.

## 11. Switches
- `CEC_HAND_CONTEXT=0`: no contextual Hand. The carrying guard (automatic selection and wheel) stays on.
- `CEC_CONTEXT=0` / `CEC_INTERNAL=0`: no automatic selection at all (as before).

## 12. Limitations
- **One body type tested at runtime:** an enemy soldier killed with the knife in Mission 1. Hidden, overlapping or in-building bodies are covered only by the rule and unit tests.
- **Save/load untested** (no automation). The body list is saved and loaded by the game itself (G.16.2); the DLL keeps no body state.
- **Hand over the armed knife only after a K1-confirmed finish:** with `CEC_IDLE_DISARM=0` (K0) the Hand is not offered over the still-armed knife after a stab. The player right-clicks first, as in 4.5.
- **While carrying, the wheel does nothing** (D116). To use an item then, the player presses its key or clicks it in the knapsack (original: the next click drops the body).
- **Decoy retrieval, bombs, the Zodiac:** the same Hand action, not offered (§8, not authorised).
- **Stage 5.5 limitations unchanged.**

## 13. Deployed test build and manual checks
- **Test DLL** `15a64c04…` (`0.5.6-stage5.6-test`), installed in `game/working/`. Copy `builds/winmm_stage5.6_test_15a64c04.dll` (git-ignored).
- **Launch:** `tools/scripts/run_test.sh` (no switches; Hand, carrying guard, decoy and shovel on by default).
- **Manual checks** (Mission 1, Green Beret, default settings):
  1. **Knife, then the Hand.** Knife the patrolling guard south-west of the start (the usual ambush). As the stab lands, put the pointer on the fallen guard: the original grab cursor appears (no right-click needed). Leave it there a moment: nothing happens. Move onto ground (arrow), back onto the body (grab), then click: he walks over and picks it up.
  2. **Carrying.** While carrying, point at a living guard: the cursor stays the arrow, nothing is selected, and he keeps the body. Click ground: he walks with it. Right-click: he puts it down beside him.
  3. **Nothing else changed.** Over living guards the knife comes up as before, the wheel still gives Knife ↔ Pistol there, and on ground the wheel still offers Decoy (and Shovel on snow).

## 14. Manual validation and carrying refinement (2026-12-20)

### 14.1 Manual validation (user, test DLL `15a64c04…`)
| Check | Result |
|---|---|
| 1. Hand right after a knife kill; hovering does nothing; the click picks the body up | PASS |
| 2. Walking while carrying; no automatic knife over living enemies; original right-click drop | PASS |
| 3. Normal contextual controls after dropping | PASS |

User observation: while carrying, the wheel still cycled Knife ↔ Pistol, and a click with either made him drop the body and use the weapon. This was the limitation listed in §12 (the wheel = the original X/G).

### 14.2 Refinement (D116): the wheel selects nothing while carrying
- **Condition (one, for any commando):** `cec_int_carrying(unit)`: his order is `ClassAUGarfio` and not finished (`cec_carry_active`: phase ≠ 0). It fills `cec_view.carrying`, which both the automatic context (D114) and the wheel plan use.
  - Phase ≠ 0 matters: right after a drop the order can still be `ClassAUGarfio` in phase 0 for a moment (seen in the log).
- **The wheel:**
  - `cec_plan_wheel` returns `CEC_SKIP_CARRYING` (pure, unit-tested).
  - `wheel_apply` checks the same condition first, before the terrain cycle, OnCommand/Deselect and the Stage 3 hot keys. It logs `wheel ±1: ignored - carrying a body` (the first step of a carry with the reason) and counts the steps (`hand stats`, and the carry-end line).
  - So no Knife, Pistol, Hand, Decoy or Shovel comes from the wheel while carrying. The terrain cycle already needed no order (§3), so the Decoy/Shovel could not be offered anyway.
- **Unchanged:**
  - movement with the body, the original keys (X, G, H, …), knapsack clicks and the right-click drop, with their original consequences;
  - camera keys, which the wheel code never touches.
  - Nothing is dropped automatically. There is no Drop Body entry, no sequencer change, no hook and no game-state write.
- **Resume:** once the game ends the carry order (drop, a new order, restart), the wheel and the contextual selection work again. The carry-end line says so.
- **Refused drop:** Cancel `0x42A950` keeps the order in phase 3 when no placement fits (G.16.4), so the guard stays on.
- **Reuse:** nothing in the guard is specific to the Green Beret. Another commando who can carry gets it as soon as he has a wheel list.

### 14.3 Tests
- **Offline:** 463/463 (12 new `carry_wheel_tests`: the phase rule; every panel state × ±1..3 steps × internal and hot-key mode; resume; automatic selection over enemy/body/ground), 15/15, exports 189/189.
- **5.6 suite: 57/57 on wine-staging and 57/57 on GE-Proton 11-9; `hand_off` 8/8 on wine-staging.** New checks:

| Check | Result |
|---|---|
| Wheel up/down stationary (ground), over a living enemy, over the carried body | nothing selected, each step logged as ignored, still carrying |
| Rapid wheel (SendInput 6 up + 6 down) | nothing selected |
| Wheel over snow and ordinary ground (sector checked) | no Decoy/Shovel, nothing pending |
| Wheel while walking with the body | nothing selected; the walk goes on with the same carry order |
| Ground click after scrolling | he walks with the body |
| Knapsack knife while carrying (original), then the wheel | the knife stays (no pistol); right-click returns, still carrying |
| X while carrying, then a click (original) | the knife order replaces the carry (`xcarry`, unchanged) |
| Other commando selected, then back | no automatic call, wheel original; back on the Green Beret still guarded |
| Right-click drop, then the wheel and the context | carry end logged with "the wheel resumes"; ground wheel Move → Decoy → Move; living enemy → knife, wheel → pistol |
| Mission restart while carrying | the guard is not stuck; the wheel works |
| `CEC_HAND_CONTEXT=0` | the wheel is still ignored while carrying |
| Refused drop | **not reproduced** (below) |

- **Refused drop:**
  - a sector survey of the start screen (the game's own sector under the pointer, 8 px, then 2 px in the forest notch) found no walkable spot blocked within ~21 units in all 8 directions;
  - with the body at the top of the notch (3 units from it) the game still dropped it (21.0 units away, through the open south side), on both runners;
  - the suite's `refuse` group checks the guard there whenever the game refuses; in Mission 1's safe area the refused case therefore rests on the decompilation (`0x42A950`, `0x42A490`, `0x559ED0`) and the unit tests.
- **Regression (logs `logs/r56b_*`, the relevant sections):**
  - wine-staging: Stage 3 (hot keys, internal, context on, diag) 65/65 each; 4.4 intent 26/26, memory off 2/2; performance 3/3; disabled sessions pass; K1 21/21; 5.1/5.2 33/33; 5.3 47/47 plus the five off sessions; 5.5 72/72 plus the two off sessions; 5.6 57/57 (rerun `logs/r56c_*`) and `hand_off` 8/8;
  - GE-Proton 11-9: context 65/65, hover 8/8, intent 10/10, K1 8/8, K0 4/4, cursor 5/5, H-1 4/4, 5.1/5.2 22/22, 5.3 47/47, 5.5 72/72, 5.6 57/57.
- **Failures, all harness:**

| Failure | Cause | Evidence |
|---|---|---|
| 5.6 first wine-staging run: 9 × "nothing selected" | The shared helper `stage55_shovel.G.pending_item` reported "decoy pending" when the log had no terrain-wheel line at all (`-1 < -1`). Fixed in the helper | Each step logged as ignored, nothing selected; rerun 57/57 |
| 4.3 "click after ≥ 150 ms" (48/49) | The trial's pointer move never reached the game: the DLL's tracked mouse and the game's mouse stayed on the ground point; the click executed the Move the game showed (rated consistent) | DLL log 273.4–275.9 s; the 200 ms trial passed |
| Earlier runs only: first suite attempts | The right-click went outside the window (commando off screen); the notch click was off screen | Fixed: `rclick_him` centres the camera and confirms the click in the DLL log |

- **The two previously unresolved checks:**
  - **performance:** passed 3/3 this time (22 calls = 20 changes + 2 counted resends), which supports the earlier classification (late resent pointer moves);
  - **4.3 ≥ 150 ms:** failed again, now with a different, logged harness cause (a lost pointer move). Earlier it was the soldier walking away. No DLL fault in either.

### 14.4 Deployed test build and manual check
- **Test DLL** `7fbecb78…` (`0.5.6-stage5.6-test2`), installed in `game/working/`. Copy `builds/winmm_stage5.6_test2_7fbecb78.dll` (git-ignored).
- **Launch:** `tools/scripts/run_test.sh`.
- **Manual check (one):** knife the patrolling guard and pick the body up as before. While carrying, turn the wheel both ways, over ground and over a living guard. The cursor stays the arrow and nothing is selected. Click ground: he walks with the body. Right-click: he drops it. Turn the wheel again: Decoy (or Knife/Pistol over a guard) comes back.

## 15. Closure (2026-12-20)
- **Carrying refinement, manual (user): 3/3 PASS.** Scrolling while carrying does nothing; movement after scrolling keeps the body; right-click drops it and normal contextual controls return. D116 approved.
- **User finding:** hovering a body selected the Hand correctly, but the wheel then cycled Knife/Pistol.
- **Correction (D117):** over an eligible body (the same `hand_target` rule as the automatic Hand) the wheel plan returns `CEC_SKIP_SINGLE_ACTION`: the Hand stays, logged `wheel ±1: ignored - the only action here is HAND`. A selection the player made with a key or the knapsack (e.g. G) is kept; the wheel does not cycle it there either. Generic for later single-action contexts.
- **Tests:** offline 467/467 (4 new), 15/15, exports 189/189. In-game (wine-staging, `stage56_body.py stab hover`) 28/29: the three new body-wheel checks pass (up/down keeps the Hand, the cursor stays `CUR_COGER`, nothing picked up; the player's pistol is not cycled).
  - The failure is harness timing: after this stab the body lay at his feet, so the Hand's approach order was too short for the sampler; the pickup itself passed ("carry: PICKED UP"). The same check passed in the four previous runs.
- **Builds:** approved DLL `builds/approved/winmm_stage5.6_7fbecb78.dll` (the manually validated build); the committed state adds D117 (`4b7830ef…`, `builds/winmm_stage5.6_final_4b7830ef.dll`). Both git-ignored.

