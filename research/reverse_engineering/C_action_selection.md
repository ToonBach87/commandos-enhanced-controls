# Investigation C: inventory action selection (highest priority)

Exe SHA-256 `349fab97…0dd7`. Static analysis, 2026-12-16. Conventions: see [README.md](README.md).

## Answer to the key question
> **Can we programmatically change the Green Beret's currently selected action without clicking on the inventory interface?**

**Yes. Strongly supported statically, and the hot-key variant is confirmed by your gameplay test** (X selects the knife and the knife cursor appears).

The keyboard hot key and the knapsack click converge on **the same internal message**: `MSGW_COMMAND` (0x47) with parameter `0x50000 | itemType`. From that point on there is a single code path, so any of the following entry points selects an item exactly as the original UI does:

| # | Mechanism (brief §9 C) | Entry point | Invasiveness | Status |
|---|---|---|---|---|
| 1 | Existing keyboard shortcut | `PostMessage(hwnd, WM_KEYDOWN/WM_KEYUP, 'X')`, or the internal `PostInputEvent(0x3d,'X',0)` = `FUN_0062c410` | lowest: identical to the user pressing X | **Confirmed by user test** (path), Strongly supported (injection) |
| 2 | Existing input command | `MessageBus::Send(from, to=interface id, MSGW_COMMAND 0x47, 0x50000\|itemType, 0)` | low: same message the button and hot key send | Strongly supported |
| 3 | Internal action-selection function | `ClassSubInterfaceAliado` slot 23 `FUN_005e16e0(itemType)` (*analyst: OnItemPressed*) | medium: direct call; must run on the game thread | Strongly supported |
| 4 | Modify verified internal state | write `+0xdc0`/`+0xdb4` and call `SetUserCursorSet` | **not recommended**: bypasses the guards (availability, vehicles, multiplayer, toggling) | Hypothesis |

**Recommended for the PoC: mechanism 1** (hot-key injection). Mechanism 2 is the fallback if key injection turns out to be unreliable (focus or timing). Both reuse the original code end-to-end.

## C.1 Hot-key path (Confirmed by static analysis; the start and end were observed by the user)
1. WM_KEYDOWN `'X'` → `ClassDxWin::OnWindowMessage 0x6418e0` → `TranslateKeyMessage 0x63e8f0` → event 0x3d (MSG_KEYDOWN) with char `'X'` → event queue → `PumpInput 0x62bba0` → bus → `ClassVentanaEngine` handler `0x602320`.
2. `0x602320` → `HandleGlobalHotkeys 0x600a90`. `'X'` without modifiers is **not** in the global table (only Shift+X = developer teleport), so it reaches `FUN_005ebd60(0x3c, 'X')`. Its `this` is the interface controller, loaded via `mov ecx,[edi+0x95c]`.
3. `0x5ebd60`:
   - `'C'` → `OnCommand(5, 0x46 IT_AGACHARSE)` (crouch).
   - `'S'` → `OnCommand(5, 0x47 IT_LEVANTARSE)` (stand).
   - Otherwise → `FUN_00605a00(key)` on `InterfaceCtl+0x320` (a `ClassVentanaMenuUsar`, the use/knapsack menu).
4. `0x605a00` loops over the menu's buttons (array `+0x7c`, count `+0x11c`, max 40) and calls `FUN_00564ed0(key)` on each.
5. `0x564ed0` (disassembly, Confirmed):
   ```
   if ((btn+0x124 != 0 || btn+0x3c != 0) && (char)btn[0x128] == key && btn+0x14 != 0)
       MessageBus::Send(btn->id, btn->owner->id, 0x47 /*MSGW_COMMAND*/, 0x50000 + (u16)btn[0x2c], 0)
   ```
   - The button's hot key byte at `+0x128` is written in `FUN_00608630` (adds a button to the menu) from `[item+0xb4]`.
   - *Strongly supported:* this is the item table's hot-key byte. In `ClassInterfaceItem` the hot key sits at `+0xe0` = `0x2c + 0xb4`.
   - The button id `+0x2c` = item type id.

