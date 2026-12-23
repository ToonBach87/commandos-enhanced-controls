# Investigation G (Stage 4.2): frame order, click path, selection, cursor, picks, visibility, walkability

Exe SHA-256 `349fab97…0dd7`. Static analysis on 2026-12-17 (Ghidra dump `analysis/dumps/all.c`, `tools/scripts/re.py`, `disasm.py`, `dwords.py`, `vtfind.py`), with runtime confirmation where stated (see `F_runtime_validation.md` §F.11). Conventions: see [README.md](README.md).
- Names in *italics* or marked *analyst* are analyst-assigned.
- `Class*`, `MSG*`, `CUR_*`, `FL_*` and the list names in §G.6 are the game's own strings.
- Decompiler output is not source code.

## G.1 One game frame (Strongly supported static; runtime-consistent, see F.11)

`ClassEngineJuego` vtable `0x6F3828` slot +0x14 = `FUN_0059bf40` (*analyst: EngineTick*). It runs once per main-loop iteration:

1. `FUN_0062eb10` → `FUN_0062b880`: drains the Win32 queue with `PeekMessage`/`TranslateMessage`/`DispatchMessage`.
   - The window procedure (and therefore our subclass and our `WM_TIMER`) runs **here**.
   - Key and mouse messages are only translated into the game's own input queue `*(0x7B72DC)` here. Nothing is applied yet.
2. In gameplay mode (engine `+0x108 == 0`): `FUN_0059bad0(1)` (*analyst: GameFrame*).
   - `engine+0x34 += 1` first. This is the "20 Hz clock" of F.8: it is a per-frame counter incremented **after** the Win32 drain and **before** input is applied. That explains why F.8 saw it change between a key's arrival and its application.
   - World and logic: vtbl +0xC `FUN_005926a0` (element manager), vtbl +0x18 `FUN_005977f0` (per-element +0x20 updates), `FUN_00629a50`, optional subsystems, `FUN_0062e520`.
   - **`InterfaceCtl` update `FUN_005ebf00`** (if `engine+0x1428`), which:
     - animates the current cursor record (`FUN_005ec3a0`);
     - runs `FUN_005ebdd0` → ***ResolveCursor* `FUN_005eb270`** → ***SetGameCursor* `FUN_00603ae0`**, which writes the current cursor record `0x7B3638` and the cursor's target mask `engine+0x78`;
     - stores the selected commando id `engine+0x64`.
   - vtbl +0x1C `FUN_00592670`.
   - Render (`FUN_0063a380`, vtbl +0x10 `FUN_00596dd0` → `FUN_0063a580`).
   - **Then *PumpInput*** (`FUN_00593ce0` → `FUN_0062bba0`). It drains the game's input queue and dispatches every event **synchronously** through `MessageBus::Send` `FUN_00616480`, which calls the receiver's slot 0 directly.
     - Keys reach `ClassVentanaEngine` `0x602320` → item hot keys → `OnCommand` (C.1).
     - Mouse events reach the world view → `FUN_0061cd80` → `FUN_0061c610` (picks + virtual message) → engine `0x594d10` → `InterfaceCtl`.
   - `FUN_006164c0(1)` (deferred bus messages), `FUN_0059b110`.
3. `FUN_0062eba0`: `*(0x7B72E8)->vtbl[+0x10]` at the end of every tick (*Hypothesis:* frame pacing).

Paused (`engine+0x84 != 0`): `FUN_0059bad0` pumps input directly (`0x59bb0c`) and skips the frame body.

**Consequences:**
- The cursor drawn in frame N reflects the panel state **before** frame N's input. A selection changed by input in frame N is first drawn in frame N+1, about one frame (50 ms) later. This is what the user's manual log shows (4.1 §15).
- A click applied in frame N is picked with the mask `engine+0x78` resolved at the start of frame N's interface update. If a selection key was applied earlier **in the same pump**, the click executes the new selection with a target filtered by the **previous** cursor's mask. Runtime Confirmed (F.11).
- Our proxy gets no in-frame callback: the only winmm import is `timeGetTime`, used once in the `ClassDxWin` constructor `FUN_006409e0`. The DLL runs only in step 1 (Win32 drain) and on its own worker thread.

## G.2 Click → order (Strongly supported static; runtime Confirmed for the knife)

1. `FUN_0061c610` builds the click message from the **filtered** pick (engine slot +0x24, cursor mask):
   - `MSG_BOTON1VIRTUAL` (0x2D) if the pick is −1;
   - `MSG_BOTON1SELECCION` (0x34) with the element otherwise.
   - Double click: 0x2F / 0x36. Right button: 0x2E / 0x35.
2. Engine `0x594d10`: 0x2D needs `engine+0x34 > 5`, then `FUN_00593f50`; 0x34 goes to `FUN_00593f20`. Both call ***OnLeftClick* `FUN_005eb880`** (`InterfaceCtl`):
   - with a pending click mode (eye/camera), that mode handles the click;
   - with no element → `MSGA_ACTUASOBREPUNTO`;
   - an ally element whose panel slot +0x54 says so → switches the selected commando (`FUN_005e70a0`);
   - otherwise → `MSGA_ACTUASOBREELEMENTO`;
   - the message is sent to the current panel through `FUN_005e6bc0`.
3. ***OnWorldMessage* `FUN_005e0570`** (`ClassSubInterfaceAliado`). It never reads the cursor:

   | Panel state | What happens |
   |---|---|
   | 2 | `FUN_005de440`: cancels the current action (`+0x28` CanInterrupt, then `+0x34` Cancel) and arms Goto 0x23 in the embedded slot |
   | 3 / 5 | ***ArmSelected* `FUN_005de2b0`**. In state 5 it first calls the running action's CanInterrupt (`+0x28`) and **Cancel (`+0x34`)**, then `SetActiveUserAction(slot.ACCION)` → state 4. This is the original "explicit click replaces the order" rule |
   | 4 | if the armed slot is the embedded Goto slot or type 0x29: re-arm as in state 2 |

   Finally the click message goes to the unit's active action: `*(panel+0xF80)+0x14 → vtbl[+0x10](msg, pick, flags)`.
4. What each action does with the message:
   - **Knife** `AuAcuchillar` slot 4 `FUN_0041f180`:
     - element → draws the weapon (`MSGA_ARMA_DESENFUNDADA`) and goes for the element: `vtbl+0x64`, state `+0x160 = 3`, target `+0x174`;
     - point → walks there armed: `vtbl+0x60`, which is the Goto routine `FUN_0041e7d0`; state 2, no target.
   - **Pistol** `AuDisparar` slot 4 `FUN_00427800`: element **and** point both go to `FUN_004272f0(pick)` (*analyst: FireAt*).

## G.3 Selection functions (`ClassSubInterfaceAliado`, vtable `0x6F8AE4`; Strongly supported, runtime Confirmed where stated)

| VA | Analyst name | Behaviour |
|---|---|---|
| `0x5eb370` | *InterfaceCtl::OnCommand* (thiscall, `ret 0xC`) | `(short code, uint id, int flag)`; ignored if `engine[0x44]==1` or `code != 5`. Ids 0x28–0x2A (eye/camera/info) and 0x2C–0x31 (portraits) are handled here; **default → `FUN_005e6d40`** (single-player: panel `vtbl+0x10`; network: serialised). Called by the knapsack menu `ClassVentanaMenuUsar` slot 0 `FUN_00608180` for every item button's `MSGW_COMMAND 0x50000|type` (the hot-key path, C.1), by `0x602320` and by `0x5ebd60`. **Runtime: called directly (E3), it selects within the same message** |
| `0x5e16e0` | *OnItemPressed* (slot 23) | Pressed item ≠ armed and ≠ selected → `FUN_005e1030`, which switches on the state: 2 select; 3 deselect+select; 4 `FUN_005deab0`+select; 5 deselect+select. Pressed item **is** the armed or selected one → only if slot `+0x3C` BITDESACTIVA: the action's Cancel (`+0x34`). **This is why X is a no-op in state 5 over an armed knife: the knife is "the armed item" and its BITDESACTIVA is 0.** An interface rule, not an order-system requirement |
| `0x5dfeb0` | *SelectItemSlot* | 2→3; **4→5** (`FUN_005deab0` only clears a slot flag `+0x34` for item `+0xF84`; no Cancel); sets `+0xDC0`, the unit cursor set (`FUN_0055ee70`), BEMPIEZAACTIVA (`FUN_005de370`) |
| `0x5dfde0` | *Deselect* (thiscall, no stack args) | 3→2 (cursor set `0x14`); **5→4, restoring the armed slot's cursor set; no Cancel**. **Runtime Confirmed (E2): the running knife order (same action object, state, target) continues** |
| `0x5dff80` | *OnRightClick* (slot 24, `+0x60`) | 3 or 5 → Deselect; 4 → CanInterrupt (`+0x28`) then Cancel (`+0x34`) |
| `0x5de2b0` | *ArmSelected* | see G.2 |
| `0x5de440` | *ArmGoto* (state-2 click) | Cancels the current action, then Goto (fork notes, Strongly supported) |
| `0x5e0f10` | *OnHover* (slot 17) | State 2 (and 4 with Goto armed): ground → 0x14 CUR_ARROW, or **0x20 CUR_PIOLET over a climbable wall** (`FUN_005dffe0`); usable element (`FUN_005de3f0`) → 0x15 CUR_USAR. States 3/4/5: the selected/armed action's `vtbl+0x3C(pick)` (stores its validity). Input = the **filtered** pick |

So the order (unit `+0x33C` action, panel `+0xDBC` armed slot) and the selection (`+0xDC0`, state 3/5) are separate in the original design:
- state 5 is "an intended next item over a running order";
- only a click (`ArmSelected`) or the right-click handler in state 4 cancels anything.

## G.4 Cursor (Strongly supported static)

- **Records:** table `0x7B3640`, stride 0xD4, filled by static initialisers (e.g. `0x6D6AE0` registers id 0x20 "CUR_PIOLET", mask 4; id 1 "CUR_CUCHILLO", mask 2).
  - Fields: `+0` id, `+4` (image set), `+8` name, `+0x20..` up to 5 frame ids, `+0x34..` hotspots, `+0x5C..` frame durations, `+0x70` sprite object, `+0xCC` target mask, `+0xD0` current frame.
- ***SetGameCursor* `FUN_00603ae0(id)`:**
  - `FUN_005ec230` looks up the record → `engine+0x78 = mask`;
  - `FUN_005ec2a0` → `0x7B3638 = record`; ids 0x18/0x19 also switch a view mode through `FUN_0059d560`.
