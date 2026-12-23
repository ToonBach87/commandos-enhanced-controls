# Investigation E: action execution, movement and move-then-act

Exe SHA-256 `349fab97…0dd7`. Static analysis, 2026-12-16. Conventions: see [README.md](README.md). This is secondary to C, so the depth is deliberately limited.

## Summary
| Question | Answer | Confidence |
|---|---|---|
| Movement command | Left click on ground with no item: `OnWorldLeftClick 0x5eb880` → `MSGA_ACTUASOBREPUNTO` (0x106) to the sub-interface → `OnWorldMessage 0x5e0570`. That arms the default action **AuGoto (type 0x23)** (`FUN_005de440`) and forwards the message to the unit's active action | Strongly supported |
| Destination coordinates | Carried in the pick struct; the point is at `pick+4` (passed to `vtbl[+0x60]` as `param_3+1`, with `param_3[9]` as an extra argument) | Strongly supported |
| Run vs walk | Double-click variants (`…DBLCLK`, 0x108/0x109) set the action's `+0x164` "run" flag | Confirmed (knife) |
| **Compound move-then-act** | **Built in.** Every user action (`ClassAU*`) derives from `ClassAcUsuarioGoto` (ctor `0x41d220`). On `MSGA_ACTUASOBREELEMENTO` the knife walks/runs to the element and then stabs; on `MSGA_ACTUASOBREPUNTO` it walks to the point | Confirmed (knife), Strongly supported (others) |
| Action queue | Messages `MSG_EMPILAACCIONES` (9, "stack actions"), `MSG_DESEMPILATODASACCIONES` (10), `MSG_DESINSERTAACCION` (2) exist. Their use for allies is not traced | Unknown |
| Interruption / cancel | Right-click → `CancelOrDeselect` (slot 24, `0x5dff80`) → `action->CanInterrupt (+0x28)` → `action->Cancel (+0x34)`. Re-selecting another item disarms the old action first | Strongly supported |
| Busy state | Per-action state `+0x160`: knife 2 = going to point, 3 = going to element, **5 = performing (new commands ignored)**. Panel state 1 = inactive | Confirmed (values) / Strongly supported (meaning) |
| Equipment placement (bear trap) | `AuManejacepo` (type 0x34) is **not** a Goto action: pressing the trap drops it at the Sapper's feet (`PARAM "SUELTA"`). Move-and-place must be sequenced by the mod (Goto, then press trap) | Strongly supported |
| Pathfinding / arrival / facing | RTTI `BuscadorPuntoAPunto`, `GridSeek*`; `ClassAcUsuarioGoto` ctor initialises a seeker (`FUN_005da6d0(unit,1,'PASW',0.3f)`) | Hypothesis |

## E.1 World left click (Confirmed)
`ClassEngineJuego 0x594d10` on `MSG_BOTON1VIRTUAL` → `0x593f20` → **`InterfaceCtl::OnWorldLeftClick 0x5eb880`**:
1. If a click-mode object is pending (`+0x1dc`): call it and clear it.
2. Copy the pick struct (`FUN_00587b00`, adding the modifier flags from `+0x2f0/+0x2f4`).
3. `pick.element == 0` → `msg = MSGA_ACTUASOBREPUNTO`.
4. Otherwise, if the element is an ally that is not ours and `sub->vtbl[+0x54]()==0`, select that ally instead (`FUN_005e70a0`). Else `msg = MSGA_ACTUASOBREELEMENTO`.
5. `FUN_005e6bc0(current_sub, msg, &pick, 0)` → `sub->vtbl[+0x24]` = **slot 9 `OnWorldMessage 0x5e0570`**. In a network game it is serialised instead.

`0x5eba90` is the double-click twin (uses the `…DBLCLK` ids). `0x5ebc60` (right click) sends 0x2e (`MSG_BOTON2VIRTUAL`).

## E.2 `OnWorldMessage 0x5e0570` (Strongly supported)
- It is ignored unless the panel is active (`+0xdb8` unit, `panelState` ∉ {0,1}).
- Before dispatch:

  | `panelState` | Action |
  |---|---|
  | 2 (no item) | `ArmDefaultGoto 0x5de440`: cancel the current action if interruptible, `SetActiveUserAction(0x23 AuGoto)`, `panelState=4`, armed slot = built-in slot `+0xdc4`, `action->vtbl[+0x30](+0xe14)` |
  | 3/5 (item selected) | `ArmSelectedAction 0x5de2b0` (see C.3 step 7) |
  | 4 (armed) | if the armed slot is the built-in goto slot (or AuEscalar 0x29 is finished): `vtbl[+0x60]` (cancel) and re-arm goto |

- Right click (0x2e) skips arming.
- Then for `ACTUASOBREELEMENTO`, `ACTUASOBREPUNTO` and their DBLCLK/MULTIPLE variants it **forwards the message to the active action**: `(*(unit+0x33c))->vtbl[+0x10](msg, &pick, extra)`.
- It also handles the developer messages `MSG_TELEPORTSELECCIONADO` and `MSG_INVENCIBLE`, which are only reachable via dev-only hot keys.

