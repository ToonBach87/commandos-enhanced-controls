# Stage 4.1: read-only target detection and classification

Status: **approved 2026-12-17** (D41) after the user's manual diagnostic validation (§15). Branch `stage-4.1` (from `master` `76207b0`, tag `stage-3-complete`), local tag `stage-4.1-complete`. Stage 4.2 continues on `stage-4.2` (`docs/stage4_2_architecture.md`).

Executable: `comandos.exe` SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`, image base 0x400000, no relocations. All addresses are VAs.

Naming and evidence:
- Names in *italics* are analyst-assigned.
- `Class*` names are RTTI names from the binary. `FL_*` and `CUR_*` names are the game's own strings.
- Decompiler output is not source code.

Labels: **Confirmed** (runtime-observed, usually with static support), **Strongly supported** (static, consistent with runtime), **Hypothesis**, **Unknown**.

Research notes with the full evidence: `research/reverse_engineering/F_runtime_validation.md` §F.10. Decisions: D38–D40.

---

## 1. Summary

| Question | Answer | Confidence |
|---|---|---|
| Can the game's own picking result be read without changing anything? | Yes. On every world mouse event, the game stores two pick results (element indices) in its world-mouse object at `0x7B7328`. | Confirmed |
| Does hover detection depend on the selected action? | The **filtered** pick (`+0x12C`) does: it is filtered by the current cursor's target mask. The **unfiltered** pick (`+0x130`) does not. | Confirmed |
| Is there an action-independent stage? | Yes, the unfiltered pick: `ClassEngineJuego` vtable slot +0x28, `FUN_005985f0`. | Confirmed |
| Living vs dead, enemy vs friendly | Element kind (`vtbl+8`: 1 = `ClassBicho`, 2 = `ClassBichoAliado`) plus the game's own flag word `+0x228`: `FL_MUERTO` 0x1000, `FL_VIS_SOLDADOALEMAN` 0x4, `FL_VIS_ALIADO` 0x8, … | Confirmed on Mission 1 |
| Dead bodies | Removed from the pick list. **The game's picks never return a body** (treated as ground). The prototype finds bodies with its own rectangle test over the all-elements list. | Confirmed |
| Are stored picks always current? | No. They refresh on mouse messages and while the camera scrolls, **not** when units move under a still mouse. Observed: stale for over 1.2 s; a soldier walking through the point was never picked. | Confirmed |
| Interface regions | The game copies the pointer into its world mouse only over the world view. Over the top bar, notebook strip and knapsack graphic, it keeps the old position. | Confirmed |
| Read-only prototype | `CEC_TARGET_DIAG=1` (off by default). It logs the classification, picks, coordinates, cursor and panel state on change. 21/21 automated checks pass. | Confirmed |
| Cost | About 0.24 ms mean (max 0.72 ms) per evaluation every 50 ms on the game thread, roughly 0.5 % of one core. | Measured |
| Regression | Stage 3: native 121/121, forwarding 15/15, exports 189/189, in-game 65/65 + shutdown, with diagnostics off and on. | Confirmed |

## 2. Files changed (branch `stage-4.1`, uncommitted)

| File | Change |
|---|---|
| `mod/src/cec_target.h`, `mod/src/cec_target.c` | **New.** Read-only target reader: world-mouse object, picks, element lists, body scan, live re-evaluation, cursor record. |
| `mod/src/cec_logic.h`, `mod/src/cec_logic.c` | Pure classifier `cec_classify_target`, `cec_over_world` and the flag constants (unit-tested natively). |
| `mod/src/cec_game.h`, `mod/src/cec_game.c` | `cec_gameplay_now()`: the game's gameplay predicate in 4 reads. |
| `mod/src/cec_main.c` | `CEC_TARGET_DIAG=1`: 50 ms timer → `target_tick()`. `WM_MOUSEMOVE` positions are recorded (only in gameplay), always forwarded unchanged. Version `0.4.1-stage4.1-diag`. |
| `mod/build.sh` | Compiles `cec_target.c`. |
| `mod/tests/test_native.c` | +22 checks (17 classification, 5 over-world rule): 119 standalone, 121 inside `run_tests.sh`. |
| `mod/tests/target_diag_checks.py` | **New** automated in-game check of the diagnostics (21 checks). |
| Docs | This file; F.10; D38–D40; roadmap; handover; CLAUDE.md; README; `D_target_detection.md`; toolchain. |

With `CEC_TARGET_DIAG` unset, the only behavioural difference from Stage 3 is one extra `switch` case for `WM_MOUSEMOVE` that does nothing.

## 3. Reverse-engineering findings

### 3.1 Mouse-event path (static Strongly supported; runtime Confirmed for the stored values)

1. Window procedure `0x63D890` → input queue `*(0x7B72DC)` → per-frame dispatcher `FUN_0061cd80` (messages 0x24–0x2C; mouse move = 0x2A).
2. `FUN_0061cd80` → `FUN_0061c610` (*BuildMouseMessage*, only caller `FUN_0061cd80`). It:
   - calls `engine->vtbl[+0x24](x, y)` → `FUN_00598430` (*PickFiltered*);
   - calls `engine->vtbl[+0x28](x, y)` → `FUN_005985f0` (*PickUnfiltered*);
   - calls the interface hit tests `FUN_00618f60` (rect list `+0x258`), `FUN_00619020` (regions `+0x1B0`) and `FUN_006190a0` (windows `+0x1C8`);
   - then calls `FUN_00645d00` (only caller `FUN_0061c610`), which stores the results in the world-mouse object `0x7B7328`;
   - builds `MOUSEMOVEVIRTUAL` (0x33) when the filtered pick is −1, else `MOUSEMOVEVIRTUALSELECCION` (0x3A) with the element.
   - Message ids come from the game's table at `0x76BE68`.
3. Screen→world: `FUN_00645e00` → `FUN_00613830` (*ScreenToWorld*) gives the world point plus a surface object, then a height-plane correction.

World-mouse object `0x7B7328`; offsets analyst-derived, values runtime-confirmed:

| Offset | Content |
|---|---|
| `+0x11C/+0x120` | viewport position (client − 2, y − 45) |
| `+0x124/+0x128` | client position as the game sees it (= window client − 2; posted and real pointer alike) |
| `+0x12C` | filtered pick index (−1 = none) |
| `+0x130` | **unfiltered pick index** |
| `+0x134` | interface rect pick |
| `+0x138` | region id |
| `+0x13C` | window object |
| `+0x14C/+0x150/+0x154` | world x, y, z (floats) |
| `+0x164/+0x168` | map-pixel point = viewport + camera |
| `+0x16C` | surface / plane object (meaning Unknown) |

Pick indices refer to the element manager's all-elements array: `*(0x7B72F0)` `+0x1E0`, count `+0x1DC`.

### 3.2 The picks (static Strongly supported; runtime Confirmed)

Both picks scan the element manager's **pick list** (`+0x240`, count `+0x23C`; 26 entries on Mission 1, the whole map). Each tests the element's map-pixel rectangle (`+0xE8` x, `+0xEC` y, `+0xF0` w, `+0xF4` h) and keeps the element with the **largest world y** (`+0xC`, frontmost). Runtime overlap test: PATR_NORTE_0001 (y 530) over PATR_NORTE_0003 (y 495) → the game picked 0001, as the rule predicts.

The filtered pick also requires a match between the element's target mask `+0x234` and the cursor's mask `engine+0x78`:
- kind 2 (commandos) always qualifies, except the selected commando (`id == engine+0x64`) for most masks;
- kind 1 needs `(e+0x234 & mask) != 0`, or mask == −1;
- bits 4/0x20 have extra rules using `+0x238`/`+0x23C` and `engine+0x7C/+0x80`.

The cursor mask comes from the current cursor record (table `0x7B3640`, stride 0xD4, mask at `+0xCC`; current record pointer **`0x7B3638`**), which `FUN_00603ae0` (*SetGameCursor*) sets.

Runtime, VIGI_COM1 hovered in three selection states:

| Selection | Cursor (mask) | Filtered | Unfiltered |
|---|---|---|---|
| none | 0x14 CUR_ARROW (4) | − | VIGI_COM1 |
| knife | 0x2 CUR_CUCHILLO_ACT (2) | VIGI_COM1 | VIGI_COM1 |
| pistol | 0x1D CUR_NPISTOLA (1) | VIGI_COM1 | VIGI_COM1 |

Further observation: with the pistol selected over the armed knife (state 5), hovering the selected Green Beret gave filtered = COMANDO and cursor 0x1C CUR_PISTOLA. **The filtered pick is not a "valid target" signal.**

### 3.3 When the stored picks are refreshed (Confirmed; one trigger Hypothesis)

| Trigger | Evidence |
|---|---|
| Any world mouse message | `FUN_0061c610` is reached only from the dispatcher (Confirmed). |
| Camera scrolling with a still mouse | Runtime Confirmed: the map point and pick update every frame. Static: `ClassVisorComandos` vtable `0x6F3AE4` slot +0x4C = `FUN_0059e8a0` (thunk `0x40BC62`) always calls `FUN_0061d5c0` (the `ClassVisorMundo` slot +0x4C base). That calls `FUN_0061c240`, which integrates the scroll velocity with friction (`+0x28..+0x34`), and re-dispatches 0x2A when it reports movement (Strongly supported). |
| Units moving under a still mouse | **Not a trigger.** Runtime: 20 s with a still mouse on a patrol route; VIGI_LANCH0 crossed the point for 0.67 s and was never picked. In another run the pick kept a soldier, and the walking Green Beret, about 1.25–1.4 s after they left. The eventual clearing is attributed to the camera still decelerating after the test's arrow-key centring (**Hypothesis**). |

Other 0x2A re-dispatch sites exist: `FUN_0061d310/360/3b0/400/450/490/4d0/540/580/620`, called from controller/interface code. Which ones fire in normal play is **Unknown**.

Consequence for 4.2+: a contextual decision made while the mouse is still must not rely on the stored pick alone. The prototype re-evaluates the unfiltered rule live (`live=` in the log) and flags the stored pick as `STALE` when its rectangle no longer contains the point.

### 3.4 Screen, viewport, map, world and camera (Confirmed)

- client (window) → game client: −2 px in x and y.
- game client → viewport: y − 45 (top bar).
- viewport + camera → **map pixels**; camera = `+0x164` − `+0x11C`.
- map → world: x = map x; y = map y × 1.5557; z = 0 on flat ground.
- Camera store: `ClassVisorComandos` `+0x84` (heap; no static pointer found). It is not needed because the world-mouse object gives it directly.
- After loading a save, the world-mouse object is reset (map (0,0)) until the next mouse event.

### 3.5 Element facts used for classification (Confirmed on Mission 1)

Flag word `+0x228`: bit names come from the game's own debug dump (strings `FL_*`).

| Element | `+0x228` | Kind | `+0x234` mask | Notes |
|---|---|---|---|---|
| Living soldiers (VIGI_*, CUARTEL*, PATR_*, pat_cond*) | `0x88004` = FL_ENEMIGOACTIVO 0x80000, FL_TIENESECUENCIAREPOSO 0x8000, FL_VIS_SOLDADOALEMAN 0x4 | 1 | 0x183 | in the pick list |
| Dead soldier (VIGI_COM0 after a stab) | `0x9020` = 0x8000, **FL_MUERTO 0x1000**, FL_VIS_ALEMANMUERTO 0x20 | 1 | 0xC | removed from the pick list; in lists `+0x1E0` and `+0x270`; `+0x23C` = 0x20 |
| Commandos (COMANDO, LANCHERO, CONDUC) | `0x8008` = 0x8000, FL_VIS_ALIADO 0x8 | 2 | 0 | `+0x4` id; selected = `engine+0x64` (0xE4) |
| Truck CAMION | `0x240810` (FL_VIS_OBJETO 0x10, FL_OCLUSOR 0x800, FL_ESPILOTABLE 0x40000, FL_NOTOOLTIPDINAMICO 0x200000) | 1 | 0x85 | |
| Huts ALBERGUE01-03 | `0x200211` (FL_VIS_CASA 0x200, FL_VIS_OBJETO 0x10, NOSOLIDO 1) | 1 | 0x4 | |
| Barrels BARRIL1-5 | `0x200010` | 1 | 0xA5 | |
| Boat BALSA | `0x240010` | 1 | 0x24 | |
| Manned gun ART_AMETRALLADORA | `0x288005` (includes FL_VIS_SOLDADOALEMAN) | 1 | 0x83 | classified enemy-alive: **documented ambiguity** |
| Decoy SEGNUELOUNO | `0x101` (FL_VIS_SENUELO 0x100) | 1 | 0x20 | not in the pick list |
| Houses CASA*, scenery | 0 or FL_VIS_OBJETO | 1 | 0 | not in the pick list; never picked |

## 4. Original picking architecture (overview)

```
WM_MOUSEMOVE ─► input queue ─► FUN_0061cd80 ─► FUN_0061c610 ─┬─ engine slot +0x24 FUN_00598430 (filtered by cursor mask)
camera scroll ─► ClassVisorComandos +0x4C ─► FUN_0061d5c0 ───┘  engine slot +0x28 FUN_005985f0 (unfiltered)
                                                                 interface hit tests (rect/region/window)
                                                             └─► FUN_00645d00 stores results @0x7B7328
                                                             └─► MOUSEMOVEVIRTUAL / ...SELECCION (element) → interface/panel
