# Overwatch: feasibility study (exploratory research, not approved; Stage 6.4 side study, 2026-12-21)

**Question:** could a commando hold a persistent Overwatch state in which he fires on his own at an eligible enemy entering his weapon's effective range?

**Method:** static analysis of `comandos.exe` (SHA-256 `349fab97…0dd7`), about 15 minutes, read-only, plus the group findings G.22. Nothing implemented, no runtime patch, no hot key. Names are analyst-assigned.

| Question | Finding | Confidence |
|---|---|---|
| Native automatic engagement for commandos? | **None.** The commando shot `ClassAUDisparar` (vtable `0x6DCEBC`) fires only on the element/point messages from a click (`0x427800`). Automatic fire exists only in the enemy "Ac" actions (`ClassAcDisparar` 0x6ECF5C, `ClassAcCanon`, `ClassAcTanque`, `ClassAcTorreta`, `ClassAcNidoMetralleta`), driven by mission-data AI and vision organs (`ClassVista01/02/03`). Reusing that AI on a commando would mean building AI objects. | Strongly supported |
| Reusable range and line-of-sight test? | **Yes:** `0x426CF0` thiscall(shoot action, weapon index, element, x, y, z) needs the weapon owned (`+0x98+4i`) and loaded (`+0x48+4i`), then range + LOS (`0x5D09A0` → `0x5D04D0`). Ranges are in the weapon table `0x7501E0` (0xA8 per entry): pistol 300, rifle 1000, SMG 400. It uses no mouse or camera state.<br>Read-only in its own body; the terrain/obstacle callees were not fully audited. The cursor verdict `0x4276F0` is **not** pure: it writes the mouse world point. | Strongly supported |
| Targets without the mouse? | **Yes:** element list `*(0x7B72F0)+0x1E0`, enemy `+0x228 & 4`, dead `& 0x1000`, inside a building `+0x138` (4.1, 5.6). | Strongly supported |
| Issue a shot without a click or a selection change? | **Only through a new mechanism.** The game's own order call `0x560100(unit, action, param)` (used by the game for bombs, traps and carrying) cancels the unit's current order, activates the shoot action (`0x426040`, weapon name), and a target message (`vtbl+0x10`, `MSGA_ACTUASOBREELEMENTO`) starts the shot. Each of these changes game state outside OnCommand/Deselect (D48). The panel of a non-selected commando would be left out of step (**Unknown**). | Strongly supported |
| Detect completion? | **Yes:** shoot action `+0x28`: 2 aim → 4 fire → 3 recovery → 1 armed idle; out of ammunition → 0 (finished). A shot = ammunition decrement (`0x4273E0`). A kill = target `+0x228 & 0x1000`. All visible to the per-step observer (`engine+0x60`). | Strongly supported |
| Several commandos at once? | **Structurally yes:** each unit has its own actions, order and ammunition. | Strongly supported |

## Requirements and costs
- **Hooks:** none for evaluation (polling in the DLL's per-step pass).
- **Dispatch:** direct order calls (`0x560100` plus the target message). That is a new gameplay-state-changing mechanism and needs approval.
- **Architecture:** a per-commando Overwatch state machine, a target-priority policy, re-arming, cancel on any player order, the panel-sync question, and save/load and restart handling.
- **Performance:** cheap if distances are compared before the LOS call (6 commandos × ~100 elements, a few raycasts per step at 20 Hz). LOS cost per call has not been measured.
- **Gameplay:** autonomous fire changes balance (reaction time, kills the player did not choose). It also:
  - makes native noise that can alert enemies or reveal hidden or disguised commandos;
  - spends limited ammunition;
  - needs policy decisions (which enemies, alerted or unaware; vehicles; friendly fire; never grenades) and rules for dug-in, carrying, diving and vehicle states.

## Recommendation
**Feasible only with new mechanisms that need approval, and it is a gameplay change outside "controls only".**
- Target evaluation could reuse native code (`0x426CF0` plus the element list). Dispatch could not: it needs direct order calls.
- If ever pursued:
  1. validate `0x426CF0` as read-only at runtime;
  2. prototype dispatch through `0x560100` in a test build only;
  3. decide the gameplay policy before writing code.
- **Lighter, controls-only alternative:** the player's own group click in the game's group pistol mode (G.22, Group Combat Mode) already gives every selected commando the shot on one click.
