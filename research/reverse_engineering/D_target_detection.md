# Investigation D: target detection under the cursor

Exe SHA-256 `349fab97…0dd7`. Static analysis, 2026-12-16. Conventions: see [README.md](README.md).

> **Update (Stage 4.1, 2026-12-17):** screen→world, the picks, interface regions and the enemy/dead/friendly/object classification are now located and runtime-confirmed. See `F_runtime_validation.md` §F.10 and `docs/stage4_1_target_detection.md`.
> - Screen→world: `FUN_0061c610` / `FUN_00645e00` / `FUN_00613830`.
> - Picks: `ClassEngineJuego` slots +0x24 (filtered by cursor mask) / +0x28 (unfiltered), stored at `0x7B7328+0x12C/+0x130`.
> - Classification: kind via `vtbl+8`, flag word `+0x228` with `FL_MUERTO` 0x1000.
>
> The "Unknown" rows below are kept for history.

## Summary
| Question | Answer | Confidence |
|---|---|---|
| How is the object under the cursor found? | The world view turns each mouse event into a *virtual* message that carries a **pick result**. The struct is copied by `FUN_00587b00`: `+0` element pointer (0 = ground), then world coordinates (`+0x1c..` used as the ground point), plus a modifier word. The engine forwards it to the interface controller | Strongly supported |
| Per-frame hover | `ClassEngineJuego` (0x594d10) on `MSG_MOUSEMOVEVIRTUAL[SELECCION]` → `InterfaceCtl::OnMouseMoveWorld 0x5e5470` → current sub-interface **slot 17 `OnHover(pick)` = 0x5e0f10** | Confirmed |
| Validity check for the selected action | `OnHover` calls `FindAction(slot.ACCION)->vtbl[+0x3c](pick)` (stores validity). `ResolveCursor` later asks `sub->vtbl[+0x40]()` → `action->vtbl[+0x38]()` and picks the "OK" or "NR" (not-possible) cursor | Strongly supported |
| Cursor feedback | Every item has 4 cursors from data (`LCURSOR`, `LCURSORNR`, `LCURSORALT`, `LCURSORALTNR`). Names are in the exe (`CUR_CUCHILLO` / `CUR_NCUCHILLO` / `CUR_CUCHILLO_ACT`, `CUR_PISTOLA` / `CUR_NPISTOLA`, …). `FUN_00603ae0` (*analyst: SetGameCursor*) shows them | Strongly supported |
| Enemy / friendly / dead / object classification | Elements have a virtual **kind** (`elem->vtbl[+8]()`) and a flag mask at `+0x23c` matched against the unit's capability mask `unit+0x304`. Ally detection is by token lookup among the sub-interfaces. **Enemy vs dead vs object: not yet identified** | Partially Strongly supported / Unknown |
| Screen→world conversion | Not located yet. It happens before the virtual messages are created | Unknown |
| Reusable for context-sensitive selection? | **Yes, strongly supported:** the game already evaluates "can the selected action act on what is under the cursor" every mouse move | Strongly supported |

## D.1 Hover chain (Confirmed except where noted)
1. `ClassEngineJuego` handler `0x594d10`. Disassembly at `0x594f82`–`0x595035`: it compares the message with the ids of `"MSG_MOUSEMOVEVIRTUAL"`/`"MSG_MOUSEMOVEVIRTUALSELECCION"` and then calls `0x40b168 → 0x5e5470` with ECX = `engine+0x1428`.
2. `0x5e5470`: if a click-mode object is pending (`+0x1dc`, e.g. the eye/camera/info mode), it calls `obj->vtbl[+0x10]`. Otherwise it calls `current_sub->vtbl[+0x44](pick)` = **`ClassSubInterfaceAliado` slot 17 `0x5e0f10`** (*analyst: OnHover*).
3. `0x5e0f10` behaviour by `panelState`:

   | State | Behaviour |
   |---|---|
   | **2 (no item: default mode)** | If `pick.element == 0` (ground): `FUN_005dffe0(&pick.point, 0, 0)`. This requires `unit+0x30c & 1` and calls `FUN_005704d0(x, y)` (~~*Hypothesis: "is a walkable/usable cell"*~~ **corrected in Stage 4.2: the climbable-wall (ice-pick) test**, G.7); success → cursor `0x20` = `CUR_PIOLET`. If there is an element: `FUN_005de3f0(elem)` = `elem->vtbl[+8]() == 1 && (elem[+0x23c] & unit[+0x304])` → cursor `0x15`. Otherwise `0x14`. It then sets `SetUserCursorSet(c,0,0,0)` |
   | 3/5 (item selected) | uses the selected slot's `ACCION` |
   | 4 (armed) | uses the armed slot's `ACCION`; if that is AuGoto (0x23), behaves as state 2 |
   | 3/4/5 (all) | if an element is present, `FUN_00618f00(elem)` (an index lookup on the element list, Hypothesis); then **`action->vtbl[+0x3c](pick)`** |

