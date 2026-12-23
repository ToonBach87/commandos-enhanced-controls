# Stage 5.5: contextual shovel and move-and-bury for the Green Beret

Status:
- **Approved 2026-12-19** (D110) after the user's manual validation (3/3, §14) and visual review of the cursor sheets; the 16-row equipment cursor layout is approved for Shovel and Decoy. Committed on `stage-5.5`; local tag `stage-5.5-complete`. Approved DLL `builds/approved/winmm_stage5.5_ffd2ae9e.dll` (git-ignored).
- Branch `stage-5.5` (from `stage-5.4-complete`, `43d531e`).
- Exe SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`.
- Decisions D100–D110. Evidence: research notes G.15 (static) and F.19 (runtime).

Names of functions, fields and states are **analyst-assigned**, except RTTI class names (`ClassAUCamuflarse`, `ClassAUGoto`) and the game's own strings (`CAMUFLARSE`, `PALA.RLE`, `C_FLECHA.RLE`, FL_VISTOAUX, LAND/WATER/SNOW/DEEPWATER, …).

## 0. Stage 5.3–5.4 closure (§2)
- Commit `43d531e` on `stage-5.3` ("Stage 5.3-5.4: player-facing contextual decoy for the Green Beret (approved)"); local tags `stage-5.3-complete` and `stage-5.4-complete`; nothing pushed.
- Manual log preserved: `logs/manual_stage54_20261219_cec_mod.log` (git-ignored, sha256 `cd1db4b4…6e37`). Results recorded in the 5.3–5.4 report §15 and D99.
- Approved DLL: `builds/approved/winmm_stage5.4_10f9b16d.dll` (git-ignored). Exe hashes (original, working copy, Heroic) all `349fab97…`; the Heroic install has no mod files; no art in git.
- Branch `stage-5.5` created from that commit.

## 1. Summary
- **Contextual shovel, default on, no switches.** For the Green Beret in Move (idle):
  - ordinary ground: Move → Decoy → Move (unchanged from 5.4);
  - **snow the game lets him dig into: Move → Shovel → Decoy → Move**; both directions wrap; one step per physical notch.
  - Selecting Shovel changes nothing in the game (DLL state only); the cursor becomes the Move arrow with the original shovel knapsack art.
  - Left-click: the original Move. After the **confirmed arrival** (Stage 5.2 rule), the DLL revalidates and calls the game's own shovel command (`OnCommand(5, 0x21, 0)`, exactly the F key path) **once**; the game digs in (≈3 s animation), and the sequencer verifies that he is dug in.
- **Eligibility = the game's own rule (G.15.1)**: the shovel works only if the commando's own terrain sector is of type SNOW (2) and he is not seen by an enemy. The DLL reads the same sector record under the pointer that the game will give him there. No colours, no coordinates, no new rule.
- **Buried state:** detected from the game's own shovel order (phase 5 and `unit+0x21C` = 1). While the shovel order runs, the wheel and the automatic contextual selection do nothing; the original controls stay (right-click comes out). A real problem was found and fixed: the 5.4 wheel could select the knife while dug in, bypassing the game's disabled buttons (§6).
- **No new hook.** H-2 now carries two cursors (decoy and shovel), same site, same checks. After the user's review, both use a new layout rule: smaller art beside the arrow with a fixed 2 px gap, no overlap (§5; size awaiting approval). No other code patch, no game-state write.
- **Tests:** offline 413/413; new in-game suite `mod/tests/stage55_shovel.py` 72/72 on wine-staging and on GE-Proton; the full regression passes; two single checks in older suites failed once and passed on rerun (timing flakes, §9).

## 2. Burying eligibility (§4)
### 2.1 The game's rule (Confirmed, G.15.1)
`ClassAUCamuflarse` activate `0x4231D0` digs in if and only if:
1. the commando's current sector `unit+0xE4` exists and its type is 2 (SNOW), and
2. `unit+0x230` (the FL_VISTOAUX "seen" latch, G.15.3) is 0.

Otherwise the game refuses at once (voice 3, order finished). There is no other check: no destination (the shovel acts where he stands), no special case for boundaries, buildings or walls. If "seen" becomes true during the 3 s dig, the game aborts it (phase 6).

### 2.2 Investigated cases
| Case | Game rule | Mod |
|---|---|---|
| Snow (sector type 2, walkable) | digs in | Shovel offered (tested in game, 2 points) |
| Ordinary ground (type 0 LAND) | refused | not offered; Move ↔ Decoy (tested) |
| Water, deep water (types 1, 3) | refused | not offered; deep water is not walkable anyway |
| Snow/ground boundary | decided by the sector the commando stands in after the walk | offered exactly on the snow side; 3 boundary pairs tested on both sides (§9) |
| Snow that is not walkable / unreachable | never reached | not offered: the existing walk-direct test (the game would redirect the point) and the `CUR_ARROW` test |
| Buildings, objects, walls, climbable walls | not ground | not offered (target class ≠ ground, native cursor ≠ `CUR_ARROW`), as for the decoy |
| An enemy sees the commando | refused / aborted | not offered at the point; revalidated at arrival with the unit's own latch; an abort during the dig is reported as a failure, never retried |
| Destination at or near his own position | n/a | a click on the commando picks the commando (not ground): not offered. Short moves (14–22 units) arrive normally (F.19.3) |

- **Which surfaces are SNOW is the mission's own data.** Mission 1 has 42 SNOW sectors out of 552, all flagged walkable (0x80). Other missions' terrain (e.g. sand in the desert missions) is untested: whatever the mission marks as type 2 is offered, nothing else.
- **Prediction vs. revalidation:** at the hover the DLL reads the sector under the pointer (the world mouse's `+0x16C`, the same lookup the game uses to set `unit+0xE4`). At the arrival it rechecks the unit's own `unit+0xE4` type and `unit+0x230`, so the call is made only when the game's own test will pass (the game then makes the final decision; a refusal would be logged as a failure, no retry).

### 2.3 Test locations (mission 1)
- The Green Beret starts on the snow field (x ≈ 1000–1350, y ≈ 3480–3640). Snow: (1180,3550), (1100,3540) world, i.e. just south-west of him.
- Ordinary ground: south of the field (y > 3640, e.g. (1114,3693)) and west of x ≈ 1000.
- Not walkable: north of the start ((1260,3440)).

## 3. Original shovel behaviour (§7)
| Question | Finding |
|---|---|
| Key / knapsack | F, or the knapsack button: both `MSGW_COMMAND(0x47, 0x50000|0x21)` → `OnCommand 0x5EB370(5, 0x21, 0)` (game thread, thiscall on the interface controller; the same guarded internal call already approved in 4.2/4.3) |
| Internal action | `ClassAUCamuflarse` (vtable `0x6DC90C`), slot 0x21, ACCION 0x35 |
| Availability | DISPONIBLE 1, BEMPIEZAACTIVA 1, PARAM empty; the shovel is never used up |
| Terrain / state required | own sector SNOW, not seen (§2.1); the panel must accept the command (the command path applies its usual state rules) |
| Immediate action or order | an **order**: the panel goes to state 4 (armed 0x21); phase 1 → 7 (dig animation "CAMUFLARSE", 60 steps ≈ 3 s) → 4 → **5 (dug in, persists)** |
| Positive success | shovel order phase 5 and `unit+0x21C` = 1; the unit leaves two element lists (`+0x38` 0x1E → 0x0C) |
| Failure | refused: order finished at once (phase 0, voice 3). Interrupted during the dig (seen, right-click): phase 6 → 0 |
| Effects | cursor: `CUR_ARROW`; knapsack: every button except the shovel disabled; enemies do not pick him (he left the lists) |
| Coming out | the original right-click (panel handler → CanInterrupt + Cancel `0x423010`): out at once, panel 2, back in the lists. F again, left-click on the ground, X: no effect (F.19.4) |

## 4. Wheel cycle (§5)
| Situation (Green Beret, single player, Move, idle) | Wheel |
|---|---|
| Ordinary open ground | Move ↔ Decoy (5.4, unchanged) |
| Snow where the shovel is offered | Move → Shovel → Decoy → Move (up); Move → Decoy → Shovel → Move (down) |
| Snow, decoy out | Move ↔ Shovel |
| Neither offered | Move only (logged why) |
| Enemy, friend, object, item selected, order running | the Stage 4.4 cycle, unchanged |
| **Shovel order running (digging / dug in)** | **ignored** (logged); no selection |

- Implemented as one 3-entry cycle (0 Move, 1 Shovel, 2 Decoy) in the existing `cec_cycle` with per-point availability: no separate shovel infrastructure.
- Switching between Shovel and Decoy while pending changes only the sequencer's pending item (`cec_seq_switch`, PENDING only).
- Pending rules are the 5.4 rules, applied to whichever item is pending: it ends when the point stops offering that item.
  - Pending Shovel, pointer onto ordinary ground: ended (Move cursor), and **not restored** on returning to snow (D99).
  - Pending Decoy, pointer from ordinary ground onto snow: **kept**, because the decoy is still offered there; the wheel then continues in the snow cycle. Not ambiguous: the decoy cursor stays on screen and the same click rules apply.
- Original keys and knapsack: unchanged (F, Q, X, G, …). Any non-camera key ends a pending item, as in 5.4.

## 5. Equipment cursors (§6; layout refined after the user's review, D108–D109)
- Sources, read at runtime from the user's `WARGAME.DIR`: `CAMUFLAR.WAD\PALA.RLE` (81×80) and `SENUELO.WAD\SENUEL.RLE` (73×101), each with its own palette. Nothing is written or distributed.
- **First version (reviewed by the user):** 28 rows in the lower-right corner with the arrow drawn over the art. The arrow obscured the shovel; the decoy needed more spacing.
- **Layout rule now (`cec_art_layout`, the convention for every future equipment cursor):**
  - box = the native 42×32 Move cursor box; the arrow and its hotspot exactly as the game's Move arrow;
  - art scaled to `icon_h` rows, aspect ratio kept, original palette colours and translucency kept;
  - isolated single pixels left by scaling are dropped (the decoy's thin sound arcs otherwise become specks that set its spacing);
  - bottom-aligned, where the Move cursor's own star sits, then slid in from the right until **2 clear pixels** remain to the arrow (8-neighbour distance): never overlapping, the same spacing for every item;
  - an item that cannot be placed that way has no cursor and is not offered.
- **Why the box is not enlarged (G.15.5):** the game sizes the cursor's save-under buffer and draw rectangle from the image it selects (`0x637230`). H-2 swaps the image only at the draw, so a larger cursor would be clipped or leave unrestored pixels. Enlarging needs game-state writes or a hook at set time: not done, approval required.
- **Size reference:** the Move cursor's star is 149 px, bounding box 19×18 (x 23..41, y 13..30), in the pocket right of the arrow's shaft. That pocket is all the free room.
- **Sizes tested** (gap 2, native box):

| Rows | Reduction | Shovel | Decoy |
|---|---|---|---|
| 28 | — (first version) | overlapped the arrow | overlapped slightly |
| 22 | −20 % | does not fit (mock-up only) | 16×22 fits |
| 21 | −25 % | does not fit (mock-up only) | 15×21 fits |
| 20 | −30 % | does not fit (mock-up only) | 14×20 fits |
| **16** | **−43 %** | **16×16 at (26,16)** | **12×16 at (26,16)** |

- **Provisional default: 16 rows for both** (`CEC_ART_ICON_H`), the only height at which both fit; same position, same gap, star-sized. **Final size: for the user to approve.** A per-item height (e.g. shovel 16, decoy 20) is a small change if preferred.
- Comparison sheet (git-ignored, game art): `logs/stage55_shots/cursor_sizes_1x.png` (native) and `cursor_sizes_8x.png`. It shows the original Move cursor with its star, the first version, −20/−25/−30 % (shovel as mock-ups on a 48×34 canvas, red frames; the game's box edge dashed) and the 16-row fit, on snow and dark ground.
- In-game screenshots of the new cursors: `logs/stage55_shots/` (`shovel_cursor_*`, `decoy_cursor_*`, native and 8×).
- **Validation of the layout (DLL `ffd2ae9e…`, 2026-12-19):**
  - Offline: 419/419 and 15/15 (new art checks: placement at the gap, bottom alignment, no item pixel within 2 px of the arrow, no fit → no cursor, invalid layouts rejected, isolated pixels dropped, mock-up box encodes).
  - wine-staging: 4.6 cursor 5/5, H-1 4/4, norefresh 3/3, native 1/1; presented cursor = screen at every click (18/0); 5.3 47/47 (+ dctx0, h2off, noart, trunc, bad palette); 5.5 72/72 (+ noart, shovel_off).
  - GE-Proton 11-9: cursor 5/5, H-1 4/4, 5.3 47/47, 5.5 72/72.
  - On screen: >90 % of each composite's opaque pixels at the pointer (the suites' cursor match); after the pending action ends, no shovel art remains and the original arrow is back. The composite keeps the game's 42×32 box, so clipping, save-under and screen-edge handling are the game's own, unchanged.
- Drawn by H-2 (the approved site `0x636FAA`); `cec_h2_install` takes a list of item cursors. **No additional hook.**
- Missing or invalid art: that item is not offered; the other is unaffected. Tested with `CEC_TEST_SHOVEL_ART_FAIL=1`, missing and truncated `WARGAME.DIR`.

## 6. Buried state (§9)
- **Detection:** the unit's current order is `ClassAUCamuflarse` (vtable check). Phase 1/7/4 = digging; phase 5 + `unit+0x21C` = 1 = dug in.
- **Problem found and fixed:** in a dug-in state the 5.4 wheel still called `OnCommand(5, 0x07)` and selected the knife (4 → 5), although the game disables every button except the shovel while dug in. `OnCommand` does not check those buttons; the hot-key path does.
  - Fix: while the shovel order is active, the wheel does nothing (logged once per notch), and the automatic contextual selection computes nothing actionable (counted, not applied). This holds even with the contextual features off.
- **Remaining controls (original):** right-click comes out; F does nothing; left-click on ground does nothing; other items' keys do nothing. The mod changes none of this.
- **Mouse moves and wheel never make him come out.** Tested.

### 6.1 Contextual emerging: options (deferred, not implemented)
- (a) Left-click on ground while dug in = come out and walk there. It needs the game's own Cancel called by the DLL (a new internal call) followed by the original Move; needs approval.
- (b) A wheel entry "Come out" while dug in. Needs a cursor and the same internal Cancel; needs approval.
- (c) **Keep the original right-click (recommended for now).** It is one click, it is what the manual describes, and it has no risk of an accidental exit.

## 7. Sequencer integration (§8)
1. Hover snow, wheel to Shovel: `cec_seq_arm(…, 0x21)` (PENDING; DLL state only).
2. Click: passed on unchanged; accepted only if H-2 drew the shovel cursor at that point (`cec_h2_on_screen()`); bound to the new Move order (same rules as the decoy: no adjusted destination).
3. Arrival: the Stage 5.2 rule (arrived flag at step a, finished at a+1, no unobserved step).
4. Revalidation: Green Beret, panel 2, no order, shovel slot available (DISPONIBLE, ACCION 0x35), **own sector SNOW, not seen**, at the destination.
5. `OnCommand(5, 0x21, 0)` once; success only if the new order is the shovel in phase 1. Then VERIFY (window 100 steps, covering the 60-step dig) until phase 5 + `unit+0x21C` = 1 → "dug in".
- Cancellations: all the 5.2/5.4 ones (replacement click, right-click, failure, invalid equipment, adjusted destination, missed steps, death, commando change, restart, load, any non-camera key). An interruption during the dig is reported as a failure; **never retried**.
- Camera: arrow keys and edge scrolling during pending and walking do not cancel (tested).
- Destinations at the commando: a click there selects the commando (not ground), so the shovel is never offered; F is the way to dig in place. Very short moves keep the full arrival rule.

## 8. Switches
| Variable | Effect |
|---|---|
| (default) | decoy and shovel contextual actions on |
| `CEC_SHOVEL_CONTEXT=0` | shovel off; exactly the 5.4 behaviour (Move ↔ Decoy everywhere) |
| `CEC_DECOY_CONTEXT=0` | the whole terrain wheel off (decoy and shovel; Stage 4.6 behaviour), as before |
| `CEC_CURSOR_H2=0` | H-2 off → both off |
| `CEC_TEST_SHOVEL_ART_FAIL=1` (with `CEC_TEST_HOOKS=1`) | test only: the shovel art is treated as unavailable |

## 9. Test results
### 9.1 Stage 5.5 suite (`mod/tests/stage55_shovel.py`, session `CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1`)
**72/72 on wine-staging 11.22 and 72/72 on GE-Proton 11-9** (final build `36df1686…`).

| Group | Covers |
|---|---|
| startup | both cursors composed from the install; shovel code verified; H-2 with both cursors; both features on |
| terrain | 10 points: 2 snow, 1 ground, 1 not walkable, 3 boundary pairs. At each point, the game's own sector type under the pointer and the wheel offer agree (shovel exactly on walkable SNOW) |
| wheel | Move → Shovel → Decoy → Move and Move → Decoy → Shovel → Move; panel 2, no order, nothing called, decoy held. Shovel and decoy cursors on screen over snow (100 % of the composite); back to Move: no shovel art, arrow present; pointer moves keep the pending shovel; two notches in one go |
| transitions | pending Shovel ended on ordinary ground and not restored on return; pending Decoy kept onto snow (its cursor shown); the wheel then continues in the snow cycle; ended on the commando himself, on not-walkable ground, by X (the player's knife), by a right-click, by F (the original F then digs in, no sequencer call) |
| success | dug in once after the confirmed arrival, with camera arrow keys while pending and while walking (the camera really moved); the call came after the arrival; he stands on SNOW; the edge-scrolling and double-click (run) variants |
| dug in | panel 4, shovel armed; the game's own buttons: only the shovel enabled; the wheel ignored (logged); X, left-click on ground: nothing; the sentry under the pointer: no automatic knife; right-click: out (panel 2, `+0x21C` 0, back in the lists); then offered again; no retry |
| negative | right-click during the walk; replacement click; unobserved arrival (test hook); right-click during the dig (the game interrupts it: one call, failure reported, no retry); pointer onto ordinary ground and click in one burst (the click is not accepted as a shovel click); mission restart during the walk; mission restart while dug in |
| original | F on snow: animation phase 7, then dug in; only the shovel button enabled; F again: nothing; right-click: out; F on ordinary ground: refused at once |
| sessions | `CEC_TEST_SHOVEL_ART_FAIL=1`: shovel off, decoy on, Move ↔ Decoy on snow, F works (6/6). `CEC_SHOVEL_CONTEXT=0`: the same (5/5). Missing or truncated `WARGAME.DIR`: both off (5.3 sessions below) |

- Development runs before the final build: 62/70, then 46/47. All failures were test-harness issues, fixed in the test:
  - an off-screen fallback that scrolled twice;
  - the "arrow only" check counting arrow pixels that overlap the shovel art;
  - a restart during a walk too short to catch;
  - an on-screen bound stricter than the map view.
- DLL change made from these runs: the end log line for VERIFY now reads "called once, … NOT confirmed (no retry)" instead of "NOT used".

### 9.2 Full regression (scratchpad `regress55.sh r55 all`, logs `logs/r55_*`)
| Suite | Wine-staging 11.22 | GE-Proton 11-9 |
|---|---|---|
| Offline (`run_tests.sh`: native unit tests, art tests, exports) | 413/413, 15/15, exports 189/189 | — |
| Stage 3 suite, `CEC_INTERNAL=0` / `CEC_CONTEXT=0` | 65/65 / 65/65 | — |
| Stage 3 suite, context on / + diagnostics / H-1 off (`CEC_DECOY_CONTEXT=0`) | 65/65 / 65/65 / 65/65 | 65/65 |
| 4.1 target diagnostics / 4.2 experiments | 21/21, 28/28 | — |
| 4.3 context (`CEC_DECOY_CONTEXT=0`) | 48/49; rerun alone 49/49 | hover 8/8 |
| 4.3 context, Stage 4.3 timing rule | 49/49 | — |
| 4.4 intent (**decoy and shovel on**) / memory off | 25/26; rerun alone 26/26 / 2/2 | memory 10/10 |
| 4.4 timing (measurement), 4.3 performance | rc 0, 3/3 | — |
| Feature disabled (`CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`) | 2/2 each | — |
| 4.5 K1 (default) / K0 | 21/21 / 8/8 | 8/8 / 4/4 |
| 4.5 presented cursor vs screen | pass (10 agree, 2 boundary) | — |
| 4.6 cursor refresh / H-1 / no refresh / native reference | 5/5, 4/4, 3/3, 1/1 | 5/5, 4/4 |
| H-1 off latency | 3/3 | — |
| 5.1/5.2 | 33/33 | 22/22 |
| 5.3/5.4 (`CEC_SHOVEL_CONTEXT=0`, D107) | 47/47; off sessions `CEC_DECOY_CONTEXT=0`, `CEC_CURSOR_H2=0`, missing art, truncated art: 3/3, 3/3, 4/4, 4/4; palette refusal 3/3 | 47/47 |
| **5.5** | **72/72**; no-art 6/6; shovel off 5/5 | **72/72** |

- **4.3 "hover, then click after ≥ 150 ms … from 200 ms rated consistent":** at the 200 ms step the game's own resolved cursor was already `CUR_ARROW` and the panel in state 2: the patrolling target had left the pointer. The same check failed in earlier regressions (`s433`, `s44_rule43`, `s44f_rule43`, `s53a`). Only the knife/Deselect path was involved (no terrain-wheel or shovel line); the session had the terrain wheel off.
- **4.4 "rapid A/terrain alternation ending on terrain: Move":** the DLL deselected on the final ground point (2 ms after the move). 46 ms later, with no further pointer move, the game's own pick under that point reported the sentry (the ground point lies beside his silhouette), and the knife/pistol was selected again. No terrain-wheel or shovel code ran in that sequence. The harness also logged 8 resent hover moves (helper stalls) in this session.

### 9.3 Untested / limits of the tests
- Other missions' snow (and whatever terrain other missions mark as type 2).
- "Seen" refusal at the arrival (needs an enemy to see him exactly then; logic only, plus the game's own abort during the dig, which is tested via the right-click interruption path).
- Death during the walk (same code path as 5.2/5.3, tested there; not repeated).
- Native Windows; multiplayer (excluded, as for all internal calls); pixel formats other than the one H-2 verifies.

## 10. Files changed
- `mod/src/cec_move.c/.h`: shovel code verification, availability, unit terrain, shovel phase, perform and result.
- `mod/src/cec_seq.c/.h`: `cec_seq_switch` (pending item change).
- `mod/src/cec_h2.c/.h`: several item cursors (`cec_h2_item`, `cec_h2_has`, `cec_h2_item_draws`).
- `mod/src/cec_art.c/.h`: comments (the shovel entry is now used).
- `mod/src/cec_main.c`: 3-entry terrain cycle, shovel offer/pending/sequencer branch, dug-in guards, switches, stats, version `0.5.5-stage5.5-test`.
- `mod/tests/test_native.c`: 5.5 cycle and switch checks. `mod/tests/stage55_shovel.py`: new suite. `mod/tests/stage53_decoy.py`: `composite(item)`.
- Docs: this report, G.15, F.19, D100–D109, handover, roadmap, toolchain, CLAUDE.md.

## 11. Limitations
- Shovel offered only while idle (state 2, no order), like the decoy (approved sequencer arming rule).
- Only mission 1 terrain was examined in game; other missions' SNOW sectors are the game's own data and untested.
- "Seen" at the hover is not predicted (the latch belongs to the commando, not the destination). If an enemy sees him at arrival, the DLL does not call; if during the dig, the game aborts it. Both are reported, never retried.
- Native Windows, multiplayer and other pixel formats: unchanged limitations from 5.4 (untested / excluded / H-2 refuses).

## 12. Readiness for Stage 5.6
- Stage 5.6 has no defined scope yet (roadmap). Not started.
- What 5.5 leaves ready: the terrain cycle takes further entries; H-2 takes further item cursors; the sequencer is item-agnostic (one perform/verify branch per item); the dug-in guard is a template for other "busy" orders.
- Candidates from `docs/controls_design.md` §5, each needing its own investigation and approval: contextual emerging (§6.1), body pickup/carrying, climbing, contextual decoy retrieval.
- Review points closed: the cursor legibility (§5, 16-row layout approved, D110). Still idle-only for the shovel, like the decoy. Emerging stays the original right-click (D110).

## 13. Deployed test build and manual checks
- First test DLL `36df1686…` (28-row cursors). After the cursor review, test DLL `ffd2ae9e…` (16-row layout, D108–D109) installed in `game/working/`; copies `builds/winmm_stage55_layout16.dll` and, approved, `builds/approved/winmm_stage5.5_ffd2ae9e.dll` (git-ignored).
  - `comandos.exe` hashes: original, working copy and Heroic all `349fab97…0dd7`; no winmm/cec files in the Heroic install. Screenshots with game art stay in the git-ignored `logs/stage53_shots/`.
- Launch: `tools/scripts/run_test.sh` (no switches; decoy and shovel are on by default).
- Manual checks (mission 1, Green Beret selected, Move). He starts on the snow field; ordinary brown ground lies further south.
  1. **Cycle and cursor.** Hover snow a short way south-west of him. Turn the wheel: Shovel (arrow + shovel), then Decoy, then Move. The other direction reverses the order. Nothing happens to the commando. With Shovel shown, move the pointer south onto the brown ground: the plain Move arrow returns, and it stays Move back on snow. On the brown ground the wheel offers only Decoy.
  2. **Move-and-bury.** On snow, select Shovel and click a point a few steps away; scroll with the arrow keys during the walk. He walks there, then digs in (≈ 3 s) only on arrival. While he is dug in, the wheel and mouse movement do nothing. A right-click brings him out.
  3. **Cancel.** Select Shovel, click a farther snow point, and right-click during the walk: he stops, and he does not dig in.

## 14. Manual validation (user, 2026-12-19)
Session with the test DLL `ffd2ae9e…` (16-row equipment cursors), default settings.
- Log preserved as `logs/manual_stage55_20261219_cec_mod.log` (sha256 `87f2017e…0b1c`, git-ignored). 157 lines, no WARNING or FATAL.

| Check | Result | Log evidence |
|---|---|---|
| 1. Snow wheel cycle, revised cursor art, pending Shovel ends on leaving snow | PASS | Shovel and Decoy cursors composed at 26,16 with a 2 px gap; 10 Shovel offers by the wheel in both directions, every one "nothing called"; 4 × "pending shovel ended, back to Move: not snow (terrain sector LAND)" |
| 2. Move-and-bury, camera during the walk, dug-in protection, original right-click emerging | PASS | Moves #1 and #3: arrival confirmed (0.9 from the destination), `OnCommand(5, 0x21)` once each, dug in confirmed (phase 5, `unit+0x21C` = 1); 14 camera keys during sequences; 23 wheel steps ignored while digging or dug in; "the shovel order ended (the commando is out)" after the original right-click |
| 3. Right-click during the walk: no burying | PASS | Move #4: "right-click during the sequence - shovel NOT used by the sequencer"; movement stats: 1 cancelled, 0 logic steps not observed |

Also: H-1 and H-2 removed and verified at exit; 0 automatic selections refused. The user reviewed the native and 8× comparison sheets and approved the 16-row layout for both items. Retain the original right-click to emerge; no automatic emerging (D110).