## C.2 Click path (Confirmed)
- `ClassBoton` handler `0x631400` (vtable 0x6fc70c slot 0): on MSG_BOTON1RELEASE (0x26) over the captured button it does `Send(…, 0x47, 0x50000 + id, 0)`.
  - The same function also sends sub-codes 1 (press), 2 (release), 3/4 (toggle), 6 (hover).
  - It also maps MSG_KEYDOWN with internal key −0x1d to code 5. *Hypothesis:* Enter on a focused button.
- `ClassBotonMochila` handler `0x564b50` and `ClassBotonGrafico` `0x564640`: on `MSG_BOTON2RELEASE` they send `0x47, 0x50000+id` with **flag 1** (right-click on an item).

## C.3 Common path after MSGW_COMMAND (Confirmed unless marked)
1. The receiver forwards `(code = param>>16, id = param & 0xffff, flag)` to `InterfaceCtl::OnCommand` `FUN_005eb370(code, id, flag)`. For example, `ClassVentanaEngine 0x602320` does this for ids 0x28–0x2a and 0x46/0x47. *Strongly supported:* the knapsack menu's owner does the same for item ids.
2. `0x5eb370`:
   - It ignores the call if `DAT_007812b8[0x44]==1` or `code != 5`.
   - Ids 0x28/0x29/0x2a create `ClassPulsacionPendienteOjo/Camara/Info` (eye, camera, info click modes).
   - Ids 0x2c–0x31 are the portraits.
   - **default → `FUN_005e6d40(InterfaceCtl+0x380 /*current sub-interface*/, 5, id, flag)`**.
3. `0x5e6d40`: single-player → `sub->vtbl[+0x10](5, id, flag)`. In a network game it serialises the command instead (`FUN_00498170`).
4. `ClassSubInterfaceAliado` slot 4 `0x5e0520`: if `code==5`: `flag==1` → `FUN_005de920(id)` (right-click item behaviour), else **`this->vtbl[+0x5c](id, flag)` = slot 23 `FUN_005e16e0`**.
5. `FUN_005e16e0` (*analyst: OnItemPressed(itemType)*):
   - If the pressed item is **not** the currently armed/selected one: `FUN_005dcea0(id)` finds the slot by type, `FUN_005de980` highlights it, then `FUN_005e1030(id)`:

     | `panelState` (+0xdb4) | Action |
     |---|---|
     | 2 (nothing selected) | `SelectItemSlot` |
     | 3 (item selected) | `DeselectItemSlot` → `SelectItemSlot` |
     | 4 (action armed) | disarm/cancel helper `FUN_005deab0` → `SelectItemSlot` |
     | 5 | as 3 |

   - If it **is** the current one: it calls the active action's `vtbl[+0x34]` when `FUN_0055eeb0` allows. *Strongly supported:* pressing the same item again cancels/toggles it.
6. `SelectItemSlot` `FUN_005dfeb0(itemType)`:
   - Finds the slot; `panelState` 2→3 (or 4→5).
   - **`+0xdc0 = slot`** (*analyst: selectedSlot*).
   - Calls **`ClassBichoAliado::SetUserCursorSet(slot.LCURSOR, slot.LCURSORALT, slot.LCURSORNR, slot.LCURSORALTNR)`** = `FUN_0055ee70` on `+0xdb8`. This writes `unit+0x328/+0x32c/+0x330/+0x334`; the knife cursor appears through this.
   - Then `FUN_005de370`: if `slot.BEMPIEZAACTIVA`, arm immediately (`ArmSelectedAction`).
7. `ArmSelectedAction` `FUN_005de2b0`, run at the next world click unless already armed:
   - `ClassBichoAliado::SetActiveUserAction(slot.ACCION)` = `FUN_00560090` sets `unit+0x33c` = `FindAction(typeId)`. For the knife this is the `AuAcuchillar` instance, type 0x25.
   - Then `action->vtbl[+0x30](slot.PARAM)`, `panelState=4`, `+0xdbc = slot`, `+0xdc0 = 0`.
   - Called from `OnWorldMessage 0x5e0570` (panelState 3/5, any message except right-click 0x2e).