per frame: ResolveCursor FUN_005eb270 (panel state + hover) ─► SetGameCursor FUN_00603ae0 ─► record @0x7B3638, mask → engine+0x78
```

The loop: **selection → cursor → cursor mask → filtered pick → cursor**. The unfiltered pick is the only stored result outside this loop.

## 5. Supported classifications (prototype)

| Class | Rule | Status |
|---|---|---|
| `not-gameplay` | menus, videos, loading, no commando panel | Confirmed |
| `interface` | the game's world mouse did not follow the pointer (`cec_over_world`) | Confirmed (top bar, notebook, open and closed knapsack) |
| `ground` | no element and no body at the point | Confirmed. **Walkable vs non-walkable is not known.** |
| `enemy-alive` | kind 1, no FL_MUERTO, FL_VIS_SOLDADOALEMAN | Confirmed (also matches the manned gun, see above) |
| `enemy-dead` | body scan: kind 1, FL_MUERTO + FL_VIS_ALEMANMUERTO | Confirmed (one stabbed soldier) |
| `selected-commando` | kind 2, id == `engine+0x64` | Confirmed |
| `friendly-commando` | kind 2, other id | Confirmed |
| `commando-dead` | kind 2 with FL_MUERTO or FL_VIS_ALIADOMUERTO | rule only, not observed |
| `building` | FL_VIS_CASA | Confirmed (huts) |
| `object` | FL_VIS_OBJETO (truck, barrels, boat) | Confirmed. Vehicles are not separated from other objects yet (FL_ESPILOTABLE 0x40000 is a candidate). |
| `decoy`, `dog` | FL_VIS_SENUELO / FL_VIS_PERRO | rule only (decoy element seen but not pickable; no dogs in Mission 1) |
| `unknown` | any other combination | reported explicitly, never guessed |

Not distinguished: civilians/neutrals (none in Mission 1), building entrances vs buildings, obstacles, outside-viewport (the game clamps to the view), non-walkable terrain.

## 6. Independence from the selected action (Confirmed)

- The classification uses the unfiltered pick, live re-evaluation, flags and kind. None of these depends on the cursor or selection.
- Runtime: the same classes were produced in movement mode, knife selected, pistol selected, knife armed (state 4, order `ClassAUAcuchillar` running), pistol over armed knife (state 5) and after the player's cancel.
- The automated checks also verify that hovering never changed the panel state, the selection or the order.
- The prototype never changes the action to probe (requirement §5). It reads only.

## 7. Visibility and overlap

- **Overlap:** frontmost by world y (`+0xC`), as in the game (Confirmed with two patrol soldiers).
- **Body under a living unit:** the game's pick wins, so the living unit is reported (unit-tested; observed with the Green Beret standing over the body).
- **Visibility:** the prototype reports only what the game's pick list and on-screen rectangles contain. On Mission 1 the pick list contains all 26 pickable elements of the whole map, but the point is always inside the visible view, so nothing outside the view can be reported.
  - Whether the game hides elements (fog, interiors, enemies in buildings) from the pick list or by other means is **Unknown**. Mission 1 has no such case.
  - The prototype adds no information the game's own pick would not give, except **dead bodies**, which are visible on screen (green corner markers in the original).
  - Recommendation: 4.2 must re-check this on missions with interiors.
- **Rectangles vs pixels:** the game's own rule uses rectangles, not sprite transparency (Strongly supported). The original cursor can still disagree (see §3.2 and §8).

## 8. Comparison with the original cursor

| Situation | Original cursor | Picks | Prototype |
|---|---|---|---|
| Enemy, movement mode | ARROW | filt − / unf enemy | enemy-alive |
| Enemy, knife | CUCHILLO_ACT | both enemy | enemy-alive |
| Beside the enemy, knife | CUCHILLO | none | ground |
| Dead body, knife | CUCHILLO (not ACT) | none | enemy-dead |
| Dead body beside the GB, pistol over knife (state 5) | **PISTOLA** (can shoot) | **none** | enemy-dead |
| Selected GB, state 5 | PISTOLA | both GB | selected-commando |

This fits Stage 1's D.1: the hover handler `0x5E0F10` calls the selected action's own validity test `action->vtbl[+0x3C](pick)`, and *ResolveCursor* (`FUN_005eb270`) chooses the OK or NR cursor from it (Strongly supported). The cursor therefore reflects the action's own target test (e.g. the pistol check `0x4276F0`), not only the stored picks.

Which test accepted the body-only point in state 5 is **Unknown**.

## 9. Prototype results

Every in-game run used the private Xephyr display `:73` with the mod's working copy. Logs are in `logs/stage41_*`.

| Scenario | Result |
|---|---|
| Living enemy, movement / knife / pistol | enemy-alive ×3; filtered pick changes with the action, unfiltered does not |
| Ground beside the enemy | ground (all modes) |
| Selected GB, LANCHERO, truck, barrel, boat, hut, manned gun, sentry in barracks | selected-commando, friendly-commando, object, object, object, building, enemy-alive, enemy-alive |
| Top bar, notebook strip, knapsack (open: item clicks; closed: bag graphic) | interface. The game treats part of the closed bag's bounding box (e.g. (560,360)) as world, so the prototype does too. |
| Knife armed (state 4, GB walking), pistol over armed knife (state 5), after the player's cancel | classes unchanged; panel, selection and order are logged correctly |
| GB walking under a still mouse; enemy walking under a still mouse | stored pick STALE after the unit leaves; `live` follows it |
| Camera scrolling with a still mouse | picks and map point update during scrolling |
| Dead body (knife armed, pistol over knife, movement, knife selected) | enemy-dead; body + GB overlap → selected-commando (GB frontmost) |
| Save (slot S41) / load | after load: new panel and unit pointers, world mouse reset until the next move, classes correct afterwards |
| Mission restart | classes correct with the new objects |
| ESC menu open | not-gameplay. Pointer moves during the menu are ignored (fix: they never reach the game's world mouse either). |
| `mod/tests/target_diag_checks.py` | **21/21 passed** |

## 10. Performance

- Each evaluation, every 50 ms (20 Hz) on the game thread, makes about 140 VirtualQuery-checked reads (106–111 elements, 26 pickable).
- Mean **0.22–0.24 ms**, max **0.72 ms** across about 15 000 evaluations, i.e. about 0.5 % of one core.
- About 3 % of evaluations are skipped while player input is still in the game's queue (so the mouse object is never read mid-update).
- Diagnostics off: no cost beyond one `switch` case.
- For 4.3+, the same reads can be done only on mouse/camera change, plus a cheap per-tick live check. VirtualQuery results can also be cached per region.

## 11. Regression

| Suite | Diagnostics off | Diagnostics on |
|---|---|---|
| `mod/run_tests.sh` (native 121, forwarding 15, exports 189) | ALL PASSED (`logs/stage41_run_tests.txt`) | n/a |
| `mod/tests/ingame_session.py` | 65/65 + clean quit + shutdown (`logs/stage41_ingame_regression.txt`) | 65/65 + clean quit + shutdown (`logs/stage41_ingame_regression_diag.txt`) |
| `mod/tests/target_diag_checks.py` | n/a | 21/21 (`logs/stage41_target_diag_checks.txt`) |

Deployed for the tests: `game/working/winmm.dll` = `builds/winmm.dll` SHA-256 `6c1551488c2923de53f84b5e0556adc03bb76045a7f656ae4d6a589769bd075c` (0.4.1-stage4.1-diag). The original and working `comandos.exe` hashes are unchanged.

## 12. Remaining uncertainties

1. Walkable vs non-walkable ground: candidates are the surface object at `+0x16C` and `FUN_005704d0`. **Unknown.**
2. The other 0x2A re-dispatch sites, and exactly when the stored picks refresh in normal play. **Partly Unknown.**
3. Visibility rules for hidden elements (interiors, fog), civilians, dogs, vehicles vs objects, entrances: not present or not tested in Mission 1. **Unknown.**
4. The inputs of the original cursor resolution (`FUN_005eb270`), e.g. the PISTOLA cursor over a body with no pick. **Unknown.**
5. Manned gun (`ART_AMETRALLADORA`) carries FL_VIS_SOLDADOALEMAN, so it is classified as enemy-alive. Whether the knife can target it: **Unknown.**
6. Other missions: flags, lists and the 2 px / 45 px offsets were confirmed on Mission 1 at 640×480 only.
7. Native Windows: untested (Wine only).

## 13. Recommendations for 4.2 (evidence; nothing implemented)

- **Hover source:**
  - Classify from the unfiltered pick, re-evaluated live with the game's own rule (rectangle + frontmost), plus the body scan.
  - Never use the filtered pick or the cursor as input, because both depend on the selection.
  - Use `cec_over_world` for interface regions.
- **The cursor is the game's own drawing, driven by panel state** (*ResolveCursor* → *SetGameCursor*). Without memory writes, an overlay or calling game functions, the only way to make the cursor show "knife" or "pistol" is the game's own selection, i.e. the original hot keys (as Stage 3 does).
  - The fundamental requirement "the cursor must accurately communicate what the next click will do" therefore ties the intended action to the game's selection.
  - Option D ("intended action separate from the ongoing order") can keep the order intact: selecting an item never cancels an order (F.7/F.9). But it needs the cursor to follow the selection.
- **The state-5 constraint (F.9) is the crux:**
  - With an armed knife order, pressing G gives state 5, which keeps the order.
  - Returning to the knife needs a right-click (5→4, which does not cancel). X is a no-op in state 5.
  - Options to evaluate in 4.2, for the user to choose:
    - **(a)** accept a right-click only in state 5 (the 5→4 transition is non-cancelling, Confirmed). It must never be sent in state 4, where a right-click cancels. This is A′-like and was rejected for Stage 3.
    - **(b)** leave state 5 as is (limitation).
    - **(c)** click-time translation: deliver the hot key immediately before the forwarded click in the same message pass, with no delay. This conflicts with the "cursor must be accurate" rule unless combined with hover-time selection, and is currently a restricted technique.
    - **(d)** a separately approved indicator (overlay).
  - Evidence for each is in F.7/F.9/F.10. No option is implemented.
- **Debounce on the live classification, not the stored pick.** The stored pick can be stale for over a second; the live rule is cheap (26 rectangles).
- **Re-read pointers every tick** (load/restart replace the panel, unit and element objects; Confirmed again).

## 14. Manual diagnostic validation checklist (for the user)

Start the test game with the diagnostics on and read `game/working/cec_mod.log` (lines `target: …`):
```
mod/deploy_test.sh install
CEC_TARGET_DIAG=1 tools/scripts/run_test.sh
```
This is the same launcher as for the Stage 3 manual tests. For GE-Proton's Wine, use the isolated `prefixes/cec-proton` method of `docs/stage3_testing.md` §4 (needs `winmm=n,b`, D27). The Heroic installation is not involved.

Nothing should change in the game: no item selected, no cursor change, no command.

| # | Do | Expect in the log |
|---|---|---|
| 1 | Mission 1, select the Green Beret, hover the sentry near the barracks | `target: enemy-alive` with `unfiltered=VIGI_…` |
| 2 | Press X, hover him again; press G, hover again | still `enemy-alive`; `sel=CUCHILLO` / `sel=PISTOLA`; cursor id changes |
| 3 | Hover open ground | `ground` |
| 4 | Hover the Green Beret; hover the Driver/Sapper | `selected-commando`; `friendly-commando` |
| 5 | Hover the truck, a barrel, a hut | `object`, `object`, `building` |
| 6 | Hover the top bar, the notebook on the right, the knapsack | `interface` |
| 7 | Scroll the camera with the arrow keys without moving the mouse | the class follows what passes under the pointer |
| 8 | Keep the mouse still in a sentry's path | when he passes: `(live enemy-alive)` and later `STALE` on the stored pick |
| 9 | Knife the sentry, then hover the body | `enemy-dead` with `body=VIGI_…` |
| 10 | Give a knife order on the ground (armed), hover an enemy; press G (state 5), hover again | classes unchanged, `panel=4` / `panel=5`, order unchanged |
| 11 | ESC menu, then back | `not-gameplay`, then normal classes |
| 12 | Save, load, restart the mission | classes keep working |
| 13 | Play normally for a few minutes with the wheel | Stage 3 behaviour unchanged; `target diag:` lines report a mean below 1 ms |

## 15. Manual diagnostic validation by the user (accepted 2026-12-17, D41)

The user ran the 4.1 checklist with `CEC_TARGET_DIAG=1` (182 s session, DLL `0.4.1-stage4.1-diag`). The log is preserved read-only as `logs/stage41_manual_validation_cec_mod.log` (git-ignored, SHA-256 `6aac41a4ffa763d95900beffc8f054d904079f581003adfed3bf73b4a497f2b6`; previous-run log alongside).

Accepted by the user: friendly-commando, ground and interface classification; camera tracking; equipment selection; armed-item detection; the transition out of gameplay.

Contents (lines are written only on change):

| Item | Count / value |
|---|---|
| `target:` lines by class | ground 122, enemy-alive 37, interface 35, friendly-commando 17, not-gameplay 6, building 5, object 2 |
| Orders seen | `ClassAUGoto` (movement; panel state 4 with no armed item slot), **`ClassAUManejaSegnuelo`** (decoy, armed item type 0x25; kept for Stage 5 research) |
| Cursors seen | CUR_ARROW, CUR_CUCHILLO, CUR_CUCHILLO_ACT, CUR_PISTOLA, CUR_NPISTOLA, CUR_USAR, CUR_NCOGER |
| Cost | mean 188 us, max 291 us per evaluation |

Two observations, followed up in Stage 4.2 (`docs/stage4_2_architecture.md` §4):
1. **Selection ahead of the cursor.** All 61 selection changes in the log were first logged with the previous cursor; the new cursor appeared one 50 ms sample later (49–51 ms in 47 cases). Static analysis in 4.2 explains this: the game resolves the cursor early in each frame and applies queued input at the end of the frame.
2. **Evaluations skipped while input was pending: 1279 of 1800 (71 %)** during real play, against about 3 % in the automated runs. A real mouse keeps the game's input queue non-empty at most samples, so the 4.1 rule "skip while input is pending" is too conservative for interactive use.