## E.3 Knife execution (Confirmed)
`ClassAUAcuchillar` slot 4 `0x41f180` (*analyst: AUAcuchillar::OnMessage*):
- `MSGA_ACTUASOBREELEMENTO[DBLCLK]` with `pick.element != 0` and state `+0x160 != 5`:
  - Send `MSGA_ARMA_DESENFUNDADA` (draw weapon).
  - `+0x164 = isDblClk`.
  - **`this->vtbl[+0x64](element, isDblClk, 1, 0)`**: *Strongly supported:* `ClassAcUsuarioGoto` "go to element", where the 2nd arg = run.
  - `+0x174 = element`, `+0x168 = 0`, **state `+0x160 = 3`**.
- `MSGA_ACTUASOBREPUNTO[DBLCLK]` and state != 5:
  - Clear the target; state = 2.
  - **`this->vtbl[+0x60](&pick.point, pick[9], isDblClk, 1, 0)`**: *analyst: "go to point"*.
- Others → base handler `FUN_0041dd30`, plus `MSG_GETDEBUGINFO`.
- So "double-click with the knife makes him run to the victim and stab" (manual) is this code path. The arrival → stab transition happens in the per-frame update (not traced; Unknown).

## E.4 Reuse for move-and-place (feasibility)
- The engine already implements **select item → click target → walk/run there → perform**, with cancellation and replacement handled by the panel state machine (C.4).
- **The bear trap is different (Strongly supported, consistent with the manual):**
  - Manual p. 34: *"Click on the trap to release it on the ground"*. Code:
    - `ClassAUManejaCepo` (type 0x34, vtable 0x6dd78c) slot 4 `0x4306e0` handles only `MSG_SOY_UN_CEPO`/`MSG_GETDEBUGINFO`. It passes everything else to the **`ClassAcUsuario`** base handler `0x41cc60`, not the Goto base. Its constructor `0x430620` calls the `ClassAcUsuario` ctor `0x41cbc0`, not `ClassAcUsuarioGoto`'s.
    - Its activate slot 12 (`+0x30`) `0x42ff50` starts the drop when the slot's `PARAM` is `"SUELTA"` ("release").
    - Its cancel slot 13 `0x42ff80`.
  - **So the trap drops at the Sapper's current position when the item is pressed. There is no built-in walk-then-place for it.**
- **Consequence for move-and-place:** the mod must sequence two original commands:
  1. A Goto to the clicked point (the original no-item left-click path, or the AuGoto action).
  2. When the Sapper has arrived and is idle, "press" the trap (hot key `J` / `MSGW_COMMAND 0x50000|0x05`).
  - The cancellation rule from the brief applies: any new user command before arrival must discard the pending trap.
  - The engine pieces (goto, arrival, item drop) are reusable. Only the sequencing and arrival detection are new.
  - Arrival can be detected by polling the unit's active action/state (to be identified in Stage 5) or by hooking the goto completion.
- **Which user actions already walk to the target first (Confirmed statically, 2026-12-16).** The test is whether each `ClassAU*` constructor (the function that stores the class vftable) calls the `ClassAcUsuarioGoto` base ctor `0x41d220` or the plain `ClassAcUsuario` ctor `0x41cbc0`:

  | Goto-derived (move-then-act built in) | Plain (acts where the commando stands / ranged) |
  |---|---|
  | `ClassAUAcuchillar` (knife), `ClassAUAlicate` (pliers), `ClassAUJeringuilla` (injection), `ClassAUBotiquin` (first aid), `ClassAUInsignia`, `ClassAUCoger` (pick up), `ClassAUCogeBarril`, `ClassAUUsar` (use), `ClassAUUsarVehiculo`, `ClassAUEscalar` (climb), `ClassAUGarfio` (grapple), `ClassAuBucear` (dive), `ClassAUBeAtHome`, `ClassAUGoto` | `ClassAUDisparar` (shoot), `ClassAULanzallamas`, `ClassAUManejaCepo` (**trap**), `ClassAUManejaBomba` (**bomb**), `ClassAUManejaSegnuelo` (**decoy**), `ClassAUManejaItem`, `ClassAUCamuflarse`, `ClassAUDisfraz`, `ClassAUAgacharse`, `ClassAUQuietorrr` |

  So **all three "place an object" actions (trap, time bomb, decoy) are in-place**. Move-and-place needs the sequencing described above for each of them. The other interactions already move first natively.

## Unknowns / validation
1. Arrival detection and the transition "goto finished → perform". Validation: knife slots 9/23–26 (`0x41f8a0`, `0x41e960`, `0x41e7d0`, `0x41eab0`, `0x41e1c0`) and `ClassAcUsuarioGoto` vtable.
2. Arrival detection for a plain Goto (needed to sequence move-and-place).
3. Facing direction, animation state, character busy flags (`unit+0x338` bits 0x1/0x2/0x8/0x10/0x100/0x200 are tested in the panel code; meaning unknown).
4. Whether the action stack messages (`MSG_EMPILAACCIONES`, …) are used for allies (a possible queue for compound commands).
