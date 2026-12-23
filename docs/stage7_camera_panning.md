# Stage 7: mouse camera panning (report; approved 2026-12-22, D160, tag `stage-7-complete`)

Hold the pan key (Z since D170; Left Ctrl until then) and move the mouse: the camera follows the mouse in any direction, stops when the mouse stops, and is not limited by the screen edges. Release Ctrl: the normal contextual controls resume.

- Test DLL `0.7.0-stage7-test2`, `builds/winmm_stage7_test2_3749d2f6.dll` (deployed in `game/working`). The first build (`test1`, `7cd4495b`) was accepted on 2026-12-22. Two refinements were authorised the same day: click suppression while panning (D157) and the move-camera cursor through H-2 (D158).
- **Test3 (D159):** the user's manual checks passed on 2026-12-22, except a visual defect: the pistol flashed over the move-camera cursor. Corrected in `0.7.0-stage7-test3`, `builds/winmm_stage7_test3_e1503137.dll` (§5a).
- Decisions D155–D159; RE G.23; runtime F.28.
- Exe SHA-256 `349fab97…` verified in `game/working`, `game/original` and the Heroic install.
- Level 2 (new gameplay feature): offline tests, the new suite, directly related regressions, targeted GE-Proton runs.

## 1. How it works
| Part | Mechanism | New to the project? |
|---|---|---|
| Camera movement | The world view's own setter `FUN_0061D4D0` (analyst name SetCameraPos). It is the function the game uses for mission start and savegame load. It applies the game's own map clamp, and it has no inertia. Code bytes are checked; it is called on the game thread in single-player gameplay only. | **New native call** (read-and-call like OnCommand; no hook, no patch, no direct memory write) |
| Relative mouse movement | Win32 raw mouse input, registered only while panning. The pointer is held at the press point with `ClipCursor` (1×1). `WM_INPUT` is passed to the game unchanged; the game uses neither API. | **New Win32 APIs** (not game hooks) |
| Fallback | Pointer re-centring with `SetCursorPos` (`CEC_PAN_INPUT=pointer`, or automatic without raw input) | |
| Pointer consistency | After the DLL itself moves the pointer (out of the edge-scroll band at the press, or a re-centring), the game receives one `WM_MOUSEMOVE` at the new point through the original window procedure. This is the hot keys' delivery path. | **New synthesized pointer move** (no click, no key) |
| Clicks while panning (D157) | Left/right down, up and double-click messages are held back from the game while panning; a held-back press has its release held back too, also after the release of the key. Nothing is replayed. The game reads buttons only as these messages (G.23.5). | **Approved narrow click suppression** |
| Move-camera cursor (D158) | H-2 (same hook site) gives the per-frame cursor draw the game's own `CUR_DESPLAZA` image object (`C_CAM2.RLE`, 35×35), centred on the pointer by its native hotspot (16, 17). It is drawn with the game's clip, blitter and palette, and limited to the world view. | **Approved H-2 extension** (no new hook) |
| Native arrows/edge scroll | Unchanged. They keep their own momentum (G.23.2). | |

Runtime patches: still only H-1 and H-2. No game-state writes. No click replay, delay or interception outside active panning.

## 2. Behaviour
**Press**
- Over the world view, the key starts panning (log "camera panning ON"). The press point becomes the anchor; inside the edge-scroll band (x 0/1, right/bottom 2 px) it moves 6 px inward first, so the game's own edge scroll does not run.
- Over the portraits or the interface (top band), with a mouse button held, or with Alt/Shift held: the key stays the game's own for the whole hold. Ctrl+click portrait grouping is unchanged.
- If the game has not yet applied the pointer over the world view (open knapsack, or no mouse move since the focus came back), the press waits. Panning starts as soon as the game applies a pointer over the world view.
- A press during continuous mouse motion starts panning at once (Stage 8.2 correction, D168). The game's world mouse is compared with the pointer position the game has applied, which is one frame behind the live pointer, so the mouse no longer has to stop first. This applies only while the pointer is moving (a move within 200 ms); a stationary or stale pointer follows the rule above.

**While panning**
- The camera moves by counts × sensitivity ÷ scale per game frame, including diagonals. It stops at once when the mouse stops: no inertia, no acceleration.
- At a map bound the game's own clamp holds the camera; reversing responds at once. Continuous movement is not limited by the screen edges: the pointer stays held.
- Automatic contextual selection, wheel cycling (the wheel is ignored and logged) and Combat Mode changes are suspended.
- The selected or pending action stays: a pending decoy or shovel, an explicit hot-key weapon, an automatic knife.
- Orders continue (an ordinary walk went on during panning and arrived).
- **Clicks are held back** (D157): a left, right or double click gives no command and changes no selection, and each is logged ("held back"). A press made while panning keeps its release from the game even when Ctrl is released first. The next ordinary click is the game's own.
- **Cursor:** the game's move-camera cursor (four arrows around a camera) is shown centred on the held pointer. It is clipped at the top band, and nothing is left behind (D158). The previous cursor returns at the release: the arrow, an explicit weapon's cursor or a pending decoy's.

