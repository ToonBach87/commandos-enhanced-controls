# F. Runtime validation of the Stage 1 model (Stage 2.1 / 2.3)

Exe SHA-256 `349fab97…0dd7` (GOG). Date: 2026-12-16.

| Item | Detail |
|---|---|
| Environment | wine-staging 11.22, test prefix `prefixes/cec-test`, Wine virtual desktop "CEC" 1024×768 (game runs 640×480), Mission 1 "Baptism of Fire" |
| Method | All memory access read-only |
| In-DLL observer | `winmm.dll` proxy, `mod/src/cec_game.c`; VirtualQuery-checked reads on the game thread every 100 ms; logs only changes |
| External observer | `tools/scripts/cec_state.py` reads `/proc/<pid>/mem` (Linux; `kernel.yama.ptrace_scope = 0`) |
| Inputs | Posted to the game window only (`builds/tools/cec_sendkey.exe` via `mod/wine_tool.sh`) |
| Screenshots | GDI capture in the CEC desktop (`cec_snap.exe`, with `WINE_D3D_CONFIG=renderer=gdi` for that run only) |

Raw evidence:
- `logs/stage21_watch.txt`;
- `logs/stage24_ingame_test_run*.txt`, `logs/stage24_ingame_test_after_restart_load.txt`;
- `logs/stage25_session_final.txt`;
- the DLL log format shown below.

Logs are git-ignored local files.

Labels: **Runtime-confirmed** means observed in the running game. *Static* means it comes from Stage 1 and was not exercised at runtime. Names are analyst-assigned unless they are RTTI or game strings.

## F.1 Object graph (runtime-confirmed)
| Path | Observed | Notes |
|---|---|---|
| `*(0x7812B8)` | `ClassEngineJuego` (vptr `0x6F3828`). Address `0191ecc8` in both launches | Constant during a session, including mission restart and save load |
| `engine+0x1428` | Interface controller (`0192f010` / `0192f068` in two launches) | **Exists already at the main menu** (Stage 1 assumed 0 outside missions: corrected). Unchanged by load/restart |
| `ctl+0x380` | `ClassSubInterface` (base class) when no commando is selected; `ClassSubInterfaceAliado` (vptr `0x6F8AE4`) when one is selected | The vtable check is the reliable "commando selected" test |
| `subif+0x8` | Inline token string: `COMANDO` (Green Beret), `LANCHERO` (Marine) | Mission 1: portrait 1 = COMANDO, portrait 2 = LANCHERO |
| `subif+0xDB8` | Unit (`ClassBichoAliado`) | |
| `subif+0xD80` | Slot array, stride 0x94, terminated by type 0 | Static model confirmed |
| `unit+0x33C` | Active user action. `None` when idle; `ClassAUAcuchillar` when the knife is armed; `ClassAUGoto` during a plain move | RTTI read via vptr[-1] → COL → TypeDescriptor |
| `unit+0x328` | Cursor id: **20** default, **2** knife, **28** pistol | Visual appearance still to be checked by the user |
| `unit+0x338` | Flags: 0 in all observed states | Bits 0x8/0x10 were never set; their meaning remains *static Hypothesis* |

**Lifetimes (runtime-confirmed):**
- **Loading a save:** creates new panel and unit objects (`subif 026e3a68→025c8b60`, `unit 0346e610→02699c30`).
- **Restarting the mission:** creates a new panel (`→02573f08`).
- **Selecting another commando:** switches `ctl+0x380` to that commando's own panel object (Marine `0393c3c0`, back to the Green Beret's `02a53670`).

So pointers below the controller must be re-read on every use. The DLL does that and keeps no cached game pointers.

## F.2 Engine mode field and gameplay gate (runtime-confirmed; new)
`engine+0x108` (analyst: *mode*):

| Value | When observed |
|---|---|
| 3 | startup videos |
| 1 | main menu **and the in-game ESC menu** (including Save/Load screens and the save-name text entry) |
| 0x12 | mission video / briefing / loading |
| 0 | in game, including the scripted in-game intro |

- The game itself gates gameplay mouse input with `FUN_00594590`: allowed iff `engine+0x110 != 1 && mode ∈ {0, 0xE, 0x11}`. Its caller `FUN_005947c0` also requires `GetFocus() == game HWND`.
- The DLL uses the same predicate.
- **Why it matters:** while the ESC menu is open, the knapsack panel stays valid in memory. An earlier prototype build therefore posted `X` into the menu. Posted letters *do* reach the save-name text field (we typed a save name "CEC" this way). The gate prevents this.

## F.3 Knapsack panel state machine (runtime-confirmed)
`subif+0xDB4` state, `+0xDC0` selected slot, `+0xDBC` armed slot, `+0xF84` (*new*: type of the most recently selected/armed item, cleared on deselect).

| From | Input (original game path) | To | Notes |
|---|---|---|---|
| 2 idle | `X` | 3, sel=knife, cursor 2 | |
| 2 idle | `G` | 3, sel=pistol, cursor 28 | **Pistol hot key is G (verified)** |
| 3 knife | `X` again (also ×3 within 60 ms) | unchanged | No toggle, no cancel |
| 3 knife | `G` | 3, sel=pistol | Direct switch |
| 3 knife | left-click on ground | **4**, armed=knife, action `ClassAUAcuchillar` | Click arms the action; commando walks |
| 4 knife armed | `X` | unchanged state | **Stage 3: the walk continues** (no-op, see F.7) |
| 4 knife armed | `G` | **5**, sel=pistol, armed=knife | |
| 5 | `X` | **unchanged (no-op)** | **Corrected in Stage 3.** Stage 2 recorded "→ 4". Its trace had no input timestamps; the 5→4→2 sequence there matches two right-clicks. Re-measured three times with timestamped inputs (F.7) |
| 4 | right-click | 2 | One right-click fully cancels |
| 3 | right-click | 2 | |
| 2 | left-click on ground | 4 with `ClassAUGoto` → 2 when done | Default move path confirmed |

Slots observed:

| Commando | Slot type/DISPONIBLE (+ ACCION id) |
|---|---|
| Green Beret | `PISTOLA/1` (0x28 AuDisparar), `CUCHILLO/1` (0x25 AuAcuchillar), `0xF/1` (0x2D AuCoger: hand), `0x25/1` decoy (0x33), `0x26/0`, `0x27/0` (decoy on/off, 0x33), `0x21/1` (0x35 AuCamuflarse: hide), `0x46/1` crouch, `0x47/0` stand (0x3B) |
| Marine | `CUCHILLO/1`, `PISTOLA/1`, `0x3/0`, `0xF/1`, `0xE/0`, `0x48/1`, `0x46/1`, `0x47/0` |

`DISPONIBLE` (+0x2C) behaves as "usable now": Stand = 0 while standing; decoy on/off = 0 before the decoy is placed.

## F.4 Keyboard path (runtime-confirmed, with static support)
- **Item hot keys:** handled on **MSG_KEYDOWN only, with modifier bits = 0** (`FUN_00600a90` → `FUN_005ebd60`). Key-up is only used by the cheat detector.
  - Runtime: 0, 50 and 200 ms holds all behave identically.
  - No polling is involved for letters: they are queued events. The community's 40 ms limit applies only to the `GetKeyState`-polled keys (arrows, modifiers, space, numpad).
- **`1`:** selects the Green Beret. **`2` did not select the Marine** in Mission 1: number keys identify commandos, not portrait positions (*Hypothesis:* fixed per-commando numbering). Clicking the selected commando's portrait deselects him.
- **Posted `WM_KEYDOWN`/`WM_KEYUP`:** processed even when the game window is minimised or unfocused. The DLL must therefore check focus itself. `SendInput` goes to the focused window only (it typed into Notepad when the game was not focused).

## F.5 Window / loader facts (runtime-confirmed)
- **Load order:** with the default load order, Wine loads `winmm.dll` from the game directory (`native`), and the proxy then loads `C:\windows\system32\winmm.dll` (`builtin`). Both modules coexist. **No `WINEDLLOVERRIDES` is needed** (wine-staging 11.22).
- **Window:** class `WarWin`, title `COMMANDOS`, class WNDPROC `0x63D890`.
- **Subclass order:** Wine's ddraw subclasses the window too. Depending on timing, the DLL subclasses before ddraw (`orig = 0x63D890`) or after it (`orig` in Wine's ddraw). Chaining works in both orders.
- **Edge scrolling:** the game edge-scrolls from the **real** pointer position (`GetCursorPos`). When the host mouse is outside the Wine desktop window, Wine reports a position at the edge (observed y = −14) and the map scrolls. This is a test-setup artefact, unrelated to the mod.

## F.7 Armed-action investigation (Stage 3; runtime-confirmed with static support)
Exe SHA-256 `349fab97…0dd7`. Date: 2026-12-16.

| Item | Detail |
|---|---|
| Method | Original inputs only (posted X/G, clicks, right-clicks) |
| Sampling | Panel state, unit position and the active action's internal state every 50 ms (`/proc/<pid>/mem`) |
| New offsets | `unit+0x8`/`+0xC` = world position (floats, runtime-confirmed by diffing during a walk). Goto-derived action `+0x160` = internal state (0 idle/cancelled, 2 going to point, 3 going to element; E.3) |

