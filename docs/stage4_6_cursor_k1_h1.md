# Stage 4.6: K1 default, knife cursor animation, H-1 experiment, pending-cursor and Stage 5.1 architecture

Status: **approved as a development milestone (2026-12-18, D80); Stage 4 complete.** Committed on `stage-4.6`, local tag `stage-4.6-complete` (D81). Manual results: §11.
- Test DLL: `0.4.6-stage4.6-test`, SHA-256 `f240703329bcb608…`, deployed in `game/working/` (copy: `builds/winmm_stage4.6_test_f2407033.dll`, git-ignored). Switches: `CEC_IDLE_DISARM=0` (K0), `CEC_HOVER_REFRESH=0` (no pointer re-evaluation), `CEC_CURSOR_H1=1` (H-1 experiment).
- Exe: `comandos.exe` SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` (the only supported exe).
- Names of functions and fields are analyst-assigned unless they are RTTI or string-table names. Decompiler output is not source code.
- Static evidence: `research/reverse_engineering/G_frame_selection_cursor.md` G.12. Runtime evidence: `research/reverse_engineering/F_runtime_validation.md` F.16.

## 1. Stage 4.5 closed (§1–§2 of the authorisation)
- **Manual result recorded** (4.5 report §14, D72). The first session was accidentally started without `CEC_IDLE_DISARM=1` (K0). Its results are documented as K0 and **not** counted as K1 failures. The second, correctly started K1 session passed all three essential checks.
- **Logs** (read-only copies, git-ignored):
  - `logs/manual_stage45_20261218_k1_cec_mod.log`: 3 K1 disarms, each after a completed stab and each confirmed by the game; 15 correct refusals (approach, stab, state 5, already cancelled); no inconsistent click.
  - `logs/manual_stage45_20261218_k0launch_cec_mod.log`: K0 as expected. One false click rating at the ESC menu's exit button, fixed in 4.6 (D76).
- **Exe hashes:** original baseline, working copy and Heroic installation all `349fab97…0dd7`; no mod files in the Heroic installation. Repository: only source and documentation tracked.
- **Done:**
  - commit `eac02b7` "Stage 4.5: presented-cursor diagnostics, K1 idle knife disarm experiment, architecture review (approved)" on `stage-4.5`;
  - local tag `stage-4.5-complete`;
  - approved DLL kept read-only as `builds/approved/winmm_stage4.5_5b47bf01.dll`;
  - branch `stage-4.6` created (D73). Nothing pushed or published.

## 2. K1 on by default (§3, D74)
- `g_k1` now starts on. `CEC_IDLE_DISARM=0` restores K0 (the original knife behaviour). Any other value, or no value, means K1.
- **Startup diagnostics:**
  - `K1 idle knife disarm on (default): … CEC_IDLE_DISARM=0 restores K0`, or `CEC_IDLE_DISARM=0: K0 - …`;
  - followed by the existing code-verification line `K1 idle knife disarm (panel handler 0x5DFF80, knife Cancel 0x41F080): code verified`;
  - `K1 off (…)` if the verification or the contextual selection is unavailable.
- **All K1 safety conditions are unchanged** (4.5 report §6): only a positively idle knife order, only over open terrain, never during an approach, stab, walk or unreachable stop, never over a player choice or lock or a pending click, only through the panel's own `FUN_005DFF80`, and the game's own 4 → 2 is verified.
- **Not expanded:** the knife only; no other item or order type is cleared.
- **Tests:** `stage45_k1.py` now treats the default session as K1 and a `CEC_IDLE_DISARM=0` session as K0. Both check their startup line (§8).

## 3. Intermittent knife cursor animation (§4)
### 3.1 Cause (Confirmed: static G.12.1 + runtime F.16)
**The "still" and "animated" knife are two different cursors chosen by the game itself, not one animation that stops.**
- `CUR_CUCHILLO_ACT` (animated) is the knife's cursor when its action has an element under the pointer: the same image drawn alternately 5 px apart, every 3 frames.
- `CUR_CUCHILLO` (still) is its "nothing to act on" cursor (`LCURSORNR`).
- The game picks between them from a flag in the knife's action object (`+0x170`). It sets that flag only when it applies a **pointer event** while the knife is the active item.
- The flag is **not reset** when the knife is put away. A newly selected knife therefore shows whatever the knife saw at its last pointer evaluation, until the next pointer event.

### 3.2 Comparison (F.16)

| Route | Pointer | Result |
|---|---|---|
| Unmodified game (`CEC_DISABLE=1`), X key | resting on a soldier, knife last evaluated over ground | still for 150–250 ms (3–6 frames), then animated without any pointer movement (the game re-evaluates by itself; source Unknown, G.12.1) |
| Unmodified game, X key | moved onto the soldier afterwards | animated at once |
| Unmodified game, knapsack knife | pointer moved back onto the soldier | animated at once |
| Unmodified game, X key | resting, knife last evaluated over a soldier | animated at once (stale flag happens to be right) |
| 4.5 mod, automatic knife | arriving on the soldier and stopping within about one frame | **still for about 2.0 s** (1977–1983 ms in 3/3 trials), then animated |
| 4.5 mod, automatic knife | still moving inside the silhouette | animated at once |
| 4.5 mod, wheel step on a resting pointer | resting | the item's stale variant: e.g. `CUR_NPISTOLA` for the pistol until the pointer moved |
| Leaving a soldier and returning | moving | as "automatic knife": depends on whether the pointer stops within a frame of entering |
| Knife armed (state 4) after an attack, K0 | moving | animated over soldiers, still over ground (correct verdicts) |
| K1 | — | K1 clears the knife over open ground; the next soldier gets an automatic knife, as above |

- **Conclusion:** the variant logic, the animation itself (timer, frame index) and its initialisation are native and untouched. The mod does **not** reset, pause or mis-initialise the animation.
- **But the mod made the stale still variant last much longer:** its selection changes happen without a following pointer event. The game's own refresh came only after about 2 s, against 3–6 frames after a key in the unmodified game. With the 4.4 motion rule, the knife is selected one frame after the pointer enters the silhouette: if the pointer stops there, the still knife stayed; if it kept moving, the knife animated. That is the "sometimes".

### 3.3 Correction (D75, `CEC_HOVER_REFRESH=0` disables it)
- **Smallest justified correction:** after a selection change the mod itself made (automatic, wheel, K1) **while the game had no pointer move left to apply**, the DLL hands one `WM_MOUSEMOVE` at the unchanged position to the original window procedure: a 0 px mouse move.
  - The delivery path is the same one Stage 3 used for hot keys.
  - The game then re-evaluates the pointer with the new item exactly as it would after the player's own move: knife verdict, pistol range test, Move's arrow/use/climb cursor.
- **Ordering, found in testing:**
  - The re-evaluation must happen after the game has resolved the new selection's cursor. The pointer event re-picks with that cursor's mask, and a re-pick with the previous item's mask finds no soldier.
  - The first version sent the move at once and left the still knife in 1 of 3 trials. The final version waits until the cursor record has changed (at most 300 ms; normally one frame), then sends it.
  - The move is sent only if the pointer has not moved and no other input is waiting. Otherwise the player's own input re-evaluates anyway.
- **Not done:** no click, key or button; no position change; nothing while pointer moves are still queued; nothing over the interface; no game data written.
- **Result:** the animated knife follows an automatic selection on a resting pointer within 2–3 frames.
  - `stage46_cursor.py refresh`: 43, 103, 102, 99, 103 and 104 ms from the automatic selection to `CUR_CUCHILLO_ACT` (6/6). That is faster than the unmodified game after the X key (147, 151, 195, 197 ms; `native` mode).
  - With `CEC_HOVER_REFRESH=0` the 4.5 behaviour returns: the still knife stays for more than 1 s (`norefresh` mode).
  - A wheel step on a resting pointer shows the same variant as a 1 px pointer move afterwards (3/3).

## 4. H-1 experiment (§5, D77; `CEC_CURSOR_H1=1`, default off)
Full static verification: G.12.2. Code: `mod/src/cec_h1.c`.

| Item | Established |
|---|---|
| Original bytes | `0x5EC062`: `e8 e4 db e1 ff` = `call 0x409C4B` (thunk `e9 80 21 1e 00` → `0x5EBDD0`, the ResolveCursor wrapper; its only call site) |
| Replacement bytes | only the rel32 `0x5EC063..0x5EC066`: `e4 db e1 ff` → `rel32(h1_resolve − 0x5EC067)`; opcode, length and every other byte unchanged |
| Instruction boundaries and control flow | unchanged. The next instruction `0x5EC067 cmp [esi+0x2e0],edi` uses only callee-saved registers. `eax` (return value) is overwritten before use on every path. The stack is balanced (no arguments, nothing popped) |
| Why the new cursor appears in its own frame | the frame's own push (`0x5EC04A`) runs before the resolution and can only show the previous record. `h1_resolve` calls the original resolution, then, if the resolved record differs from the record on the display layer, calls *AnimateCursor*(view, 1): the forced push the engine itself makes on every mode change. The display object draws synchronously, so the frame's render presents the new shape |
| Tooltips, buttons, animation, interface | the resolution (with its UI command replay) runs exactly once, as before. The forced push touches only the cursor record's frame index, the frame timer, the sprite and the display object. The animation continues: the timer restarts at the forced push, so nothing is pushed twice. Tested: the animated knife keeps animating; the Stage 3 suite and the 4.3 context checks pass with H-1 on (§8) |
| Installation | game thread, at its first subclassed message, after: exe hash; 37 bytes `0x5EC042..0x5EC066`; the 6 bytes after; the current rel32; both thunks; the first 16 bytes of `0x5EBDD0` and `0x5EC3A0`. `VirtualProtect` 4 bytes, write, restore protection, `FlushInstructionCache`, read back |
| Restoration | `WM_NCDESTROY` and DLL detach: only if the site still holds the DLL's rel32; the original rel32 is written back and verified; the outcome and statistics are logged. The DLL is pinned, so the patched call can never point into an unloaded module |
| Thread safety | only the game thread executes `FUN_005EBF00`; install and restore run on it while the instruction is not executing; a return address `0x5EC067` lies after the modified bytes |
| Exe and byte verification | as above; any mismatch → `H-1 NOT installed: <reason>`, original untouched, the rest of the mod unaffected |
| Runtime guards | each frame: engine mode 0, both records inside the record table, a view object, records differ; otherwise only the original work runs |
| Not involved | clicks (no interception, suppression, delay or replay); rollback; game state |

### 4.1 Measured (F.16)
Details: F.16.2. Same harness and pointer paths for both; clicks 0–200 ms after the pointer reaches a soldier or leaves him; screen captures of the cursor.

| | H-1 off | H-1 on |
|---|---|---|
| Automatic decision → new cursor on the display layer | median **100 ms**, max 243 | median **11 ms**, max 94 |
| Record resolved → on the display layer | median 55 ms, max 194 | median 0 ms, max 3 |
| Clicks where the executed action differed from the captured cursor | **6 of 12** (42–49 ms after the decision) | **2 of 12** (8 and 14 ms after the decision) |
| The DLL's presented-cursor rating (`seen=`) vs the capture | 12/12 agree | 10/10 agree outside the boundary; both disagreements rated `boundary` |
| Manual selection (X key), record → display (`stage46_cursor.py latency`) | automatic median 98 ms (n 28, max 148); manual median 49 ms (n 16, max 100) | automatic 0 ms (n 28, max 0); manual 0 ms (n 16, max 0); GE-Proton: 0 ms (n 20 + 12) |

- **H-1 reduces the mismatch substantially but does not eliminate it.** It removes the game's one-frame presentation lag, for every cursor change, including original keys.
- What remains is the time between the DLL's decision (the end of a message pass) and the next frame's presentation. A click made in those few milliseconds executes the new selection while the old shape is still visible. Same-frame presentation cannot close this, as the authorisation anticipated.
- **Animation:** with H-1 the animated knife keeps alternating its frames while the pointer rests (§8).

### 4.2 Remaining cursor/action inconsistencies
- **Residual click race** (H-1 on or off): a click within roughly one frame of a selection change, made before the new shape can be on screen.
  - Measured: 2 of 12 with H-1, 6 of 12 without.
  - Closing it entirely would need the click handling that is excluded: delay, suppression or rollback.
  - The DLL's `seen=` rating identifies these clicks (`boundary` with H-1; `SEEN-MISMATCH` without).
- **Presentation after the display layer** (Wine, compositor, monitor) is outside any software's view. The screen captures of the private Xephyr display include Wine's presentation but not a monitor.
- **The knife's verdict is a game rule:** a knife newly selected by the player with a resting pointer still shows the still variant for 150–300 ms in the unmodified game. The mod does not change the player's own selections.

## 5. Pending equipment cursor: architecture proposal (§6; nothing implemented)
Static evidence: G.12.3, G.12.1. Nothing below is implemented; it needs separate approval.

### 5.1 What the game offers
| Question | Finding |
|---|---|
| Existing decoy/shovel cursor? | **None.** The cursor table has 47 records (`CUR_*` names); the decoy (`0x25`/`0x26`/`0x27`) and shovel (`0x21`) slots name `CUR_ARROW`, because the original never needs a "place" cursor: selecting them acts at once (`BEMPIEZAACTIVA` = 1) |
| Unused artwork? | the table's records use cursor images 0–46 except 15, 16, 19, 33, 37, 43. Their content is **Unknown** (a game asset; validation: a visual check of those images, e.g. with a temporary record swap in the test copy, or the user looking at the asset) |
| How the shown cursor is chosen | once per frame in *ResolveCursor* `0x5EB270` from the panel (selected item, action verdict, `LCURSOR`/`LCURSORNR`) or from an interface tool object (eye/camera/info, InterfaceCtl `+0x1DC`) |
| Native "pending tool" pattern | the eye/camera/info click modes: an interface object owns the cursor and receives the pointer evaluations. Creating such objects from the DLL would be a game-state write (not allowed) |
| Animation, hotspot | per record: up to 5 images, frame times, hotspots (`+0x20/+0x34/+0x5C`). Any existing record keeps its own animation and hotspot |
| Snow | the terrain sector under the pointer (`0x7B7328+0x16C`, type 2 = snow) is already read by the DLL. Whether the shovel needs more (not occupied, not visible) is Unknown |

### 5.2 Recommended architecture: "P-1, displayed pending cursor"
1. **State (DLL only):** `pending = {item: decoy|shovel, owner: wheel, target class: terrain[/snow]}`.
   - Set by a wheel step in a terrain context. Cleared by a wheel step back to Move, a right-click, Esc, any player key or knapsack choice, a commando change, leaving the context, a menu, a mode change, or load/restart.
   - **The panel stays in state 2 (Move).** No item is selected, so nothing is deployed and a click is the original Move click.
2. **Cursor:** at the H-1 site, after the game's resolution, while `pending` is set and the game's own record is the plain movement arrow (`CUR_ARROW`, so climb, use, hand and interface cursors always win):
   - set a chosen record with *SetCursorRecord* `0x5EC2A0` (record only; **not** *SetGameCursor* `0x603AE0`, which also writes the pick mask);
   - force the push, as H-1 does.
   - The next frame's resolution resets the record by itself, so nothing persists when `pending` is cleared or the DLL stops.
3. **Artwork:** reuse an existing record whose meaning fits (candidates to be judged by the user, e.g. `CUR_USAR` for "use here"), or an unused image if one turns out to be suitable. New artwork would need a new record (memory the game owns) or an overlay, and neither is authorised.
4. **Click:** passed on unchanged (Move). The Stage 5 sequencer (§6) performs the item after verified arrival. With no sequencer, the pending state must not be offered at all.
5. **Interface transitions:** over the interface (portraits, knapsack, buttons) the game's own record is not the plain arrow, so the override stops by itself. Menus and pause: H-1's mode guard.

### 5.3 Required changes and approvals
- **H-1 as a permanent, enabled hook** (today: an experiment, off by default), extended with the record override. This is a new runtime-patch use: approval needed.
- A terrain wheel cycle `[Move, Decoy]` / `[Move, Shovel, Decoy]` with a pending-action owner (4.5 report §9.2).
- The Stage 5 sequencer: without it a pending cursor would promise an action that never happens.
- An artwork decision.

### 5.4 Risks
- **Cursor ≠ action until the sequencer exists:** see 5.3.
- **Pick mask:** the override must leave the mask alone. The record setter does; the full setter does not. A wrong mask changes what the next pointer evaluation can pick.
- **Hotspot:** a borrowed record has its own hotspot; the arrow's is the tip. A pending cursor with a centred hotspot could make the player aim differently from the Move click point, which is the arrow's tip.
- **Climb/use/hand:** they must keep priority. The rule "override only over the plain arrow" gives that.
- **Animation:** the global frame timer is shared. Forced pushes restart it, so the animation of the override record is the record's own, restarted when it appears (as on a mode change).
- **Without H-1:** a pending cursor could only be shown by selecting an item, which deploys the decoy. The pending cursor therefore **depends on a hook**; there is no hook-free equivalent with original artwork.

## 6. Stage 5.1 implementation proposal (§7; not implemented)
Builds on the 4.5 report §10 and G.12.4. **Scope of 5.1: the decoy only, Green Beret only, single player.**

### 6.1 Flow
1. **Intent:** a pending Decoy (§5) is set, and the player left-clicks ground point P.
   - The DLL records: commando, P (world mouse `+0x164`), the click's time, the panel state (2), and the next frame's order.
   - **The click is passed on unchanged**, so the game starts its own Move.
2. **Identify the Move order:** in the first drain after the click is applied, the unit's active user action `unit+0x33C` must be a **new** `ClassAUGoto` object (vtable `0x6DD1B4`) in phase 2.
   - Its stored destination `+0x30/+0x34` must equal P, or the game's adjusted point (if adjusted: Hypothesis "P not valid" → drop the intent).
   - Identity: address + vtable + the destination.
   - **No matching order → drop the intent** (e.g. the click went to the interface, or the game chose another action).
3. **Watch the order at every drain** (the 15 ms context timer should give at least one look per frame; to be validated in step 6.3.1). **Drop on:**
   - any new player input (click, key, knapsack, wheel, right-click);
   - another active order; the order no longer in phase 2 without arrival;
   - a commando change; engine mode ≠ 0; load/restart; death; unit flags such as carrying or buried.
4. **Arrival evidence, both required:**
   - (a) the same order seen in phase 2 with arrived `+0x164 == 1` (the game's own arrival callback, G.12.4);
   - (b) in the next drain, the order has finished (phase 0) and the unit stands within 1.2 × its radius of the destination.
   - **Failure:** blocked, path failed (the game's "voice 3" path), cancelled by a right-click or replaced: phase 0 without (a). → drop.
   - **Missed window:** never seen with (a) → drop. Safe by default; it costs a placement, never an unwanted one.
5. **Revalidate**, all at once:
   - the decoy slot is available (`DISPONIBLE`) and its count is not zero;
   - the panel unit is the commando; state 2; no queued input; no button held;
   - the ground under the commando is valid for the item (snow, for the shovel later).
6. **Perform once:** the approved `OnCommand(5, 0x25)` (Option E). The game places the decoy by its own rules, at the commando's feet. The DLL writes no game data.
7. **Verify** that a decoy element appears in the element list within N frames. Log the result; clear the intent in every case. No retry.

### 6.2 Safety properties
- Never deploys after a cancel, a failure, an unreachable stop or a replacement command. Never deploys twice. Never deploys from hover.
- Never intercepts, delays, suppresses or replays a click: the click is the original Move.
- A switch, off by default (e.g. `CEC_MOVE_PERFORM=1`), until the user approves it after manual testing.

### 6.3 First steps of 5.1 (each with tests)
1. **Runtime validation of the arrival evidence (G.12.4):**
   - plain moves: reachable, unreachable, blocked, cancelled, replaced, run;
   - is phase 2 + arrived seen in exactly the arrival cases?
   - If the window can be missed, measure how often.
2. A read-only "move-and-perform dry run" diagnostic: logs "would place now" without calling anything.
3. Only then the guarded `OnCommand` call behind the switch.
4. In-game tests for every drop condition; manual check by the user.

### 6.4 Decisions needed from the user before 5.1
- Approval of the sequencer as a new automatic trigger class: an internal call after a player click, on arrival.
- The pending-cursor approach (§5, needs a permanent H-1-type hook) or a provisional cue without a cursor (e.g. none: the player knows the wheel position). The latter makes the action invisible and is **not recommended**.
- The artwork choice.

## 7. Other changes
- **Menu-transition click rating (D76):** a click made while the DLL's last look saw a menu, pause or loading screen is not rated. Found in the 4.5 K0 manual log: the ESC menu's exit button was rated `MISMATCH`. Diagnostic only.
- **Version** `0.4.6-stage4.6-test`. **Stats line** extended: menu clicks, pointer re-evaluations (sent / not needed / expired), H-1 statistics.

## 8. Automated validation
DLL `f240703329bcb608…` (110 592 bytes). Regression script: scratchpad `regress46.sh`. Logs: `logs/s46r_*` (full run), `logs/s46x_*`/`s46y_*` (re-runs after harness fixes).
- Environment: wine-staging 11.22 in `prefixes/cec-test` on the private display `:73`; GE-Proton 11-9 in `prefixes/cec-proton`.

### 8.1 Results

| Area | Configuration | Result |
|---|---|---|
| Offline: unit tests, Wine forwarding, compatibility guard, exports | — | 269/269, 15/15, guard ok, 189/189 exports |
| Stage 3 in-game suite | `CEC_INTERNAL=0` (exact Stage 3), `CEC_CONTEXT=0`, context on, context + diagnostics, **H-1 on** | 65/65 in each (context + diagnostics: after the F2 harness fix, §8.2) |
| 4.1 target checks / 4.2 experiments | context off | 21/21, 28/28 |
| 4.3 context checks | default; Stage 4.3 timing rule; **H-1 on** | 48/49 (harness, §8.2; the same check passed 4 of 5 targeted repeats), 49/49, 49/49 (twice) |
| 4.4 intent (per-enemy memory) / memory off | default | 26/26, 2/2 |
| 4.4 timing measurements, performance | default | measured (no regressions); perf 3/3, deciding evaluation mean 314 µs |
| Features disabled | `CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1` | pass; K1 logs "off" with the context or the internal calls disabled |
| **K1 default** | no variable | 21/21 (re-run `s46y`, incl. the startup line). First re-run 20/21: harness, §8.2 item 5 |
| **K1 with H-1 on** | `CEC_CURSOR_H1=1` | 21/21 |
| **Explicit K0** | `CEC_IDLE_DISARM=0` | 6/6 (incl. the startup line; the knife stays armed after the walk and the explicit stab) |
| Presented cursor vs screen capture (CP-0) | default | 11 agree, 0 disagree, 8 not comparable |
| **4.6 cursor: pointer re-evaluation** | default | 5/5 (twice): animated knife 43–104 ms after the automatic selection; wheel variant = 1 px move variant; animation advances |
| **4.6 cursor: switch off** | `CEC_HOVER_REFRESH=0` | 3/3 (after the test fix, §8.2): no re-evaluation sent; the still knife lasts > 1 s again |
| **4.6 cursor: unmodified game** | `CEC_DISABLE=1` | reference: selection → animated knife 147–397 ms over three sessions (the game's own re-evaluation; its timing varies) |
| **H-1 on** | `CEC_CURSOR_H1=1` | 4/4 (twice): installed after the code checks; record → display 0 ms (n 28 + 16); animation advances; removal logged at exit |
| **H-1 off** baseline | default | record → display: automatic median 51–98 ms, manual 49–75 ms |
| **GE-Proton 11-9** | Stage 3 suite; 4.3 hover; 4.4 intent; K1 default; K0; 4.6 cursor; H-1 | 65/65 (after the F2 fix), 8/8, 10/10, 8/8, 4/4, 5/5, 4/4 (record → display 0 ms; installed and removed) |
| Restart and mission load | every session loads Mission 1 from the menu; the K1 suite restarts the mission (ESC → New game → Restart mission) | pass. With H-1 the patch stays installed across restarts (frame counts continue, 2 frames outside play skipped by the guard); its removal and verification are logged at the Quit-menu exit (`H-1 removed (game window destroyed): original rel32 ffe1dbe4 restored and verified`) |
| Saving and loading a saved game | — | **not automated** (as in 4.5: manual only) |
| Native interface | Stage 3 suite: knapsack, portraits, top bar, ESC menu, Quit menu, clean shutdown | pass |

### 8.2 Genuine failures vs harness failures
- **Genuine mod failures: none found.**
- **Harness failures (investigated, fixed in the tests or explained):**
  1. **K1 suite run as K0 in the default session** (full run). The default startup line itself contains "CEC_IDLE_DISARM=0 restores K0", and the mode detection matched it. Fixed (`stage45_k1.py`). The behaviour seen in those runs was correct K1 behaviour.
  2. **F2 "knife approach to a walking soldier"** (context + diagnostics, and GE-Proton). The patrol stayed in the top band of the view: both aims clicked at y 129–134, where the game turns a knife click on a soldier into a walk to a point. A known engine/harness effect, noted in the test since Stage 4.3. Fixed: the click point itself must be below the band. 65/65 on re-run in both.
  3. **4.3 "one call only while the pointer stays on the soldier"** (1 of 1 full run, 1 of 5 targeted repeats). Each time, a Wine-generated pointer move at the previous position (ground) arrived *after* the test's moves onto the soldier, with an older message time. The DLL correctly undid the knife on that genuine pointer move and re-selected it when the test's resent hover arrived. Its re-evaluation came only after the undo, at the same ground position (DLL log `logs/s46_onecall_cec_mod.log`, 104.131–104.231 s).
  4. **`norefresh`** asserted that every trial keeps the still knife for more than 1 s. One trial got the game's own pointer event (the pointer was still moving when the knife was selected), which is the native "sometimes". The check now asserts that the switch is honoured (no re-evaluation sent) and that the still knife appears at least once.
  5. **K1 "explicit knife choice kept"** (one run): the test's pointer move back to open ground was not delivered (the helper stalled; the DLL's pointer stayed at the destination). K1 correctly refused ("pointer not over open terrain") and the knife stayed armed. The check also expects the refusal reason that only appears over ground. The next run passed 21/21.
  6. **First H-1 click measurement:** the mission was lost (mode 5) after a mid-sweep knife click walked the Green Beret towards the sentry. The run was stopped; its completed rounds were used.
- **Not tested automatically:**
  - climbing (as in 4.5: no climbable wall located near the test area);
  - network games (excluded by the guards);
  - native Windows;
  - the manual checks of §10.

## 9. Remaining limitations
- **Residual click race** (§4.2): H-1 reduces it (2 of 12 vs 6 of 12 measured mismatches) but cannot remove it without click handling, which is excluded.
- **H-1 is an experiment:** off by default; tested on wine-staging 11.22 and GE-Proton 11-9 only. Native Windows untested.
  - The patch depends on this exe's code. Any other exe or code state: not installed, logged.
- **The pointer re-evaluation** applies only to the DLL's own selection changes. The player's own X key on a resting pointer keeps the game's native delay (150–400 ms). Changing the player's own selections was not justified.
- **The game's own re-evaluation** after a key on a resting pointer has an Unknown source (G.12.1); its timing varied between sessions (147–397 ms).
- **Pending cursor and Stage 5.1** are proposals (§5, §6). Neither is implemented, and both need decisions.
- Unchanged from 4.5: Mission 1 geography limits the harness; climbing manual only; "target killed by another cause" unit-tested only; network games excluded.

## 10. Manual check (at most three essential checks)
**One session, three checks.** Start: `CEC_CURSOR_H1=1 tools/scripts/run_test.sh`. K1 is the default, H-1 is enabled for this session only, and the pointer re-evaluation is on by default.

| # | Check | Expected |
|---|---|---|
| 1 | **Knife cursor animation.** Several times, move the pointer from open ground onto an enemy and stop on him (do not move further). Also scroll the wheel to the pistol and back while resting on him | the knife cursor jiggles (animated) within a fraction of a second, **every time**; it is no longer sometimes a still image. The pistol shows its normal "in range / out of range" cursor without moving the mouse |
| 2 | **H-1 and the interface.** Play normally for a few minutes: hover enemies, terrain, the portraits, the knapsack and the buttons; open and close the ESC menu; move quickly from an enemy to open ground and click at once | cursor shapes, animation, tooltips and panel buttons look and behave as before; no flicker, freeze or crash. A quick click executes what the cursor showed (a remaining mismatch, if seen, is the residual race of §4.2; please note it) |
| 3 | **K1 default and a clean exit.** Kill an enemy with the knife, move the pointer to open ground and click; then quit the game through the menu | after the kill the arrow returns over ground and the click moves the Green Beret without a right-click; the game exits normally |

After the session: `cp game/working/cec_mod.log logs/manual_stage46_<date>_cec_mod.log`. The log must contain `H-1 installed` and `H-1 removed`.

## 11. Manual results (2026-12-18, approved)
One session with `CEC_CURSOR_H1=1` and the defaults (K1, pointer re-evaluation). Log preserved as `logs/manual_stage46_20261218_h1_cec_mod.log` (git-ignored; also the user's copy `logs/stage4_6_manual_h1.log`).

| # | Check | Result |
|---|---|---|
| 1 | Knife animates when stopping on enemies; wheel to the pistol shows its cursor without moving the mouse | PASS |
| 2 | Cursors, tooltips and buttons normal; quick enemy ↔ terrain transitions responsive | PASS |
| 3 | Knife kill, then open ground without a right-click: automatic knife clearing | PASS |

What the log shows (read-only diagnostics):
- `H-1 installed` at 0.048 s after code verification (rel32 `ffe1dbe4` → DLL); `H-1 removed (game window destroyed): original rel32 ffe1dbe4 restored and verified` at 383.4 s. 6600 frames, 105 forced presentations, 1 frame skipped by the guards (outside play).
- 26 clicks: 0 executed an action other than the cursor on the display, 0 at a boundary, 0 made before the new shape was on screen. 58 automatic calls, 0 refused.
- K1: 2 disarms, both confirmed by the game (4 → 2); 9 refusals, all for the documented reasons (approaching phase 3, stab phase 5, already cancelled phase 0).
- 25 pointer re-evaluations.
- Cosmetic: the final stats line is written after the removal and therefore says `H-1: not installed`; corrected in the next build to say `removed`.