### State summary (analyst-assigned names)
| `panelState` (+0xdb4) | Meaning (Strongly supported) | Cursor |
|---|---|---|
| 1 | panel inactive/disabled (e.g. busy) | — |
| 2 | **no item selected**; default behaviour (move/select/use) | `0x14` arrow, `0x20` ground-move, `0x15` element (set per hover by `OnHover`) |
| 3 | **item selected** (e.g. knife), not yet used | slot's `LCURSOR`/`LCURSORNR` |
| 4 | **action armed / running** (`+0xdbc` = slot) | from the action |
| 5 | item selected while another action is armed | slot's |

## C.4 Cancellation (Strongly supported)
- **Right-click** in the world → `InterfaceCtl::OnWorldRightClick 0x5ebc60` → `MSG_BOTON2VIRTUAL` (0x2e) → `OnWorldMessage 0x5e0570` → slot 24 `FUN_005dff80`:

  | `panelState` | Result |
  |---|---|
  | 3 or 5 | `DeselectItemSlot` → cursor set `(0x14,0,0,0)`, state 2 |
  | 4 | if `action->vtbl[+0x28]()` (*analyst: CanInterrupt*) then `action->vtbl[+0x34]()` (*analyst: Cancel*) |

- Knife `Cancel` = `0x41f080`: sends `MSGA_ARMA_ENFUNDADA` (weapon sheathed), clears state `+0x160` and target `+0x174`, calls `vtbl[+0x40](2)`.
- Selecting a different item while one is armed runs `FUN_005deab0` + `DeselectItemSlot` first. *Strongly supported:* **the original code already prevents a stale action from firing when the selection is replaced.**

## C.5 Feasibility notes for the mod
- **Cycling Knife ↔ Pistol** = inject `X` or `G` (or send `MSGW_COMMAND 0x50000|0x07` / `|0x01`). Switching knife→pistol goes through the state-3 branch (deselect, then select). This is the same as pressing G while the knife is selected, which the original game allows.
- **Do not re-send the current item.** Pressing the same item again takes the "already selected" branch (toggle/cancel). The mod must track or read `+0xdc0`/`+0xdbc` and the slot type `+0x20`.
- **Returning to Move** (wheel to "Move" or a hover over terrain) = the same as right-click deselect (state 3 → 2). Use the original right-click path, or `DeselectItemSlot`.
- Hot keys only work when the item exists, is available (`DISPONIBLE`) and the button is enabled (`btn+0x124` / `+0x3c`). Failures are silent, which is safe.
- Multiplayer: `0x5e6d40` serialises commands in network games. Mechanisms 1 and 2 stay correct there; mechanism 3 would bypass it.
- **Stage 4.2 runtime (F.11, G.3):**
  - `FUN_005eb370` (*OnCommand*) called directly with `(5, type, 0)` selects within the same message, never cancels, and keeps a running order (state 4→5).
  - `DeselectItemSlot` `FUN_005dfde0` gives 5→4 with the running order untouched. This is the way back to the armed item without a right-click.
  - The X no-op in state 5 is an interface rule (the same-item branch of `FUN_005e16e0`).

## Unknowns / validation (for Stage 2)
1. **Runtime confirmation** that a synthetic `WM_KEYDOWN 'X'` posted by our code (not the keyboard) selects the knife. Expected: yes, since the message path is the same. Validation: PoC log + visual check.
2. Which object receives the knapsack buttons' MSGW_COMMAND, i.e. the `btn->owner` of `ClassVentanaMenuUsar` buttons. Validation: break on `0x5eb370` with a knapsack click; read the caller.
3. Exact semantics of `vtbl[+0x28]`/`+0x2c`/`+0x30`/`+0x34` for each action class. Knife: `+0x28` → `0x41eda0` returns 1; `+0x34` → `0x41f080` sheathes.
4. Whether keys are processed while the game is paused or during "busy" states (`panelState 1`).
