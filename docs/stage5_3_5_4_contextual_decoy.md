# Stage 5.3–5.4: the contextual decoy for the Green Beret

Status:
- **Approved 2026-12-19** (D99) after the user's manual validation (3/3, §15). Committed on `stage-5.3`; local tags `stage-5.3-complete` and `stage-5.4-complete`. Approved DLL `builds/approved/winmm_stage5.4_10f9b16d.dll` (git-ignored).
- Branch `stage-5.3` (from `stage-5.2-complete`, `97b2867`).
- Exe SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`.
- Decisions D90–D98. Evidence: research notes G.14 (static) and F.18 (runtime).

Names of functions, fields and states are **analyst-assigned**, except RTTI class names (`ClassAUGoto`, `ClassAUManejaSegnuelo`) and the game's own strings (`C_FLECHA.RLE`, `SENUEL.RLE`, `CUR_COGER`, …).

## 1. Summary
- **The player-facing contextual decoy works without terminal commands or switches** (default on).
  1. Hover open ground: Move, as before.
  2. One wheel notch: Decoy. The cursor becomes the game's own Move arrow with the decoy's original knapsack art beside it.
  3. Another notch (either direction): back to Move.
  4. Left-click a destination: the click is passed on unchanged and is the original Move (original pathfinding).
  5. After the confirmed arrival (Stage 5.2 rule), the game's own decoy action runs once and the decoy is dropped.
  6. Afterwards: Move again; the decoy is no longer offered while it is out.
- **Wheel cycle over open ground: Move ↔ Decoy**, both directions, wrapping, one step per physical notch (D29 handling unchanged).
  - Selecting Decoy changes nothing in the game: panel state 2, no order, no call, decoy held. Decoy is pending in DLL state only.
- **Conservative pending rules:** the pending decoy ends at once (and never comes back by itself) when:
  - the pointer leaves open ground (enemy, object, friend, interface, a climbable wall, ground the game would redirect);
  - any key, button or wheel step, except the unmodified camera arrow keys;
  - the commando, mission or game state changes.
  - A click while the decoy cursor is not actually on screen for that exact point is passed on as an ordinary Move, without the decoy.
  - So an invisible pending decoy can never turn an attack into a move-and-deploy.
- **Cursor:** composed at start-up from the user's own `WARGAME.DIR`. It uses the cursor archive's Move arrow and the knapsack image `SENUELO.WAD\SENUEL.RLE` with its palette, downscaled to 28 px high.
  - It is drawn by the game's own blitter through a new, narrowly scoped hook **H-2**: one rel32 at `0x636FAA`, byte-verified, restored at exit.
  - Nothing is written to disk; no artwork is distributed.
- **Camera:** the arrow keys (statically shown to be camera-only in play) and edge scrolling no longer end a pending or running sequence. Every other key still does.
- **Tests:** a new in-game suite `mod/tests/stage53_decoy.py` covers wheel, transitions, success, negative, original controls, load, feature-off sessions, missing and invalid art, and the H-2 palette refusal. It passes 45/45 on wine-staging and 42/42 + 16/16 on GE-Proton. The full regression passes except two known harness flakes (one passed on rerun; §9).

## 2. Wheel cycle (§4)
| Situation (Green Beret, single player, gameplay) | Wheel notch |
|---|---|
| Pointer over open ground, Move (state 2, no order), decoy available and eligible | Move → **Decoy** (pending, DLL state only) |
| Decoy pending | Decoy → **Move** (either direction: a 2-entry cycle wraps) |
| Pointer over open ground, decoy not offered (decoy out, unavailable, commando busy, point not walkable or redirected, other native cursor, H-2 unusable) | nothing happens; the log says why (`terrain wheel +1: Move only - decoy not offered: …`) |
| Pointer over an enemy, friend, object or body | the Stage 4.4 cycle, unchanged (knife/pistol, per-enemy memory) |
| An item selected/armed (state ≠ 2) or an order running | the Stage 4.4 cycle, unchanged |
| Other commandos, network game, menus | unchanged |

- **Changed behaviour (D91):** over open ground in Move, the wheel used to select Knife/Pistol (Stage 3/4 behaviour). With the contextual decoy on, the ground cycle is Move ↔ Decoy instead.
  - Knife/Pistol remain on X/G, the knapsack, the wheel over enemies, and the wheel when an item is already selected.
  - With the feature off (`CEC_DECOY_CONTEXT=0`, `CEC_CURSOR_H2=0`, or the art unavailable) the old behaviour returns exactly. This is tested.
- **Eligibility** (all must hold, rechecked on every pointer evaluation while pending):
  - H-2 installed and usable;
  - the Stage 5.2 decoy verifications (slot 0x25 = `IT_SEGNUELO` DISPONIBLE, action and item-table checks);
  - panel state 2 with no order;
  - the live target is open ground (`CEC_TGT_GROUND`), walkable without redirection (`CEC_WALK_DIRECT`);
  - the game's own resolved cursor there is `CUR_ARROW` (id 0x14). This excludes climbable walls (`CUR_PIOLET`) and other native contextual cursors.
- **Limitation:** Decoy is offered only while the commando is idle (no running order), as the approved sequencer's arming rule requires. To deploy at a new point while walking, the player stops first or uses Q.

## 3. Pending and transition rules (§4)
| Event while Decoy is pending | Result | Tested |
|---|---|---|
| Pointer moves over open ground | stays pending; the decoy cursor follows | yes |
| Pointer onto an enemy | ended; the ordinary automatic knife follows (Stage 4.3) | yes |
| Pointer onto a friend/commando or an object | ended | yes (commando; no object was on screen near the start: logic identical, target class ≠ ground) |
| Pointer into the interface (top band, knapsack) | ended | yes |
| Climbable wall (native `CUR_PIOLET`) | ended (cursor id ≠ `CUR_ARROW`) | logic only: no climbable wall near the mission 1 start (untested in game) |
| Ground the game would redirect | ended | yes (the adjusted point) |
| Wheel notch | back to Move | yes |
| Unmodified arrow key | ignored (camera) | yes |
| Any other key (X, G, Q, I, P, digits, ESC, …), Shift/Ctrl/Alt + arrow | ended; the key reaches the game unchanged | yes (X, Q, P) |
| Right-click | ended (and the game's own right-click) | yes |
| Other commando selected, mission restart, load | ended | yes |
| Left click with the decoy cursor on screen for that point | the original Move; sequencer CLICKED | yes |
| Left click without it (e.g. the click before the next evaluation) | passed on as an ordinary Move; pending ended | yes (counted in `decoy stats`) |

- The **cursor is the truth:** the sequencer accepts the click only if H-2 drew the decoy cursor in the last cursor draw, the point is eligible and the game's pointer is at the click position.
- Once ended, the pending decoy is never restored automatically; the player scrolls again. This is the conservative option that §4 asks for.

## 4. Cursor art (§5)
- **Source (loaded at runtime, read-only):** the user's `WARGAME.DIR` beside the exe.
  - `CURSORES.WAD`: the Move arrow shape, from the cursor images `C_TIERRA`/`C_INTROG`/`C_AGUA`/`C_AIRE`, with the cursor palette.
  - `SENUELO.WAD`: `SENUEL.RLE` (73×101) and `P_SENUEL.PAL`.
  - Loaded on the DLL's worker thread in ~1 ms; cached in memory; nothing written.
- **Composite (42×32 = the native Move cursor box):**
  - the original arrow (301 px, the common shape of the four arrow cursors, tip at (1,1)) is kept at its native position;
  - the decoy art is area-averaged to 20×28 and placed at (22,4), where the native Move cursor shows its star;
  - colours are snapped to colours the art itself uses (136 colours, no new colours, no smoothing beyond the downscale). Low-coverage pixels are transparent; mostly-shadow pixels use the game's own translucent run;
  - RLE: 969 bytes, the game's format.
- **Size:** about 32 px is not attainable inside the 42×32 box without covering the arrow (the box is the game's save-under size). The art is 28 px high (D96).
- **Hotspot:** unchanged by construction. The game positions the substitute exactly like C_FLECHA (same record, hotspot and 42×32 box), and the composite keeps the arrow tip at C_FLECHA's pixel (1,1). The in-game screenshots show the arrow exactly where the native Move arrow is drawn.
- **Missing or malformed resources** (file missing, truncated, corrupted, unexpected format; checked by bounded parsing, row-by-row decoding and exact sizes): the log says why, the contextual decoy is off and the wheel behaves as in Stage 4.6. All three cases were tested in game (§9).
- **Shovel:** the same loader composes `CAMUFLAR.WAD\PALA.RLE` (81×80; 28×28 at (14,4), 104 colours). Prepared and unit-tested only; no shovel action exists.
- **Screenshots** (actual game frames, captured from the private display; git-ignored because they contain game art):
  - `logs/stage53_shots/decoy_cursor_1x.png` and `_8x.png` (pending Decoy);
  - `logs/stage53_shots/move_cursor_1x.png` and `_8x.png` (after returning to Move: the native star again);
  - the composite itself: `builds/tools/cec_artpreview game/working/WARGAME.DIR 0x25 <prefix>` (`<prefix>_{grass,sand}_{1x,8x}.ppm`).

## 5. Cursor rendering: H-2 (§6)
H-1 cannot draw custom art: it only changes *when* a resolved cursor record is presented. H-2 is needed (D90).

| Topic | H-2 |
|---|---|
| Site | `0x636FA9`: `e8 b2 fd ff ff` = `call 0x636D60` inside `FUN_00636F30` (the cursor sprite draw; callers: the per-frame cursor draw `0x636FC0` and the mouse-move redraw `0x637390`). Only the rel32 at `0x636FAA..0x636FAD` changes |
| Original | `call 0x636D60`: thiscall, ECX = display, 8 stack args (surface, image, rect*, src*, shade, flags, p7 = palette override, p8), `ret 0x20`. It clips (`0x635080`), then the RLE blitter `0x635170` locks the display, takes the palette (`p7 ? p7 : image+0x30`, shade 0x10 → `[pal+0xA4]` via `0x625F40`), draws spans with `0x647C10` and unlocks |
| Replacement | the rel32 points to `h2_draw` in the DLL (thiscall, same 8 args, `ret 0x20`). It **always calls `0x636D60` with the same arguments**. Only when all of these hold does it pass a substitute *image* argument: pending decoy shown; H-2 usable; image non-null; surface 0 (the display); shade 0x10; flags 0; p7 = p8 = 0; engine mode 0; and the image is the validated `C_FLECHA.RLE` object (same address and pixel pointer as validated). No other control-flow change |
| Substitute | a copy of the live C_FLECHA image object (0x58 bytes). Its pixel data, row table, LUT and palette-object pointers point to DLL buffers: the composed RLE (game format), the table [live tag, 42, 32, row offsets], the 256-entry LUT, and a palette object whose `+0xA4` points to that LUT (the only field read for shade 0x10). Same size, same format: the game's own clipping, locking, blitting, save-under and hotspot apply |
| Thread | the game thread (window procedure / frame loop). Installed during the first gameplay message on that thread, so it never races the draw |
| Surface, palette, transparency | the game's RGB565 display surface via its own lock. The LUT is the cursor archive's palette, used unconverted as the game does. Transparency: `FF k` skip runs; translucency: `FE k` runs (the game's 50% blend) |
| First-draw validation | name `C_FLECHA.RLE`, 42×32, RLE flag, first row index 3, table size 140, table w/h. The live palette object's `+0xA4` equals the image's LUT pointer, and **the live 512-byte LUT equals the file's cursor LUT** (other pixel format or modified files → permanently unusable, logged, decoy no longer offered). Tested with `CEC_TEST_H2_BADLUT=1` |
| Interaction with H-1 | independent sites (`0x5EC062` vs `0x636FAA`), independent functions. H-1 presents a new cursor record in its frame; H-2 changes only the image drawn for the arrow record. Both on in all tests |
| Ownership and lifetime | all buffers are static in the DLL (no game heap). The live image is never written. The substitute is used only during the call; nothing is retained by the game |
| Installation | only if `CEC_DECOY_CONTEXT` and `CEC_CURSOR_H2` are not 0, the artwork composed, and the bytes verified: all of `FUN_00636F30` (0x88 bytes), the call target, and the prologues/paths of `0x636D60`, `0x635170`, `0x6351EA`, `0x625F40`, `0x647C10`. `VirtualProtect` (4 bytes), write, restore protection, `FlushInstructionCache`, read back. Any mismatch → not installed, logged, feature off |
| Restoration | at `WM_NCDESTROY` of the game window and at DLL detach (H-2 before H-1): restored only if the site still holds the DLL's value, then read back and logged (`H-2 removed … restored and verified`). Seen at every clean quit in the suites |
| Compatibility | requires the exact supported exe (byte checks). The exe on disk is never modified |
| Performance | one comparison chain per cursor draw; validation once (and again only if the image object changes). In tests ~20 000 draws per session, 0 refused |
| Failure behaviour | any failed check → the original image is drawn (the call is always made), the decoy is no longer offered, the reason is logged once |
| Wine/GE-Proton | identical on wine-staging 11.22 and GE-Proton 11-9 (§9) |

## 6. Sequencer integration (§7)
- Unchanged Stage 5.2 rules: binding to the click's Move order (applied click count, within 10 steps, accepted destination within 2 units of the requested point); arrival confirmed (arrived flag at step a, finished at a+1, every step observed); revalidation; one call of `OnCommand(5, 0x25)` (the Q path); verification; no retry.
- New: arming comes from the wheel (origin "wheel") instead of the test message. The click-time cursor check (§3) applies to wheel arming only. The test message keeps its 5.2 semantics and is registered only with `CEC_TEST_HOOKS=1` or `CEC_SEQ_DECOY=1`.
- Cancellation:
  - replacement click, right-click, failure or unreachable, missed steps, pause key, restart/load, other commando: tested;
  - invalid equipment (decoy gone before the call): revalidation, as in 5.2;
  - death: identity/lifecycle checks of 5.2 (not reproduced in game).
- After deployment: back to Move. The wheel then reports "decoy not available (slot 0x25 DISPONIBLE 0)"; no second call within 2 s, and none later.

## 7. Camera (§8)
- **Static (G.14.6):** in play, the arrow keys only scroll the camera.
  - The game polls them with `GetKeyState` (`0x62BBA0`).
  - Their key messages match no row of the gameplay hot-key table `0x772438`, and the item hot keys accept only unmodified letters A–Z.
  - Menus use them, but there the DLL has no sequence.
- **Rule (D94):** an unmodified `WM_KEYDOWN` of VK_LEFT/RIGHT/UP/DOWN is neutral for a pending or running sequence. With Shift/Ctrl/Alt held, or as `WM_SYSKEYDOWN`, it counts as a key and ends the sequence. No other key is whitelisted; PgUp/PgDn are chat keys (not camera) and still end it.
- Mouse movement and edge scrolling never ended a sequence (no input message other than `WM_MOUSEMOVE`).
- **Tested:** held arrow keys (SendInput, 300 ms) while pending and while walking moved the camera (821 → 719). Edge scrolling during the walk moved it (819 → 519). The decoy was deployed after arrival in both cases.

## 8. Adjusted destinations and placement (§9)
- **Requested vs accepted:** the game adjusts a Move destination when the clicked ground is not walkable (example: click 1271.0,3467.7 → accepted 1257.3,3489.4, 25.7 units; F.17).
  - In 5.3/5.4 such points are **not even offered**: the target model's walk test reports redirection on hover, so the wheel says "the game would move the destination here (not walkable)".
  - The 5.2 bind check (≤ 2 units) remains as a second guard.
- **Arrival vs accepted:** arrival is confirmed when the arrived flag is set; the unit stops within ~2–3 units of the accepted destination (logged).
- **Deployed position (G.14.7):** the game's drop code (`0x431430`) places the decoy at the distance *commando radius + decoy radius + 1* (`0x559ED0`; observed 20.8–21.5 units). The direction is the commando's facing angle first; if that spot is not free, it tries 16 directions in 22.5° steps.
  - Observed (3 logged deployments): twice within 6° of the walking direction (ahead of the commando), once 135° off.
  - Relative to the clicked point, the decoy therefore lands about 19–22 units away, normally slightly beyond it in the walking direction.
- **Predictability:** good enough for a decoy. The offset is small compared with the decoy's purpose (sound lure), and it is the same as with the original Q after walking there.
- **Recommendation (D97):** keep the original placement and the exact-destination rule. No tolerance, no compensation. Possible later work (not proposed now): mention in the manual that the decoy is dropped beside the commando at the destination, as Q does.

## 9. Test results
### 9.1 Stage 5.3–5.4 suite (`mod/tests/stage53_decoy.py`, session `CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1`)
| Group | Wine-staging 11.22 | GE-Proton 11-9 | Covers |
|---|---|---|---|
| start-up | 4/4 | 4/4 | art composed, H-2 installed, decoy on, composite rebuilt for the screen match |
| wheel | 9/9 | 6/6 in the regression, whose screen capture had failed (harness: ffmpeg inherited GE-Proton's library path; fixed, capture failure is now a failed check); rerun `wheel` alone: **16/16 incl. the on-screen match (100 %)** | up/down Move → Decoy → Move, wrap, two notches, nothing changed in the game; **decoy cursor on screen (100 % of the composite's opaque pixels and of the decoy art at the pointer)**; back to the native arrow; pointer moves keep it |
| transitions | 9/9 | 9/9 | enemy (automatic knife follows, decoy not restored), interface, commando, X, right-click, other commando, Q, "decoy out" |
| success | 9/9 | 9/9 | deploy after confirmed arrival; camera arrow keys while pending and walking (camera really moved); edge scrolling during the walk; run; call after the arrival line; no retry; not offered afterwards |
| negative | 7/7 | 7/7 | right-click and replacement during the walk; adjusted point not offered; unobserved arrival; pause; unreachable; restart |
| original | 4/4 | 4/4 | Q, I on/off, Hand retrieval, offered again after retrieval |
| load + final | 3/3 | 3/3 | saved game loaded during the walk; the wheel follows the loaded game; no WARNING/FATAL |
| **Total** | **45/45** | **42/42** + wheel rerun 16/16 | |
| feature off (`CEC_DECOY_CONTEXT=0`, `CEC_CURSOR_H2=0`, missing art, truncated archive) | 3/3, 3/3, 4/4, 4/4 | — | no H-2, Stage 4.6 ground wheel (knife), Q works, reason logged |
| corrupted art (one byte flipped in `C_TIERRA.RLE`) | 4/4 (earlier session, same build except the BADLUT hook) | — | `run crosses the row end` |
| H-2 palette refusal (`CEC_TEST_H2_BADLUT=1`) | 3/3 | — | refused at the first draw, pending ended, original arrow, not offered afterwards |
- Statistics of the main run: 22 offered, 3 ended by leaving open ground, 1 click refused (decoy cursor not on screen), 8 camera keys during sequences; H-2 14 259 draws, 703 with the decoy cursor, 0 refused.

### 9.2 Full regression
Final build `10f9b16d…` (188 928 bytes), scratchpad `regress53.sh s53final all` (logs `logs/s53final_*`).

| Suite | Wine-staging 11.22 | GE-Proton 11-9 |
|---|---|---|
| Offline (`run_tests.sh`: native unit tests, art tests, exports) | 397/397, 15/15, exports 189/189 | — |
| Stage 3 suite, `CEC_INTERNAL=0` | 65/65 (clean quit; H-2 and H-1 restored and verified) | — |
| Stage 3 suite, `CEC_CONTEXT=0` | 65/65 | — |
| Stage 3 suite, context on, `CEC_DECOY_CONTEXT=0` | 64/64 + 1 skipped (as before) | 65/65 |
| Stage 3 suite, context + diagnostics, `CEC_DECOY_CONTEXT=0` | 65/65 | — |
| Stage 3 suite, H-1 off, `CEC_DECOY_CONTEXT=0` | 64/65 (known flake, below) | — |
| 4.1 target diagnostics / 4.2 experiments | 21/21, 28/28 | — |
| 4.3 context, `CEC_DECOY_CONTEXT=0` | 49/49 | hover 8/8 |
| 4.3 context, Stage 4.3 timing rule | 49/49 | — |
| 4.4 intent (**decoy on**) / memory off | 26/26, 2/2 | memory 10/10 |
| 4.4 timing (measurement), 4.3 performance | rc 0, 3/3 | — |
| Feature disabled (`CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1`) | 2/2 each | — |
| 4.5 K1 (default) / K0 | 18/19, rerun alone 21/21 / 6/6 | 8/8 / 4/4 |
| 4.5 presented cursor vs screen | pass (11 agree, 1 boundary) | — |
| 4.6 cursor refresh / H-1 / no refresh / native reference | 5/5, 4/4, 3/3, 1/1 | 5/5, 4/4 |
| H-1 off latency | 3/3 | — |
| 5.1/5.2 (message arming, **decoy on**) | 33/33 | 22/22 |
| **5.3/5.4** | **45/45** + off/art/palette sessions | **42/42** |

- **Stage 3, H-1 off, "F2 … walk continues after the wheel":** a known harness flake (the same check failed in nine earlier regressions, Stages 4.3–4.6). The knife approach to the patrolling soldier was already standing still before the wheel step (position unchanged). The decoy context was off in that session. Not related.
- **K1, "pointer then moved onto open ground -> cleared":** the DLL log shows no pointer evaluation after the test's move to open ground until the test's own cleanup right-click 4 s later. The move never reached the game (the harness's known helper stall). There was no decoy activity in that session (start-up lines only), and the same case passed on GE-Proton.

### 9.3 Changed expectations
- Stage 3 suite (`ingame_session.py`) and Stage 4.3 suite (`stage43_context.py`): their wheel tests over open ground in Move expect Knife/Pistol, which the terrain cycle replaces by design (D91).
  - In the default session these checks fail as expected (21 of 65 and 4 of 49 respectively, all ground-wheel checks; log: "terrain wheel …").
  - The suites are therefore run with `CEC_DECOY_CONTEXT=0`, which restores the Stage 4.6 behaviour exactly and is a supported switch.
  - The default behaviour over open ground is covered by `stage53_decoy.py`; enemy cycling and memory by `stage44_intent.py` in the default session.

### 9.4 Untested
- Native Windows (as for all stages).
- A climbable wall while pending (no wall near the mission 1 start; the rule is the native cursor id).
- Death of the Green Beret during the walk (5.2 lifecycle logic).
- Other display pixel formats (the palette check refuses them; only RGB565 under Wine was available).

## 10. Original decoy compatibility (§10)
- **Q** drops the decoy beside the commando (sequencer not involved); while pending, Q ends the pending decoy and then works as usual. Tested.
- **I** switches the lying decoy on/off and back (slots 0x26 ↔ 0x27). Tested.
- **Retrieval (original controls):** Hand (H), then a click on the lying decoy (cursor `CUR_COGER`) walks there and picks it up; the decoy is held again and the wheel offers it again. Tested.
  - In Move the cursor over the lying decoy is the plain `CUR_ARROW` (the pick is the decoy element `SEGNUELOUNO`). A plain click does not retrieve it, and nor does Q beside it.
- **Contextual retrieval (investigation only, not implemented):** hovering the lying decoy could offer the Hand on its own (as for bodies, §5 of `controls_design.md`). That would use the game's Hand path (`OnCommand` for the hand slot). Needs a decision on wheel entries for decoy-on/off versus pick-up. Not authorised.

## 11. Files changed
- New:
  - `mod/src/cec_art.c/.h`: archive, WAD, RLE and palette readers; composer; install loader;
  - `mod/src/cec_h2.c/.h`: hook H-2;
  - `mod/tools/cec_artpreview.c`: native preview tool, writing to `logs/` or the scratchpad only;
  - `mod/tests/stage53_decoy.py`.
- Changed:
  - `mod/src/cec_main.c`: terrain wheel, pending/hover rules, click-time check, camera keys, start-up, restoration, statistics, test hooks;
  - `mod/build.sh`;
  - `mod/tests/test_native.c` (art unit tests, 395/395);
  - `mod/tools/cec_sendkey.c` (`K:<vk>[,hold]`);
  - `.gitignore` (`*.ppm`, `*.rgba`, `logs/stage53_shots/`).
- Docs: this report, G.14, F.18, D90–D98, `toolchain.md`, `handover.md`, `roadmap.md`, `CLAUDE.md`.

## 12. Limitations
- Decoy only when the Green Beret is idle (no order running).
- The ground wheel no longer gives Knife/Pistol while the feature is on (D91).
- The pending decoy is deliberately fragile: crossing an enemy or the interface ends it, and the player must scroll again.
- Single player only (as Stage 4.3).
- The art is 28 px high, not 32 (the native cursor box).
- H-2 depends on the exact exe and an RGB565 display with the cursor archive's palette (checked).

## 13. Readiness for Stage 5.5
- The sequencer, the terrain cycle and the art/cursor pipeline are item-agnostic. The shovel art loads already.
- A shovel needs:
  - snow detection;
  - the shovel's own action and verification;
  - an eligibility rule.
- All of these are excluded until 5.5 is authorised. Not started.

## 14. Deployed test build and manual checks
- Test DLL `10f9b16d…` installed in `game/working/` (copy `builds/winmm_stage5.4_test_10f9b16d.dll`, git-ignored).
  - `comandos.exe` hashes: original, working copy and Heroic all `349fab97…0dd7`; `WARGAME.DIR` unchanged; no winmm/cec files in the Heroic install.
- Launch: `tools/scripts/run_test.sh` (no switches needed; the contextual decoy is on by default).
- Manual checks (mission 1, Green Beret selected, Move):
  1. Hover open ground and turn the wheel one notch: the cursor shows the Move arrow with the decoy box beside it. Turn again (either direction): the normal Move cursor returns. Nothing happens to the commando.
  2. With the decoy cursor shown, click a nearby open-ground point; scroll the camera with the arrow keys during the walk. The Green Beret walks there and drops the decoy only on arrival. Afterwards the wheel over ground does nothing (decoy out).
  3. Restart the mission. Select the decoy with the wheel, move the pointer onto the sentry (the knife cursor appears), then back to ground and click. It must be an ordinary walk with no decoy dropped.

## 15. Manual validation (user, 2026-12-19)
Session with the test DLL `10f9b16d…`, default settings (no switches).
- Log preserved as `logs/manual_stage54_20261219_cec_mod.log` (sha256 `cd1db4b4…6e37`, git-ignored). 199 lines, no WARNING or FATAL.

| Check | Result | Log evidence |
|---|---|---|
| 1. Wheel Move ↔ Decoy, decoy cursor, selection without deployment | PASS | 28 wheel selections of Decoy and 23 returns to Move by the wheel, in both directions; every one "nothing called"; H-2 drew 821 of 6433 cursor frames with the decoy cursor, 0 refused |
| 2. Move, then decoy on arrival; camera during the walk; decoy no longer offered | PASS | Click at 27.4,40.8 → move #1 bound (0.00 from the requested point); 24 camera keys counted during sequences without ending them; arrival confirmed at step 1401 (1.1 from the destination); `OnCommand(5, 0x25)` once; decoy placed 20.8 from the commando (22.5 from the destination); slot 0x25 DISPONIBLE 0 afterwards |
| 3. Pending decoy, pointer onto an enemy (knife cursor), back to ground, click: ordinary walk | PASS | 4 × "pending decoy ended, back to Move: not open ground (… enemy-alive)", then the automatic knife selection and the deselection on ground; the following click was an ordinary Move (no sequence, no decoy) |

Also observed:
- The user confirmed that the behaviour of check 3 is the intended one: a pending decoy that ends on leaving its context is **not restored** on return to ground (D99).
- While the Green Beret was walking (panel state 4, an order running), the wheel over ground gave the ordinary Knife/Pistol cycle. This is by design: the terrain cycle is offered only to an idle commando (idle-only rule, §12).
- H-1 and H-2 were removed and verified at exit. Movement statistics: 7 orders, 0 logic steps not observed.