### What the game distinguishes
| Concept | Where | Evidence |
|---|---|---|
| **Selected item** (what the next world click will use) | panel `+0xDC0` → slot; state 3 (nothing armed) or 5 (something armed) | `SelectItemSlot 0x5dfeb0`; runtime |
| **Armed item** (whose action is the unit's active user action) | panel `+0xDBC` → slot; state 4/5. For a plain move it is the built-in slot `panel+0xE58` (slot type 0) | `ArmSelectedAction 0x5de2b0`, `FUN_005e02f0`; runtime (`armed` reads type 0 during `ClassAUGoto`) |
| **Active action** | `unit+0x33C`. `panel+0xF80` = `unit+0x328`, so the panel reaches it as `*(+0xF80)+0x14` | `FUN_0055ee60` returns `this+0x328` (Confirmed) |
| **Action awaiting execution** | state 3, or state 5 (selected over an armed one). It is armed only by the next world click | runtime |
| **Moving towards a target** | state 4/5 with a Goto-derived action, internal state 2 (point) or 3 (element), and position changing | runtime |
| **Performing** (e.g. the stab itself) | internal action state after arrival | **not observed**: no enemy was targeted in tests |
| Highlighted item ("ACTIVA") | `panel+0xF84` = type, slot `+0x34` = ACTIVA flag; cleared by `FUN_005deab0` | static, runtime (`armtype`) |

Slot properties relevant here (parser `FUN_005dcf70`; the names are the game's own keys):

| Offset | Key | Knife/pistol value | Meaning |
|---|---|---|---|
| `+0x3C` | `BITDESACTIVA` | 0 | Pressing the item again deactivates it. **This is the only condition under which the "same item" branch acts** |
| `+0x74` | `BEMPIEZAACTIVA` | 0 | Arm immediately on selection (decoy, hide and crouch have 1) |
| `+0x34` | `ACTIVA` | — | Highlight flag |
| `+0x40` | `ILUMINAITEM` | — | |
| `+0x90` | `BPERMITIDOENVEHICULOS` | — | |

### Item press `FUN_005e16e0` (static, Strongly supported; matches every runtime observation)
1. Unit flags (`*(+0xF80)+0x10` = `unit+0x338`):
   - **bit 0x8:** resync the panel from the active action first (`FUN_005e02f0`: armed slot = slot of the active action, selected cleared, state 4).
   - **bit 0x10:** a different branch entirely (Hypothesis: special unit modes). The mod skips both bits, as in Stage 2.
2. Pressed type ≠ armed type **and** ≠ selected type → `FUN_005e1030`:

   | State | Action |
   |---|---|
   | 2 | select |
   | 3 | deselect, then select |
   | 4 | clear the highlight, select → **state 5** |
   | 5 | deselect (back to 4), then select (5) |

   **No path cancels or changes the active action.**
3. Otherwise (same item): take the selected slot, else the armed slot. **Only if** its `BITDESACTIVA != 0` and the active action may be interrupted (`action+0x28`) is the action's `+0x34` (Cancel) called. For the knife and pistol nothing happens.
4. The armed action is replaced only by the next **world click** in state 3/5 (`ArmSelectedAction`: CanInterrupt → Cancel old → set new). Right-click:
   - in state 3/5 it deselects (5 → 4 restores the armed item's cursor);
   - in state 4 it cancels the action if interruptible.

### Runtime comparison of the original X and G (the commando walking unless noted)
| State before | X | G | Walk |
|---|---|---|---|
| 4: knife armed (walking or idle) | no-op | → 5 (pistol selected over the armed knife) | continues |
| 4: plain move (Goto armed) | → 5 (knife selected) | → 5 (pistol selected) | continues; on arrival the game goes to **3** with the item still selected |
| 5: pistol over armed knife | **no-op** | no-op | continues |
| 5: knife over armed Goto | no-op | → 5 pistol | continues |
| 5 | right-click → 4 (back to the armed item); a 2nd right-click cancels the armed action → 2 | | 1st: continues |

**Conclusion:** in the original game, selecting another item never cancels or redirects an ongoing command. A new command happens only on the next world click. The only original way back from "pistol selected over an armed knife" to the knife is a right-click; there is no hot-key path. See the Stage 3 design note in `docs/stage3_wheel_cycling.md` §4.

### Input timing (static, Confirmed; runtime-consistent)
- **Queueing:** the window procedure only translates key and mouse messages into the game's internal input queue (`FUN_0063e8f0` → `FUN_0062c410`; uses msg, VK and repeat count only). The queue is drained once per frame (about 20 fps; the frame counters at `engine+0x34`/`+0x60` advance 12 per 0.6 s).
- **Consequence:** panel state is about one frame stale after any input, but the order of inputs is preserved.
- **Delivery choice:** a key handed to the original window procedure during the wheel message enters that queue at the wheel's position. A *posted* key would instead be appended behind messages already waiting. Runtime-confirmed: with posting, a burst of wheel, wheel, X, wheel delivered as one batch applied the mod's key after the player's X.

## F.8 Stage 3.1: main loop, input queue, wheel delivery, knife attacks (runtime-confirmed with static support)
Exe SHA-256 `349fab97…0dd7`. Names are analyst-assigned unless they are RTTI or game strings.

### Main loop and input queue
| Item | Evidence | Label |
|---|---|---|
| `FUN_0059bf40` is one main-loop iteration: first `FUN_0062eb10` → `FUN_0062b880` (`PeekMessage`/`DispatchMessage` until the queue is empty), then the engine-mode switch (`engine+0x108`; mode 0 → `FUN_0059bad0`, the gameplay frame), which applies the input queue | static (callees, switch); runtime: queue filled during the pass, emptied about 1 ms later together with the panel change | Confirmed |
| The window procedure `FUN_0063e8f0` → `FUN_0062c410` → `FUN_0062c140` appends input to the input-queue object `*(0x7B72DC)` (analyst name). `+0`/`+4` are indices, both `-1` when empty (constructor `FUN_0062c090`); `+4` = index of the last entry; `+0x74C` = mode (0 drops input). Entries per input (runtime): key press 3, click (down+up) 2, mouse move 1 | static; runtime sampler: `+4` 0→1→2 while pumping, `(0,2)` while applying, then `(-1,-1)` with the panel change in the same sample | Confirmed |
| **The frame counters `engine+0x34`/`+0x60` are a 20 Hz clock, not a pass counter:** in all 16 timed key presses the counter changed after the key had entered the queue but before it was applied, several times even between the entries of one key press. Whether it is driven by a timer thread or elsewhere in the loop is not determined (Unknown) | runtime sampler (16 keys) | Confirmed (timing); Unknown (mechanism) |
| **Consequence:** input handled in message pass N is applied before pass N+1. The reliable "applied" signal is the queue seen **empty at the start of a later message** (before the game's window procedure sees it). A changed frame counter is not reliable; Stage 3.1's first build used it and the in-game test "G then 3 fast detents" caught the error | runtime; in-game suite | Confirmed |
| Pause (P): engine mode 4; the frame counter and in-game time stop; the gameplay gate is false, so the wheel does nothing. In one probe a letter key also ended the pause (not investigated further) | runtime | Confirmed (pause), Hypothesis (letter key) |

### Game cursor element (replaces the "camera unknown" item in F.6)
- `engine+0xBC` points to a `ClassElementoCursor` object (RTTI; token `CURSOR`). Its `+0x8`/`+0xC` floats are the **world position under the game's cursor**, i.e. the game's own screen→world result.
- Moving the pointer to a known client point and reading it gives the camera: `world_x = screen_x + bx`, `world_y = 1.5557 × screen_y + by` (measured; the y factor is the isometric scaling). Helper: `cursor_world()` in `tools/scripts/cec_state.py`.
- Arrow keys scroll about 428 world units/s in x and 666/s in y. Edge scrolling follows the game cursor, which follows the real pointer (`GetCursorPos`).
- Unit objects (RTTI `ClassBicho` / `ClassBichoAliado`, vtables `0x6F0EC4` / `0x6F18EC`) carry an inline name at `+0x14` (e.g. `COMANDO`, `pat_cond0_0001`, `ARBOL30`) and an animation name at `+0x1B0` (`REPOSO`, `ANDAR`). Runtime only; other fields unknown.

### Wheel messages under Wine (cause of the "reversed direction" report)
| Observation | Evidence | Label |
|---|---|---|
| The user's desktop (KDE Plasma, Wayland) sets `ScrollFactor=1.5` for their mouse (`~/.config/kcminputrc`). XWayland then emits 1 or 2 wheel clicks per physical detent, alternating, with the remainder carried | config file; the user's DLL log | Strongly supported |
| Wine merges wheel input that is still queued into one `WM_MOUSEWHEEL` (deltas 240, 360, 720 in the user's log; pattern 120, 240, 120 for successive detents) | the user's log; reproduced with `SendInput` (`cec_sendkey seq 0 h:120x2` → one message, delta 240) | Confirmed |
| The Stage 3 DLL counted every 120 as one step. On a two-item list one extra notch flips the result, so from movement mode one detent up often ended on the pistol. Posted test messages (exactly 120 each) never showed this | the user's log vs the tests | Confirmed |

### Knife attack on a living enemy: original keys vs wheel (Mission 1, soldier `pat_cond0_0001`)
Setup each time: Green Beret at (1261,3503), knife selected (X), left-click on the patrolling soldier, then 600 ms later the input below; sampled every 20 ms. The walk ends at the edge of the start area (≈1195,3440): the terrain blocks the path and the knife action keeps waiting (`ClassAUAcuchillar` internal state 3, target set).

| Input during the approach | Panel | Action after | Walk |
|---|---|---|---|
| none | 4 (knife armed) | `ClassAUAcuchillar`/3, target the soldier | to (1195,3439) |
| original G | 5 (pistol over the armed knife) | unchanged | same path, same end |
| wheel down (mod) | 5 | unchanged | same path, same end |
| original G, then X | 5; X is a no-op | unchanged by G and X (in this run the click missed the moving soldier, so the knife was armed on the ground: internal state 2, no target) | same |
| wheel down, then up (mod) | 5; the up step is logged `skip:armed-item-not-selectable`, nothing sent | unchanged | same |
| then right-click | 4, knife armed again, same action and target | | continues |
| then a 2nd right-click | 2, action cancelled | none | stops (the player cancelled) |

**Conclusion:** scrolling cancelled and redirected nothing. The "stuck" scrolling the user saw is the original state-5 rule (F.7): from "pistol selected over the armed knife" no hot key, and so no wheel step, leads back to the knife; only right-click does. The game rejected nothing in the user's log (every send was confirmed within 49–100 ms).

## F.9 Stage 3.2: when the armed state clears (static Strongly supported; runtime Confirmed)
Exe SHA-256 `349fab97…0dd7`. Report: `docs/stage32_armed_action_investigation.md`. Logs: `logs/stage32_exp_*.txt`.

**Static (decompiler output, not source).**
- **Panel update** `FUN_005e14b0` (no direct callers; probably a vtable slot: Hypothesis). In state 4 or 5, if `unit+0x33C == 0` or the action's vtable `+0x2C` returns true:
  - it clears the unit's action pointer (`FUN_0055ee00`);
  - state 4 → 2 (armed slot 0, default cursor 0x14); state 5 → 3.
  - Helpers: `FUN_0055eee0(p)` = 1 if `*(p+0x33C) == 0`, else the action's `+0x2C`; `FUN_0055ee60` returns `p+0x328`.
- **Action vtable slot `+0x2C`** ("finished", analyst-assigned). Each slot is an incremental-link `jmp` thunk:
  - `ClassAUAcuchillar` `0x6DC40C` → `FUN_0041edb0`: `+0x160 == 0`;
  - `ClassAUGoto` `0x6DD1B4` → `FUN_0042aac0`: `+0x160 == 0`;
  - `ClassAUDisparar` `0x6DCEBC` → `FUN_00425c90`: `+0x28 == 0`;
  - `ClassAUCamuflarse` `0x6DC90C` → `FUN_004230b0`: `+0x28 == 0`.
- **Knife `+0x160` writers:**
  - `FUN_0041f180`: 3 with a target (`+0x174`), 2 for a point;
  - `FUN_0041f570`: 3 → 5 when the stab starts (`"SACACUCHILLO"`);
  - `FUN_0041ed10` (and `FUN_0041ed50`): 1, target cleared;
  - **only `FUN_0041f080` (slot `+0x34`, cancel) writes 0.** It also sends `MSGA_ARMA_ENFUNDADA`.
- **Right-click** `FUN_005dff80`:
  - state 3/5 → `FUN_005dfde0` (deselect only);
  - state 4 → if `+0x28` (may interrupt) then `+0x34` (cancel).
  - `FUN_005e1030` (item press, different item) calls the deselect as well.

**Runtime.**
- Setup: Mission 1, Green Beret, Xephyr `:73`, 20 ms read-only sampling. "Pure original" = `CEC_DISABLE=1`.
- The successful stab used the user's ambush method: wait at the inside corner of the lower wall foundation (691,3596); when `VIGI_COM0` turns north at about (312,3475), select the knife and double-click him. Confirmed by screenshot.

| Observation | Value |
|---|---|
| Knife walk to ground, arrived | knife `/2` indefinitely; panel 4 (5 if the pistol was chosen); same with the mod disabled |
| Stab | `/3` (target) → `/5` → `/1`, target cleared, 0.3–0.7 s after the stab starts; **panel stays 4/5** |
| Plain move arrival | `ClassAUGoto/2` → none; panel 4 → 2 or 5 → 3 in the same frame |
| State 5, X / knapsack knife / G / knapsack pistol | no change |
| 1st right-click in state 5 | → 4, the walk continues |
| 2nd right-click (state 4) | knife `/0`; next frame panel → 2; **walk stops at once** (stopped at 734,3581 short of 691,3596) |
| Pistol armed by a ground click | `ClassAUDisparar` persists in state 4; the knife cannot be chosen over it (mirror) |

## F.10 Stage 4.1: what is under the cursor (static Strongly supported; runtime Confirmed where stated)
Exe `349fab97…0dd7`. Full report: `docs/stage4_1_target_detection.md`. Names in *italics* are analyst-assigned. Raw logs: `logs/stage41_*`.

### Path and stored results
- **Callers:**
  - `FUN_0061c610` (*BuildMouseMessage*) has one caller, the dispatcher `FUN_0061cd80` (messages 0x24–0x2C, move 0x2A).
  - `FUN_00645d00` (stores results) has one caller, `FUN_0061c610`.
  - `FUN_00645e00` → `FUN_00613830` (*ScreenToWorld*).
- **Picks:** `ClassEngineJuego` vtable `0x6F3828`:
  - slot +0x24 = `FUN_00598430` (thunk `0x40ABE1`, *PickFiltered*);
  - slot +0x28 = `FUN_005985f0` (thunk `0x402E46`, *PickUnfiltered*).
  - Both scan `*(0x7B72F0)+0x240` (count `+0x23C`): rectangle `+0xE8..+0xF4` (map px) contains the point; largest world y `+0xC` wins.
  - Filter: element mask `+0x234` vs cursor mask `engine+0x78`, from the cursor record `*(0x7B3638)+0xCC` (table `0x7B3640`, stride 0xD4).
  - Kind 2 qualifies except the selected commando (`+0x4 == engine+0x64`) for most masks.
- **World-mouse object `0x7B7328`** (runtime Confirmed):

  | Offset | Content |
  |---|---|
  | `+0x11C` | viewport |
  | `+0x124` | client − 2 |
  | `+0x12C` | filtered index |
  | `+0x130` | unfiltered index |
  | `+0x134` | rect pick |
  | `+0x138` | region |
  | `+0x13C` | window |
  | `+0x14C` | world xyz |
  | `+0x164` | map point |

  - Indices refer to `*(0x7B72F0)+0x1E0`.
  - Camera = `+0x164 − +0x11C`. World y = map y × 1.5557.
- **Action dependence:** VIGI_COM1 in movement / knife / pistol → filtered −/VIGI_COM1/VIGI_COM1, unfiltered VIGI_COM1 ×3 (Confirmed). In state 5 the filtered pick and cursor CUR_PISTOLA (0x1C) accept the selected commando.

### Refresh (Confirmed except where noted)
- Refreshed on world mouse messages and while the camera scrolls.
  - Static: `ClassVisorComandos` vtable `0x6F3AE4` slot +0x4C = `FUN_0059e8a0` (thunk `0x40BC62`).
  - It always calls `FUN_0061d5c0` (= `ClassVisorMundo` `0x6FBE5C` slot +0x4C).
  - That calls `FUN_0061c240`, a scroll-velocity integrator with friction, and re-dispatches 0x2A when it returns non-zero.
- **Not** refreshed when units move under a still mouse:
  - 20 s still-mouse run: a soldier crossed the point for 0.67 s and was never picked.
  - The stored pick kept a soldier, and the walking Green Beret, 1.25–1.4 s after they left. That later clearing is probably camera deceleration (Hypothesis).
- Other 0x2A re-dispatch sites (`FUN_0061d310…0061d620`): Unknown when they fire.

### Classification facts (Mission 1, Confirmed)
Flag word `+0x228`; names from the game's own flag-dump strings:

| Element | `+0x228` | Kind | Mask `+0x234` | Notes |
|---|---|---|---|---|
| Living soldiers | 0x88004 (FL_ENEMIGOACTIVO, FL_TIENESECUENCIAREPOSO, FL_VIS_SOLDADOALEMAN) | 1 | 0x183 | |
| Dead soldier | 0x9020 (**FL_MUERTO 0x1000**, FL_VIS_ALEMANMUERTO) | 1 | 0xC | `+0x23C` 0x20; removed from the pick list (kept in `+0x1E0`, `+0x270`); never returned by either pick in any selection state |
| Commandos | 0x8008 (FL_VIS_ALIADO) | 2 | — | |
| Truck | 0x240810 | 1 | — | FL_VIS_OBJETO, FL_OCLUSOR, FL_ESPILOTABLE |
| Huts | 0x200211 | 1 | — | FL_VIS_CASA |
| Barrels | 0x200010 | 1 | — | |
| Boat | 0x240010 | 1 | — | |
| Manned gun ART_AMETRALLADORA | 0x288005 | 1 | — | includes FL_VIS_SOLDADOALEMAN |
| Decoy | 0x101 | 1 | — | FL_VIS_SENUELO; not pickable |

Overlap: PATR_NORTE_0001 (y 530) over 0003 (y 495) → game picked 0001 (frontmost rule Confirmed).

### Interface and lifetime (Confirmed)
- The world mouse follows the pointer only over the world view. Boundary probe: top bar (client y ≤ 45), notebook strip (x ≈ 605+), knapsack graphic.
  - At the top edge (client y 46) the game clamps by 1 px.
  - Pointer moves delivered while a menu is open do not reach the world mouse.
- After loading a save the world-mouse object is reset (map 0,0) until the next mouse event.
- Save/load and mission restart replace the panel, unit and element objects (re-read every tick).

### Original cursor vs picks
In state 5, over a body-only point beside the Green Beret, the cursor was CUR_PISTOLA (can shoot) while both picks were empty. The cursor resolution `FUN_005eb270` has inputs beyond the stored picks: **Unknown** which.

## F.11 Stage 4.2: frame timing, live picks, internal selection calls, visibility (runtime Confirmed unless noted)

Static model: [G_frame_selection_cursor.md](G_frame_selection_cursor.md). Build `0.4.2-stage4.2-exp`. Mission 1 on the private display. Logs `logs/stage42_*` (git-ignored). Checks: `mod/tests/stage42_experiments.py`.

### Corrections to earlier notes
- **D.1 / 4.1:** `FUN_005dffe0` → `FUN_005704d0` is the **climbable-wall (ice-pick) test** feeding `CUR_PIOLET` (0x20). It is not walkability (G.7).
- **4.1 §3:** world-mouse `+0x134` is the pick over the "4 TIP" list (`FUN_00618f60`), not an interface rectangle pick. It was empty on Mission 1 (`TIP` count 0).
- **F.8:** the frame counter `engine+0x34` is incremented at the start of the frame step, after the Win32 message drain and before the game applies its input queue. This is why it "ticked mid-pass" (G.1).

### Frame order and click timing
- **Race test**, Green Beret idle, mouse on VIGI_COM1. `X` and a left click delivered in the same message pass:
  - result: `ClassAUAcuchillar` armed with internal state 2 (act on point) and no target: the knife walked to the point;
  - the DLL's click diagnostic reported "selection change queued ahead".
  - Same sequence with the click 150 ms later: internal state 3, target = VIGI_COM1.
  - This confirms G.1/G.2: a click applied in the same frame as a selection executes the new item with the target filtered by the previous cursor's mask.
- **The user's 4.1 observation** (selection ~50 ms before the cursor) = one frame: the selection is applied at the end of frame N; the cursor is resolved and drawn in frame N+1.

### E1: game pick function called from the DLL (`FUN_005985f0`, slot +0x28)
- **Code verification passed:** vtable slot, thunk `e9a5571900`, 16 code bytes.
- **Calls:** 1200, 5400 and 8400 calls in three sessions (the last after a save load and a mission restart), **0 disagreements** with the DLL's read-only re-evaluation.
- **Probes:** the call, the stored pick and the re-evaluation all agreed on VIGI_COM1, COMANDO, CAMION, ALBERGUE01 and open ground.
- **Moving patrol under a still pointer:** the call returned PATR_NORTE_0001/0002 while the stored pick was empty.
- **Cost:** mean 11–13.5 µs for two calls.
- **No change** to the stored picks, selection or cursor.

### E2: internal Deselect (`FUN_005dfde0`), test-triggered only
- **Refused** in states 2, 3, 4 (panel unchanged).
- **State 5** (pistol selected over a knife order walking to a point):
  - called → state 4, knife armed, nothing selected;
  - the **same action object** with the same internal state (2) and target (0);
  - the Green Beret kept walking (17–21 units in 0.3 s);
  - the unit's cursor set was restored to the knife's.

### E3: internal item selection (`FUN_005eb370` *OnCommand*(5, type, 0)), test-triggered only
- **State 2:** knife selected inside the same message (state 3) before any frame ran.
- **Refused:** for the already selected item; for items other than knife and pistol; with input pending.
- **E3 + click in the same pass** (mouse on VIGI_COM1): knife act-on-element, internal state 3, target set. Compare the race test, where the queued hot key gave act-on-point.
- **Running knife order (state 4) + E3 pistol:** state 5, same order object and internal state, still walking; then E2 → state 4, same order.
- Static: the panel path reads only the low 16 bits of the id, so `type` and the hot key's `0x50000|type` are equivalent (`FUN_005e16e0`, `FUN_005de980`).

### Visibility, bodies, sectors
- **Membership `+0x38`:**

  | Element | Value | Lists |
  |---|---|---|
  | living soldiers | `0xE` | not VISIBLES |
  | commandos | `0x1E` | |
  | ALBERGUE01 | `0x2E` | |
  | truck | `0x1E` | |
  | ART_AMETRALLADORA | `0xC` | compartment `+0x138` set: inside the gun |

- **Stabbed sentry VIGI_COM0:**
  - flags `0x9020` (FL_MUERTO + FL_VIS_ALEMANMUERTO);
  - membership `0x10` (VISIBLES only, not SELECCIONABLES), compartment 0;
  - `cec_body_eligible` accepts it; hover → `enemy-dead body=VIGI_COM0`;
  - list counts: VISIBLES 7, SELECCIONABLES 26, TIP 0.
- **Sectors:**

  | Place | Sector | Walk class |
  |---|---|---|
  | open ground | LAND `0x80` | direct |
  | hut footprint | LAND `0x114` | redirected (NOTRANSITABLE) |
  | river | WATER `0x80`, DEEPWATER `0x80` | |
  | slopes / edges | LAND `0x4`, `0x104` | |

### Lifetime
After a save-game load and a mission restart (new panel `subif` and unit objects; loading mode 0x12), E1 kept running, and race, E1 and E2 passed again (21/21). No crash or stale pointer use.

### Other observation
A pistol click on open ground:
- panel 3→4, pistol armed, `ClassAUDisparar` internal state 1, `+0x24 = +0x28 = 1`, unit animation `REPOSO`;
- no alarm logged.
- Whether a shot is fired: Unknown.

## F.12 Stage 4.3: internal selection in production, contextual selection, click timing (runtime Confirmed unless noted)

- Build `0.4.3-stage4.3-test`, exe SHA-256 `349fab97…0dd7`, Mission 1.
- Private display `:73`: wine-staging 11.22 in `prefixes/cec-test`, and GE-Proton 11-9's Wine in `prefixes/cec-proton`.
- Logs `logs/s43*_*`, `logs/s434*_*` (git-ignored).
- Static basis: G.9. Names are analyst-assigned.

### Internal selection from the wheel (4.3.1)
- `OnCommand(ctl, 5, type, 0)` from the wheel handler changes the selection within the same message:
  - 2→3;
  - 3→3 (knife ↔ pistol);
  - 4→5 over a knife order or a Goto (same action object, internal state and target; the walk continues).
- Logged 1–46 ms after the wheel input; the delay is the deferral while the player's earlier input is being applied.
- `Deselect(panel)` from the wheel in state 5 → 4. The armed knife's order is untouched (same object, state, target), the walk continues. This works both during the knife walk and in the idle armed state after arrival.
- Panel `+0xF84` read 7 with the knife selected (state 3), 0 in state 2. This confirms G.9.2.
  - The first 4.3.1 run refused every 3→3 step because of the earlier `+0xF84 == 0` guard; corrected by D50.
- The step that follows a right-click is applied 1.5–3 ms after the game applied the click (Stage 3 hot keys: about one frame later). Once the intermediate state 2 lasted under 0.3 ms.

### Contextual selection (4.3.2/4.3.3)
- Hover over VIGI_COM1 (state 2) → knife selected by the DLL; the game then draws `CUR_CUCHILLO` itself.
  - Ground → `Deselect` → `CUR_ARROW`.
  - One call per target change: no repeats while the pointer rests.
- **Pointer move → automatic change:** 46–51 ms (one game frame: the game applies the move at the end of its frame, and the next pass's timer decides). 20/20 changes for 20 delivered moves (final build `c69a10e2`; an earlier run counted 16/16 when the helper delivered only 16).
- **Cost:**
  - a deciding evaluation including the call: mean 279–334 µs, max 324–393 µs;
  - all evaluations without diagnostics: mean 247–249 µs, max 590–810 µs;
  - at most one evaluation per 50 ms frame, plus one after a pointer move.
  - The cost is the 4.1 target read (≈108 elements, each `VirtualQuery`-checked).
- **Classes:**
  - CAMION and BARRIL1 (object), ALBERGUE01 (building), LANCHERO (friendly commando) and COMANDO (selected) → nothing;
  - an automatic knife is undone over them;
  - interface (top bar, knapsack) and the in-game menu → no call.
- **Player input:**
  - a G key or the knapsack pistol is kept over the soldier and over ground;
  - X on ground is kept;
  - a right-click on the soldier is respected while the pointer stays still, even when another soldier walks under it;
  - after a player pointer move, the next target is automatic again.
- **Wheel:** after the automatic knife, wheel → pistol (kept on that soldier); moving the pointer away from him hands the selection back to automatic selection (Move on ground); a soldier walking away from a still pointer does not. A wheel choice made on ground is kept over soldiers and ground (the player's choice).
- **Orders:**
  - plain walk + soldier → knife over the walk (4→5, same Goto object), back on ground → `Deselect` (5→4, same Goto object, the walk goes on);
  - knife order + ground → nothing (`move-not-selectable-over-armed-item`, G.9.3);
  - knife order + soldier → nothing (already armed).
- **Moving soldier under a still pointer:** PATR_NORTE_0001 walking under the pointer → knife selected; walking away → `Deselect`. The decision uses the live re-evaluation; the game's stored pick was stale.
- **Right-click timing (found and fixed in 4.3.4):**
  - a right-click's button-down and button-up arrived 60 ms apart, and the game applied the deselect only in a later pass;
  - the context step at the end of the button-down pass had already consumed the "right-click seen" flag while the panel was unchanged (state 3);
  - so the deselect then looked like a game-made change, and the knife was re-selected on the same soldier (once in four runs).
  - Fix: the flag is kept until the context observes the panel change (max 600 ms); unit-tested.
- **Right-click lock (found and fixed in 4.3.4):**
  - right-click on patrol soldier `pat_cond0_0001`, then his partner `pat_cond0_0002` walked under the still pointer 150 ms later;
  - the per-target lock ended and the knife was selected again.
  - Fix: the lock ends only after a player pointer move of more than 4 px from the right-click, followed by a target change.
- **Wheel scope under a still pointer (found and fixed in 4.3.4):**
  - wheel → pistol over a running knife approach, with the pointer on `pat_cond0_0001`;
  - the soldier walked away from under the still pointer, and the context undid the pistol (`Deselect`, 5→4) 6414 ms after the last pointer move.
  - Fix: like the right-click lock, the wheel's scope ends only after a player pointer move of more than 4 px.
- **Wheel-choice scope (found and fixed in 4.3.4):**
  - with a plain walk running, the wheel selected the knife on ground (5);
  - when the walking Green Beret passed under the still pointer (target: selected commando), the context undid it with `Deselect`, because every wheel choice became automatic when the target changed.
  - Fix: only a wheel step made on a living soldier is handed back to automatic selection; elsewhere it counts as the player's choice.
- **Camera scrolled under a still pointer:** the knife follows the new target (undone on ground).
- **Restart and load:** new panel objects (addresses changed); the context resets and works again.
- **Another commando:** LANCHERO → no call. Back to the Green Beret → works.
- **Original behaviour noted:** in state 2, a left click on a soldier starts a `ClassAUGoto` that ends within ~0.3 s (5→3 if a selection lies over it).
- **Harness fact:** the game re-reads the real cursor position (e.g. after a click). A pointer parked over a soldier made the game's world mouse jump back onto him. The tests therefore warp the private display's pointer with every hover.

### Click / cursor consistency (§9)
- **Click in the same pass as the pointer move (0–40 ms, sometimes 60 ms):** no automatic change happens before the click. The click executes what was drawn: a brief Goto (original).
- **100 ms:** the knife cursor had been resolved; the click was made within the frame that drew it → flagged `EARLY`.
- **150–200 ms:** consistent; the knife acts on the soldier (internal state 3, target VIGI_COM1).
- **No click after an automatic change executed an item different from the cursor the game had resolved**: 0 `MISMATCH` caused by automatic changes. The only two `MISMATCH` clicks came from the player's own explicit input in the same pass: the wheel (below) and the original X key followed by a click (drawn `CUR_ARROW`, executed knife; original game behaviour, F.11).
- **Wheel and click in the same pass** (G, then wheel up + click):
  - the knife (the wheel's choice) acted on the soldier (state 3);
  - the DLL flagged `MISMATCH`: drawn `CUR_NPISTOLA` (mask 0x1), executed knife;
  - the pistol mask includes the soldier's type mask `0x183`, so the target was the same.
  - This is the same class of event as the original X + click (F.11 race).
- **Interpretation:** a window of about one frame (≤ 50 ms plus display latency) remains between an automatic change and its cursor appearing. The DLL detects it; closing it needs the rollback mechanism, which is designed in `docs/stage4_3_contextual_selection.md` §8 and needs approval.

### Environments
- **wine-staging 11.22:** all suites.
- **GE-Proton 11-9's Wine** (isolated prefix, `WINEDLLOVERRIDES=winmm=n,b`): exe SUPPORTED, internal functions code-verified; Stage 3 suite 65/65 with the walk checks; context hover 8/8.
- **Windows:** untested.

### Still open
- The network-game branch was not exercised (excluded).
- `FUN_004272f0` with a point (does the pistol fire?): Unknown; the tests never click with the pistol.

## F.13 Stage 4.4: cursor-transition timing, presentation, click outcomes (runtime Confirmed unless noted)

- Build `0.4.4-stage4.4-test`, exe SHA-256 `349fab97…0dd7`, Mission 1, private display `:73` (wine-staging 11.22, `prefixes/cec-test`).
- Instrumentation: `CEC_TIMING_DIAG=1` (read-only `tm:` lines on one wall clock: pointer moves, buttons, frame boundaries = the game's input queue seen empty, target changes, decisions with the 20 Hz frame counter `engine+0x34`, cursor-record changes) and an `ffmpeg x11grab` recording of a 40×40 patch of `:73` at 100 fps without the X pointer, classified against reference patches (`mod/tests/stage44_timing.py`).
- Logs: `logs/s44_*` (git-ignored). Names are analyst-assigned.

### How the game draws its cursor
- **Static (Strongly supported):** the window procedure `FUN_006418e0` hides the Windows cursor during play.
  - `WM_SETCURSOR`: `SetCursor(NULL)` when window `+0x3CC == 0`.
  - Mouse messages: `FUN_0063e6f0(0)` (`ShowCursor(FALSE)`) when `+0x3D0 == 0`.
  - The named-cursor path (`FUN_0063e780`, `LoadCursorA`) is used only when `+0x3D0 != 0`.
  - The runtime values of `+0x3CC/+0x3D0` were not read.
- **Runtime:** captures without the X pointer show the game's cursor sprite; the game image changes in 50 ms steps (20 Hz).
- **Position:** after a pointer jump, the sprite is drawn at the new position 5–12 ms after the move message. That is within the same message pass/frame: the render after the drain uses the real pointer position.
- **Shape:** the shape is selected from the cursor record (`*(0x7B3638)`). It appears on screen one frame after the record changes. Original hot key X (no mod decision): the record changes in the frame that applies the key; the knife is on screen 58–111 ms after that frame boundary (4 runs). Right-click deselect: the arrow appears 104–161 ms after the button.
- **Consequence:** after any selection change made at the end of message pass N (an automatic `OnCommand`/`Deselect`, or input applied by the game), the record is resolved in frame N and the new shape is drawn by frame N+1. The old shape stays visible for about two renders (~100–110 ms).
  - Visual check (strip of captured frames): automatic knife decided at t = 0; arrow still drawn at +7 ms and +57 ms after the record had changed; knife from +107 ms.

### Where the Stage 4.3 delay came from (Confirmed)
- 4.3 made automatic decisions only when the game's input queue was empty (`context_tick` returned early, and `cec_int_guard(automatic)` refused).
- During continuous pointer motion every message pass leaves moves queued, so the decision waited until the pointer rested (+1 frame).
- Manual log of the 4.3 validation (`logs/manual_stage43_20261217_1934_cec_mod.log`): 93 of 108 automatic calls came 48–51 ms after the *last* pointer move; none earlier.
- A first 4.4 attempt to decide for the DLL's newest pointer position classified the pointer as `interface`: the over-world check compares it with the game's applied position, which lags while moves wait. The final rule decides for the **position the game has applied** (the DLL's position when the input queue was last seen empty). That is the position this frame's cursor is resolved for.

### Enemy → terrain and terrain → enemy, by rule (12/6/30-step sweeps of 10 ms; times from the frame in which the pointer crossed the soldier's rectangle)

| Rule | Sweep | Decision | Cursor record | Arrow / knife on screen at the end point |
|---|---|---|---|---|
| 4.3 (`CEC_CTX_MOTION=0`) | enemy→terrain 55 ms | 99–100 ms (arrival + ~45) | 148–149 | 158–201 ms; **knife shown there first** |
| 4.3 | enemy→terrain 104–151 ms | 149 | 150–198 | 203–251; knife first |
| 4.3 | enemy→terrain 348–350 ms | 344–347 (arrival + 47) | 392–397 | 404–405; **knife over terrain for ~100 ms after arrival** |
| 4.4 (default) | enemy→terrain 52–55 ms | 53–54 | 98–99 | 104–154; knife first |
| 4.4 | enemy→terrain 102–148 ms | 53–54 | 97–98 | 107–113 (arrow already when the pointer arrives) |
| 4.4 | enemy→terrain 300–348 ms | 51–55 | 97 | **arrow when the pointer arrives** (256–299 = arrival) |
| both | terrain→enemy 53–151 ms | 45–48 after the crossing | 46–97 | 150–157 (knife) |

- Decision → cursor record: one frame. Record → shape on screen: one more frame (the game's pipeline above).
- Terrain → enemy is the same under both rules: the crossing usually is the arrival.

### Clicks during the transition (4.4 rule; reachable terrain point; the commando walked back between trials)
- **Enemy → terrain:**
  - clicks mid-sweep, or 0–20 ms after arrival, execute the knife's act-on-point walk; the knife was on screen (the batch that carried the last moves also carried the click, so the guard refused the change);
  - **50 ms:** Move executes while the captured frame still shows the knife (`EARLY`);
  - **100–200 ms:** Move with the arrow on screen.
- **4.3 rule for comparison:** knife walk up to 50 ms after arrival; Move from 100 ms.
- **Terrain → enemy (two runs, 7 delays each):**
  - 0–50 ms: Move/brief Goto with no or the arrow cursor on screen;
  - **50–150 ms after arrival: the knife acts on the soldier while the captured frame still shows the arrow** (6 cases; decision 48–98 ms before the click);
  - from 150–200 ms: knife with the knife on screen.
  - One click arrived 1 ms after the automatic change in the same message pass (`MISMATCH`: record still arrow, knife executed).
- **Wine batches input:** moves posted every 10 ms reach the game in one batch per message pass. The last moves of a fast sweep and a click therefore usually arrive in the same pass.
- **Interpretation:** the remaining inconsistency is the game's own two-render shape latency after any selection change, not a stale mod state. Deliberate persistence (a wheel or player choice) is logged with its reason; none of the transitions above were held deliberately.

### Click diagnostics corrected (read-only)
- `EARLY` now means: the click's input time (`GetMessageTime`) precedes the first message of the second frame after the automatic change.
- Against the captured frames it flagged all 7 clicks that saw the old shape, plus one boundary click (150 ms) that had already seen the new shape. Not one was missed.
- 4.3's rule (one frame) missed the second-frame cases.

## F.14 Stage 4.4: knife order states, hysteresis, target memory (runtime Confirmed unless noted)

### Knife order states (`mod/tests/stage44_knife.py`, `logs/s44_knife_samples.txt`; read-only, 20 ms sampling)
- **Ground point, single click:** phase 2, arrived `+0x168` 0, path handle `+0x40` 1 → at arrival (2228 ms): arrived **1**, path 0, `+0x28` 1→0. Phase stays 2; panel 4, knife armed.
- **Ground point, double-click (run):** `+0x164` = 1; arrival at 951 ms with the same transition.
- **Plain Move to the same point:** `ClassAUGoto` ends at 2186 ms (panel 4 → 2). Walking speed equals the knife walk's.
- **Point the Goto cannot reach** (beside the sentry): the knife walk starts and moves, then stops. Phase 2, arrived **0**, path 0 until the end of the sample (4 s).
- **Knife on the sentry (far):** phase 3, target `VIGI_COM1`, arrived 0. Two right-clicks: cancelled, panel 2.
- The cancel-mid-walk scenario did not start (its far point was outside the play area); cancel is covered by F.9.
- **Conclusion:** arrival is signalled by `+0x168`. Unreachable and stopped cannot be told apart from a temporary stop, and lack of movement is not used.

### Hysteresis (`CEC_GRACE_MS`, one session per value; `logs/s44_grace_*`)
- Decision after leaving a soldier: 54–58 ms (0), 104–149 (50), 196–199 (100), 244–248 (150), 297–299 (200).
- Excursions shorter than the grace cause no call; with 0 each excursion costs two calls, and the remembered pistol returns every time.
- Clicks on terrain during the grace executed the knife's walk (`will execute=CUCHILLO`): 50 ms with grace ≥ 50, 100–150 ms with grace ≥ 100.
- Table and recommendation: `docs/stage4_4_player_intent.md` §4.

### Target memory (`mod/tests/stage44_intent.py`)
- Pistol remembered for VIGI_COM1 and restored on return (0 ms after the game frame).
- Another soldier (VIGI_COM0 or a patrol) got the knife.
- A camera scroll under the parked pointer restored A's pistol when A passed under it (world moving under a still pointer, like 4.3's knife).
- Cleared by:
  - right-click on A;
  - wheel back to the knife;
  - a commando switch ("selected commando changed");
  - restart and load ("gameplay ended (menu, loading or videos)").
- **First runtime finding, fixed:** a right-click on terrain made right after leaving A (before the next evaluation) cleared A's memory. Now only a right-click within 4 px of the applied pointer position, on the current target, clears it (unit test added).

## F.6 Still static / not runtime-verified
- Behaviour with unit flags 0x8/0x10 set (vehicle, carrying, …). The mod skips those states.
- The "performing" phase of an attack (stab/shot after arrival). Wheel input during it goes through the same panel rules (selection only), but it was not exercised.
- ~~Location of the camera / screen→world conversion~~: the game's cursor element gives it (F.8). The hover pick itself (which object is under the cursor) is still static only.
- Multiplayer serialisation path (`0x5e6d40`).
- Commando number-key mapping (F.4).

## F.15 Stage 4.5 runtime: presented cursor and K1 (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`)

### F.15.1 Presented cursor (CP-0) against screen captures
- **Method:** `stage44_timing.py seen` (logs `logs/s45seen_*`), build `5b47bf01…`.
  - Each click is rated by the DLL with the image the display layer had at the click's input time (`seen=`, G.11.1).
  - The rating is compared with the last `ffmpeg x11grab` frame before the click, classified against reference patches (knife / arrow / none).
- **Result:** 19 clicks.
  - **10** comparable clicks agreed.
  - **1** disagreed (terrain → soldier, click 100 ms after arrival: screen arrow, DLL knife), and the DLL had rated it `boundary` (pushed within 15 ms before the click).
  - **8** were not comparable: the sprite was not in the captured patch yet (0–20 ms after the move) or the click was mid-sweep.
- **The race is now visible as what the player saw.**
  - Example: a click 80 ms after arriving on the soldier executed the knife while the screen showed the arrow. The DLL rated it `seen=CUR_ARROW: SEEN-MISMATCH`, whereas the 4.4 record-based field said `CUR_CUCHILLO`.
- **K1 suite clicks** (`logs/s45_k1_full_cec_mod.log`): 22 left clicks, 18 `SEEN-CONSISTENT` and 4 `SEEN-MISMATCH`:
  - two deliberate harness races (a knife selected over the patrol, the move and click on the ground in the same pass; the stab's double-click 120 ms after the hover, its down and double events);
  - one click on the commando portrait (95,20). Over the interface the display shows the arrow while the record stays the knife, and the click executes no item. This was a false rating; clicks on the top bar (client y < 45) are now excluded.
- **Confidence:** Strongly supported (small sample; Wine only).
- **Unknown:** the right and bottom interface areas; native Windows.

### F.15.2 K1 in-game (`stage45_k1.py`, `CEC_IDLE_DISARM=1`; `logs/s45_k1_full*`, 20/20)

| Scenario | Observed |
|---|---|
| Automatic knife walk to a ground point, pointer on ground | walking samples phase 2 / path set / arrived 0: knife armed; arrived flag at 1231 ms; K1 call at the next evaluation; panel 4 → 2 at 1331 ms; order phase 2 → 0 |
| Pointer on the commando at arrival | refused "pointer not over open terrain"; cleared once the pointer reached ground |
| Explicit knife (X) walk | refused "explicit choice … not consumed"; armed until the right-click |
| Wheel to pistol during the walk (state 5), then right-click back | refused "state 5", then "player choice or right-click lock"; armed |
| Pause during the idle state | nothing while paused (no evaluation in mode 4); cleared after unpausing over ground |
| Another commando and back | nothing for the other commando; back on the Green Beret the order is fresh to the DLL → origin unknown → refused as explicit |
| Walk towards an unreachable point (from the mission start) | moved 88 units with phase 2, arrived 0 **and path handle 0** throughout; refused "stopped without arriving"; never cleared |
| Automatic stab on VIGI_COM0 (ambush) | approach phase 3 and stab phase 5 refused; phase 1 → K1 "attack completed (stab seen)" → 4 → 2, 101 ms after the end of the stab; VIGI_COM0 dead |
| State 2 | no K1 activity |

- **All 4 disarm calls were followed by the game's own 4 → 2.** No warnings.
- Refusals logged once per change (20 refusal lines over the session).
- **Path handle:** `+0x40` = 0 while the unit moves towards an unreachable point. It is not a movement indicator (D69). K1 decisions use only phase, arrived and target.
- **Mission 1 geography (harness):**
  - the ground around VIGI_COM1 is not connected to the Green Beret's side: a Goto there ends within 0.2 s, or walks towards the barrier at about y 3030–3096;
  - walking there exposed the Green Beret, and the mission was lost twice (mode 5) during probing;
  - the K1 tests therefore use the ambush corner (691,3596).
- **Not reproduced:** a knife target dying by another cause (phase 1 without a stab). Covered by unit tests only.

## F.16 Stage 4.6 runtime: knife cursor variants, pointer re-evaluation, H-1 (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`)

### F.16.1 Knife cursor: still vs animated (G.12.1)
Method:
- The DLL samples, read-only, every 2 ms:
  - the cursor record `*(0x7B3638)`;
  - the knife action's verdict `+0x170` (action found from the unit's action list, `ACCION` 37);
  - the filtered pick `0x7B7328+0x12C`;
  - the panel selection;
  - the presented record.
- Before each trial the verdict is primed to 0: X over ground, a pointer move, right-click. Otherwise a verdict of 1 left from an earlier trial hides the effect (probe pitfall).
- Scratchpad probes `s46/probe3`–`probe7`.

| Case | Build | Result (ms from the panel selection) |
|---|---|---|
| X with the pointer resting on the sentry | unmodified (`CEC_DISABLE=1`) | still `CUR_CUCHILLO` one frame after the selection; verdict 0 → 1 and `CUR_CUCHILLO_ACT` after **198, 198, 297 ms** (3 trials), without pointer movement. The source of that evaluation is Unknown (G.12.1) |
| X, then the pointer moved onto the sentry / knapsack knife then onto the sentry / leave and return | unmodified | `CUR_CUCHILLO_ACT` at once (pointer event) |
| Verdict already 1 from earlier, X on the sentry | unmodified | `CUR_CUCHILLO_ACT` at once |
| Automatic knife, pointer resting on the sentry | 4.5 | still for **1977, 1979, 1983 ms**, then `CUR_CUCHILLO_ACT` (3/3) |
| Wheel step to the pistol, pointer resting on the sentry | 4.5 | `CUR_NPISTOLA` (the pistol's "no target" variant) until the pointer moved |
| Automatic knife, pointer resting on the sentry | 4.6 (pointer re-evaluation) | `CUR_CUCHILLO_ACT` about **100 ms** (2 frames) after the selection in 5/6 trials. The 6th: the helper's pointer had left the sentry, and the knife was correctly undone (harness) |

- **First 4.6 attempt** (move sent right after `OnCommand`): `CUR_CUCHILLO_ACT` in only 2 of 3 trials. In the failing trial the verdict stayed 0: the game applied the synthetic move before *ResolveCursor* had set the knife's mask, so the pick used the arrow's mask, which does not pick soldiers.
  - The final design waits until the cursor record has changed.
- **A same-position `WM_MOUSEMOVE`** leaves the game's mouse position unchanged (read before/after: equal in every trial).

### F.16.2 H-1: cursor latency and click consistency against screen captures
Method:
- `stage44_timing.py` transition clicks (terrain → soldier and soldier → terrain, 0–200 ms after the pointer arrives) with `ffmpeg x11grab` captures of the cursor patch.
- Scratchpad `s46/h1measure.py`; latencies from the DLL's `tm:` lines (`s46/declat.py`).
- Logs: `logs/s46_h1on_measure*.txt|log`, `logs/s46_h1off_measure*`.

| Measure | H-1 off | H-1 on |
|---|---|---|
| automatic decision → new record resolved | median 49 ms (n 55, max 95) | median 10 ms (n 76, max 94) |
| record resolved → record on the display layer | median 55 ms, max 194 | **median 0 ms, max 3** |
| automatic decision → record on the display layer | median 100 ms, mean 112, max 243 | **median 11 ms, mean 26, max 94** |
| `stage46_cursor.py latency` (record → display, automatic + manual X) | see the regression (F.16.3) | see the regression |
| clicks comparable with the capture | 12 | 12 |
| executed action ≠ captured cursor | **6** (decision 42–49 ms before the click; all rated correctly by the DLL's `seen=`) | **2** (decision 8 and 14 ms before the click; both rated `boundary` by the DLL) |
| DLL `seen=` vs capture, outside the boundary | 12/12 agree | 10/10 agree |

- **Caveat:** the DLL notices a new record or a new pushed image only at its own next message, so every column includes the time to that look. That H-1 also shortens "decision → record" (median 49 → 10 ms) is **not explained** (Unknown). The decisive figures are "decision → display" and the screen captures.
- **Residual (not removable by H-1):** the screen can only change in the first frame after the decision. A click made in the few milliseconds between the decision and that frame's presentation still executes the new selection while the old shape is visible.
  - Observed twice in 12 comparable clicks: 8 and 14 ms after the decision.
  - The DLL rates exactly these clicks `boundary`.
- **Harness accident:** in the first H-1 run, a mid-sweep knife click walked the Green Beret 110 units towards the sentry and the mission was lost (mode 5) in round 3. The results of rounds 1–2 and part of round 3 were kept; the run was stopped.

### F.16.3 Regression (4.6 report §8)
- No genuine mod failure.
- Six harness failures, each investigated: K1 mode detection; the F2 aim in the top band; a late Wine pointer move at the old position; the `norefresh` assertion; an undelivered helper move; a mission lost by a mid-sweep click.
- **H-1:**
  - stays installed across mission restarts (the frame counts continue);
  - its removal is verified at a normal exit;
  - record → display 0 ms on wine-staging 11.22 and GE-Proton 11-9.
- **The unmodified game's own knife re-evaluation** after X on a resting pointer took 147–197 ms in one session and 295–397 ms in two others (Unknown source; G.12.1).

## F.17 Stage 5.1/5.2 runtime: Move order lifetime, arrival detection, decoy sequencer (exe `349fab97…0dd7`, wine-staging 11.22 and GE-Proton 11-9, private display `:73`)

### F.17.1 Goto field sampling (scratchpad `s51/s51_goto.py`, `s51_unreach.py`)
Method: the Goto fields are sampled at every drain (= between two logic steps), read-only, during plain moves.

| Case | Observed |
|---|---|
| Short walk (~70 units) | start: phase 2, arrived 0, moving 1. Path state 2 at step a−1. **Step a: arrived 1, moving 0, destination := unit position.** Step a+1: phase 0, `unit+0x33C` = 0, panel 4 → 2 |
| Adjusted destination | click (1271.0, 3467.7) → destination at the start (1257.3, 3489.4) (25.7 units) |
| Double-click run | `+0x3C` = 1; same sequence, fewer steps |
| Unreachable point (beyond the river) | path state 0, handle 0; the commando walked ~1.5 s, then flags `0x20` and finished in the same step; arrived never 1 |
| Pause (P) mid-walk | engine mode 4; `engine+0x60` frozen; the order unchanged until resumed |

### F.17.2 Observer results (`CEC_MOVE_DIAG=1`, `mod/tests/stage51_move.py observe`)
- Every successful move: arrival flag at step a, finish at a+1, **0 steps not observed**.
  - Unit 0.2–2.5 units from the destination at the flag.
  - Clicked point = accepted destination (0.0), except for the deliberately adjusted case (25.7, reported).
- Right-click: `cancelled`, flag never seen.
- Replacement click: `replaced`; the new click is a new instance on the same object, which arrives.
- Knife order: `replaced` (another order object).
- Pause: `lost`; the resumed walk is a new instance that arrives.
- Test hook `CEC_TEST_MOVE_BLIND` (200 steps hidden around the arrival): `missed` (1 step gap), never `arrived`.
- Unreachable: `failed`, flag never seen.
- Long walk (~295 units, ~125 steps): arrived, every step observed.
- Statistics of the final runs: see the Stage 5 report §8.

### F.17.3 Decoy sequencer (`CEC_SEQ_DECOY=1`, `stage51_move.py negative positive`)
- **Success:**
  - armed (panel 2, slots unchanged);
  - the click was passed on unchanged; requested = accepted (0.00);
  - bound; the decoy was held at all 71 samples during the walk;
  - arrival confirmed;
  - `OnCommand(5, 0x25)` called exactly once → `ClassAUManejaSegnuelo` phase 4 (drop);
  - within 2 steps: slot 0x25 DISPONIBLE 0, 0x26 DISPONIBLE 1, the decoy lying 22.4 units from the destination and 20.8 from the commando (the game's own drop distance, as with Q).
- A double-click run likewise ended in one call and one placement.
- **Never deployed:**
  - cancel message; right-click during the walk; a replacement click; an adjusted destination;
  - arrival inside unobserved steps; pause; another commando selected; an interface click;
  - mission restart; unreachable destination.
- Every sequence ended with a logged reason and no call.
- **Duplicate prevention:** a later Move does nothing. Arming is refused while the decoy is out (slot 0x25 DISPONIBLE 0).
- **Original Q** with the sequencer enabled but not armed: drops the decoy as before.
- **Design consequence found by the harness:** any key ends a pending sequence, including the arrow keys that scroll the camera. Conservative, and correct for a proof of concept. For Stage 5.3, camera keys may deserve to be neutral (to be decided).

## F.18 Stage 5.3/5.4 runtime: H-2, decoy cursor, terrain wheel, camera, placement (exe `349fab97…0dd7`, wine-staging 11.22 and GE-Proton 11-9, private display `:73`)

### F.18.1 Live cursor objects (scratchpad `art/live3.py`, read-only `/proc/<pid>/mem`)
- The display sprite `*(0x7B72E8)+0x38` → `+8` is the live image object of the current cursor. For `CUR_ARROW` it is `C_FLECHA.RLE`.
- Its pixel data equals the file's RLE byte for byte; its table equals the file's post-data table; its LUT (512 bytes) equals `CURSORES.WAD` offset 404. Identical on wine-staging and GE-Proton.

### F.18.2 H-2 in operation
- Start-up lines, in order:
  - `decoy cursor artwork composed: SENUELO.WAD SENUEL.RLE (73x101) + the arrow: art 20x28 at 22,4, 136 colours, 969 bytes of RLE (0–1 ms)`;
  - `H-1 installed`;
  - `H-2 installed: call rel32 at 0x636FAA fffffdb2 -> …`;
  - `contextual decoy ON`.
- At every clean quit: `H-2 removed (game window destroyed): original rel32 fffffdb2 restored and verified`, before the H-1 removal.
- Typical session: ~14 000–21 000 cursor draws, 600–1 900 with the decoy cursor, 0 refused (wine-staging and GE-Proton).
- **On-screen check** (`stage53_decoy.py wheel`; ffmpeg x11grab of `:73`, compared with the composite built from the same file by `cec_artpreview`):
  - while pending: 100 % of the composite's opaque pixels and 100 % of the decoy art found at the pointer;
  - after returning to Move: decoy art 16 % (background coincidences), arrow head 100 %.
  - Screenshots in `logs/stage53_shots/` (git-ignored).
- **Palette refusal** (`CEC_TEST_H2_BADLUT=1`): at the first substituted draw `H-2: contextual cursor disabled: the game's cursor palette differs …`; the pending decoy ended, the original arrow was drawn, and the wheel then reported `contextual cursor unavailable`.

### F.18.3 Terrain wheel and pending rules (`stage53_decoy.py wheel transitions`)
- Wheel ±1 over ground: `Move -> Decoy` 4–45 ms after the input; panel state 2, no order, slots (1,0,0), no `OnCommand`. A second notch in either direction gives `Decoy -> Move`.
- Pointer onto the sentry: `decoy: pending decoy ended, back to Move: not open ground (… target enemy-alive)`, then the automatic knife (Stage 4.3) in the same pass.
- Ended without deployment: interface (top band), a commando, key X (the knife then selected by the player, state 3), right-click, other commando, Q (the original Q then drops the decoy).
- Ground the game would redirect (the F.17 adjusted point 1271,3468): `decoy not offered: the game would move the destination here (not walkable)`.
- A click before the next evaluation after the pointer moved onto the interface was counted as `clicks refused (decoy cursor not on screen)` and passed on unchanged.

### F.18.4 Sequence with camera input (`stage53_decoy.py success`)
- SendInput Left/Right holds (300 ms) and posted Up/Down while pending and while walking: the camera moved (x 821 → 719); no ending; the decoy was deployed after the confirmed arrival.
- Edge scrolling during the walk (pointer at x = 0): the camera moved (819 → 519); deployed.
  - Pointer at x = 2 does not scroll; x = 0 and 1 do.
- Double-click (run): deployed after arrival.
- After each deployment: `decoy not offered: decoy not available (slot 0x25 DISPONIBLE 0)`; exactly one `OnCommand(5, 0x25)` per sequence.

### F.18.5 Negative cases (`stage53_decoy.py negative load`)
- Each case ended with the logged reason and no call:
  - right-click during the walk;
  - replacement click (`another click during the sequence (new order)`);
  - unobserved arrival (`missed (a logic step was not observed)`);
  - pause key (`key pressed during the sequence`);
  - unreachable (`failed`);
  - mission restart; saved game loaded during the walk.
- After the load, the wheel followed the loaded game's slots.

### F.18.6 Original decoy controls (`stage53_decoy.py original`)
- Q: drop. I: slots (0,1,0) → (0,0,1) → (0,1,0).
- Retrieval: in Move, the cursor over the lying decoy is `CUR_ARROW` (pick = `SEGNUELOUNO`). A plain click there and Q beside it leave it lying.
  - Hand (H) gives `CUR_COGER` over it; a click picks it up (slots (1,0,0)), and the wheel offers the decoy again.

### F.18.7 Placement samples (logged positions, analysis script in the scratchpad)
| Walk vector | Decoy relative to the commando | Distance | Angle vs walk |
|---|---|---|---|
| (19, 54) | (9.0, 19.0) | 21.0 | −5.9° |
| (−69, 5) | (−20.6, 3.7) | 20.9 | −5.9° |
| (−122, 7) (run) | (13.9, −15.8) | 21.0 | 134.5° |

### F.18.8 Artwork failures (sessions with `CEC_TEST_ART_FILE`)
- Missing file: `WARGAME.DIR cannot be opened`.
- Truncated (1 MB): `CURSORES.WAD not found in WARGAME.DIR`.
- One byte flipped in `C_TIERRA.RLE`: `C_TIERRA.RLE: run crosses the row end`.
- In each case: `contextual decoy OFF`, no H-2, the wheel on ground gave the knife (Stage 4.6), and Q worked.
- `CEC_DECOY_CONTEXT=0` and `CEC_CURSOR_H2=0`: the same, with their own start-up line.

## F.19 Stage 5.5 runtime: terrain sectors, the shovel, the dug-in state, move-and-bury (exe `349fab97…0dd7`, wine-staging 11.22 and GE-Proton 11-9, private display `:73`)

### F.19.1 Mission 1 terrain (read-only `/proc/<pid>/mem`; scratchpad `s55/sectors.py`, `s55/secmap.py`)
- 552 sectors; 42 of type 2 (SNOW), all with flags 0x80 (walkable). The second sector array is empty.
- The Green Beret starts at (1261,3503) on SNOW sector #1. Snow field ≈ x 1000–1350, y 3480–3640; LAND to the south (y > 3640) and the west (x < 1000); not walkable to the north (e.g. (1260,3440): LAND, flags 0x114).
- The world mouse's `+0x16C` sector equals the one the game later stores in `unit+0xE4` at the same point (checked at the dig sites: the unit stood on type 2 after each move-and-bury).
- Boundary pairs (snow side / ground side): (1190,3625)/(1190,3660), (1240,3585)/(1260,3615), (1010,3555)/(985,3555). The sector type flips between each pair, and the wheel offer flips with it (`stage55_shovel.py terrain`).

### F.19.2 Original shovel (posted F; `s55/watch.py` sampler, 25 ms)
- On snow, idle: panel 2 → 4 (armed 0x21); `ClassAUCamuflarse` phase 1 → 7 (60 steps) → 4 → 5; `unit+0x21C` 0 → 1; `unit+0x38` 0x1E → 0x0C. Cursor `CUR_ARROW`.
- On LAND: refused at once (the order ends in the same step; no phase 7 seen; panel back to 2).
- Right-click during phase 7: the game interrupts (phase 6 → 0; not dug in).
- Mission restart while dug in: the new mission starts normally (not dug in).

### F.19.3 Short moves and own-position clicks
- Moves of 14 and 22 units: the arrival flag, then the finish one step later (the normal Stage 5.1 rule).
- Clicks 6 px and 0 px from the commando pick the commando himself (target = the selected commando, not ground): no shovel offer, no order.

### F.19.4 While dug in
- Knapsack buttons: only the shovel (0x21) stays enabled (`+0x3C`); all others 0.
- F again, left-click on ground, posted X: no effect. Right-click: out at once (panel 2, no order, `+0x21C` 0, `+0x38` 0x1E).
- **5.4 DLL problem:** a wheel notch while dug in called `OnCommand(5, 7)` and the knife was selected (panel 4 → 5), although its button was disabled. The automatic selection did not act (armed-choice rule, "player-lock"). With the 5.5 guard, the wheel is ignored and logged; tested with the sentry under the pointer too.

### F.19.5 Move-and-bury (`stage55_shovel.py success negative`)
- Sequence log (example): wheel → "Move -> Shovel" (DLL only) → click passed on ("the shovel cursor was on screen") → bound to move #1 → arrival flag at step a, CONFIRMED at a+1 → revalidated → `OnCommand(5, 0x21)` once ("digging started … phase 1; panel state 4") → after ≈ 62 steps "dug in: shovel order phase 5, unit+0x21C = 1".
- Shovel cursor on screen: 100 % of the composite's opaque pixels at the pointer.
- Negative: right-click during the walk, replacement click, unobserved steps (test hook), mission restart during the walk → no call. Right-click during the dig → the game interrupts; logged as "ended without digging in", one call, no retry.

## F.20 Stage 5.6 runtime: bodies, the Hand, carrying and dropping (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`; probe `mod/tests/probe56.py`, suite `mod/tests/stage56_body.py`)

### F.20.1 The body (Mission 1, after the knife ambush on VIGI_COM0)
- At mission start the body list (`engine+0x14C8`) is empty. After the stab it holds exactly the victim: the same element as in the all-elements list.
- VIGI_COM0's body:
  - flags 0x9020 (FL_MUERTO);
  - `+0x38` 0x10 (VISIBLES);
  - `+0x134` 0, `+0x138` 0, `+0x238` 0;
  - rectangle 27×32 (standing: 24×43).
- The Green Beret: `+0x304` = 0xA9 (bit 0x20: can carry), `+0x308` = 0x84, `+0x130` = his container id (changes per mission start).

### F.20.2 Original hover cursors
- Move (state 2) over the body: CUR_ARROW. The 5.5 DLL classified it `enemy-dead` and did nothing.
- H → state 3, item 0xF:
  - over the body: CUR_COGER (mask 0x20);
  - over ground: CUR_NCOGER.
- The commando standing over the body: the pick is the commando (`selected-commando`), so no Hand target at those points.

### F.20.3 Original pickup (H, then a click on the body)
- The click is an "act on point". State 4, armed 0xF; `ClassAUCoger` phase 3; valid 1; body `+0x17C` = the body.
- He walks to the body (about 48 units/s, the native approach), then phase 5.
- Then the order becomes `ClassAUGarfio`:
  - phase 2 (lifting; panel briefly in state 2);
  - phase 3 (carrying; panel state 4 with armed type 0: the armed slot is the embedded carry slot `+0xE58`, action 0x37).
- The body: `+0x134` = the commando's `+0x130`; `+0x38` = 0 (out of VISIBLES); its position follows the commando.

### F.20.4 Original drop: right-click while carrying
- Immediate: the body lands beside the commando, about 20.5–21 units away (radius sum + 1).
- The body's `+0x38` returns to 0x10 and `+0x134` to 0; the panel goes to state 2 with no order.
- No other drop control was found statically (G.16.4). Not tested at runtime: H while carrying, and a hit while carrying (`MSGA_IMPACTO` → drop, static only).

### F.20.5 While carrying
- Knapsack buttons: all stay enabled (0xF, 0x25, 0x1, 0x7, 0x21 = 1), unlike when dug in. Cursor CUR_ARROW.
- A ground click walks with the body: same carry order (phase 3), about 32 units/s, ≈ 2/3 of the normal walking speed.
- X while carrying: state 5, knife selected over the carry slot. A ground click then starts the knife order, which replaces the carry order: **the body is dropped** (original).
- **5.5 DLL problem (since 4.3):** hovering the living VIGI_COM1 while carrying made the context select the knife automatically ("context: enemy-alive VIGI_COM1 -> select CUCHILLO (OnCommand) state=4->5 … order=ClassAUGarfio"). The next click would have dropped the body and attacked, where the original click walks with the body. Fixed by the carrying guard (D114): with the 5.6 DLL the same hover logs "nothing to do: carrying-a-body" and the body stays carried.

### F.20.6 Friendly bodies
- When the Green Beret was killed (a harness walk into view), his own body (vtable of the allied class, flags 0x9040) entered the body list.
- So the list is not limited to enemies. The DLL offers the Hand only for enemy soldiers' bodies (kind 1).

### F.20.7 The 5.6 DLL in play
- Manual probe run (DLL `e8b8370b…`):
  - hover the body → "hand: … Hand offered", `select HAND (OnCommand) state=2->3`, game cursor CUR_COGER;
  - ground → Deselect 3→2;
  - back → Hand;
  - click → ClassAUCoger walk → ClassAUGarfio phase 3, "carry: PICKED UP";
  - living enemy while carrying → "carrying-a-body";
  - right-click → "carry order ended … 21.0 from the commando, in VISIBLES 1".
- First attempt: `select HAND … NOT applied: item 0xf not available`. This was the DLL's own select wrapper, which accepted only wheel items; fixed by also accepting the list's body default.
- Suite `stage56_body.py` (DLL `15a64c04…`): 38/38 on wine-staging and on GE-Proton 11-9; `hand_off` 7/7. The stab group needs the pointer on the body within the ≈ 0.8 s stab animation; with the Wine helper (≈ 1 s per pointer move) the earlier runs missed it, and K1 then cleared the knife over ground (the Hand came from Move instead). With direct X pointer moves on the private display (`xwarp.py`, 16–51 ms) the transition "Hand over the finished knife, 4 → 5, same knife order object" was observed in every run.
- Edge grid (≈ 110 points around the body): the DLL's Hand offers matched the game's own Hand verdict (`CUR_COGER` vs `CUR_NCOGER`) at every point.

### F.20.8 Carrying refinement: the wheel while carrying (DLL `7fbecb78…`, 2026-12-20)
- With D116, wheel steps while carrying (stationary, walking, rapid SendInput bursts; over ground, snow, a living enemy, the carried body; over the player's own knapsack knife) select nothing: the log shows `ignored - carrying a body`, and the panel, selection and carry order are unchanged. 57/57 on wine-staging and GE-Proton.
- After a right-click drop the log showed the commando's order still `ClassAUGarfio` for a moment, then gone. The carry has ended when the phase is 0, not when the order object disappears (`cec_carry_active`).
- **Refused drop not reproduced:**
  - Sector survey of the Mission 1 start screen through the game's own pointer sector (world mouse `+0x16C`; 3975 points at 8 px, then the notch at 2 px): open ground `LAND 0x80`, snow `SNOW 0x80`, the forest `LAND 0x114` (NOTRANSITABLE) as one block.
  - The only enclosed spot, the forest notch (map ≈ 1196,2210), is open to the south. A right-click there (3 units from its top) dropped the body 21.0 units away. Static evidence for the refused case: G.16.4.


## F.21 Stage 5.7 runtime: knapsacks, targeted weapons, the decoy (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`; probe `mod/tests/probe57.py`, suite `mod/tests/stage57_batch.py`)

### F.21.1 Mission 1 knapsacks
- Read from slot `+0x20` type, `+0x2C` disponible, `+0x48` action, plus the knapsack button `+0x3C`.
- Selection keys: 1 Green Beret, 3 Marine, 5 Driver. Keys 2, 4 and 6 leave the selection unchanged (those commandos are absent).

| Commando (token) | unit +0x304 / +0x308 | Items (action) |
|---|---|---|
| Green Beret `COMANDO` | 0xA9 / 0x84 | pistol 0x01 (0x28), knife 0x07 (0x25), Hand 0x0F (0x2D), decoy 0x25 / on-off 0x26, 0x27 (0x33), shovel 0x21 (0x35), movement 0x46/0x47 (0x3B, no button) |
| Marine `LANCHERO` | 0x0D / 0x02 | knife (0x25), pistol (0x28), raft 0x03 (0x32, unavailable), Hand, diving suit 0x0E (0x24, unavailable), harpoon 0x48 (0x28) |
| Driver `CONDUC` | 0x1B / 0x00 | pistol (0x28), Hand, medkit 0x45 (0x39), SMG 0x20 (0x28) |

- **Shared mechanisms:** the pistol, SMG and harpoon share action 0x28; the knife is 0x25 for both commandos who carry it.
- **Native cursors**, sentry out of range, original hot keys:
  - knife: `CUR_CUCHILLO_ACT` (over the soldier) / `CUR_CUCHILLO`;
  - pistol: `CUR_NPISTOLA`;
  - SMG and harpoon: `CUR_NPTOMIRA`.

### F.21.2 The decoy
- After Q: element `SEGNUELOUNO`, kind 1, flags 0x101, `+0x238 = 4`, `+0x38 = 0x1A` (off). Knapsack: decoy 0x25 unavailable (button 0); 0x26 available (button 1).
- The original H over it gives `CUR_COGER`.
- I → `+0x38` 0x1E (bit 4 set: on); buttons 0x26 off, 0x27 on. I again → 0x1A; buttons swap back.
- Before 5.7, hovering it in Move gave the target class `decoy`, "nothing to do: no-default".
- **Retrieval** (Hand + click, original): the decoy returns to the knapsack (0x25 available; 0x26/0x27 unavailable). The element stays in the element list, held: `+0x134` = the commando's container and `+0x38 = 0` (in no list). The CEC rule's "not held" and VISIBLES conditions exclude it.


## F.22 Stage 6.1 runtime: missions by password, all knapsacks, ground-deployed equipment (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`; `mod/tests/ingame_session.py --mission N`, suite `mod/tests/stage61_batch.py`)

### F.22.1 Missions by password
- Codes from `mission_codes.py` typed into NEW GAME → PASSWORD (posted characters, then RET): DQIG1 → mission 3 (`MAPA0003`), QN9GN → mission 4 (`MAPA0002`), `IA8HV`/codes for 5–20 likewise. Mode 1 → 0x12 (loading/briefing) → 0. Session start (videos, menu, password, briefing skip) about 50 s.
- The menu ignores the first click after a transition; the helper repeats the PASSWORD click until the buffer `0x7AF550` holds the code.

### F.22.2 Knapsacks (slot type, DISPONIBLE, action `+0x48`, BEMPIEZAACTIVA `+0x74`, PARAM `+0x50`)
| Commando (token) | unit +0x304 / +0x308 | Items (action, PARAM) |
|---|---|---|
| Sniper `FRANCOT` (m4) | 0x809 / 0x20 | pistol (0x28 `PISTOLA`), sniper rifle `MIRILLA` 0x0C (0x28), Hand |
| Sapper `ARTIFIC` (m4) | 0x4209 / 0x149 | pistol, grenade 0x06 (0x28), Hand, trap 0x05 (0x34, BEMP 1, `SUELTA`), time bomb 0x49 (0x31, BEMP 1, `SUELTA`, unavailable) |
| Sapper `ARTIFIC` (m3) | 0x4009 / 0x141 | pistol, time bomb (unavailable), wire cutters 0x22 (0x36), Hand, trap |
| Spy `ESPIA` (m3) | 0x69 / 0x00 | syringe 0x23 (0x26 `LETAL`), pistol, Hand, insignia 0x24 (0x38, unavailable), uniform 0x1E (0x3C, unavailable), medkit 0x45 (0x39) |
| Driver `CONDUC` (m4) | 0x41B / 0x10 | pistol, SMG (unavailable in m4), Hand, medkit |
| Green Beret, Marine | as F.21.1 | (also the decoy on/off PARAMs `ACTIVA`/`DESACTIVA`) |

- Native targeting cursors with the item selected over a soldier: sniper rifle `CUR_MIRA`, grenade `CUR_NGRANADA` (pistol `CUR_NPISTOLA`, harpoon `CUR_NPTOMIRA`, knife `CUR_CUCHILLO_ACT`, as F.21.1).
- Original J with the Sapper (m3): trap action `0x6DD78C`, panel 4, trap element `CEPO` from held (`+0x38` 0) to placed (`+0x38` 0xE) about 20 units beside him within 0.75 s; trap slot DISPONIBLE 1 → 0.

### F.22.3 Contextual ground equipment (6.1 build)
- Mission 4, Sapper: over open ground the wheel gives Move → Trap → Move (time bomb unavailable, no remote bomb); hovering and scrolling leave knapsack, panel and order unchanged. Click → original Move (move #1, destination = clicked point) → arrival CONFIRMED (step 14107) → `OnCommand(5, 0x05)` once: trap order phase 2, panel 4 → put-down phases 5–6 seen → finished (step 14123): "trap placed"; slot 1 → 0.
- Mission 6, Sapper (trap + remote bomb held): the wheel gives Move → Trap → Remote bomb → Move. Trap as above ("trap placed", step 5691). Remote bomb: original Move, arrival CONFIRMED 0.9 from the destination → `OnCommand(5, 0x04)` once: bomb order phase 4, panel 4 → phases 4–5 → finished: "remote bomb placed" (step 6730); the slot stays available (more bombs held). Nothing detonated (the `ACTIVA` path is never called).
- Mission 3, Sapper: at one destination on snow the game set the Goto's arrival flag with the commando 10.0 units short (unit 2519.7,151.6, destination 2528.0,157.1; reproducible from the same start). The sequencer's tolerance (8 units, D84) ended the sequence: nothing called, trap kept. Other arrivals in 6.1: 0.9 units. Interpretation (Hypothesis): the game stops short when the exact point cannot be reached (obstacle at the destination); the conservative rule then refuses, as designed.
- Targeted weapons, all commandos, missions 3 and 4 (`stage61_batch.py weapons`): over a stationary soldier the default is selected at once; the wheel cycles the commando's available list both ways; nothing executes. Spy syringe cursor `CUR_JERINGALETAL_ACT`. A walking patrol under a resting pointer is picked only when the game refreshes its pick (F.10): the suite uses stationary soldiers.

## F.23 Stage 6.2 runtime (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`; DLL `0.6.2-stage6.2-test1` `687e1052`; suite `mod/tests/stage62_batch.py`)
- **Art (G.19.1):** composed at start-up in every session: decoy 12×16, shovel 16×16, trap 14×16, remote bomb 6×16, time bomb 16×16 (crop of the timer end, D131), all bottom-aligned with a 2 px gap.
  - On-screen check (x11grab, composite from `cec_artpreview`): trap, remote bomb and time bomb cursors match 100 % of their opaque pixels at the pointer (missions 2, 3, 6).
  - Comparison sheet (local, game art): `logs/stage62_cursor_sheet.png`.
- **Arrival (G.19.2), arrival flag vs the accepted destination:**
  - Mission 2, time bomb: 8.03 units, follower goal = destination → CONFIRMED by the native radius, placed.
  - Mission 2, trap: 11.77 units, goal = destination. The 10-unit build refused it; this led to the 1.2 × `unit+0x54` term. `unit+0x54` = 10.0 for all commandos seen. That trap case is covered offline; it was not re-run in-game.
  - **Mission 3, trap at the 6.1 spot** (refused in F.22): 10.64 units, goal = destination → CONFIRMED, placed.
  - Mission 6: 0.88 and 0.96 units (normal).
- **Hand on objects (G.19.3):**
  - Placed traps and bombs have `+0x38 = 0xE` (never in VISIBLES), `+0x228 = 0x11`. The first build required VISIBLES and offered nothing; the rule now ignores VISIBLES for objects.
  - Green Beret (+0x308 0x84) over a trap or bomb: no Hand.
  - Sapper (0x141): Hand selected at once (`CUR_COGER`); the wheel is ignored ("the only action here is HAND").
  - Click = the original pickup: the trap returns to the knapsack; the bomb `+0x134` = the Sapper (missions 3 and 6).
- **First aid (G.19.4):**
  - Missions 4 and 6, every commando over the nearest friend: hovering never selects first aid. The wheel is ignored with the reason ("no usable first aid kit" or "not wounded"; Driver, Sniper with a kit, patients at full health).
  - A wounded patient was not available without a state write: the selection path is covered offline only.
- **Grenade (mission 4, Sapper):** ground hover = Move. Cycle Move → Trap (pending) → Grenade = OnCommand (state 3, no order, the game's own `CUR_GRANADA`). Next step → Move (Deselect). Wheel down from Move → Grenade. Knapsack unchanged (nothing thrown).
- **Weapons (mission 3):** Green Beret, Marine, Sapper, Spy as in F.22. The Spy's insignia is not in his cycle while its button is disabled (not disguised).
- **Correction run (DLL `0.6.2-stage6.2-test1` `94c947ec`, user report: first aid unavailable, weapon cycling over himself):**
  - Cause 1: the DLL's own guard `cec_int_select` allowed only the targeted-weapon lists, so `OnCommand(5, 0x45)` was never called; the log wrongly said "NOT applied by the game". Cause 2: the selected commando (`CEC_TGT_SELECTED_COMMANDO`) fell through to the weapon wheel.
  - Wounding through normal play (mission 6): the commando walks toward the soldier `BAP2_INICIO` until he is shot once (−30), then runs back. Grenades are no option: one landing 110 units from the Driver killed him outright (mission 4).
  - Friend: Green Beret 110/200, Sniper medic. Hover never selects first aid; the wheel selects it (state 3, no order) with `CUR_BOTIQUIN` without moving the mouse (D75 re-evaluation added to the 6.2 wheel path; before: `CUR_NBOTIQUIN` until a pointer move); next step back, previous step first aid again; the original click heals (110 → 114 … rising). 9/9.
  - Self: Sniper 10/100 over himself: the wheel selects first aid, `CUR_BOTIQUIN`; his click on himself heals 10 → 44. 7/7.
  - Self-hover, healthy: all six commandos (mission 4: five; mission 3: Spy and three others), wheel ±1 ×5 never changes the selection. Friend refusal paths again pass (mission 4).
  - Grenade: the wheel selection over open ground, then the original click starts `ClassAUDisparar` (thrown 240 units away, nobody hurt).
- **Zodiac:** the original T at the Marine's start position in mission 4 deploys nothing (no water there); the fold is untested in-game.

## F.24 Stage 6.3 runtime (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`; DLL `0.6.3-stage6.3-test1` `2c40c9df`; suite `mod/tests/stage63_batch.py`, scenarios `mod/tests/scenarios.py`)
- **Saves:** SendInput Ctrl+S (`cec_sendkey S:S`) writes `QLOAD.SAV`; SendInput Ctrl+L restores (Green Beret moved 61 units, back to the saved spot). The 5.6 note "cannot be automated" came from looking in the wrong folder: the test prefix linked My Documents to `$HOME/Documents`, so test saves (since 2026-12-16) went to `~/Documents/Pyro Studios/Commandos`. The prefix's Documents is now a local directory (the old folder was copied, not removed). The Heroic prefix keeps its own saves (unaffected).
- Scenarios kept (`game/saves/`, git-ignored, byte-identical quick saves): `m6_start`, `m12_start` (Spy disguised), `m13_start` (Marine with Zodiac, water), `m13_boat` (Zodiac deployed). Loading `m13_start` from a running mission 13 restored it. A saved wounded commando (mission 6) was not reusable: the save includes the alerted soldier, who shoots again within seconds (deleted).
- **Zodiac (mission 13):** T at the start ledge: nothing (no water in reach); from shallow water (sector type 1, world 1860,3626) T deploys the boat beside him. Marine over the boat: nothing selected, `CUR_USAR` (D140); wheel → Hand (`CUR_COGER`), next step back to `CUR_USAR`; Hand + click folds (boat `+0x134` = his container); Green Beret over the boat: `CUR_USAR`, the wheel is ignored; the original click boards (Marine `+0x138` set). 13/13.
- **Barrel (mission 13, Green Beret):** `+0x238 = 0x80`, `+0x23C = 0x80` (native use for him): `CUR_USAR` default, wheel → Hand, the click starts the original `ClassAUCoger`; the walk stalls at 1809,3441 (barrel on the quay, unreachable from the ledge): pickup completion not validated.
- **Insignia (mission 12, disguised Spy):** button enabled; over a patrol soldier the wheel cycles syringe → pistol → insignia; the original click: phases 3 → 4 (talking), panel state 4, still talking 3 s later. 6/6. The cursor read just after the wheel step was `CUR_NINSIGNIA` (the patrol moved off the resting pointer; Unknown whether stale).
- **Masks:** traps and bombs `+0x23C = 0` (6.2 auto-Hand unchanged; mission 6 deploy + pickup regression 16/16).

## F.25 Stage 6.4 runtime (exe `349fab97…0dd7`, wine-staging 11.22, private display `:73`; DLL `0.6.4-stage6.4-test1` `06d80c34`; suite `mod/tests/stage64_batch.py`)
- **Native selection during a Move:** E3 OnCommand(pistol) on the Green Beret while walking changes the panel 4 → 5 (pistol over the armed Goto slot). The same Goto order keeps moving; on arrival the panel goes 5 → 3 with the pistol selected.
- **Alt alone:** SendInput Left Alt down, then up: logic steps keep advancing (46 in 1.3 s), no system-menu stall.
- **Combat Modifier, defaults and wheel** (Left Alt; mission 13: Green Beret, Sniper, Marine, Sapper, Driver; mission 6; mission 12 Spy):
  - The press gives the default: pistol; rifle `MIRILLA`; pistol; pistol; and for the Driver the pistol, because his SMG is not in his mission 13 knapsack (skipped as unavailable).
  - The wheel visits every usable combat weapon and wraps. The choice survives pointer moves across contexts. Release over ground → Move.
  - Mission 12's start (Green Beret and Sniper in `ClassAUBeAtHome`, unit flags 0x10, buttons disabled): nothing prepared.
- **During a Move:** the press gives pistol 4→5, the same Move goes on; release → Deselect 5→4, the same Move.
- **Restricted states:**
  - Accepted trap deployment: nothing prepared during the walk; the trap went down, then the pistol (still held).
  - Pending trap: replaced by the pistol.
  - Insignia conversation: nothing changed, still talking after the release.
- **Commando switch while held:** the new commando's default after the panel settles ("waiting: panel unit is not the selected commando", then the press).
- **Focus loss:** ends Combat Mode, with no re-entry.
- **Cursor over a soldier while held:**
  - Left Alt: `CUR_CAMARA`, the game's tracking mode (G.21.1).
  - Caps Lock: the pistol's own `CUR_NPISTOLA` (out of range there).
  - Release → the knife (contextual default).
- **Harness limit:** a SendInput-held modifier is released by Wine when the pointer is warped, on SendInput arrow keys or on a focus change (modifier resync from the X state). Held-key tests use posted pointer moves. Real keys are not affected (Hypothesis; manual check).
- **Contextual Zodiac (mission 13):**
  - Shallow water (1860,3626): Move → Zodiac offered (cursor shown). Rock or unwalkable points: not offered.
  - On the start ledge the first rule (water within 41 units) offered it, the game refused (voice 3, boat still held) and the DLL detected the refusal without retrying. With the line and outline samples added, the ledge is no longer offered.
  - Water click: the original Move, confirmed arrival, revalidated from his position (water in 9 of 32 directions), one OnCommand(5, 3), boat `+0x134` → 0 at (1885,3659). Hovering the boat afterwards: `CUR_USAR` (D140).
- **Results:**
  - Stage 6.4: mission 13 34/34 (Alt) and 26/27 (Caps Lock; the failure was the test expecting `CUR_PISTOLA` where the game showed `CUR_NPISTOLA`; check corrected); mission 6 18/18; mission 12 combat 8/8 and talk 9/9 (fresh mission; test fixes noted in the report).
  - Regression: 6.3 boat/barrel 13/13, 6.2 deploy/pickup 16/16 (fresh mission).

## F.26 Stage 6.4 extension: Space, group selection, Group Combat Mode (DLL `0.6.4-stage6.4-test2`, wine-staging, `:73`)
- **Space as the modifier (mission 13):** single-commando suite 31/31.
  - A simulated held key's auto-repeat (75 WM_KEYDOWNs with bit 30, every 33 ms) did not disturb it: the press was applied in the same message pass, the wheel 38 ms after its input during the repeats, there was one ON line, and the game mode was unchanged. The harness's own wall-clock times include the helper's start-up.
- **Group selection, both native ways:**
  - right-drag box (mission 13, all five commandos);
  - Ctrl+click on the portraits (mission 1, far apart; mission 12, including the prisoner `PRESO`).
  - Result: current panel = `ClassSubInterfaceMultiple` (`MULTIPLE`), `engine+0x64 = −1`, `ctl+0x2FC` = number selected.
- **Group pistol command:**
  - Press: group mode 0→2 and every member 2→3 with the pistol. Mission 1: the Driver's SMG through `0x5E6D40` (`METRALLETA`).
  - During an ordinary group move: mode 1→2, walking members 4→5 with the same Goto still moving; members that arrived meanwhile 5→3.
  - Release: Deselect 3→2 and 5→4 (the move went on); the reset gives mode 0; the cursor is back to the arrow about 0.2 s after release (the group's own hover).
  - Group mode is 1 after a formation move (`0x5E40F0` sets 0→1). Every read compares with 2 (or with 0 only to set 1), so the reset to 0 is behaviourally equivalent.
- **No cycling:** the wheel changes nothing while grouped.
- **Group cursor while held:** `CUR_NPISTOLA` over ground and over out-of-range or blocked soldiers. The group verdict is the AND of the members' "not possible" verdicts, so `CUR_PISTOLA` means that at least one member can fire.
- **Group attack dispatch:** the player's click on a soldier while held gave **every** member the game's shoot order (`ClassAUDisparar`):
  - mission 13: 5 of 5, soldier at 298–348 units;
  - mission 6: 2 of 2, at about 200 units.
  - No shot was fired in either case: the native verdict was `CUR_NPISTOLA` (out of range, or line of sight). In mission 6 the walk into range got the group spotted (mission lost). **An actual group shot is not validated automatically (manual check).**
- **After the attack:** the members stay armed (state 4, pistol) and the game's group pistol mode stays.
- **Unavailable members (mission 12):** the Green Beret and the Sniper are in their native start state (flags 0x10, state 4), and the prisoner too, so nothing was prepared for the group and the release changed nothing.
- **Results:**
  - mission 13 group 12/13 (attack without a shot);
  - mission 1 portrait group 5/5;
  - mission 12 block 5/5;
  - mission 6 attack: dispatch PASS, shot not reached;
  - offline 549/549, 15/15.

## F.27 Stage 6.5 integrated validation (DLL `0.6.5-stage6.5-test1` `13893db0`; wine-staging 11.22 and GE-Proton 11-9, `:73`; suites as in `docs/stage6_5_validation.md`, gap suite `mod/tests/stage65_gaps.py`)
- Full regression on both runners: no mod regression; harness failures and outdated expectations (D136/D138/D148) classified in the report.
- **Mission scan (all 20 missions, read-only):**
  - Commando Hand bits `+0x308`: Green Beret 0x84, Marine 0x2 (0 where he has no Zodiac), Sapper 0x141/0x149, Sniper 0x20 (mission 4), Driver 0x10 (missions 4, 7).
  - Use bits `+0x304`: Green Beret 0xA9, Spy 0x69, Sapper 0x4009.
  - Barrels (`+0x238 = 0x80`, `+0x23C = 0x80`) in most missions; nearest to a commando: mission 8 `BARRIL_CAMION_1`, 298 units.
  - Ammunition only in mission 4 (`METRALLETA` 0x10 / `+0x23C` 0x400; `BALASFRANCOTIRADOR` 0x20 / 0x800), about 5000 units away.
  - A uniform element `UNIFORME` (vtable 0x6F0EC4, `+0x23C = 0x40`) in mission 5, 896 units from the Spy.
  - No commando starts wounded. No Marine starts with a usable diving suit.
- **Zodiac from land:** mission 13 point (1887,3574), sector LAND. The DLL offered the Zodiac, the game deployed it at (1877,3610) after the confirmed arrival.
- **Boarding by other commandos:** Green Beret and Driver get the game's `CUR_USAR`, and the original click boards (`+0x138` set).
- **Quick loads across missions in one session (m13 → m6 → m12 → m13):** the DLL re-reads every pointer. Combat Mode, the context and the wheel work after each load. A load while the key is held ends Combat Mode ("gameplay left") without a later press.
- **Combat Modifier restrictions:** each refused with its reason:
  - knife order phase 2;
  - shovel phase 7 (digging) and dug in;
  - carrying (body from the 5.6 ambush).
- **Group fixes (D153):**
  - portrait switch while held: the other members deselected (3→2), his own default selected;
  - pause (mode 4) while held, release, resume: group mode 2 and pistols during the pause, then 0 and nothing selected once play resumed ("deferred release").
- **Barrel and uniform:** the original orders (`ClassAUCoger`, `ClassAUUsar`) started from the DLL's state (Hand by the wheel; native use). Both commandos were spotted on the long walk (mode 5) before pickup.

## F.28 Stage 7 camera panning (DLL `0.7.0-stage7-test1` `7cd4495b`; wine-staging 11.22 and GE-Proton 11-9, `:73`; suite `mod/tests/stage7_pan.py`, report `docs/stage7_camera_panning.md`)
- **World view and camera (G.23.1):** engine 0x191ECC8 → world view 0x1985D88 (`ClassVisorComandos`), equal to the render manager's current view while the pointer is over the world view. **Over the top band the current view is not the world view** at the DLL's timer (observed: the press over the portraits read `current 0`), although an asynchronous read from outside can still see the world view.
- **Setter `0x61D4D0`:** called from the game thread with float positions, it moves the camera exactly by the requested amount (1:1 at scale 1.0). The game's own clamp holds it at (0, 0) and (842.5, 2013.5) in mission 1 (= the arrow keys' bound). No momentum; quick save and quick load unaffected (the load restores the saved camera).
- **Native Ctrl+left-click on open ground** (Green Beret, state 2): an ordinary Move (`ClassAUGoto`), held-key mask 0x30.
- **Native Ctrl chords:** with Ctrl held, P does not pause and Esc does not open the menu; Ctrl+S quick-saves, Ctrl+L quick-loads.
- **Raw input under Wine:** relative `WM_INPUT` from XTest motion on both runners; `ClipCursor` to 1×1 holds the X pointer (re-centred 0 times).
- **Wine and the DLL's own `SetCursorPos`:** no `WM_MOUSEMOVE` reaches the game, so its pointer (and edge scroll at x = 0) stayed as before the warp. One `WM_MOUSEMOVE` through the original window procedure corrects it.
- **Harness:** after `cec_sendkey F:` (a topmost helper popup takes and returns the foreground), real X motion still produces raw input but no mouse moves for the game, also without the DLL panning. Posted moves still work.
- **Edge scroll momentum:** about 6 units after the pointer leaves the edge band (G.23.2).
- **Refinements (DLL `0.7.0-stage7-test2`):**
  - Clicks held back while panning, verified on both runners: left, right and double clicks give no order and change no selection; a press spanning the release has its release held back too; the next ordinary click is the game's own; focus loss with a held-back press is safe.
  - Move-camera cursor through H-2: 100% of its opaque pixels centred at pointer − (16, 17) with the arrow, the pistol (`CUR_NPISTOLA`, hotspot 0,11) and a pending decoy cursor.
    - No flicker (captures 120 ms apart), and no trail after a release with or without camera motion: the footprint was identical to before the press.
    - The top band was untouched (clipped at y 47). The previous cursor returned.
  - Harness: after `cec_sendkey F:` real X **button** events no longer reach the game either (as for motion); posted clicks do.
- **Cursor correction (DLL `0.7.0-stage7-test3`, D159):**
  - Posted pointer moves while panning run the game's mouse-move redraw: 16–24 redraws per hold, logged in the OFF line.
  - Every redraw drew the move-camera cursor inside the game's rectangle, for the Move arrow, the pistol, the knife and a pending decoy. None fell back to the current image.
  - Captures showed the move-camera cursor 100%; the current image's pixels outside it ≤ 6% (background noise). Each cursor, selection and pending action returned after the release.
  - The flash itself is not visible in `:73` captures, because the next frame overdraws it within one frame. The counter is the deterministic check.