- ***AnimateCursor* `FUN_005ec3a0`:** once per frame, advances the frame after `+0x5C[i]` ticks and pushes the frame image and hotspot to the sprite (`+0x70` `vtbl+4`, `FUN_006009d0`, `FUN_00600990`).
- ***ResolveCursor* `FUN_005eb270`:**
  - start from 0x14/0x14;
  - replay the panel's UI command list (`panel+0x28`, records of 0x44 bytes; commands 0x18/0x19 carry `(OK, NR)` from the unit's cursor set `unit+0x328..0x334`);
  - `panel->vtbl[+0x40]()` (the armed/selected action's `+0x38` "not possible" test) chooses NR or OK;
  - then `SetGameCursor`; `engine+0x7C/+0x80` = extra mask words.
- **Where it can change:**
  - The displayed cursor is recomputed from the panel **every frame** before rendering. Anything the DLL sets between frames is overwritten before it is drawn.
  - The only non-invasive way to show a different cursor is to change the panel (selection).
  - An independent cursor needs a code hook (e.g. the call at `0x5EB30B` inside *ResolveCursor*) or an overlay. A direct write to `unit+0x328..` would be a game-state write.

## G.5 Picks (Confirmed static; runtime Confirmed, F.11)

- **`FUN_005985f0`** (*PickUnfiltered*), `ClassEngineJuego` slot +0x28 (thunk `0x402E46`):
  - `thiscall(engine, int map_x, int map_y)`, `ret 8`;
  - iterates list `+0x240` ("4 SELECCIONABLES"): rectangle `+0xE8..+0xF4` contains the point, the largest world y `+0xC` wins;
  - returns `FUN_00618f00(elem)` (index in "1 TODOS" `+0x1E0`) or −1;
  - **reads only**; `ECX` is unused.
- **`FUN_00598430`** (*PickFiltered*, slot +0x24): same scan plus the cursor-mask rules (4.1 §3.2); reads only, plus virtual `kind()` getters.
- **`FUN_00618f60`:** the same rule over "4 TIP" (`+0x258`); its result is stored at mouse object `+0x134`. **4.1 mislabelled `+0x134` as an interface rect pick.** The TIP list was empty on Mission 1 at runtime.
- Interface hit tests on the same point: `FUN_00619020` (rect regions `+0x1B0`), `FUN_006190a0` (windows `+0x1C8`).

## G.6 Element lists and visibility (fork notes, spot-checked; Strongly supported static, runtime Confirmed for Mission 1)

The debug dumper `FUN_00645380` names the element manager's lists. Each element keeps a membership word `elem+0x38`; the bits are set and cleared by the add and remove functions.

| Container | Count / data | Game's name | Bit in `+0x38` | Add / remove |
|---|---|---|---|---|
| `+0x1D0` | `+0x1DC` / `+0x1E0` | "1 TODOS" | — | `FUN_006199f0` |
| `+0x218` | `+0x224` / `+0x228` | "3 CHOCABLES" | 2 | `FUN_00619830` / `FUN_00619940` |
| `+0x230` | `+0x23C` / `+0x240` | **"4 SELECCIONABLES"** (the pick list) | 8 | `FUN_00619710` / `FUN_006197f0` |
| `+0x248` | `+0x254` / `+0x258` | "4 TIP" | 0x80 | `FUN_00619760` / `FUN_00619810` |
| `+0x260` | `+0x26C` / `+0x270` | **"5 VISIBLES"** | 0x10 | `FUN_00619980` / `FUN_006199d0` |

- **The picks apply no visibility test.** "Visible to the pick" means membership in SELECCIONABLES.
- **Death:** `ClassAcMuerte` `FUN_005129d0`:
  - removes the element from SELECCIONABLES and never re-adds it;
  - sets FL_MUERTO and FL_VIS_ALEMANMUERTO (or FL_VIS_ALIADOMUERTO);
  - adds the body to VISIBLES only if it is not inside a building or vehicle (`+0x138 == 0`) and `+0x134 == 0`.
- **Entering a house or vehicle:** `FUN_005375c0` stores the compartment in `+0x138` and removes the unit from SELECCIONABLES and VISIBLES, unless the compartment is flagged visible. `FUN_00537530` restores both on exit. **Units inside are not pickable.** Static only; Mission 1 has no case.
- **VISIBLES = what enemy sentries can see.** Line-of-sight walk `FUN_005b89d0`; camouflage, diving etc. remove commandos from it while they stay selectable. It is not the player's draw list.
- Runtime Mission 1 (F.11): living soldiers `+0x38 = 0xE` (not in VISIBLES); commandos `0x1E`; huts `0x2E`; truck `0x1E`; a stabbed soldier `0x10` (VISIBLES only, `+0x138 = 0`). The manned machine gun's soldier `ART_AMETRALLADORA` has `+0x138 != 0` (inside the gun) and `0xC`.

## G.7 Walkability and movement validity (fork notes, spot-checked; corrects D.1)

- **`FUN_005dffe0` / `FUN_005704d0` is the climbable-wall test, not walkability.** It requires `unit+0x30C & 1` (ice-pick capability) and a zone list hit. Issued, it goes to `FUN_005de580`, which cancels the current action, arms `IT_PIOLET` and sends `MSGA_ESCALAMURO`.
  - Cursor 0x20 = `CUR_PIOLET` (Confirmed static: the initialiser at `0x6D6AE0`, string at `0x6F9AEC`).
  - `FUN_005704d0` writes scratch fields of the zone it hits.
- **The original cursor never distinguishes walkable from non-walkable ground.**
- **The terrain sector under the point** is at world-mouse `+0x16C` (`FUN_00612b50`; read-only lookup).
  - Type `[0]`: 0 LAND, 1 WATER, 2 SNOW, 3 DEEPWATER.
  - Flags `+0x50`: 1 INCLINADO, 2 SUPERPUESTO, 4 NOTRANSITABLE, 8 unnamed.
  - The names come from the game's debug printer `FUN_0055cf80`.
- **Goto to a point** (`FUN_0041e7d0`):
  - `FUN_00570d60(sector, mode)` (reads only): mode 0 is valid iff `(flags & 0xC) == 0 && type != 3`;
  - if invalid, **`FUN_00570ea0` snaps the destination to the nearest valid neighbouring sector**: the click is redirected, never refused;
  - then the path request goes out (`FUN_0048d910`).
  - Unreachable-but-valid destinations: Unknown.
- Runtime Mission 1 (F.11):
  - open ground: `LAND 0x80`;
  - hut footprint: `LAND 0x114` (NOTRANSITABLE);
  - river: `WATER 0x80` and `DEEPWATER 0x80`.
  - Bits 0x10, 0x80 and 0x100 are unnamed in the printer: Unknown.

## G.8 Unknowns after Stage 4.2
1. What `FUN_004272f0` (*FireAt*) does for a point with no target: the pistol stayed armed with internal state 1 and the unit at rest (F.11). Whether a shot was fired is Unknown.
2. Unreachable destinations, and the meaning of sector flags 8/0x10/0x80/0x100.
3. Compartment visibility flag (`compartment+0x218 → +0x10 & 0x10`): Hypothesis "open vehicle / visible house".
4. Network-game path of `OnCommand` (`FUN_00498170` serialisation): not relevant to single player; untested.
5. `0x7B72E8` slot +0x10 at the end of each tick (frame pacing?): Hypothesis.
6. *(closed in G.9)* `+0xF84` meaning; network branch of `OnCommand`; whether Move can be selected over an armed weapon.

## G.9 Stage 4.3 static findings (exe SHA-256 `349fab97…0dd7`; names analyst-assigned)

### G.9.1 Network branch of `OnCommand` (Strongly supported, static; runtime single-player values Confirmed)
- `OnCommand 0x5EB370` default case → `FUN_005e6d40(ctl, id, flag)`:
  - calls the current panel's `vtbl+0x10` **directly** when any of these holds: `engine+0xF4 == 0`, the panel is `ctl+0x37C`, or `engine+0x108 != 0xE`;
  - otherwise **serialises the command** through `FUN_00498170` (network session object `engine+0xF4`) instead of applying it locally.
- PumpInput (`0x593CE0` → `0x62BBA0`): in mode 0xE with `engine+0xF4 != 0` it reads the session's own queues (`+0x21C`/`+0x20C`).
- The engine message handler `0x594D10` routes input through `FUN_00498ba0` under the same condition.
- `Deselect 0x5DFDE0` has **no** network check: it changes the local panel directly. In a network game it would bypass the serialisation the original right-click path may rely on.
- Interpretation: network game = `engine+0x108 == 0xE && engine+0xF4 != 0` (Strongly supported). Runtime, single-player Mission 1: `engine+0x108 = 0`, `engine+0xF4 = 0` (Confirmed).
- Mode 0x11 is accepted by the gameplay gate `FUN_00594590` but is not understood (Unknown).
- **Production rule (D53):** internal calls only when `engine+0x108 == 0`, `engine+0xF4 == 0` and `engine+0x110 != 1` (`cec_mode_allows_internal`). Every other mode, including 0xE and 0x11, is excluded.
- Not runtime-tested: no network game was started (out of scope).

### G.9.2 Panel `+0xF84` = highlighted item (Confirmed: code and runtime)
- `FUN_005dea50(type)` (`ret 4`): finds the slot of `type` in the `+0xD80` list and, if found, sets slot `+0x34 = 1` and `panel+0xF84 = type`.
- `FUN_005deab0()`: finds the slot of `panel+0xF84`, then sets slot `+0x34 = 0` and `panel+0xF84 = 0`.
- Callers include:
  - `SelectItemSlot 0x5DFEB0`, for a slot with `+0x40` set (knife and pistol);
  - `Deselect`, which clears the highlight and re-highlights the armed item in state 5;
  - `FUN_005e1030`.
- Runtime (4.3.1): Green Beret, state 3 with the knife selected → `+0xF84 = 7`; state 2 → 0.
- Correction: the Stage 4.2 notes called it a "toggle item". That was an interpretation from a state-2 read only; it is the knapsack highlight of the selected or armed item.
- **Guard (D50):** refuse only if `+0xF84` is non-zero and is neither the selected nor the armed item.

### G.9.3 Move cannot be selected over an armed weapon (Strongly supported, static; runtime consistent)
- Movement lives only in the panel's embedded slot `+0xDC4` (type 0, ACCION 0x23). It is not in the `+0xD80` list, so `SelectItemSlot` (search by type, stops at type 0) cannot reach it, and neither can `OnCommand`.
- It becomes armed only through `FUN_005de440`, which first asks the current action `CanInterrupt` (`vtbl+0x28`) and then **cancels** it (`vtbl+0x34`).
- The panel state machine has no "movement selected over an armed item" state:
  - 3 = item selected;
  - 4 = item armed;
  - 5 = item selected over an armed item.
- With the knife armed, a ground click goes to the knife's act-on-point: `+0x160 = 2`, a Goto-derived walk; the knife stays armed and the knife cursor is shown (F.9/F.11).
- **Consequence:** with a weapon armed, the approved architecture cannot make "Move" the intended next action without cancelling or disarming. Alternatives are in `docs/stage4_3_contextual_selection.md` §7.


## G.10 Stage 4.4 static findings (exe SHA-256 `349fab97…0dd7`; names analyst-assigned)

### G.10.1 Cursor drawing (Strongly supported; runtime consistent, F.13)
- `FUN_006418e0` (`ClassDxWin` window procedure):
  - `WM_SETCURSOR (0x20)`: `SetCursor(NULL)` if `this+0x3CC == 0`. Otherwise it calls `FUN_0063e780` (named cursor via `LoadCursorA`, then `SetCursor` only if `+0x3D0 != 0`).
  - Mouse messages `0x200–0x206`: `FUN_0063e6f0(0)` (`ShowCursor(FALSE)` until hidden) when `+0x3D0 == 0`, then `FUN_00640530`.
- `FUN_00640530` maps each mouse message to a game input code (`0x2A` move, `0x24/0x26` left down/up, `0x2B` left double, `0x25/0x27` right down/up, `0x2C` right double). It queues it with `FUN_0062c410`: the game applies mouse input in its own frame (F.8).
- `FUN_006404a0` only tracks the button state (`+0x89C/+0x8A0`) and capture (`FUN_0063e820/850`).
- **Interpretation:** in play the Windows cursor is hidden and the game draws its cursor sprite into its frame. The sprite's position follows the real pointer at render time; its shape follows the cursor record one frame later (F.13).
- **Unknowns:** the runtime values of `+0x3CC/+0x3D0`, and why the shape lags the record by a frame (the sprite is probably switched by the cursor element's own update in the next logic step; not traced).
- **Validation:** read the window object's `+0x3CC/+0x3D0` during play; trace writes to the cursor element's sprite field.

### G.10.2 Knife action `ClassAUAcuchillar` (RTTI name; vtable `0x6DC40C`)
Vtable slots (thunk → function):

| Slot | Function | Meaning (analyst) |
|---|---|---|
| `+0x0C` | `0x41F570` | per-step update: knife logic, then the base movement step `0x41E4E0` |
| `+0x10` | `0x41F180` | message handler: `MSGA_ACTUASOBREELEMENTO[DBLCLK]` → draw (`MSGA_ARMA_DESENFUNDADA`), approach element (`+0x64`), target `+0x174`, `+0x168 = 0`, phase 3; `MSGA_ACTUASOBREPUNTO[DBLCLK]` → target 0, `+0x168 = 0`, phase 2, approach point (`+0x60`); neither while phase 5 |
| `+0x28` | `0x41EDA0` | returns 1 (can be interrupted) |
| `+0x2C` | `0x41EDB0` | "finished" = `+0x160 == 0` |
| `+0x30` | `0x41ED50` | phase 1, clears target/arrived/run/hit flags |
| `+0x34` | `0x41F080` | cancel: `MSGA_ARMA_ENFUNDADA`, target 0, phase 0, animation 2, stop (`+0x68`) |
| `+0x38/+0x3C` | `0x41EF20/0x41EF40` | flag `+0x170` (get "== 0" / set) |
| `+0x50` | `0x41EDF0` | **arrival callback: `+0x168 = 1`** (called by the base step `0x41E4E0` on path end, flags bit 1/4, or on the distance check, bit 8, < 1.2 × unit radius) |
| `+0x60/+0x64` | `0x41E7D0/0x41EAB0` | approach point / approach element (base class) |
| `+0x68` | `0x41E1C0` | stop movement (base class) |

Fields (dword index × 4):

| Offset | Meaning (analyst) |
|---|---|
| `+0x160` | phase: 0 cancelled (finished), 1 idle armed after a stab or a lost target, 2 act on a point, 3 act on an element, 5 stab animation |
| `+0x164` | double-click (run) |
| `+0x168` | arrived |
| `+0x16C` | hit delivered (`FUN_0041edc0` at animation frame 6) |
| `+0x174` | target element |
| `+0x18` | animation frame counter |

`0x41F570` per phase:
- **Phase 3, target valid (`FUN_0055aca0`) and alive (`+0x228 & 0x1000 == 0`):** plays `SACACUCHILLO`, phase 5.
- **Phase 3, target dead:** `0x41ED10` → phase 1 with everything cleared. This is the "target died by another cause" path (static only; not reproduced at runtime). The 3 → 5 branch has no distance test of its own, so the call order relative to the arrival is Unknown; runtime: the stab happens at the target (F.9).
- **Phase 3, target invalid/0:** no change.
- **Phase 5:** frame 6 → hit; at the animation end → hit if not yet delivered, then `0x41ED10` (phase 1).

Base movement step `0x41E4E0`:
- flags word `+0x2C`: bit 1 / 4 / 8 → arrival callback; bit 2 → `+0x40(3)`, `+0x54`; `0x20` → stop (`+0x68`), and if no arrival: `+0x40(2)`, `+0x58`;
- path handle `+0x40`: `FUN_0048cc80/0048cc70` decide bit 1 or `0x20`;
- `+0x28 == 1` → steering.

**Completion evidence available without heuristics:**
- phase 1 = the attack ended (stab completed, or the target lost/dead);
- phase 2 with `+0x168 == 1` = arrived at the ground point;
- phase 0 = cancelled.
"No movement" is not needed. Runtime mapping: F.14.


## G.11 Stage 4.5 static findings (exe SHA-256 `349fab97…0dd7`; names analyst-assigned)

### G.11.1 How the cursor reaches the screen (Strongly supported, static; runtime: F.15)

There are four distinct cursor states. The DLL can read the first three without modifying code.

| State | Where | Written by | When |
|---|---|---|---|
| **Calculated** (the cursor record) | `*(0x7B3638)` (record in the table `0x7B3640`, stride 0xD4); mask `engine+0x78` | *SetGameCursor* `0x603AE0` ← *ResolveCursor* `0x5EB270` | frame N, interface update, **after** the cursor push |
| **Pushed to the display** (the image the display layer draws) | render manager `*(0x7B7304)`: `+0x1C` = the record's embedded sprite object (`record + 0x70`), `+0x128/+0x12C` hotspot; display object `*(0x7B72E8)`: `+0x38` cursor image object (re-created on every image change), `+0x4C/+0x50` hotspot, `+0x3C/+0x40` position, `+0x64` save-under buffer, `+0x30` cursor visible | *AnimateCursor* `0x5EC3A0` → `0x6009D0` (6 views, `manager+0x964`) → `FUN_00632050` (view `+0x6C` = sprite; if the view is the active one, `manager+0x14`) → `FUN_0063A540` (`manager+0x1C`) → `FUN_00637230` (display) | frame N+1, interface update, **before** the resolution (`FUN_005EBF00`: `0x5EC3A0(ctl+0x388, 0)` first, `0x5EBDD0` → `0x5EB270` later) |
| **Drawn** to the display surface | display object | `FUN_00637230` → `FUN_00636FC0(1)`: restores the save-under, draws the new image at the current position (`FUN_00636F30`) | immediately when the image is pushed (synchronous) |
| **Presented** on the monitor | primary surface / Wine's front buffer | DirectDraw (Wine: wined3d) | Wine: a few ms after the draw (F.15); the monitor adds its own latency, which no software can see |

**Pointer motion takes a separate path:**
- the window procedure queues `WM_MOUSEMOVE` with `FUN_0062C410` → `FUN_0062C140`;
- for input code `0x2A` this calls `FUN_00637770(x, y)` on the display object, which moves the software cursor and redraws it at once (`FUN_00637390(1)`, save-under);
- so the cursor *position* updates inside the message drain, independently of the game frame. This explains F.13's 5–12 ms.

**Consequences:**
- The cursor shape lags its record by exactly one frame because the interface update pushes the previous frame's record before resolving the new one. This is the "two renders" of F.13, now explained statically.
- **The DLL can know which image was pushed to the display** when a click message arrives: `presented_record = *(*(0x7B7304) + 0x1C) − 0x70`, if that address lies in the record table. Read-only, no code change.
- AnimateCursor pushes only when the record's frame timer expires (`DAT_007b363c` > `record+0x5C[frame]`) or when called with `param_2 = 1`. That is why the pushed image, not the record, is the authority on what is shown.
- Engine mode changes (`FUN_00596F70`) show and hide the software cursor (`FUN_00637370` / `FUN_00636E50`) and force a push (`0x5EC3A0(…, 1)`).

**Why the game's own functions cannot present a new selection's cursor early:**
- *ResolveCursor* `0x5EB270` replays the panel's UI command list through `FUN_005E9A30`. That handler also updates tooltips and panel buttons and increments counters (`param_1[0xBF]++`, `FUN_00607F70`, `FUN_0060D720`, `FUN_005E52C0`, …).
- Its wrapper `0x5EBDD0` clears the table `0x7B315C` and rebuilds the interface buttons.
- Calling either outside its place in the frame would repeat UI side effects, so it is not an Option E candidate.
- *SetGameCursor* `0x603AE0` with a DLL-predicted id would show a cursor that the next resolution could contradict.

**Unknowns:**
- The exact surface `FUN_00636F30` draws to (primary vs. a back buffer that the render flips). It does not change the conclusion: the draw happens before the next message drain.
- Monitor latency.

**Validation:** log `manager+0x1C` changes with wall time (`CEC_TIMING_DIAG=1`) and compare with captured frames (F.15).

### G.11.2 Clearing a completed armed knife: `FUN_005DFF80` (K1)

- **Identity:** `ClassSubInterfaceAliado` vtable slot 24 (`+0x60`, *analyst: OnRightClick / CancelOrDeselect*).
  - Code bytes `56 8b f1 8b 86 b4 0d 00 00 83 e8 03 74 0a 83 e8`.
  - `__thiscall` (`ECX` = panel), no stack arguments, plain `ret`.
- **Behaviour:**
  - state 3 or 5 → `Deselect` (thunk `0x405DF3` → `0x5DFDE0`);
  - **state 4** → `a = *(*(panel+0xF80)+0x14)` (= `unit+0x33C`, F.3); if `a` and `a->vtbl[+0x28]()` (CanInterrupt) → `a->vtbl[+0x34]()` (Cancel, tail jump);
  - other states → nothing.
- **For the knife** (`ClassAUAcuchillar`, vtable `0x6DC40C`):
  - `+0x28` → thunk `0x402E73` → `0x41EDA0` = `return 1`;
  - `+0x34` → thunk `0x40B172` → **`0x41F080`** (code bytes `6a ff 68 ae a5 69 00 64 a1 00 00 00 00 50 56 a1`).
- **Effects of `0x41F080`:**
  1. `vtbl+0x40(…)` (animation/state of the action);
  2. `FUN_0055FD30`;
  3. posts `MSGA_ARMA_ENFUNDADA` ("weapon sheathed") to the unit (`FUN_00616450(-1, unit id, msg, 0, 0)`);
  4. target `+0x174 = 0`; **phase `+0x160 = 0`**;
  5. `vtbl+0x40(2)`, `FUN_0055F9A0(2)` (animation 2);
  6. `vtbl+0x68` → `0x41E1C0` (stop: priority reset of the unit's movement component `unit+0x208`, then `FUN_0041DC60`).
- **What the game does next, unchanged (F.9):** the panel's own per-frame check sees the action finished (`+0x2C`: phase 0) and disarms, 4 → 2. Selected item: none. Highlight `+0xF84` cleared by the panel.
- **Same effect as the player's second right-click in state 4** (F.9: knife `/0`, panel → 2 the next frame, the walk stops). K1 calls the function directly. No input message is synthesised, and no gameplay field is written by the DLL.
- **Expected side effects in the idle states (phase 1, or phase 2 with arrived = 1):**
  - the sheathe message/animation;
  - "stop" on a unit that is already standing;
  - no target to clear (phase 1 has cleared it already; phase 2 has none).
- **Not used:** `FUN_005DE440` (*ArmDefaultGoto*: cancel + arm the embedded Goto slot; state 4 with Goto). K2 was rejected in 4.4.
- **The path handle `+0x40` is not a movement indicator** (runtime, F.15). During a knife walk towards a point the path cannot reach, the Green Beret moved while `+0x40` stayed 0 (phase 2, arrived 0). K1 therefore never relies on it: a knife walk is complete only when the arrived flag `+0x168` is 1. `+0x40` only selects the wording of the refusal line ("still under way" vs "stopped without arriving").

### G.11.3 Remaining Green Beret abilities: static facts relevant to the architecture (§7 of the 4.5 report)

| Ability | Slot type (F.3) | Action (ACCION id) | `BEMPIEZAACTIVA` | Native movement |
|---|---|---|---|---|
| Pick up / carry body (hand) | `0x0F` | `ClassAUCoger` (0x2D) | 0 | Goto-derived (E): approaches by itself |
| Decoy | `0x25` (on/off `0x26`/`0x27`, `DISPONIBLE` 0 until placed) | 0x33 | **1: acts on selection** (F.3) | in-place (E): dropped where the commando stands |
| Hide / shovel ("Camuflarse") | `0x21` | `ClassAUCamuflarse` (0x35) | **1** | in-place (Hypothesis: not in the Goto-derived list of E) |
| Climb | — (native contextual cursor `CUR_PIOLET` 0x20, `FUN_005DFFE0` climbable wall) | `ClassAUEscalar` | — | Goto-derived |

- **Decoy and shovel cannot be a "selected item" under the cursor.** Selecting them (`OnCommand`, key or knapsack) performs them at once, at the commando's position.
- A wheel entry for them can therefore only be a **mod-side pending intent**. Its cursor cannot be shown with the original records unless a suitable one exists (Unknown: whether a record such as the "place object" cursor exists and can be selected without an item; to be traced in the cursor table `0x7B3640`).
- **Native order chaining:** the message table has `MSG_EMPILAACCIONES` (9, "stack actions"), `MSG_DESEMPILATODASACCIONES` (10) and `MSG_FINMOVETO` (8, "end of move-to"). No direct `Send` with these ids appears in the decompiled callers of `FUN_00616480` (the ids may be sent through other bus functions).
  - Whether the engine can queue "Goto, then item" for allies is **Unknown**.
  - Validation: trace the receivers of message 9 in the unit's message handler, and the senders of 8 at the end of `ClassAUGoto`.

### G.11.4 Hook candidate H-1 (documented only; not installed)
- **Location:** `0x5EC062` in `FUN_005EBF00`, the InterfaceCtl update (one call per game frame).
  - Instruction: `e8 e4 db e1 ff` = `call 0x409C4B`, an incremental-link thunk → `FUN_005EBDD0`, the ResolveCursor wrapper.
  - The cursor push comes earlier in the same function: `0x5EC042`–`0x5EC04F`: `mov ecx,[esi+0x388]; push edi(0); push ecx; call 0x40CABD` (thunk → `0x5EC3A0`).
- **Idea:** redirect the call's rel32 to a DLL function that:
  1. calls `0x409C4B` (thiscall, `ECX` = InterfaceCtl);
  2. compares the resolved record `*(0x7B3638)` with the pushed record (`*(0x7B7304)+0x1C − 0x70`);
  3. if they differ, calls `0x5EC3A0(ctl+0x388, 1)` (cdecl, two arguments). That forced push is the one the engine itself makes on mode changes.
- **Effect:** the cursor image appears in the frame of its record instead of one frame later. Details, guards and risks: 4.5 report §4.6.
- **Status:** not installed. Needs the user's approval (runtime code patch).

## G.12 Stage 4.6 static findings (exe SHA-256 `349fab97…0dd7`; names analyst-assigned; runtime: F.16)

### G.12.1 Why the knife cursor is sometimes animated and sometimes still (Confirmed: static + runtime)
**The two looks are two different cursor records the game chooses itself; nothing resets or pauses an animation.**

| Record (runtime dump of the table `0x7B3640`) | Id | Images (frames) | Frame times | Hotspots |
|---|---|---|---|---|
| `CUR_CUCHILLO` | 1 | 9 | 1 | (0,0) |
| `CUR_CUCHILLO_ACT` | 2 | 9, 9 | 2, 2 | (0,0), (5,5) |
| `CUR_NCUCHILLO` | 3 | 28 | 1 | (0,0) |

- The "animation" of `CUR_CUCHILLO_ACT` is the same knife image drawn alternately 5 px apart (a stabbing jiggle). `CUR_CUCHILLO` is that image without the jiggle.
- **Slot data** (runtime, panel slot `+0x78/+0x7C/+0x80/+0x84` = the game's own keys `LCURSOR`, `LCURSORNR`, `LCURSORALT`, `LCURSORALTNR`, parsed by `FUN_005DD920`):

  | Slot type | LCURSOR | LCURSORNR |
  |---|---|---|
  | knife `0x07` | 2 `CUR_CUCHILLO_ACT` | 1 `CUR_CUCHILLO` |
  | pistol `0x01` | 0x1C `CUR_PISTOLA` | 0x1D `CUR_NPISTOLA` |
  | hand `0x0F` | 0x17 `CUR_COGER` | 0x16 `CUR_NCOGER` |
  | decoy `0x25`/`0x26`/`0x27`, shovel `0x21`, `0x46`, `0x47` | 0x14 `CUR_ARROW` | 0 |

- **Which one is shown** (every frame): *ResolveCursor* `0x5EB270` → `SetGameCursor(panel->vtbl[+0x40]() ? ctl+0x2EC : ctl+0x2E8)`.
  - Panel slot 16 `0x5DE170` returns the active slot's action `vtbl[+0x38]` (active = selected in 3/5, armed in 4; action = *FindAction* `0x55FF90`, the unit's action object with that `ACCION` id from `unit+0x35C`).
  - Knife `ClassAUAcuchillar` `+0x38` = `0x41EF20`: `return this+0x170 == 0`. So: verdict 1 → `LCURSOR` (animated), verdict 0 → `LCURSORNR` (still).
- **When the verdict changes:** only in panel slot 17 `0x5E0F10` (*OnHover*), reached from `ClassEngineJuego` `0x594D10` on `MSG_MOUSEMOVEVIRTUAL` / `MSG_MOUSEMOVEVIRTUALSELECCION` (`0x5E5470`, D.1).
  - With an item active (states 3/4/5), it calls the item action's `+0x3C`. For the knife, `0x41EF40` sets `this+0x170 = (pick.element != 0)`.
  - In state 2 it sets the movement cursor (arrow / `CUR_USAR` / `CUR_PIOLET`) the same way.
  - The pick inside the virtual message is made when the game applies a pointer event, with the cursor mask in force at that moment (F.10). With the previous item's mask, a soldier may not be picked at all (e.g. the arrow's mask 0x4 does not pick soldiers, F.10 "Action dependence").
- **The verdict is not reset when the item is put away.** The action object lives in the unit's list, and `+0x170` keeps the value of its last evaluation. When the knife is selected again, the game shows that stale verdict until the next pointer evaluation.
- **The animation mechanism itself** (*AnimateCursor* `0x5EC3A0`):
  - the global frame timer `0x7B363C` grows by 1 per call;
  - when it exceeds `record+0x5C[frame]`, or when forced, it advances the per-record frame index `record+0xD0` (wraps at 5 or at an image of −1), pushes the image and resets the timer.
  - *SetCursorRecord* `0x5EC2A0` (called by *SetGameCursor* `0x603AE0`) only looks up the record. Besides that, it only toggles an aiming flag for ids 0x18/0x19 through `FUN_0059D560`.
  - Neither function resets the frame index or the timer, and the DLL writes neither. **An incorrectly initialised, reset or paused animation is ruled out.**
- **Where the pointer evaluation comes from without movement:** unmodified game, X pressed with a resting pointer: a further evaluation arrived 3–6 frames later (F.16). Its source is **Unknown**.
  - Candidates: the view functions `FUN_0061D4D0`/`FUN_0061D310` that re-dispatch `0x2A` (`FUN_0061CD80`), callers in the window-engine code.
  - The mod's automatic selection produced none for about 2 s (F.16).
  - Validation: a breakpoint on `0x61CD80` while pressing X with a resting pointer.

### G.12.2 H-1: exact patch, verified (Stage 4.6, D77)
- **Site:** `0x5EC062` in `FUN_005EBF00`; one call per game frame (the InterfaceCtl update). Code (original bytes):

  | VA | Bytes | Instruction |
  |---|---|---|
  | `0x5EC042` | `8b 8e 88 03 00 00` | `mov ecx,[esi+0x388]` (view object) |
  | `0x5EC048` | `57 51` | `push edi` (= 0, `xor edi,edi` at `0x5EBF0A`, never changed); `push ecx` |
  | `0x5EC04A` | `e8 6e 0a e2 ff` | `call 0x40CABD` → `jmp 0x5EC3A0` *AnimateCursor(view, 0)* |
  | `0x5EC04F` | `83 c4 08` | `add esp,8` (cdecl) |
  | `0x5EC052`–`0x5EC05B` | `8b ce e8 72 66 e1 ff 8b ce e8 8f bf e1 ff` | two interface updates |
  | `0x5EC060` | `8b ce` | `mov ecx,esi` |
  | **`0x5EC062`** | **`e8 e4 db e1 ff`** | **`call 0x409C4B`** → `e9 80 21 1e 00` `jmp 0x5EBDD0` (*ResolveCursorWrapper*, thiscall, no stack arguments, ends in a tail jump; this is its **only** call site) |
  | `0x5EC067` | `39 be e0 02 00 00` | `cmp [esi+0x2e0],edi` |

- **Replacement:** only the rel32 at `0x5EC063..0x5EC066`: `e4 db e1 ff` → `rel32(DLL function − 0x5EC067)` (e.g. `79 26 3a 77` in the first test session; the DLL's load address decides it). The opcode `e8`, the instruction length (5), every boundary and every other byte are unchanged.
- **Control flow after the call:**
  - `eax` (the call's return value) is not read before it is overwritten on every path (`0x5EC091`, `0x5EC098`, `0x5EC0B6`);
  - only `esi` and `edi` are used, and they are callee-saved (the DLL function is compiled `thiscall`, which preserves them);
  - the flags are re-set by the `cmp`;
  - stack: no arguments, and the callee pops nothing (as the original).
- **The DLL function** (`h1_resolve`, `mod/src/cec_h1.c`):
  1. calls `0x409C4B` with the same `ECX` (the original work, unchanged);
  2. if the engine mode is 0 (play), the calculated record `*(0x7B3638)` and the record on the display layer `*(*(0x7B7304)+0x1C) − 0x70` both lie in the record table, the view `*(ctl+0x388)` is non-zero, **and the two records differ**, it calls `0x5EC3A0(view, 1)`, the forced push the engine itself makes on every mode change (`FUN_00596F70`, G.11.1).
- **Why the new record then appears in its own frame:**
  - the original push at `0x5EC04A` happens before the resolution, so it can only show the previous frame's record;
  - the forced push after the resolution shows the record just resolved, through the same path (sprite image, view, display object `FUN_00637230`, which draws synchronously, G.11.1);
  - the frame's render then presents it.
- **Side effects of the forced push** (the same function, path and arguments as the engine's own forced push):
  - it advances the record's frame index once and resets the global frame timer. The next regular push of that record then comes after its normal frame time, so nothing is pushed twice;
  - no tooltip, button or panel code is involved: *AnimateCursor* touches only the cursor record, the timer, the sprite and the display objects;
  - *ResolveCursor*'s UI command replay (G.11.1) is not called again.
- **Thread safety:**
  - installed and restored on the game thread (its first message; `WM_NCDESTROY`), the only thread that executes `FUN_005EBF00`;
  - while the window procedure runs, the 5-byte instruction is not executing. A return address `0x5EC067` on the stack would be unaffected, since it lies after the modified bytes;
  - `VirtualProtect` + `memcpy` of 4 bytes + `FlushInstructionCache`, then read back.
- **Compatibility checks before installing** (any failure → not installed, original untouched, logged):
  - exe SHA-256 (startup);
  - the 37 bytes `0x5EC042..0x5EC066`; the 6 bytes after the call;
  - the current rel32 = `0xFFE1DBE4`;
  - thunk `0x409C4B`; the first 16 bytes of `0x5EBDD0`; thunk `0x40CABD`; the first 16 bytes of `0x5EC3A0`.
- **Restoration:**
  - at `WM_NCDESTROY` and at DLL detach, only if the site still holds the DLL's rel32 (otherwise left alone and logged);
  - the original rel32 is written back and verified.
  - The DLL is pinned in memory, so the patched call can never point into an unloaded module.
- **Not done:** no click is intercepted, delayed, suppressed or replayed; no rollback; no game data is written by the DLL.

### G.12.3 A pending equipment cursor independent of the selected item (§6 of the 4.6 authorisation; static, nothing implemented)
- **No decoy or shovel cursor exists.**
  - Their slots name `CUR_ARROW` (G.12.1): selecting them acts at once (`BEMPIEZAACTIVA` = 1, F.3), so the original never needs a "place" cursor.
  - The table's 47 records use cursor images 0–46 except 15, 16, 19, 33, 37 and 43. What those six images show is **Unknown**. Validation: capture each image (a read-only render is not available; needs a visual check of the cursor sprite file, a game asset).
- **How the game chooses the shown record:**
  - once per frame, in *ResolveCursor*, from the panel's command list (`0x18`/`0x19`: `LCURSOR`/`LCURSORNR` pairs) and the action verdict.
  - Interface modes with their own tool cursor (eye, camera, info: InterfaceCtl `+0x1DC` objects) bypass the panel. *ResolveCursor* then leaves the cursor to that object, and `0x5E5470` sends it the pointer evaluations. That is the game's own "pending tool" pattern.
- **What a mod-side pending cursor needs:**
  - The point where a record can be chosen after the game's resolution and before presentation is exactly the H-1 site.
  - At that point, *SetCursorRecord* `0x5EC2A0` (record only) followed by the forced push would show any existing record without changing the selection, the order or the pick mask. *SetGameCursor* `0x603AE0` must not be used: it also writes the pick mask `engine+0x78`, which changes what the next pointer evaluation can pick.
  - A click then still executes the panel's own selection (state 2: Move), which is what move-and-perform needs.
- **Snow:**
  - the terrain sector under the pointer (`0x7B7328+0x16C`) has type 2 = SNOW (the game's own debug printer, cec_logic.h). The DLL already reads it for the walk class;
  - whether the shovel needs more than snow (e.g. not occupied, not seen) is **Unknown**.

### G.12.4 Move order (`ClassAUGoto`) arrival vs failure: Stage 5.1 prerequisite (Strongly supported, static only)
Vtable `0x6DD1B4` (RTTI `ClassAUGoto`); slots → functions (incremental-link thunks resolved):

| Slot | Function | Behaviour (decompiler reading) |
|---|---|---|
| `+0x0C` | `0x42AD80` step | phase 0: nothing. Phase 2 **and** arrived `+0x164 != 0`: unit voice 2 (`FUN_0055F9A0(2)` on the unit from `+0x40` = `0x41CC10`, returns `+0x1C`), then its own finish `+0x34`. Otherwise the base movement step `0x41E4E0` |
| `+0x10` | `0x42AAD0` messages | `MSGA_ACTUASOBREPUNTO[DBLCLK]`: arrived = 0, approach point (`+0x60`, run = double-click), **phase 2**. `MSGA_ACTUASOBREELEMENTO[DBLCLK]`: arrived = 0, approach element (`+0x5C`), phase 2. Then the base handler `0x41DD30` |
| `+0x2C` | `0x42AAC0` finished | `+0x160 == 0` |
| `+0x30` | `0x42AA70` | phase 1, arrived 0 |
| `+0x34` | `0x42AAA0` finish/cancel | stop (`+0x68` = `0x41E1C0`), arrived 0, phase 0 |
| `+0x50` | `0x42ADE0` **arrival callback** | `+0x164 = 1` (called by the base step on path end, flags bit 1/4, or the distance check, bit 8, G.10.2) |
| `+0x54` | `0x42ADF0` blocked (base step: flags bit 2) | if phase 2 and not arrived: unit voice 3, finish |
| `+0x58` | `0x42AE30` path failed (base step: flags `0x20` without arrival) | if phase 2 and not arrived: unit voice 3, finish |

- **The game itself tells arrival from failure:** arrival → voice category 2, then finish in the **next** step; failure (blocked, path failed) → voice category 3 and finish in the **same** step. Both end in phase 0 with arrived 0, so the end state alone does not tell them apart.
- **Observable arrival evidence:** between the step that calls the arrival callback and the next step, the order is in phase 2 with `+0x164 == 1`. The DLL runs in the Win32 drain between logic steps (G.1). If it looks at least once per frame, it can see that state.
  - Unknown: whether two logic steps can run without a drain between them (e.g. when the game catches up). In that case the window would be missed, and the plan's answer is "no action".
- **Destination** (base approach point `0x41E7D0`):
  - `+0x30/+0x34/+0x38` = the target point after the game's own adjustment (`FUN_00570D60` test, `FUN_00570EA0` replacement point: Hypothesis "nearest valid point");
  - `+0x40` path handle; `+0x28` = 1 moving; `+0x2C` flags = 0 at start;
  - start voice category 1 unless run.
- **Validation (runtime, Stage 5.1 first step):**
  1. Sample the order at every drain during plain moves: reachable point, unreachable point, blocked by a unit, right-click cancel, replacement click, double-click run.
  2. Record whether phase 2 + arrived = 1 was seen exactly in the reachable cases.
  3. Record the unit's distance to `+0x30/+0x34` and to the clicked point.
- `MSG_EMPILAACCIONES` (9) and `MSG_FINMOVETO` (8): still not traced (G.11.4).

## G.13 Stage 5.1/5.2 static findings (exe SHA-256 `349fab97…0dd7`; names analyst-assigned; runtime: F.17)

### G.13.1 Frame loop and observation points (Confirmed: static + runtime)
- `EngineTick 0x59BF40`:
  1. the Win32 drain `FUN_0062EB10`, where the DLL runs;
  2. then exactly one `GameFrame 0x59BAD0(1)` in mode 0: logic step, interface update, render, then PumpInput (input applied).
- The replay player `FUN_00499000` (`frame_%d.par`) also calls at most one GameFrame per call.
- **Logic-step counter `engine+0x60`**: +1 only when the world runs. It is frozen in pause (mode 4) and in menus.
  - It is distinct from the frame counter `engine+0x34`, which counts every GameFrame.
- The DLL's view at the start of a message in drain *k+1* is the world after logic step *k* and after the input applied in pump *k*.
  - Because there is at most one logic step per drain, a DLL that looks once per new value of `engine+0x60` sees every step, unless the window receives no message between two frames.
  - That case is detectable: the counter then advances by more than 1.
- The unit update `0x5608C0` calls the active action's step `(*(unit+0x33C))->vtbl[+0x0C]` once per logic step.

### G.13.2 `ClassAUGoto` lifetime (Confirmed: static + runtime)
- Vtable `0x6DD1B4`. Slots:
  - `+0x0C` step `0x42AD80` (thunk `0x407F81`; base step `0x41E4E0`);
  - `+0x10` messages `0x42AAD0`;
  - `+0x34` finish `0x42AAA0`;
  - `+0x50` arrival callback `0x42ADE0` (sets `+0x164 = 1`);
  - `+0x54` `0x42ADF0`; `+0x58` `0x42AE30`.
- **One object per unit, reused for every Move order.** The address never changes. A new order is recognised by the transition into phase 2, not by a new address.
- Approach: towards a point `0x41E7D0`, towards an element `0x41E960`.
  - The element approach copies the element's position into the destination and keeps no element field.
- Fields:

  | Offset | Meaning (analyst-assigned) | Evidence |
  |---|---|---|
  | `+0x28` | moving (1 while approaching) | runtime: 1 from the start until the arrival step |
  | `+0x2C` | flags: 1 and 4 arrival, 2 blocked, 8 distance check, 0x20 failure/stop | static `0x41E4E0`; runtime 0x20 on unreachable |
  | `+0x30/+0x34/+0x38` | destination **after the game's adjustment** (`FUN_00570D60` tests the point, `FUN_00570EA0` replaces it). **Overwritten with the unit position at the stop** (`0x41DC60`) | static; runtime: click (1271, 3467.7) → (1257.3, 3489.4) |
  | `+0x3C` | run (double-click) | runtime |
  | `+0x40` | path handle | static |
  | `+0xA4` | path request state (1 in progress, 2 complete; read by `FUN_0048CC70/0048CC80`) | runtime: 2 one step before arrival; 0 with handle 0 for unreachable |
  | `+0x160` | phase (2 approach, 0 done) | runtime |
  | `+0x164` | arrived (set only by the arrival callback `+0x50`) | static + runtime |

- **Finishing:** the step after the arrival step reports finished. The unit's action pointer `unit+0x33C` is cleared, and the panel auto-disarms in the same step (Stage 3.2 rule).
- **Failure:** the order finishes at once with flags `0x20`. The arrival callback is never called, so `+0x164` stays 0.

### G.13.3 Decoy (`ClassAUManejaSegnuelo`, vtable `0x6DD82C`) (Confirmed: static + runtime; corrects the Stage 5.1 proposal)
- Slots:
  - `+0x0C` step `0x430E00`;
  - `+0x2C` finished `0x430AB0`;
  - `+0x30` activate `0x431C40`;
  - `+0x34` cancel `0x430A90`.
- Fields: phase `+0x38`; entry count `+0x28`; entry array `+0x2C` (stride 0x2C; entry+0 = element, entry `+0x24` = held by the commando).
- **Activate `0x431C40`:**
  - It first tries to pick up a lying decoy within reach (`0x431270`; phase 2 → 3; enables slot 0x25, disables the on/off slot).
  - Otherwise it drops a held one (`0x431BB0`). `0x431430` tries 16 directions in 22.5° steps for free space about 21 units from the commando.
  - Phase 4 (turn) → phase 5: the entry's held flag is cleared; `0x55EF40` disables slot 0x25 and `0x55EF20` enables slot 0x26; the order finishes.
- **Activation path of the original Q / knapsack click:** `OnCommand 0x5EB370(5, 0x25, 0)` → `0x5E6D40` → panel `0x5E0520` → OnItemPressed `0x5E16E0` → SelectItemSlot `0x5DFEB0` (2→3) → BEMPIEZAACTIVA → ArmSelectedAction `0x5DE2B0` (SetActiveUserAction ACCION 0x33, `+0x30(PARAM)`, panel 4).
  - The path is synchronous, on the game thread.
  - The network branch is excluded by the 4.3 guards (D53).
- Slots:
  - 0x25 `IT_SEGNUELO`: ACCION 0x33, BEMPIEZAACTIVA 1, PARAM empty.
  - 0x26 `IT_ACTSENUELOOFF` (PARAM "ACTIVA") and 0x27 `IT_ACTSENUELOON` ("DESACTIVA"): DISPONIBLE 0 until a decoy is out.
  - With a decoy out, slot 0x25 is DISPONIBLE 0 and the original Q does nothing.

### G.13.4 Cursor and knapsack artwork resources (Confirmed unless marked; read-only analysis of `WARGAME.DIR` in `game/working/`)
- **Archive `WARGAME.DIR`** (55.9 MB, 1075 files):
  - a tree of 0x2C-byte entries: name[32], type u8 (1 folder, 0 file, 0xFF end of folder) + 3 bytes, size u32, offset u32;
  - read by a project-local lister (scratchpad; not committed).
- **Cursors:** `DATOS\RECURSOS\BMPS\SYSTEM\GLOBAL\CURSORES.WAD` (47 857 bytes), loaded by `0x5994C0` at start-up (`"%sCURSORES.WAD"`).
  - The table `0x7B3640` (47 records of 0xD4 bytes) is bound to the images by `FUN_005EC680`, which resolves names with `FUN_00623F70`.
  - Image sizes: 16–44 px. Hotspots are in the record (e.g. `CUR_HERRAMIENTA` = `C_AZADA.RLE` 29×32, hotspot (0,16)).
- **Knapsack item art:** `DATOS\RECURSOS\BMPS\SYSTEM\OPCIONES\<item>.WAD`, loaded per slot by `FUN_005E9FD0` (`"%s%s%s.WAD"`), with the slot's `+8` name.
  - Decoy: `SENUELO.WAD` (18 862 bytes), with `SENUEL.RLE` 73×101 (image), `M_SENUEL.RLE` 73×101 (outline mask), `P_SENUEL.PAL`, and the on/off switch `INTERRUP.RLE`/`P_IN0000.RLE`/`M_INTERR.RLE` 80×46.
  - Shovel: `CAMUFLAR.WAD` (8 690 bytes), with `PALA.RLE` 81×80, `M_PALA.RLE`, `P_PALA.PAL`.
  - These images are not resident in the cursor image registry; at the time of the probe they were not resident in the interface registry `*(0x7B7300)+4` either.
- **Image entry:** name[32], data size, 0, type 3, pad, **height, width**, 8 (bits per pixel), 4; then the data.
- **RLE codec (Confirmed by an exact decode of `C_FACA.RLE`, `C_AZADA.RLE`, `M_SENUEL.RLE`, `PALA.RLE`, `SENUEL.RLE`):** `FF k` = k transparent pixels; `FE k` + k bytes = k palette indices; any other byte k + k bytes = k palette indices (a second pixel class, purpose Unknown). Rows are not marked; they are cut at the width.
  - Transparency is therefore binary (skip runs); there is no alpha.
- **Palette (Confirmed by rendering):** each item has its own palette entry `P_*.PAL`: 256 × 16-bit **RGB565**, starting right after the entry's 13-byte name field (8.3 name + NUL, padded with `0xCD`). This is unlike the image entries, which have a 32-byte name field and a header.
  - Rendered with it, `SENUEL.RLE` shows the decoy (a wooden radio-like box with a loop antenna).
  - `PALA.RLE` shows the shovel with a dark camouflage cloth (the Green Beret's dig-in item).
  - The colours are natural, with no noise.
  - Index 0 = `0xFFFF`, followed by a grey ramp.
- **Second literal class (Hypothesis):** the pixels coded with a plain count byte (not `FE`) form the dark shadow area to the right of the shovel. They are probably drawn as a translucent shadow. Unverified.
- **Suitability:** the knapsack art is 73–101 px, 2–3× the size of a cursor (28–44 px), and needs downscaling (a ~32 px variant) or a dedicated small sprite. The silhouettes are clear at that size; the decoy's outline mask is a ready-made silhouette.

## G.14 Stage 5.3/5.4 static findings: cursor drawing, H-2, art formats, camera keys, decoy placement (exe SHA-256 `349fab97…0dd7`; names analyst-assigned; runtime: F.18)

### G.14.1 Cursor sprite draw (Confirmed: static + runtime)
- `FUN_00636F30` (0x636F30..0x636FB7, thiscall on the display object `*(0x7B72E8)`, `ret 8`): draws the cursor sprite.
  - Callers: only the per-frame cursor draw `0x636FC0` and the mouse-move redraw `0x637390` (xrefs).
  - Returns 0 at once if `[this+0x38] == 0` (sprite hidden).
  - Pushes the sprite's fields and calls the generic image draw at **`0x636FA9`: `e8 b2 fd ff ff` = `call 0x636D60`**.
  - Arguments in the order of `0x636D60`'s parameters: surface (`0` = the display itself), image (sprite `+8`), rect*, src*, shade (0x10 when the function's second argument is null, else that object's `+0x24`), flags, p7 (palette-object override), p8.
  - H-2 relies only on: surface, image, shade, flags, p7 and p8 being passed through unchanged (it compares them, never computes them). Exact sprite-field roles of rect/src/flags/p8: not needed (Unknown beyond the disassembly).
- `FUN_00636D60` (thiscall, 8 args, `ret 0x20`): returns 0 for a null image, clips with `FUN_00635080`, then dispatches on `image+0x54`: 4 → the RLE blitter `FUN_00635170`.
- `FUN_00635170`:
  - the display's vtable `+0x24` gives the pitch, `+0x1C`/`+0x20` lock/unlock (display vtable `0x6FC7BC`: `0x633A30`/`0x633A60`, pitch `0x633A00`);
  - at `0x6351EA`, palette object = `p7 ? p7 : image+0x30`, then `call 0x625F40`;
  - row offsets are read from `table + first*4` (`image+0x28`, `image+0x3C`); `idiv [ebx-4]` uses `table[2]` = height.
- `FUN_00625F40`: for shade 0x10 it returns `[palobj+0xA4]` (the normal-shade 256-entry RGB565 table) and reads nothing else.
- **Image object** (in-memory WAD entry, 0x58 bytes; runtime-confirmed with the live C_FLECHA): name[32], `+0x20` pixel data, `+0x28` row table, `+0x2C` LUT, `+0x30` palette object, `+0x34` data size, `+0x3C` first row index (3), `+0x40` table size, `+0x48` height, `+0x4C` width, `+0x54` RLE flag (4).
  - The data equals the file's RLE byte for byte.
  - The table equals the file's post-data table {tag, width, height, row offsets}.

### G.14.2 RLE spans (Confirmed: disassembly of `0x647C10`; corrects the G.13.4 hypothesis)
- Per row until the width:
  - `FF k` = k pixels skipped (transparent);
  - **`FE k` + k indices = translucent**: `0x647C98` blends `((dst & 0xF7DE) >> 1) + ((lut[i] & 0xF7DE) >> 1)`;
  - any other byte `k` (0..0xFD) + k indices = **opaque** copy (`0x647CFB`).
- G.13.4 had the two literal classes the wrong way round. The knapsack shadows (e.g. the shovel's cloth shadow) are `FE` runs and are drawn translucent.
- Every row must be encoded up to the width (the blitter does not end a row early). The DLL's encoder and decoder enforce this.

### G.14.3 Cursor archive details (Confirmed)
- `CURSORES.WAD` image entry: name[32], data size, 0, 3, pad `0xCDCDCDCD`, height, width, (low 16 bits 8), 4, RLE data, then u32 table size (= (3+h)·4) and the table.
- The cursor LUT (256 × RGB565) is at offset 404 of `CURSORES.WAD`. It equals the live C_FLECHA LUT at runtime (512 bytes, wine-staging and GE-Proton); the game uses it unconverted on its RGB565 surface.
- `C_FLECHA.RLE` (the Move cursor, `CUR_ARROW` id 0x14) is 42×32 with the arrow tip at (1,1) and a dark star to the lower right. `C_TIERRA`/`C_INTROG`/`C_AGUA`/`C_AIRE` share an arrow with its tip at (0,0).

### G.14.4 Hook H-2 (design; implemented in `mod/src/cec_h2.c`)
- Only the rel32 at `0x636FAA` is changed: `0xFFFFFDB2` → the DLL's thiscall `h2_draw` (same 8 arguments, `ret 0x20`), which always calls `0x636D60`.
- A substitute image object is passed only for the plain C_FLECHA draw while a pending contextual action is shown (conditions: report §5).
- Byte checks before installation:
  - `0x636F30` (0x88 bytes: the whole function);
  - the call target;
  - `0x636D60` (0x20), `0x635170` (0x20), `0x6351EA` (0x1B), `0x625F40` (0x14), `0x647C10` (0x20).
- First-draw checks: report §5.
- Alternatives rejected:
  - drawing with a DLL blitter after the game's draw: needs the lock, pitch and save-under replicated, and a second draw path;
  - replacing the cursor record's image pointer: a game-state write, which affects all users of the record;
  - an extra cursor record: needs the game's resolve tables.

### G.14.5 Decoy cursor composition (implementation, not game behaviour; superseded by the layout rule D108, G.15.5)
- The arrow = the common shape of the four arrow cursors (8-connected from the tip; 301 px), placed with its tip at (1,1); indices and translucency from C_TIERRA.
- The art = `SENUEL.RLE` area-averaged to 20×28, snapped to colours the art uses; coverage ≥ 40 % → pixel; mostly-translucent source → `FE` run. Placed at (22,4).

### G.14.6 Arrow keys are camera-only in play (Strongly supported: static)
- `FUN_0062BBA0` (input pump) polls `GetKeyState` for VK 0x25–0x28 (held bits used by the camera scroll).
- `FUN_0063DA40` maps them through the override table `0x772FE0` to internal codes: VK_UP → 0xFFFFFFE4, VK_LEFT → 0xDD, VK_DOWN → 0xDC, VK_RIGHT → 0xDB.
- The engine's key path `FUN_00602320` → `FUN_00600A90` checks the global hot-key table `0x772438`, which has no row with these codes. Its rows are:
  - P pause, 0xEB Tab, 0xEC/0xE7 PgUp/PgDn chat, 0xFF ESC;
  - 0–9 commandos, F-keys, Shift/Ctrl combinations, developer rows.
- After the table, only unmodified letters A–Z become item hot keys.
- Menu screens (`FUN_00585970`, `0x5A5D00`, `0x5A76E0`, `0x49DCD0`, …) use the arrow codes, but not gameplay.
- Alternatives: a mission-specific use of the arrow keys was not found (Unknown for later missions); the runtime tests show only camera movement.

### G.14.7 Decoy placement (Strongly supported: static + 3 runtime samples)
- `FUN_00431430` (thiscall; the decoy drop of `ClassAUManejaSegnuelo`) tries angles k·22.5° for k = 0..15 with `thunk_FUN_00559ED0(unit, angle, 0)` until one is accepted.
  - It then adds a float read through `FUN_00616EE0` (a plain float getter; the facing angle is the likely field: Hypothesis), sets the motor angle (`MSGO_MOTOR_SETANG`) and the physics (`MSGO_MOTOR_BORRAFISICA`).
- `FUN_00559ED0` places the object at distance `radius(unit) + radius(object) + 1` (`+0x54` fields) in that direction. It rejects the spot if:
  - the height difference reaches 20;
  - or the ground plane does not fit.
- Runtime: 20.8–21.5 units from the commando. Two of three samples lie within 6° of the walking direction; one is 135° off (a blocked spot rotated in 22.5° steps).

## G.15 Stage 5.5 static findings: the shovel, terrain sectors, the "seen" latch, the knapsack while dug in (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI; runtime: F.19)

### G.15.1 The shovel action `ClassAUCamuflarse` (RTTI name; Confirmed: vtable + disassembly)
- Vtable `0x6DC90C` (RTTI), constructor `0x423350`. Knapsack slot item type 0x21, ACCION 0x35, DISPONIBLE 1, BEMPIEZAACTIVA 1, PARAM empty; hot key F. Key and knapsack click both reach `OnCommand 0x5EB370(5, 0x21, 0)` (C.1, G.9).
- Slots used (thunk → target):

| Slot | Thunk | Target | Role (analyst-assigned) |
|---|---|---|---|
| +0x0C | 0x40CFBD | 0x4234C0 | per-step update |
| +0x28 | 0x40A24F | 0x423090 | CanInterrupt (voice 2, returns 1) |
| +0x2C | 0x40C3EC | 0x4230B0 | finished = phase `+0x28` == 0 |
| +0x30 | 0x403DD7 | 0x4231D0 | activate |
| +0x34 | 0x408940 | 0x423010 | cancel (come out) |

- **Activate `0x4231D0`** (thiscall on the action; the unit through vtable `+0x40`):
  - clears `+0x28`/`+0x2C`;
  - `sec = [unit+0xE4]`; if `sec != 0 && [unit+0x230] == 0 && *sec == 2`: phase 1 and voice 2;
  - otherwise voice 3 and phase stays 0: the order is refused and reports finished at once.
  - This is the game's whole eligibility rule. It reads only the commando's **own current sector**: type 2 and "not seen". The destination does not exist for the shovel (it acts in place).
- **Step `0x4234C0`:**
  - phase 1: animation "CAMUFLARSE", `+0x30` = 4, phase 7;
  - phase 7: counts `+0x34` up to `unit+0x3D0` (60 in mission 1, ≈ 3 s), then phase 4; if `unit+0x230` becomes non-zero during phase 7: voice 3, `unit+0x21C` = 0, phase 6;
  - phase 4: removes the unit from two element lists (`0x6199D0`, `0x619940`), `unit+0x21C` = 1, phase 5;
  - phase 5: dug in, persists; if `action+0x2C` bit 1 is set → its own cancel;
  - phase 6: back into the lists → phase 0.
- **Cancel `0x423010`:** if phase 5, back into the lists (`0x619980`, `0x619830`) and voice 2; `unit+0x21C` = 0; phase 0. It is reached by the panel's right-click path (`FUN_005DFF80`, G.11) through CanInterrupt + Cancel.
- No other activation path, no destination and no terrain test besides the one above was found in the action.

### G.15.2 The unit's terrain sector (Confirmed: static + runtime)
- `unit+0xE4` = pointer to the terrain sector the unit stands in. Writers `0x4E5DA0` and `0x5377F0`, called from `FUN_00612B50` / `FUN_00612DD0` (sector lookup by position, via the grid `FUN_006115F0`).
- Sector record (stride 0x74; field names analyst-assigned):
  - `+0` type: 0 LAND, 1 WATER, 2 SNOW, 3 DEEPWATER (names from the debug printer's strings);
  - `+0x14` edge count, `+0x18` edge records (0x20 bytes each: `+0` start vertex*, `+4` end vertex*);
  - `+0x50` flags (0x80 walkable in all mission 1 snow sectors; 0x4/0x8 not walkable, as used since Stage 4.1);
  - `+0x54..+0x60` bounding box.
- Sector map `*(*(0x7B72F0)+0x150)` (also cached at `0x776FA8`): `+4` array, `+0x14` count; a second array `+8`/`+0x18` (empty in mission 1); `+0x3C` grid.
- The world mouse's sector under the pointer `0x7B7328+0x16C` comes from the same lookup (G.10/G.14). It is read-only for the DLL, so the shovel offer uses **the same sector record the game will store in `unit+0xE4` when he stands there**.

### G.15.3 The "seen" latch `unit+0x230` (Strongly supported)
- Written by `0x55C0A0` as a copy of flag 0x2000 of `unit+0x228` (FL_VISTOAUX in the debug printer `0x55CF80`).
- `FUN_005B7440` (an enemy's view pass) sets 0x2000 on allied units in its view (FL_VIS_ALIADO).
- Interpretation: "the commando is currently seen by an enemy". It refuses the shovel and interrupts the dig. Alternative: a wider "noticed" state. Both refuse the same way, and the mod only copies the game's test.

### G.15.4 The knapsack while dug in (Confirmed: runtime fields; static path C.1)
- Knapsack menu at `InterfaceCtl(engine+0x1428)+0x320`: buttons `+0x7C` array, count `+0x11C`; per button id `+0x2C`, enabled `+0x3C`, key `+0x128`.
- The hot-key path `0x564ED0` acts only on an enabled button. While dug in, every Green Beret button except the shovel (0x21) is disabled by the game.
- `OnCommand 0x5EB370` itself does not check the button: a direct call **bypasses** the disabled buttons (runtime: F.19.4). The DLL must therefore not call it while the shovel order is active.

### G.15.5 Cursor box size: why the composite stays 42×32 (Confirmed: decompilation and disassembly; names analyst-assigned)
- The cursor manager is the display object of G.14.1 (`this` of `0x636F30`). Fields used: `+0x38` sprite, `+0x3C/+0x40` box position, `+0x44/+0x48` box width/height, `+0x4C/+0x50` hotspot, `+0x54..+0x60` previous box, `+0x64` save-under buffer.
- **Set cursor `FUN_00637230`** (called when the game selects a cursor image; reinitialises only if the image id `+0x10` or the hotspot changes):
  - builds a new sprite for the image; sprite `+0x20/+0x24` = image width/height (`+0x4C/+0x48`);
  - box `+0x44/+0x48` = that size; frees and reallocates the save-under buffer `+0x64` = width × height × 2 bytes; then redraws (`0x636FC0(1)`).
- **Save `FUN_006357D0` / restore `FUN_00635880`:** copy exactly the box `+0x3C..+0x48` from/to the screen through `+0x64`.
- **Mouse-move redraw `FUN_00637390`:** a temporary buffer of the union of the old and new boxes; restores the old box, saves the new box, draws the sprite clipped to the box size, writes the union back.
- **Per-frame draw `FUN_00636FC0`:** draws the sprite with the box's rectangle (sprite `+0x18..+0x2C`).
- H-2 substitutes the image only at the draw call (`0x636FAA`). When the Move cursor is selected, the box, sprite rectangle and save-under have already been sized from `C_FLECHA.RLE` (42×32). A larger substitute would be clipped to 42×32, or (where not clipped) leave pixels outside the saved box that the restore does not remove.
- **Consequence:** a larger contextual cursor needs either game-state writes (box, sprite rectangle, buffer) or a hook at set time (`0x637230`). Both are outside the current approval. Equipment art therefore fits the native 42×32 box (D108).
- The native Move cursor has its own star in the free pocket right of the arrow's shaft (C_FLECHA minus the arrow: 149 px, bounding box x 23..41, y 13..30). That pocket is the room for equipment art: with a 2 px gap, at most 16 rows for the shovel and 22 rows for the narrower decoy (`cec_artpreview` measurements).

## G.16 Stage 5.6 static findings: the Hand, the body list, carrying and dropping (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI or game strings; runtime: F.20)

### G.16.1 The Hand `ClassAUCoger` (RTTI name; Confirmed: vtable + decompilation)
- Vtable `0x6DCB9C`; knapsack item 0xF, slot action 0x2D, hot key H.
- Slots:
  - `+0x0C` step `0x4253E0`;
  - `+0x10` message handler `0x4248A0`;
  - `+0x28` CanInterrupt `0x4244B0` (returns 1);
  - `+0x2C` finished `0x424510` (phase `+0x160` == 0);
  - `+0x30` activate `0x424480` (phase 1);
  - `+0x34` cancel `0x4244C0`;
  - `+0x38` invalid `0x424580` (`+0x16C` == 0);
  - `+0x3C` target test `0x4245A0`.
- **Target test `0x4245A0(pick)`** (decides CUR_COGER vs CUR_NCOGER): `+0x16C` = 1 if either
  - `pick.elem+0x238 & unit+0x308` (elements the commando can act on: bit 1 bomb, 2 Zodiac, 4 decoy, 8–0x80 other), or
  - `unit+0x304 & 0x20` (can carry bodies) **and** the body finder `FUN_00598360(engine, pick+0x1C, pick+0x20)` (map point) returns a body.
- **Handler `0x4248A0`:**
  - `MSGA_ACTUASOBREELEMENTO`: eligibility `0x424520` (`elem+0x238 & unit+0x308`) and `unit+0x138 == 0` → target `+0x178`, walk to the element, phase 2.
  - `MSGA_ACTUASOBREPUNTO`: if `unit+0x304 & 0x20`, the body finder at the point → `+0x17C` = body; walk, phase 3.
- **Step:**
  - Phase 2 aborts if the target is gone, `target+0x134 != 0` (inside a container: carried) or FL_MUERTO.
  - Phase 3 → `0x424CD0` (turn to the body) → phase 5.
  - Phase 5, body: `Send(-1, unit id, MSG_SOY_UN_MUERTO, body, 0)`. Element: `0x424EA0` dispatches on `elem+0x238 & unit+0x308`: 1 `MSG_SOY_UNA_BOMBA`, 2 `MSG_SOY_LA_ZODIAK`, 4 `MSG_SOY_UN_SEGNUELO` (decoy), 8–0x80 `MSG_ACTUASOBRE`. Then Cancel.
- Interpretation (Strongly supported): the Hand is one action for bodies **and** liftable elements (the decoy, bombs, the Zodiac). For bodies the click is an "act on point", so the game's own approach (its pathfinding) brings the commando to the body.

### G.16.2 The body finder `FUN_00598360` and the body list (Confirmed: decompilation)
- `thiscall`, `this` = engine `*(0x7812B8)`; arguments = map point.
- It iterates the list `engine+0x14C8`: count `+0x14D4`, array `+0x14D8`, terminated by `-1`, zero entries skipped.
- Hit: the point lies inside the element's rectangle `+0xE8,+0xEC,+0xF0,+0xF4` (x ≤ px < x+w, y ≤ py < y+h). The largest world y `+0xC` (frontmost) wins; the replacement needs a strictly larger y.
- **No visibility, carried or compartment check.** The test alone would expose a hidden body; the DLL adds the conservative rule (G.16.5).
- Filling:
  - At death, `ClassAcMuerte` `0x5129D0` → `0x59B210` adds the unit. Exceptions: its sector `+0xE4` has type 3 DEEPWATER (then `0x559340`), or its profile name `+0x140` is "PERRO" (dogs).
  - Save writes the list (`0x5986E0`); load restores it (`0x56BE10`, caller `0x56C960`).
- Runtime: friendly commandos' bodies are added too (F.20.6).

### G.16.3 Carrying `ClassAUGarfio` (RTTI name; Confirmed: vtable + decompilation)
- Vtable `0x6DD0AC`, action 0x37.
- Slots:
  - `+0x0C` step `0x42A290`;
  - `+0x10` handler `0x429E40`;
  - `+0x28` CanInterrupt `0x429940` (returns 1);
  - `+0x2C` finished `0x429950` (phase 0);
  - `+0x30` activate `0x429920` (phase 1, `+0x170` = 0);
  - `+0x34` cancel/drop `0x42A950`.
- The commando's bicho handler `0x560BF0`, on `MSG_SOY_UN_MUERTO`, calls `0x560100(AuGarfio)`:
  - the unit's order `unit+0x33C` is interrupted and cancelled (its `+0x28`, `+0x34`);
  - the carry order is activated;
  - `unit[0xCE] |= 8`.
- Handler:
  - `MSG_SOY_UN_MUERTO`: body → `+0x170`, phase 2.
  - Element and point clicks go to slots `+0x5C`/`+0x60`: he walks while carrying, and the order stays the carry order.
  - `MSGA_IMPACTO` in phase 3 → Cancel: hit while carrying, he drops the body.
- Step:
  - Phase 2: when `0x55ACA0` is ready and `body+0x134 == 0` → animation "LLEVARMUERTO". `0x559D60` attaches the body (`body+0x134` = `unit+0x130`). Then `MSGA_ARMA_DESENFUNDADA`, walk animation "ANDAR", phase 3.
  - Phase 3: carrying.
- **Every new order** (a knapsack item then a click, or another Hand) goes through `0x560100` and so cancels the carry order first: the body is dropped. This is why the DLL must not select anything automatically while carrying (D114).

### G.16.4 Dropping (Confirmed: decompilation; runtime F.20.4)
- Cancel `0x42A950`, in phase 3, runs the drop check `0x42A490`:
  - it tries 8 directions at 45°;
  - each uses `0x559ED0`: distance = radius sum + 1; the height difference must be < 20;
  - on success: `MSGO_MOTOR_BORRAFISICA`, `+0x170` = 0, `MSGA_ARMA_ENFUNDADA`.
- **If no placement fits, the body is not dropped** (the order stays). Confirmed in the decompilation of Cancel `0x42A950` (2026-12-20):
  - if phase `+0x160` is 3 and `0x42A490` returns 0, it skips the reset (`+0x160` = 0, end of the order) and only calls `+0x40(2)` and `0x55F9A0`; the carry order stays in phase 3 with `+0x170` set.
  - So a refused drop leaves the commando carrying, and the DLL's guard (the order is `ClassAUGarfio`, phase ≠ 0) stays on.
- What refuses one placement (`0x559ED0`, per direction; decompilation, names analyst-assigned):
  - the body must be attached to this commando (`body+0x134 == unit+0x130`);
  - distance = the two radii `+0x54` + 1; the terrain heights at the spot (`0x610BA0`) must not differ by 20 or more;
  - the sector there (`0x612DD0`) must exist, and the straight line from him to the spot (`0x6122C0`) must not cross a NOTRANSITABLE sector (flags `& 4`) or climb too steeply;
  - the body's shape must pass the physics collision test `0x440D90` → `0x440270`.
- Runtime search in Mission 1 (sector survey of the start screen through the game's pointer sector, 2026-12-20): the forest is one NOTRANSITABLE block; the only enclosed spot is a notch about 12–36 px wide north of the start, open to the south. No spot blocked in all 8 directions was found (F.20.8).
- Callers of Cancel:
  - the panel right-click handler `FUN_005DFF80` (CanInterrupt + Cancel);
  - `0x560100` (a new order);
  - `MSGA_IMPACTO`.
- **No destination drop exists:** the drop is always beside the commando, where he stands. There is no "drop" item and no drop cursor: the cursor table `0x7B3640` (47 names) has CUR_MANO, CUR_NMANO, CUR_COGER, CUR_NCOGER and CUR_ARROW, but nothing for dropping.

### G.16.5 The DLL's Hand rule (implementation, not game behaviour)
- `cec_target.c` reproduces `FUN_00598360` read-only over the same list (`t->hand`).
- `cec_hand_body_ok` (pure, unit-tested) offers the Hand only if all of these hold:
  - the commando can carry (`+0x304 & 0x20`);
  - the game's finder result is the **same element** as the body the conservative 4.2 rule accepts (`cec_body_eligible`: FL_MUERTO, VISIBLES `+0x38 & 0x10`, compartment `+0x138 == 0`);
  - it is an enemy soldier's body (kind 1);
  - it is not carried (`+0x134 == 0`).
- In `cec_main.c`:
  - no living pick over it (target class `enemy-dead`);
  - the knapsack's Hand button is enabled (`+0x3C`, G.15.3).
- Anything else (a hidden body in front, the commando over the body, a friendly body): no Hand, original behaviour.
- Limitation: elements the Hand lifts through `+0x238` bits (the decoy, bombs, the Zodiac) are not offered (§9 of the 5.6 report).

## G.17 Stage 5.7 static findings: decoy on/off, the Hand on the decoy (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI or game strings; runtime: F.21)

### G.17.1 Decoy on/off (Confirmed: decompilation + runtime F.21)
- Items `IT_ACTSENUELOOFF` 0x26 and `IT_ACTSENUELOON` 0x27 (item table rows `0x771D18`/`0x771D40`, key I) share the decoy's knapsack action 0x33 (RTTI `ClassAUManejaSegnuelo`).
- `FUN_00430ff0` (thiscall, the decoy action; arg = a command string):
  - accepts "ACTIVA" or "DESACTIVA" (any other string returns 0);
  - picks from its list (`this+0x2C` array of 0x2C-byte entries, count `this+0x28`) the entry with the smallest non-zero `[10]` (Hypothesis: the oldest deployed decoy);
  - sends `MSG_SEGNUELO_ONOFF` to that decoy (`FUN_00616450(-1, decoy id, msg, 0, 0)`). There is no distance check, so this is a remote switch;
  - swaps the knapsack buttons: ACTIVA enables 0x27 and disables 0x26 (via vtable `+0x40` and `thunk_FUN_0055ef20`/`0055ef40`); DESACTIVA does the reverse;
  - then updates item 2 (`thunk_FUN_0055f9a0`). Unknown: what this refresh does.
- The decoy element's handler `FUN_005289d0`:
  - `MSG_SEGNUELO_ONOFF`: if `+0x38 & 4` is clear → `FUN_006195e0` (on; `this+0x2C = this+0x28 = 1`, `thunk_FUN_005da490`, `thunk_FUN_005d9840(1)`); else → `FUN_006197b0` (off; `this+0x28 = 0`, `thunk_FUN_005d9840(0)`);
  - `MSG_ACTUASOBRE` → replies `MSG_SOY_UN_SEGNUELO` (the Hand's retrieval handshake);
  - `MSGA_SALIDADECONTENEDOR` → off; `MSGA_ENTRADAENCONTENEDOR` → `thunk_FUN_005d9840(0)`.
- Consequence for CEC (D120):
  - on/off is in-place, like the decoy drop: selecting it (OnCommand, hot key I) switches at once;
  - a wheel offer would switch the decoy by scrolling;
  - a click over the decoy always performs the selected native action (Hand: retrieval).
  - So a contextual on/off needs click interception or a new interaction design. Not implemented; the original I is unchanged.

### G.17.2 The Hand on the decoy (Confirmed: decompilation `0x4245A0` + runtime F.21)
- The Hand's target test `FUN_004245a0`: first branch `elem +0x238 & unit +0x308` (G.16.1).
- The deployed decoy has `+0x238 = 4`. The Green Beret's `+0x308 = 0x84`, the Marine's `0x2`, the Driver's `0`: only the Green Beret's Hand takes the decoy.
- CEC rule `cec_hand_decoy_ok`, all of which must hold:
  - that bit test;
  - kind 1 with `FL_VIS_SENUELO` (0x100) and not `FL_MUERTO`;
  - VISIBLES (`+0x38 & 0x10`);
  - outside (`+0x138 == 0`);
  - not held (`+0x134 == 0`);
  - plus the Hand button enabled.

## G.18 Stage 6.1 static findings: mission passwords, ground-deployed equipment (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI or game strings; runtime: F.22)

### G.18.1 Mission passwords (Confirmed: decompilation + in-game acceptance, F.22.1)
- NEW GAME → PASSWORD (menu point 245,373) edits a 5-character buffer `0x7AF550` (reset to `-----` by `0x5A7D60`; `ClassLineaPassword`, RTTI, vtable `0x6F42C0`). Submit: `FUN_005A99C0` → `FUN_005BE190` → `FUN_005BE030` → decoder `FUN_005BDE20`. `JONnn` codes are accepted only in a developer mode (`FUN_005BDAD0`), not used.
- Decoder: alphabet `0x76D680` (`P4JBCN3YV8FGH2IA6KLT1XWDMO7Q9ER5SUZ-`), constants K1 `0x76D6A8` = 0x4C404C40, K2 `0x76D6AC` = 0x414C4558. v = Σ index(cᵢ)·35ⁱ over the first four characters; the fifth is a checksum character `alphabet[((v>>15)+(v>>10)+(v>>5)) & 31]`; t = K1 ^ v, x = t & 0xFFFFF (complemented when t & 1), y = (x >> 1) ^ K2, u = y & 0x7FFFF with the parity of t & 1; `(u >> 13) / 20` must be 0..2 and `(u >> 13) % 20 + 1` is the list index. `FUN_005BDC30` maps '0' to 'O'.
- The list index skips the six tutorials of `MISIONES.DAT`: index m loads campaign mission NUMMISION m + 1 (runtime: QN9GN → index 3 → mission 4, `MAPA0002`). Codes are computed from the exe by `mod/tests/mission_codes.py` (no codes stored; nothing written).
- NUMMISION → map (`MISIONES.DAT`): 1 0000, 2 0001, 3 0003, 4 0002, 5 0006, 6 0007, 7 0018, 8 0008, 9 0009, 10 0004, 11 0015, 12 0013, 13 0005, 14 0019, 15 0016, 16 0010, 17 0012, 18 0011, 19 0017, 20 0020.
- Quick save: `QLOAD.SAV` is written/read by `FUN_005731d0` and `FUN_00594d10` (`MSG_GRABASCRIPT` / `MSG_CARGASCRIPT`); the key binding was not established (Unknown; not needed: the password path starts any mission in about 50 s).

### G.18.2 The trap (Confirmed: decompilation; runtime F.22.3)
- `ClassAUManejaCepo` (RTTI, vtable `0x6DD78C`): step `+0x0C` → `0x430830`, finished `+0x2C` → `0x42FFC0` (`[ecx+0x28] == 0`), Activate `+0x30` → `0x42FF50`.
- Activate: only PARAM `SUELTA` (the knapsack slot's PARAM, F.22.2) sets phase `+0x28` = 2; any other PARAM does nothing.
- Step: 2 = find the held trap by name (`FUN_00557C40`) and put it down (`FUN_004303B0`: the decoy's placement `FUN_00559ED0`, radius sum + 1, 16 directions × 22.5°; element kept at `+0x54`) → 5 turn (±5° or a countdown) → 6 `PONEBOMBA` animation → `FUN_00559340(1)`, finished. No placement possible → finished at once. Phases 3/4 = picking a trap up, reached only by `MSG_SOY_UN_CEPO` (`0x4306E0` → `FUN_00430200`), never by the knapsack item.

### G.18.3 Time bomb and remote bomb (Confirmed: decompilation; remote bomb runtime F.22.3)
- `ClassAUManejaBomba` (RTTI, vtable `0x6DD6B4`): step `+0x0C` → `0x42EBE0`, finished `+0x2C` → `0x42E670` (`[ecx+0x38] == 0`), Activate `+0x30` → `0x42FED0`. Bomb entries: array `+0x28`, count `+0x2C`, 0x40 bytes each (`+0` element, `+0x2C` held, `+0x3C` placing order).
- Activate: PARAM `ACTIVA`/`EXPLOTA` → `FUN_0042FA50` = remote detonation of the oldest placed bomb (`MSG_MANIPULA_BOMBA`); PARAM `SUELTA` → `FUN_0042F030`: a held bomb is put down at once (`FUN_0042E820`, the same placement `FUN_00559ED0`), phase `+0x38` = 4; any other PARAM → `FUN_0042EE40` = pick a placed bomb in reach up (phase 2).
- Step: 4 turn → 5 `PONEBOMBA` animation → entry no longer held; with `+0x34` set (the time bomb) `MSG_MANIPULA_BOMBA` starts it → finished.
- The DLL calls only the `SUELTA` path (slot PARAM checked before every call); detonation (`ACTIVADOR` 0x0D, key A, PARAM `ACTIVA`) stays the player's original key or button.

### G.18.4 Item art (Confirmed: archive)
- Knapsack art per item (item table `0x771868`): trap `CEPO.WAD\CEPO.RLE` 90×103, time bomb `CARTUCHO.WAD\CARTUCH.RLE` 67×31, remote bomb `CARTUCH2.WAD\CARTUCH2.RLE` 41×103.
- The item table names the palettes `P_CARTUC.PAL` and `P-CARTU2.PAL`; the WADs hold `P-CARTUC.PAL` and `P_CARTU2.PAL` (hyphen and underscore swapped). The DLL uses the names the WADs hold.
- At the approved 16-row standard (D110) the trap composes 14×16 and the remote bomb 6×16. The time bomb (wide, 67×31) is 35 px wide at 16 rows and does not fit beside the arrow in the native 42×32 box (not even at 10 rows): no cursor (D127).

## G.19 Stage 6.2 static findings: WAD palettes, arrival radius, Hand on objects, first aid, grenade, remaining equipment (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI or game strings; runtime: F.23)

### G.19.1 WAD palette records (Confirmed: decompilation; corrects G.13.4)
- WAD reader `FUN_00624FB0`: 400-byte header, a u32 palette count at offset 400, then the palette objects (`FUN_006276E0` → `FUN_006265C0`: **0x200 bytes of RGB565 into `+0xA4`, then 13 bytes of name**), then a u32 image count and 0x58-byte image objects.
- A record is {512 data, 13 name} at `404 + k·525`: the name **follows** its data. Records without a name are shared palettes.
- G.13.4 read the palette right after the name, i.e. the next record's data (or the image directory). That caused the green noise in the trap and remote bomb cursors (6.1 build): image bytes read as colours. The decoy and shovel took the following unnamed record, a real palette but the wrong one. With the right record they keep their shapes (alpha unchanged) and are brighter (shovel mean 34 → 58, decoy 58 → 78).
- Checked on all five WADs used: count 3 (`SENUELO.WAD` 5); the u32 after the records equals the image count.

### G.19.2 Arrival radius (Confirmed: decompilation + disassembly)
- The Goto `ClassAUGoto` embeds a path follower at `+0xA4` (`lea edi,[esi+0xA4]` at `0x41E4FC`, then `call 0x40ED04` → `0x48CC80`: state 2 complete; `0x48CC70`: 1 in progress).
- Follower fields: goal point = Goto `+0xBC/+0xC0` (z `+0xC4`), unit at Goto `+0xE0`, path at `+0x104`.
- `FUN_0048D750` sets "complete" when a path exists and |unit − goal|² < 100: **a 10-unit completion radius**. `FUN_0048DFB0` sets it when the last waypoint equals the goal.
- Base step `0x41E4E0`, flags `+0x2C`:
  - bit 1 (path complete) and bit 4 → arrival callback `+0x50`.
  - Bit 8 (`0x41E57E`–`0x41E5E3`): `edi = [esi+0x1C]` (the unit); the distance from the unit `+8/+0xC` to the destination `+0x30/+0x34` is compared with `unit+0x54 × 1.2` (double at `0x6DC260` = 1.2); closer → arrival.
  - Bit 2 (blocked) → voice 3, failure (never arrival). 0x20 → stop / failure.
  - The flags are set and cleared in the same step, so they cannot be observed afterwards.
- So the arrival flag positively excludes obstruction and cancellation. An arrival up to max(10, 1.2 × `unit+0x54`) from the goal is the game's own completion rule. `unit+0x54` = 10.0 for every commando seen (F.23), giving 12.
- Alternative not excluded: a substitute goal (the game re-targets an unreachable point). This is distinguishable because the follower goal is then not the accepted destination.

### G.19.3 Hand on objects (Confirmed: decompilation)
- Action registry `0x7AF978`, 0x24-byte entries; `+0x18` selects unit `+0x308` and element `+0x238`, `+0x1C` selects unit `+0x304` and element `+0x23C`.
- The Hand target test `0x4245A0` accepts an element when `elem+0x238 & unit+0x308` is non-zero (besides the body rule, G.16). Eligibility `0x424520` also needs `unit+0x138 == 0`. The order walks to the target first.
- Arrival `0x424EA0` switches on the **exact** AND value. Any other value does nothing.

  | Value | Object |
  |---|---|
  | 1 | bomb |
  | 2 | Zodiac |
  | 4 | decoy |
  | 8 | grenades |
  | 0x10 | SMG ammunition |
  | 0x20 | rifle ammunition |
  | 0x40 | trap |
  | 0x80 | barrel |
- Unit `+0x308`:

  | Commando | Value |
  |---|---|
  | Green Beret | 0x84 |
  | Marine | 2 |
  | Sapper | 0x141 (mission 3) / 0x149 (mission 4) |
  | Sniper | 0x20 |
  | Driver | 0x10 |
  | Spy | 0 |
- Trap: `MSG_ACTUASOBRE` → `0x4F35D0` → `MSG_SOY_UN_CEPO` → `0x560100(ClassAUManejaCepo, "")`, with no owner check.
- Bomb: `MSG_SOY_UNA_BOMBA` → `FUN_0042EE40` picks the **first unheld bomb in his own list within reach**, not necessarily the clicked one; there is no armed check.
- Zodiac: `MSG_SOY_LA_ZODIAK` → `ClassAUManejaItem` (vtable `0x6DD5F4`, PARAM `IT_BALSA`) folds it.
- Phase 2 aborts if the target is held (`+0x134`) or dead/destroyed (`+0x228 & 0x1000`). Cursors: `CUR_COGER` 0x17 / `CUR_NCOGER` 0x16.

### G.19.4 First aid, grenade, pliers (Confirmed: decompilation)
- **First aid** `ClassAUBotiquin` (vtable `0x6DC72C`, action 0x39, item 0x45 K), Goto-derived.
  - Valid target: a kind-2 commando with health `+0x1F0` < maximum `+0x1F4`.
  - Walks to the patient and heals 34; 6 uses (`+0x178`). Cursors `CUR_BOTIQUIN` / `CUR_NBOTIQUIN`.
  - Target test = vtable slot 15 `0x4216C0`: verdict `+0x16C` = 1, set to 0 when the target's kind is 2 and health `[0x7C]` < max `[0x7D]` (`+0x1F0/+0x1F4`); slot 14 `0x4216B0` returns it. **No self exclusion** (runtime F.23: self-treatment heals).
  - The verdict is refreshed only by pointer evaluations: right after a selection the game draws `CUR_NBOTIQUIN` until the pointer is evaluated (as the knife, G.12).
- **Grenade** `ClassAUDisparar` (vtable `0x6DCEBC`, action 0x28, item 0x06 E).
  - Any ground point within 300 units (`0x6DCEB4`); no line-of-throw or friend check.
  - Out of range: refusal voice, no walk. It stays armed while ammunition remains. Cursors `CUR_GRANADA` / `CUR_NGRANADA`.
- **Pliers** `ClassAUAlicate` (vtable `0x6DC5BC`, action 0x36, item 0x22 W).
  - Zone polygon test `FUN_006190A0`. Only the mission logic `ClassIntendencia03` cuts fences (`FRIE1/2/3`).
  - The cursor can be valid where nothing can be cut. **No game rule for "cuttable here" was found → deferred.**

### G.19.5 Zodiac, vehicles, climbing, remaining items (Strongly supported: decompilation)
- **Zodiac** deploy: `ClassAUManejaItem` puts it beside the commando (`0x559ED0`). The water condition and the PARAM for "deploy" were not established → **contextual deploy deferred**. The fold is covered by G.19.3.
- **Already native and contextual (no CEC work):**
  - vehicle entry (`CUR_USAR`, `ClassAUUsar` vtable `0x6DD95C`);
  - ladders (`+0x23C` 0x101);
  - ice-axe walls (`CUR_PIOLET`, `FUN_005DFFE0`).
- **Act on selection** (unsafe for automatic or wheel selection): diving suit 0x0E, uniform 0x1E, crouch/stand 0x46/0x47, detonator 0x0D.
- **Insignia** `ClassAUInsignia` (vtable `0x6DD23C`, 0x24 D): Goto-derived; targets any element; its button is enabled only while the Spy is disguised.
- **BEL equipment per commando** (from the `.MIS` knapsacks; expansion-only items excluded):

  | Commando | Equipment |
  |---|---|
  | Green Beret | knife, pistol, decoy, decoy on/off, shovel, Hand, ice axe |
  | Marine | knife, pistol, harpoon, Hand, Zodiac, diving suit |
  | Driver | pistol, SMG, Hand, first aid |
  | Sniper | pistol, rifle, Hand, first aid |
  | Sapper | pistol, Hand, trap, time bomb, remote bomb + detonator, grenade, pliers (mission 3) |
  | Spy | syringe, pistol, Hand, insignia, uniform, first aid |

## G.20 Stage 6.3 static findings: quick save, Zodiac, diving, disguise, insignia, pliers (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI or game strings; runtime: F.24)

### G.20.1 Quick save / load (Confirmed: disassembly + runtime)
- `FUN_00594D10` resolves the message ids `MSG_GRABASCRIPT` (0x6E2C54) and `MSG_CARGASCRIPT` (0x6E2C40) by name (`0x40CB0D`), compares them with the incoming key message, and writes/reads `QLOAD.SAV` (0x6F23B0; also `FUN_005731D0`). The manual binds them to Ctrl+S / Ctrl+L.
- Ctrl comes from `GetKeyState` (A_input), so posted key messages do not trigger it; SendInput does (runtime F.24). The file goes to My Documents\Pyro Studios\Commandos\OUTPUT (slots `0000000.SAV`…, quick save `QLOAD.SAV`).
- Mission order: `MISIONES.DAT` (NUMMISION n → MAPA file; `mission_codes.MISSIONS`). Spy starts disguised (`EMPIEZADISFRAZADO 1`) in missions 9, 11, 12, 17.

### G.20.2 Zodiac and diving (Strongly supported: decompilation)
- Zodiac `ClassAUManejaItem` (0x6DD5F4) **acts on selection**: activate 0x42E5C0 (gate 0x42DC20: phase 1, token, `unit+0x134 == 0`). Fold vs deploy by proximity (0x42E380: a boat named by `+0x28` within `unit+0x17C`, no occupants → fold; else deploy).
- Deploy 0x42DC90 → 0x559ED0: beside the Marine (unit radius + boat radius + 1), facing first, then ±11.25° steps (32 directions); each candidate needs height difference < 20, a sector, a clear line and the shape test (boat collider `SimBalsa` 0x6DF9EC slot `+0x44` 0x45D990: sector type 1/3 without flag 4). All fail → refusal voice, no walk.
- No native read-only "would deploy here" predicate; a contextual move-to-shore needs a sector-at-point lookup (0x612B50, thiscall on `*(0x7B72F0)+0x150`, or a reimplementation of its bounding-box + polygon test 0x610870): a new mechanism (D142).
- Diving suit `ClassAuBucear` (0x6DC834): instant on selection (0x422B10), only when every sector he stands on is type 1 (shallow water); `MSGO_MOTOR_SETBUCEAR`; unit `+0x228 |= 0x20000|0x800000`; order `+0x160 = 1` while diving. While diving, the target test 0x422030 accepts elements with `+0x23C & 0x2000` (native click).
- Boarding: the state-2 hover 0x5E0F10 → 0x5DE3F0 shows `CUR_USAR` on elements with `+0x23C & unit+0x304` (`ClassAUUsar` 0x6DD95C). The deployed boat has `+0x23C = 0x3008/0x300C`: every commando gets "use" on it.

### G.20.3 Disguise, uniform, insignia (Confirmed unless noted: decompilation)
- Uniform `ClassAUDisfraz` (0x6DCCAC): in place, no target, sends `MSGA_PONTE_EL_DISFRAZ` the next step and finishes; available only after the disguise was lost (`MSGA_DISFRAZ_VISIBLE(1)`) and not while seen (`+0x230`): U is the re-disguise.
- Acquisition: a world `ClassAcUniforme` element (0x6EFB38) through the native "use" (`ClassAUUsar` → `MSG_ACTUASOBRE` → `MSGA_DISFRAZATE`), `CUR_USAR` (Strongly supported).
- Disguise state: `ClassAcSerEspia` (0x6EEE48) `+0x30` disguised; it enables/disables knapsack item 0x24 (insignia) (0x55EF20 / 0x55EF40).
- Insignia `ClassAUInsignia` (0x6DD23C): target test 0x42B0C0 (any element); click 0x42B280 walks to the element (phase 3), within ~40 faces it (phase 2), then sends `MSGA_ECHAR_CHARLA` every step (phase 4); it never finishes by itself (right-click or a new order ends it). Receivers: enemy AI only (patrol, sergeant, Bap/Banpe).

### G.20.4 Pliers (Confirmed: decompilation)
- `ClassAUAlicate` target test 0x420460: verdict `+0x170` = any polygon of type `+0x168` (TIPOPOLYSEL) under the point (`FUN_006190A0`), in any mission. The click 0x420670 asks the mission logic (`*(engine+0x1454)` vtable `+0x24`) and walks even when the answer is 0.
- Only `ClassIntendencia03` (0x6E0BF4, mission 3) overrides that query (0x46CD00): FRIE1/2/3 → VALLA3/2/1 (table 0x7515D8), a segment containing world x, at most 30 cuts; the cut itself ('SNAP' 0x46D850) needs `logic+0x33BC == 0`; no already-cut check.
- A read-only "this click cuts" rule exists only as mission-3-private logic (offsets, a virtual-call name lookup); the pliers' own cursor is broader (D142).

## G.21 Stage 6.4 static findings: modifiers in the world view; Zodiac deployment and the sector lookup (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI or game strings; runtime: F.25)

### G.21.1 Alt, Shift and Ctrl (Confirmed unless noted: decompilation and disassembly)
- **Held-key mask:** the pump `0x62BBA0` is the only `GetKeyState` caller and polls VK_MENU (0x12, both Alt keys alike), VK_SHIFT and VK_CONTROL into `*DAT_007B72E0` (`FUN_00646D10`): Ctrl `0x30`, Shift `0xC0`, Alt `0x1800`. Key events carry Ctrl (2) and Shift (1), never Alt.
- **Alt camera mode:** every frame, `0x5EBF00` creates `ClassPulsacionPendienteCamara` (RTTI; vtable `0x6F95C4`) at controller `+0x1DC` while Alt is held, Ctrl is not held and no handler exists (`+0x1D0 = 1`). It destroys it on release.
  - **Left click:** while a handler exists, the world left click `0x5EB880` goes to the handler (`0x5E6A50`: camera tracking on a unit or vehicle, camera move on ground) and never executes the panel item, in every panel state. The double click `0x5EBA90` is ignored.
  - **Right click:** `0x5EBC60` goes to handler slot 1 (stop tracking), never the panel's cancel. `0x59BAD0` also clears the engine's recorded right press while Alt is held (Strongly supported).
  - **Hover and cursor:** handler slot 4 replaces the panel hover. The cursor becomes `CUR_CAMARA` (0x25) over an element or `CUR_DESPLAZA` (0x26) over ground, set after the panel's own cursor, so it hides weapon cursors and the H-2 art. Panel hover verdicts are not refreshed meanwhile.
  - **Selection unaffected:** OnCommand `0x5EB370` (item selection) does not touch the handler.
- **Shift:** creates `ClassPulsacionPendienteOjo` (field of view, `CUR_OJO`), with the same takeover. Whichever of Shift or Alt comes first owns the handler.
- **Ctrl:** suppresses both handlers, changes group selection, sets click flag bit 1 (the manual's vehicle fire), and disables the right-drag release path. It is reserved for camera panning (D111).
- **Window procedure:** `0x6418E0` handles WM_KEYDOWN/KEYUP/CHAR and returns 0 for WM_SYSKEYUP, so Alt alone never reaches DefWindowProc's SC_KEYMENU (runtime: no stall, F.25).
  - WM_SYSKEYDOWN goes to DefWindowProc. While Alt is held, real letter hot keys arrive as WM_SYSKEYDOWN and do nothing.
  - Alt+Enter (WM_SYSKEYUP, code −0x16) toggles the display mode (`0x62B7C0`, Strongly supported). Alt+F4 closes.
  - Window style `0xCF0000` (with WS_SYSMENU) and no menu. Fullscreen removes WS_SYSMENU and the caption.
  - No hot-key row uses Alt.
- **Consequence:** with either Alt key held, a weapon can be prepared (OnCommand) but not used. Keys the game does not use in the world view: Caps Lock (VK 0x14: no polled bit, no hot-key row; the character mapping yields no letter) and the mouse side buttons (WM_XBUTTON*: not handled, DefWindowProc). Hypothesis: neither has a side effect in the game (runtime F.25 for Caps Lock).

### G.21.2 Zodiac deployment (Strongly supported: decompilation; runtime F.25)
- **On selection:** OnCommand(5, 3) or T → `0x5DE370` → `0x5DE2B0` → the Marine's order becomes `ClassAUManejaItem` (`unit+0x33C`) → activate `0x42E5C0(PARAM "IT_BALSA")`; panel 4. Slot: ACCION 0x32, BEMPIEZAACTIVA 1 (runtime). From state 5 the current order is cancelled first, so the DLL calls it only in state 2 with no order (sequencer revalidation).
- **Activate:**
  - A boat in reach with no occupants is folded (phase 4).
  - Otherwise phase 6: the boat in his container (`unit+0x130`) is placed in the facing direction in the same call (phase 7, voice 2). If that fails, the next steps try ±11.25° pairs. After 16 pairs it refuses (voice 3, phase 1).
- **Placement `0x559ED0`:**
  - Candidate = his position + (his radius `+0x54` + the boat's radius + 1) in the direction.
  - Checks: height spread (`0x610BA0`, < 20), the clear line `0x6122C0` (no flag-4 sector on the way), the boat collider's shape test `0x440270` (centre sector type 1 or 3 without flag 4, `0x45D990`; outline against sector edges; objects).
  - Success: boat position, `MSGA_SACADECONTENEDOR`, and **boat `+0x134 = 0`** (the positive signal). Refusal: the order ends with the boat still held.
- **Sector lookup `0x612B50`:** thiscall on the map `*(*(0x7B72F0)+0x150)`, (float x, float y), `ret 8`, returns the sector record (type `+0`, flags `+0x50`, floor plane `z = +0x20·x + +0x24·y + +0x28`) or 0.
  - **Read-only:** no store outside its own frame in it or its callees `0x6115F0`, `0x610870` and `_ftol2` `0x6519C0`; no allocation, messages or stamps.
  - **Guard:** entry bytes `d9 44 24 08 53 8b d9 8b 4b 3c 85 c9 74 17 83 ec` (`0x610870`: `d9 44 24 04 83 ec 0c 56 8b f1 d9 46 54 d8 d9 df`).
  - `0x612DD0` increments `map+0x20`: not used.
- **Art:** item table row `0x771DB8` (T, `BALSA`, `BOTE.RLE`, `P_BOTE.PAL`) → `OPCIONES\BALSA.WAD`.

## G.22 Stage 6.4 extension: group selection and the native group attack, modifier keys, group cursor (exe SHA-256 `349fab97…0dd7`; names analyst-assigned unless RTTI; runtime F.26)

### G.22.1 Group selection (Confirmed: decompilation, vtables; runtime F.26)
- **Group panel:** `ClassSubInterfaceMultiple` (RTTI; vtable `0x6F9054`, token `MULTIPLE`) at controller `+0x37C`. With several commandos selected it is the current panel (`ctl+0x380`), and `engine+0x64 = −1` (runtime). `ctl+0x378` is the "no selection" panel (`NULO`, runtime).
- **Members:** `+0xD7C` holds 8-byte entries `{member panel, flags}`: 1 = end, 8 = selected, 4 = left out, 0x10 = the member's `vtbl+0x34` answered when added.
  - Helpers: count `0x5E1BF0`, last `0x5E1C30`, clear `0x5E1DA0`, add `0x5E1DD0`, toggle `0x5E1CB0`.
  - Ctrl+name selection `0x5E8030` (with `*0x7B72E0 & 0x30`).
  - Box selection: the original right-drag (runtime). Its path is probably `0x5E76A0` (not traced).
- **Overlapping fields:** the Multiple's fields overlap the commando panel's `+0xDB4`/`+0xDB8`. The DLL tells the two classes apart by vtable before reading anything (`cec_snapshot`: phase "no ally panel", `group` = 1).

### G.22.2 Group orders and the native group pistol mode (Confirmed: decompilation)
- **Commands:** group slot `+0x10` = `0x5E2790` (via thunk `0x40A623`) passes every command `(5, item, p)` to each selected member (not left out) through `0x5E8490` → `0x5E6D40` → member `vtbl+0x10` (OnItemPressed: 2→3, 3→3, 4→5, 5→5; no cancel).
  - **Pistol (item 1) only:** also sets the group pistol mode: `+0xDCC = 2`, cursor pair `+0xDD4/+0xDD8 = 0x1C/0x1D`.
  - **Crouch/stand (0x46/0x47) and the face buttons (`IT_CARA_*`, 0x35–0x43 odd):** reset it to 0.
- **Left click:** world click `0x5EB880` → `0x5E6BC0` → group slot `+0x24` = `0x5E40F0`.
  - **On ground:** a formation move (`0x5E30F0`: one destination per member, `MSGA_MULTIPLEACTUASOBREPUNTO`).
  - **On an element:** in pistol mode, or if the element is in the group's USABLES list (`0x5E29B0`), the raw `MSGA_ACTUASOBREELEMENTO` goes to every selected member (`0x5E4640`). Otherwise it is a formation move to the element.
  - **Member side:** each member's click handler `0x5E0570` arms his selected item (`0x5DE2B0`), so his `ClassAUDisparar` (vtable `0x6DCEBC`) gets the target. Range, ammunition and line of sight are checked by each member's own action at fire time (`0x426CF0` from `0x427BD0` state 2; overwatch study below).
  - **A member with nothing selected** gets the Goto armed (`0x5DE440`) and walks to the element. So the DLL prepares all members or none.
- **Right click in pistol mode:** resets `+0xDCC` and passes the right click to every member.
- **Reset:** group slot `+0x28` = `0x5E1B30` (thunk `0x4052FE`): `mov [ecx+0xDCC], 0; ret`.
  - The game calls it itself whenever the group panel becomes current: slot `+0x18` = `0x5E1880` → `+0x28`; it also resets `+0xDD4/+0xDD8` to 0x14.
- **One member:** `0x5E6D40` thiscall(ctl, member panel, 5, item, 0), `ret 0x10`. This is OnCommand's own inner call; in single player it calls `member->vtbl+0x10`, and it serialises in a network game.
  - It works on any commando panel without changing the current panel, the selection or orders.
  - Like OnCommand, it does not check the knapsack button (D103), so the DLL checks every member first.
- **Group cursor:**
  - The group hover `0x5E2F90` runs each member's hover and sets the pair: `0x1C/0x1D` in pistol mode, else `0x14` (`CUR_USAR` 0x15 over a USABLES element).
  - The group verdict `0x5E2710` ANDs every member's verdict, so `CUR_NPISTOLA` shows only when every member has it.

### G.22.3 Cursor records for the group cursor (runtime, table `0x7B3640`, record = name pointer `+8`, frame ids `+0x20`, hotspot `+0x34`)
| Id | Name | Frame | Hotspot |
|---|---|---|---|
| 0x1C | `CUR_PISTOLA` | 42 | (0, 3) |
| 0x1D | `CUR_NPISTOLA` | 36 | (0, 11) |
| 0x1E | `CUR_PTOMIRA` (SMG crosshair) | 23 | (8, 8) |
| 0x1F | `CUR_NPTOMIRA` | 32 | (16, 16) |

The SMG crosshair has another hotspot and size than the pistol cursor. Showing it in place of the group pistol cursor would need one of:
- writing `+0xDD4/+0xDD8`: a state write, and the hover rewrites them;
- an image substitution in H-2: the save-under and the draw rectangle come from the selected image, so the click point would no longer match the drawn crosshair, or trails would be left (G.15.5).

**Not implemented: the native group pistol cursor is kept.**

### G.22.4 Keys the world view does not use (Strongly supported: decompilation of the key path)
- **Translation:** the window procedure `0x6418E0` queues WM_KEYDOWN (once per repeat), KEYUP, CHAR and SYSKEYUP through `0x63E8F0`; it never calls DefWindowProc for these.
  - `0x63DA40` translates VK codes with the table `0x772FE0–0x77314F`, else `MapVirtualKeyA(vk, 2)`.
  - Codes: Esc 0xFF, F1–F12 0xFE–0xF3, Tab 0xEB (hot key "Interface izquierda - derecha"), Space 0xE0, Enter 0xEA, arrows 0xE4/0xDC/0xDD/0xDB, Home/End 0xED/0xE8, PgUp/PgDn 0xEC/0xE7 (network chat), Insert/Delete 0xEE/0xE9, numpad + − * / 0xD7–0xDA.
- **Space:**
  - The pump sets mask bit 0x100 for Space, but none of the 37 reads of `*0x7B72E0` test it.
  - No hot-key row has 0xE0, and it is not a letter, so the item hot keys (`0x5EBD60`) never see it.
  - Space is used only by videos (`ClassElemVideo` `0x588550`, `ClassModoVideo` `0x5B2240`: skip) and text fields (save name, password).
- **Letters:** item hot keys A B D E F G H I J K L M O Q R T U W X; C/S crouch/stand; P pause. N, V, Y and Z are free; Ctrl+Z is the network chat. A held item letter would repeat its hot key.
- **Mouse:** middle and side buttons go to DefWindowProc; no game handler sees them.
- **Windows key:** opens the KDE launcher; Meta+drag moves windows.

## G.23 Stage 7: the camera and the pointer (exe `349fab97…0dd7`, static: Ghidra/REA decompilation and disassembly; runtime F.28)
Names are analyst-assigned unless they are RTTI names. Decompiler output is not source code.

### G.23.1 The world view and its camera (Confirmed: vtables, disassembly; runtime F.28)
- **Path:** engine `*(0x7812B8)` `+0x142C` → `+0x14` = a `ClassVentanaEngine` (RTTI, vtable `0x6FB01C`); its `+0x99C` = the world view, RTTI `ClassVisorComandos` (vtable `0x6F3AE4`), derived from `ClassVisorMundo` (vtable `0x6FBE5C`). At runtime it equals the render manager's current view `*(*(0x7B7304)+0x14)` while the pointer is over the world view.
- **Camera sub-object at view `+0x80`** (from `LEA ECX,[ESI+0x80]` in the scroll wrappers):

  | Offset (view) | Content | Confidence |
  |---|---|---|
  | `+0x80` | clamp enabled (1) | Strongly supported |
  | `+0x84/+0x88` | integer camera position (map, top-left of the viewport) | Confirmed (runtime) |
  | `+0x8C/+0x90` | viewport size (610×435 at 640×480) | Confirmed (runtime) |
  | `+0x94` | projection object; its `+0x2C` = scale (1.0), `+0x24/+0x28` position | Strongly supported |
  | `+0x98` | smooth-scroll flag (1) | Strongly supported |
  | `+0x9C` | maximum scroll speed (16.0) | Strongly supported |
  | `+0xA0/+0xA4` | float camera position | Confirmed (runtime) |
  | `+0xA8/+0xAC` | velocity; `+0xB0/+0xB4` impulse | Strongly supported |
  | `+0x100` | "modified" flag, set by the setter (saved as `MODIFICADO`) | Strongly supported |
  | `+0x120` | cleared by every native scroll; meaning **Unknown** (scripted camera move or tracking are candidates) | Unknown |

### G.23.2 Native scrolling (Confirmed: decompilation)
- **Per-frame tick `FUN_00602980`** = `ClassVentanaEngine` vtable slot `+0x4C` (thunk `0x40AE3E`, table entry `0x6FB068`).
  - Gates: the focus window is the game window, and the gameplay gate `FUN_00594590`.
  - Held-key mask `*DAT_007B72E0`: arrows left 8, right 4, up 1, down 2. Speed 0x10; Ctrl (`0x30`) 4, Shift (`0xC0`) 0x20, both 0x40.
  - Edge scroll from the render manager's pointer `*(0x7B7304)+0x18` (x, y): x == 0, y == 0, x ≥ W−2, y ≥ H−2 with W, H = `DAT_007B72E4[0xB]`, `[0xC]` (640, 480); `[3]` = mouse present.
  - Calls the view methods `0x61D360` (left), `0x61D310` (right), `0x61D3B0` (up), `0x61D400` (down); writes `view+0x120 = 0`; zoom bits 0x2000/0x200/0x400 → `FUN_0061D490`.
- **Inertia:** the wrappers call `FUN_0061CAF0`/`0x61CB80`/`0x61CC10`/`0x61CCA0`. With the smooth flag they add impulse (s·1.5/8, at most s·1.5); the integrator `FUN_0061C240` (from the view refresh `FUN_0061D5C0`) applies the velocity with 0.7 friction. Arrow and edge scrolling therefore have momentum (runtime: about 6 units after the pointer leaves the edge).

### G.23.3 The camera setter `FUN_0061D4D0` (analyst name: VisorMundo::SetCameraPos; Confirmed: decompilation; runtime F.28)
- thiscall(view, `const float pos[2]`), `ret 4`. Sets the float and integer position, the projection (`FUN_0060FE90`) and the clamp `FUN_0061BD30` (ECX = camera). If the view is current it refreshes the pick (`FUN_0061CD80(0x2A)`). It sets `view+0x100 = 1`. No velocity or impulse: no inertia.
- Callers in the game: savegame load `0x603360`, mission init `0x604F00`, `ClassVentanaEngine` `0x600850` (from `0x59CCC0`, int x, y).
- First 24 code bytes (checked before use): `8b 44 24 04 53 55 8b d9 8b 08 56 57 8d b3 80 00 00 00 8d 7e 20 89 0f 8b`.
- Other view methods: `FUN_0061D580` centre on a world point (debug dialog), `FUN_0061D450` zoom, `FUN_0061CD50` world point at the viewport centre.
- Validation: runtime F.28 (exact 1:1 steps, the clamp at both map bounds equals the arrow keys' bound, saves and loads unaffected).

### G.23.4 The pointer (Strongly supported: imports and xrefs)
- The game hides the system cursor (`FUN_0063E6F0`, ShowCursor) and draws its own. It calls `SetCursorPos` only in replay (`FUN_0062BA60`) and never `ClipCursor`. No DirectInput; no raw input.
- Native Ctrl: Ctrl+left-click on open ground is an ordinary Move order (runtime, F.28). The world view polls Ctrl only for the scroll speed. Ctrl+click on the portraits adds a commando to the group (6.4, G.22.1).

### G.23.5 Mouse buttons reach the game only as messages (Confirmed: decompilation, import xrefs)
- The window procedure `0x6418E0` passes 0x200–0x206 (move, left and right down/up/double-click) to `FUN_00640530`. It translates them to internal input codes (0x2A move, 0x24/0x26/0x2B left down/up/double, 0x25/0x27/0x2C right) with the position from lParam only; wParam (MK_ flags) is ignored. Middle and side buttons (0x207+) are not handled.
- The only `GetKeyState` call site is the input pump `0x62BBA0`. It polls keyboard keys only (arrows, Ctrl, Shift, Alt, Space, numpad + − *, Home, End); no mouse button VK. The only capture calls are `SetCapture` at `0x63E834` (in `0x63E820`) and `ReleaseCapture` at `0x63E85D`; that they pair with the button messages is a Hypothesis (not traced).
- Consequence: holding back a button's down together with its up leaves no game-side button state (Stage 7 click suppression, D157).

### G.23.6 The move-camera cursor and the per-frame cursor draw (Confirmed: decompilation, disassembly; runtime F.28)
- **Record:** cursor table `0x7B3640` (stride 0xD4) index 0x22 = `CUR_DESPLAZA`: one frame (`+0x20` = 5, `+0x24` = −1), hotspot `+0x34/+0x38` = (16, 17).
  - Each record holds an image selector at `+0x70` (vtable `0x6E2D68`). `+0x74` = the cursor image list; `+0x78` = the image object of the selected frame (`FUN_005EC3A0` selects it through `(+0x70)->vtable[1](frame)`).
  - For 0x22 the image object is `C_CAM2.RLE`, 35×35: a camera with four arrows (`C_CAM1.RLE` = the plain camera). Image list order: `C_AGUA` 0, `C_AIRE` 1, `C_AZADA` 2, `C_BARRIL` 3, `C_CAM1` 4, `C_CAM2` 5 (stride 0x60 at runtime).
- **Image draw `FUN_00636D60`:** (surface, image, `rect*` = x, y, w, h on screen, `src*` = x, y offset in the image, shade, flags, palette override, p8). The clip `FUN_00635080` intersects the rectangle with the surface's clip rectangle (display `+0x10..+0x1C` = 0, 0, 640, 480) and moves the source offset by the cut.
- **Per-frame cursor (`0x6371B0`):** draw `0x636FC0(0)` (save the box `0x6357D0`, draw the sprite `0x636F30`), present (`[*0x7B72E4]` vtable `+0x80`), then restore only the box (`0x635880`).
  - The mouse-move redraw `0x637390` draws into a temporary surface (surface ≠ 0) of the old and new box union.
  - Runtime (F.28): a cursor drawn beyond its box in the world view, the right-hand strip and the knapsack edge left nothing behind after the release, also with the camera still. These areas are recomposed every frame. The top band was not tested this way (the DLL clips there).

### G.23.7 The mouse-move cursor redraw draws through the same call, redirected (Confirmed: decompilation; runtime F.28)
- `FUN_00637770` (thiscall display, x, y): when the pointer position differs from the box position it stores the new box (pointer − hotspot) and calls `FUN_00637390(1)`.
- `FUN_00637390(1)` redraws the cursor between frames:
  - It reads the union of the old and new boxes from the screen into a temporary buffer (`FUN_0064bed0(..., 0, 1)`), puts the old save-under back, and saves the new box.
  - It then redirects the display: `+0x24 = 2`, `+0x2C` = buffer, `+0x28` = its width, `+0x34 = 1`. With the box size limited to the buffer (`FUN_0046e580`) and the sprite's position relative to the buffer, it calls `FUN_00636F30(0, sprite)`. That is the H-2 call with surface **0**, and the rectangle in **buffer coordinates**. It then writes the buffer back to the screen (`FUN_0064bed0(..., 1, 1)`).
  - The clip `FUN_00635080` with surface 0 still uses the display's screen clip, so only the game's own rectangle keeps the draw inside the buffer.
- Runtime: during panning, each `WM_MOUSEMOVE` with a new position runs it. In the sample the rectangle was `0,0 34×34`, buffer width 34, box on screen 300,249 (pistol). Posted moves trigger it on `:73`; on the user's desktop the player's own mouse does.
- Consequence for Stage 7 (D159): the test2 move-camera draw clipped this rectangle as screen coordinates (y ≥ 47), so nothing remained and H-2 drew the current cursor's own image. That was the pistol flashing over the move-camera cursor. Test3 recognises the redirect (`+0x24 == 2`, `+0x34 == 1`), draws inside the game's rectangle only, and never draws the current image while panning.

## G.24 Stage 8.2: Ctrl+click and the pan key (exe `349fab97…0dd7`, static: Ghidra/REA decompilation; runtime F.29)
Names are analyst-assigned. Decompiler output is not source code.

### G.24.1 Where the game's Ctrl+click comes from (Confirmed: decompilation)
- `FUN_0059BAD0` (engine frame step), when its argument is non-zero, copies the polled held-key mask (`*DAT_007B72E0`, written by the input pump `0x62BBA0` from `GetKeyState`, G.21.1) into the interface controller (`engine+0x1428`): `+0x2F0 = mask & 0x30` (Ctrl), `+0x2F4 = mask & 0xC0` (Shift).
- The world left click `0x5EB880` passes `(+0x2F4 != 0) * 2 | (+0x2F0 != 0)` to `thunk_FUN_00587B00` with the click record, before the panel's `MSGA_ACTUASOBREELEMENTO` / `MSGA_ACTUASOBREPUNTO`. The double click `0x5EBA90` and the right click `0x5EBC60` read the same fields.
- So "Ctrl+click" is decided by the real Ctrl state when the game applies the click; the click message's own `MK_CONTROL` is not used.
- Readers of the held-key mask (all 31 instruction references): the pump, `0x59BAD0` (the copy above), Ctrl+name selection `0x5E8030`, the per-frame camera/eye handler `0x5EBF00` (Ctrl suppresses it), the right-drag release `0x594030` (not with Ctrl), the scroll speed `0x602980`, `ClassLista` slot 0 `0x64D930`, `ClassVentanaTexto` slot 15 `0x5F6320` (a text offset with Ctrl), `0x63AB80` (graphics area; callers `0x63BB40`, `0x63BFE0`, `0x6460D0`; purpose Unknown), `0x62F0C0`/`0x62E780` (writers). **No hover or cursor code reads Ctrl:** aiming looks the same with or without Ctrl.
- The consumer of the Ctrl flag (vehicle and machine-gun fire, SMG volleys, per the game manual) was not traced (Unknown).
- **Consequence (D170):** Ctrl held + mouse motion means "aim the next Ctrl+click" to the game and "pan" to CEC; only a later click tells them apart. Coexistence would need a motion threshold (losing aim-while-held and the instant activation, D168), passing clicks while panning (Ctrl+click on ground = Move, D157), or delaying clicks (rejected). Panning moved to Z.

### G.24.2 Z is free in gameplay (Strongly supported: data and decompilation)
- Global hot-key table `0x772438` (`analysis/dumps/keytable.txt`): the only Z row is `0x7726D8` mods 2 (Ctrl) "Ventana Chat ( RED )" (network chat).
- Letter keys: `FUN_005EBD60` handles C (crouch, OnCommand 0x46) and S (stand, 0x47) and passes every other letter to `FUN_00605A00`, which offers it to each knapsack button (`thunk_FUN_00564ED0`, up to 0x28), which compares it with the button item's hot key. The item table `0x771868` has no Z (letters A B D E F G H I J K L M O Q R T U W X).
- Menus use arrows and text fields only (G.14.6); a password containing Z is typed normally (CEC passes the pan key's messages to the game unchanged).