**Release**
- The pointer is free. The context decides again for the point now under the pointer:
  - an automatic choice follows the new point (knife → Move when panned off the sentry; Move → knife when panned onto him);
  - the player's explicit choice (e.g. G) stays;
  - a pending decoy or shovel is evaluated by its own rule (D99: it ends if the new point is no longer eligible ground).

**Combat Mode (Space)**
- Panning has priority, and Combat Mode is frozen, not ended:
  - Space, then Ctrl: the weapon stays during the pan; releasing Ctrl with Space still held, Combat Mode goes on.
  - Ctrl, then Space: nothing until the pan ends; Combat Mode starts at the release.
  - Space released during the pan: Combat Mode ends after the pan.

**Lifecycle**
- Focus loss, the menu, pause, a quick load and a mission restart end panning. The key then needs a fresh press.
- The clip and raw input are always released. A load is detected by the world view becoming unreadable or the logic steps going back.
- Native Ctrl chords stay the game's own: Ctrl+S quick save while panning, Ctrl+L quick load (ends panning).
- Network games: off.

## 3. Configuration
| Variable | Default | Values |
|---|---|---|
| `CEC_PAN_KEY` | `Z` (D170; `LCTRL` until then) | `V`, `N`, `Y`, `CAPSLOCK`, `MOUSE4`, `MOUSE5`, `LCTRL`/`RCTRL`/`CTRL` (takes the game's Ctrl+click while panning), a VK number. If it equals the Combat Modifier key, panning uses Z (V if the Combat Modifier is Z). |
| `CEC_PAN_SENS` | 1.0 (one camera unit per mouse count at scale 1) | 0.05–20 |
| `CEC_PAN_INVERT` | none | `x`, `y`, `xy` |
| `CEC_PAN_INPUT` | raw | `pointer` (re-centring) |
| `CEC_PAN` | on | `0` = off: Ctrl is entirely the game's own |
| `CEC_PAN_CLICKS` | held back | `1` = clicks pass to the game while panning (the first test build) |
| `CEC_PAN_CURSOR` | on | `0` = the current cursor stays while panning |

## 4. Tests and results
| Area | Suite | wine-staging 11.22 | GE-Proton 11-9 |
|---|---|---|---|
| Logic (delta, sensitivity, inversion, anchor, press decision) | `test_native` (`test_pan`, 40 checks) | 589/589; `run_tests.sh` 15/15 | n/a |
| Cardinal/diagonal steps, no inertia, pointer held, map bounds, edge band, release, wheel, action preservation, orders, Combat Mode, portraits, clicks, focus/pause/menu/save/load | `stage7_pan.py` (all groups) | 55/55 | 55/55 |
| Sensitivity 2 + X inverted (steps and bounds) | `basic bounds` | 21/21 | n/a |
| Sensitivity 0.5 + Y inverted, key Right Ctrl | `basic` | 16/16 | n/a |
| Pointer fallback (`CEC_PAN_INPUT=pointer`) | `basic edge release` | 18/18 | 18/18 (with sensitivity 2, XY inverted) |
| Key Caps Lock | `basic` | 16/16 | n/a |
| `CEC_PAN=0` | `off` | 2/2 | n/a |
| Related: wheel, hot keys, internal selection | Stage 3 suite, 4 modes | 65/65 ×4 | n/a |
| Related: contextual selection | 4.3 | 49/49 | n/a |
| Related: pending decoy, camera keys, feature-off sessions | 5.3 + off/art/palette sessions | 47/47, all off sessions pass | n/a |
| Related: Combat Mode, Ctrl+click portrait groups | 6.4 missions 1 and 13 | 16/17, 44/45: only the startup version check, which expected 0.6.x (updated) | 17/17 (updated check) |
| **Test2 (refinements)** | | | |
| Offline after the refinements | `test_native`, `run_tests.sh` | 589/589, 15/15 | n/a |
| Move-camera cursor: centred, no flicker, no trail (camera still / moving), top band, right strip, knapsack edge, pistol and pending-decoy cursors restored | `cursor` | 16/16 (fresh session) | included in 49/49 |
| Clicks held back: left, right (pistol kept), double, press spanning the release, button held at the press, focus loss; next click native | `clicks` | 9/9 | included in 49/49 |
| Orders and an accepted decoy deployment with panning and held-back clicks during the walk | `corders`, `cdeploy` | 2/2 | included in 49/49 |
| Whole suite, test2 (all groups, `life` last) | `stage7_pan.py` | 77/78; the one failure was the test wheeling to the shovel on snow (fixed; 43/43 rerun incl. `cdeploy`) | 49/49 (`basic cursor corders cdeploy combat portraits clicks`) |
| Pointer fallback: no move-camera cursor | `basic edge release nocursor` | 19/19 | n/a |
| `CEC_PAN_CLICKS=1` | `click` | 5/5 | n/a |
| Related: 5.3 decoy (H-2 change) | 5.3 + off/art/palette sessions | 45/47: two transient failures (the edge scroll did not move the camera, so that disturbance never happened; a pending decoy over a commando not ended in time). Both groups passed on rerun, 23/23; all off/palette sessions pass | n/a |
| Related: Stage 3 context suite; 6.4 mission 1 | | 65/65; 17/17 | n/a |

Representative measurements (wine-staging, scale 1.0):
- **Steps:** exactly 1:1 (e.g. 48 counts → 48.0 camera units, diagonals ±40/±40).
- **Stop:** no camera change within 0.6 s of the last motion.
- **Bounds:** 4800 counts up-left stop at (0, 0) and down-right at (842.5, 2013.5), the same bound the arrow keys reach.
- **Edge:** at x = 0, the native edge scroll moves about 80 units in 0.2 s; after the press only about 6 units of its own momentum remain, then the camera is still.
- **Orders:** a walk covered 43 units during 0.8 s of panning and arrived at the clicked point.

## 5. Remaining limitations
- **Move-camera cursor:**
  - Shown only with the pointer held (raw input, the default). In the pointer fallback (`CEC_PAN_INPUT=pointer`) the game's mouse-move redraw would alternate the two cursors, so the current cursor stays there.
  - It needs H-2. With `CEC_CURSOR_H2=0` or `CEC_DECOY_CONTEXT=0` H-2 is not installed, and the current cursor stays.
- **Drawing beyond the cursor box:** the move-camera cursor is larger than the arrow's box (35×35 centred vs 42×32 below-right of the pointer). Beyond the box it relies on the game recomposing the world view, the right-hand strip and the knapsack every frame. The tests show exactly that: nothing left behind, also with the camera still. The top band is never drawn on.
- **Clicks over the interface** while the key is native (portraits, top band) are untouched by design. Middle and side buttons are never touched (the game does not use them).

## 5a. Cursor correction (test3, D159)
- **Symptom (user, test2):** with the pistol selected, the pistol image appeared and disappeared over the move-camera cursor while panning.
- **Cause:** whenever the game receives a pointer move, it redraws the cursor between frames (`FUN_00637390`). It does this through the same call H-2 hooks, but drawing into a temporary buffer with buffer coordinates. On the user's desktop the mouse produces such moves while panning; the test display's raw-input motion did not. Test2 treated these coordinates as screen coordinates, found nothing of the move-camera image left inside the world view, and drew the original image instead. The next frame drew the move-camera cursor again, hence the flashing.
  - It was not an animated weapon cursor or the background restoration: the pistol cursor has one frame, and the flash came only from this redraw path.
  - It affected every cursor.
- **Correction:** H-2 recognises the redraw and draws the move-camera image inside the rectangle the game gave for it. It never draws the current cursor's image while panning. Weapon selection, pending actions and orders are not touched.
- **Tests:** `credraw` (posted moves while panning, per cursor: Move arrow, pistol, knife, pending equipment).
- **Results (test3):**
  - wine-staging: `basic action combat cursor credraw corders cdeploy clicks` 56/56; pointer fallback `basic nocursor` 16/16 (an earlier run was 15/16: the session's first motion step measured −66 for −48; not reproduced, and that mode does not use the changed code); 5.3 decoy 47/47 with all off/palette sessions; offline 589/589, 15/15.
  - GE-Proton: `basic cursor credraw clicks portraits combat` 51/51.

## 6. Defects found by the tests and fixed (within this stage)
| Defect | Fix |
|---|---|
| A press at the screen edge: the DLL's own warp is not reported by Wine, so the game kept the pointer at x = 0 and edge-scrolled during the whole hold | The game is told the moved pointer (one `WM_MOUSEMOVE`, §1) |
| A press before the game had applied the pointer (e.g. after the focus came back) locked the key to native for the hold | The press waits for the game to apply the pointer |
| Over the portraits the refusal named "not gameplay": the render manager's current view follows the pointer | The world view is checked only once the pointer is over it; correct reason logged |
| A quick load while panning was noticed only through the view check | Also ended when the logic steps go back |

## 7. Notes
- **Native, unchanged:** with Ctrl held, P does not pause and Esc does not open the menu. These are the game's own Ctrl chords. Pause/menu first, then Ctrl: no panning.
- **`view+0x120`:** the native scroll clears it; its meaning is unknown, and the DLL does not write it. No effect observed in the tests; scripted camera moves (if any use it) were not tested.
- **Harness:** the test's focus helper (`cec_sendkey F:`) leaves the Wine virtual desktop delivering real X motion as raw input, but neither motion nor buttons as mouse messages. This happens without panning too. The suite runs that group last and uses posted moves/clicks after it.
- **The user's desktop:** the tests use XTest on a private Xephyr display (real held keys and relative motion). Raw mouse input on KDE Wayland via XWayland is not tested here (manual check 1). Without it the pointer fallback is used automatically.

## 8. Manual checks
Test2's three checks passed (user, 2026-12-22). Test3's check (pistol and knife cursors while panning) passed (user, 2026-12-22); no further issues. For reference, the check was:
1. **Cursor while panning with a weapon:** select the pistol (G), hold Left Ctrl and move the mouse slowly and then quickly, in circles. Expected:
   - only the move-camera cursor is visible, with no pistol flashing over it;
   - after releasing Ctrl the pistol cursor is back and the pistol is still selected;
   - the same with the knife (X).