4. Knife `AuAcuchillar` (vtable 0x6dc40c):
   - slot 15 (`+0x3c`) = `0x41ef40`: `this+0x170 = (pick.element != 0)`.
   - slot 14 (`+0x38`) = `0x41ef20`: `return this+0x170 == 0`.
   - **So at hover time the knife only checks "is there an element".** The real target check (enemy, reachable, alive) happens on execution.
   - *Strongly supported* for the knife. The pistol (`AuDisparar`, vtable 0x6dcebc slot 14 = `0x4276f0`) does a real check: it gets a target from `FUN_00425e60` and does a range/line test `FUN_00426cf0(target, …)`.
5. `InterfaceCtl::ResolveCursor 0x5eb270` (per frame, called from `0x5ebdd0`):
   - It processes the sub-interface's UI command list (`sub+0x28`, 0x44-byte records) through `FUN_005e9a30`. Command 0x18 stores `(cursorOK, cursorNR)` into `+0x2e8/+0x2ec` (command 0x19 does the same for the ALT pair when `+0x2f0` alt-mode is set). The commands come from `FUN_005def30`, which emits `0x18 (unit+0x328, unit+0x330)` and `0x19 (unit+0x32c, unit+0x334)`.
   - Then `SetGameCursor(sub->vtbl[+0x40]() ? +0x2ec : +0x2e8)`. `ClassSubInterfaceAliado` slot 16 = `0x5de170` returns `action->vtbl[+0x38](itemType)` (the "not possible" test).

## D.2 Classification building blocks found so far
| Need (brief §9 D) | Found | Status |
|---|---|---|
| Friendly character | `FUN_005e7580(token)`: an element whose token matches an ally sub-interface. Used by left click to switch selection | Strongly supported |
| "Usable by this commando" element | `FUN_005de3f0(elem)`: `elem->kind()==1` and the flag-mask match with `unit+0x304` | Strongly supported (meaning of kind 1 unknown) |
| ~~Walkable terrain~~ Climbable wall (`CUR_PIOLET`) | `FUN_005dffe0(point)` → `FUN_005704d0(x,y)` | Strongly supported (Stage 4.2, G.7). Walkability: terrain sector `0x7B7328+0x16C` + `FUN_00570d60`, G.7 |
| Enemy / soldier, dead or unconscious | element kinds and `ClassBicho` state not yet mapped. RTTI has `ClassBicho`, `ClassBichoAliado`, many `ClassAcp*` enemy behaviours (e.g. `AcpPatrullero`, `AcpSargento`) and `AcMuerte` (death action) | Unknown |
| Interactive objects | RTTI `ClassAc*` per object type (doors `AcPuertaAnmEvento`, barrels `AcBarrilExpl`, …); `AuUsar` (0x2c), `AuCoger` (0x2d) | Unknown (not traced) |

## D.3 Implications for context-sensitive actions
- The **pick result** for the current mouse position already arrives at `OnHover` (slot 17) every mouse move. Hooking or observing this function gives us the hovered element pointer at no extra cost.
- For "Knife by default on a living enemy" we still need an **element classifier** (enemy? alive?). Options:
  - Ask the game: call the candidate actions' own validity methods (`vtbl[+0x3c]` then `vtbl[+0x38]`). This is cheap, but the knife's check is too permissive (any element).
  - Read element type/state: needs `ClassBicho` layout work (side/`BANDO`, life/state). Stage 4 investigation.
  - The pistol check `0x4276f0` already contains a real target validation and is a good lead for "is a valid enemy target".

## Unknowns / validation
Status after Stage 4.1:
- Pick struct: now known (F.10).
- Kind ids: 1 `ClassBicho`, 2 `ClassBichoAliado`.
- Screen→world: located.
- Dead soldiers: `FL_MUERTO`; removed from the pick list.
- Still open: walkability, hidden-element visibility, the cursor's validity inputs. **Answered in Stage 4.2:** [G_frame_selection_cursor.md](G_frame_selection_cursor.md) G.4–G.7.

- The pick struct layout beyond `+0` (element) and the point fields. Validation: dump the struct at a breakpoint on `0x5e0f10`.
- The element kind ids (`vtbl[+8]`) for soldiers/civilians/objects. Validation: list the RTTI classes implementing slot 2 and read their constants (static), then confirm at runtime.
- Where screen→world picking is done (before `MSG_*VIRTUAL`). Validation: callers of `FUN_00587b00` / producers of the `0x2d/0x2e` virtual messages (`ClassVisorMundo`).
- How dead or unconscious soldiers are represented (BEL has no knock-out, but dead bodies can be carried).
