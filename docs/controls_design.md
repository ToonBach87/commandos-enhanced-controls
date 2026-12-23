# Enhanced controls: design notes

Status: **draft**. Action lists must be grounded in what the original game supports. Entries marked "manual" come from the official 36-page UK manual shipped with the GOG version (`MANUAL/Manual.pdf`). Entries marked "RTTI" come from class names in `comandos.exe`. Internal behaviour still needs Stage 1 confirmation.

## 1. Interaction model (from the brief)
1. Select a commando. Hovering a target makes the game compute the applicable actions.
2. The cursor shows the **default** action, preferring non-lethal where one exists.
3. The **mouse wheel** cycles actions up or down and **never executes**.
4. **Left-click** executes via original mechanics. Right-click keeps its original meaning (cancel / drop).
5. Unavailable actions are filtered by commando, inventory, target type and state.
6. The original backpack UI and hot keys remain functional. The enhanced scheme is optional.

## 2. Original controls (manual, verified 2026-12-16)

The manual says: *"The hot keys for each special action work just like if you clicked on that item in your knapsack. Keep in mind that you can only use them if the corresponding items are in the knapsack of the selected man."*

### Global keys
| Key | Function |
|---|---|
| 1…7 | Select commando (manual: Green Beret, Sniper, Marine, Sapper, Driver, Spy, guest) |
| 0 | Deselect all |
| F1 | Help |
| F2…F7 | Camera/window modes |
| P | Pause |
| Num + / Num − / Num * | Zoom in / zoom out / normal |
| TAB | Move knapsack left/right |
| ESC | Main menu |
| Ctrl+B | Mission briefing |
| Ctrl+S / Ctrl+L | Quick save / quick load |
| Alt+Click | Camera tracks target |
| Ctrl+Click | Shoot volley (armed vehicle / machine gun / Driver's submachine gun) |
| Shift+Click | Show selected enemy's field of view |
| Click / double-click on terrain | Walk / run |
| Right-drag | Box select (Ctrl+click faces for multi-select) |

### Action hot keys (manual)
| Key | Function (manual wording) |
|---|---|
| A | Explode remote bomb |
| B | Release bomb |
| C | Lie down on the ground |
| D | Diving gear (Marine) **or** Distract enemy (Spy) |
| E | Grenade |
| F | Shovel |
| G | Pistol |
| H | Hand (pick up items / carry bodies / barrels) |
| I | Activate/deactivate acoustic decoy |
| J | Trap (Sapper) **or** Harpoon (Marine) |
| K | First aid kit |
| L | Lethal injection |
| M | Submachine gun |
| Q | Release acoustic decoy |
| R | Precision rifle |
| S | Stand up |
| T | Release inflatable boat (shallow water only) |
| U | Reuse uniform |
| W | Pliers |
| X | Knife |

Letters are reused per commando (D, J), so the game resolves hot keys against the **selected commando's** inventory.

### Per-commando abilities (manual)
| Commando | Abilities against targets / terrain |
|---|---|
| Green Beret ("Tiny") | Knife X (double-click = run and stab); Pistol G; Decoy release Q / activate I; Shovel F (hide in snow/sand, right-click to emerge); Hand H (carry body, carry barrel, drop barrel on body to hide it); climb (contextual climbing-axe cursor on climbable walls) |
| Sniper ("Duke") | Rifle R (limited ammo); Pistol G; First aid K |
| Marine ("Fins") | Knife X; Pistol G; Harpoon J; Diving gear D; Inflatable boat T; pilots boats |
| Sapper ("Inferno") | Pistol G; Grenade E; Pliers W; Time bomb / remote bomb B (+ A detonate); Bear trap J (pick up again with H) |
| Driver ("Tread") | Pistol G; Submachine gun M (Ctrl+click volley); First aid K; drives vehicles; mans machine guns/artillery |
| Spy ("Duchamp") | Lethal injection L; Uniform U; Distract D (talk to enemy, right-click to dismiss); First aid K; Hand H (carry body) |

### Important for the brief's example
- The brief's illustrative Green Beret cycle "Knock out → Knife → Shoot" assumes a **knock-out** action.
- **BEL appears not to have one.** It is absent from the manual, and no knock-out/punch user-action class exists in the RTTI (`ClassAU*`). The community reports knock-out as a **BCD** addition.
- **Proposed BEL Green Beret enemy cycle: Knife → Pistol** (default Knife, the silent option). This needs your decision, since no non-lethal option exists for him in BEL.
- The Spy's **Distract** is the main non-lethal enemy action in BEL. To be confirmed in Stage 1 via `ClassAcUsuario` subclasses.

## 3. Draft action lists (to be validated in Stage 1)
| Commando | Hover living enemy (default first) | Hover terrain (default first) | Notes |
|---|---|---|---|
| Green Beret | Knife, Pistol | Move, Release decoy, Shovel (snow/sand only) | Hover body → Hand (carry). Hover barrel → Hand |
| Sniper | Rifle, Pistol | Move | Rifle ammo limited; hide Rifle at 0 ammo |
| Marine | Knife, Harpoon, Pistol | Move, Dive (shallow water), Release boat (shallow water) | |
| Sapper | Pistol, Grenade | Move, Bear trap (move-and-place), Bomb (move-and-place), Grenade | Wire fence → Pliers |
| Driver | Pistol, SMG | Move | Vehicles/guns via existing context cursor |
| Spy | Distract (non-lethal default), Lethal injection | Move | Uniform state matters |

## 4. Design decisions (user, 2026-12-16)
Answered by the user during Stage 1 (see `docs/decisions.md` D9, D11–D13):
1. **Green Beret default on living enemies: Knife.** (BEL has no knock-out.)
2. **Mouse wheel cycles Knife ↔ Pistol** for the Green Beret on enemies.
3. **Movement is the default action over ordinary terrain.**
4. **Scrolling never executes an action**; only left-click executes, through the original mechanics.
5. **Original inventory controls and keyboard shortcuts stay functional.**

Still open (not blocking Stage 1):
- Wrap-around vs clamp at the ends (moot for a 2-entry cycle; matters for longer lists).
- Whether a modifier key temporarily restores the original behaviour.

## 5. Green Beret full contextual action system (agreed future design, user 2026-12-17)
Recorded at the Stage 4.3 approval as **future design requirements**. They are not implemented in Stage 4.4.

| Context | Default | Wheel alternatives | Notes |
|---|---|---|---|
| Living enemy | Knife | Pistol | implemented in Stage 4.3 |
| Dead enemy | original hand cursor, shown automatically | — | clicking approaches and picks up the body (original mechanics) |
| Normal terrain | Move | Decoy | Decoy: move to the clicked valid location and deploy it (original mechanics) |
| Snow-covered terrain | Move | Shovel, Decoy | Shovel: move to the clicked valid snow location and bury the Green Beret (original mechanics) |
| Climbable wall | original climbing action and cursor | — | the game already provides this natively; enhanced selection must not override it |

Rules:
- Equipment availability, terrain restrictions and original gameplay rules always apply.
- Wherever the original game already provides intuitive contextual behaviour, preserve it rather than replace it.
- Complete and validate the Green Beret's full contextual action system before extending enhanced controls to the other commandos.

### 5.1 Architecture review (Stage 4.5, read-only; details in `docs/stage4_5_integration.md` §9–§10)

| Context | What the current model already has | What is missing |
|---|---|---|
| Living enemy | knife default, pistol by wheel, per-soldier memory (4.3/4.4) | — |
| Dead enemy | body detection and eligibility (4.1) | a "body" class whose default is to leave state 2 so the game's own hand cursor shows (small change) |
| Open terrain | Move default (state 2) | Move as a **wheel entry**; Decoy as a **pending action** (it acts on selection, so it cannot be a selected item); its cursor |
| Snow | — | a snow test for the pointed ground (Unknown); Shovel as a pending action |
| Climbable wall | native cursor and action preserved (no default, state 2) | — |
| Special states (carrying a body, buried, decoy placed, climbing) | — | each needs its own static investigation |

- The wheel needs a **context-specific cycle builder**: (target class, terrain) → entries {Move, selectable item, pending action}, with availability from the panel slots.
- Pending actions are executed by the Stage 5 **move-and-perform sequencer** (proposed, not implemented): the original Move click, verified arrival, revalidation, then the item's original selection.

### 5.2 Armed knife after its purpose (Stage 4.5; default changed in 4.6)
- **K0 (`CEC_IDLE_DISARM=0`, original behaviour):** an armed knife stays armed after an attack or a knife walk until the player right-clicks or chooses something else.
- **K1 (default since Stage 4.6, D74; `CEC_IDLE_DISARM=0` = K0):** an *automatic* knife whose order is positively idle (walk arrived, or attack ended), and an *explicit* knife after a completed stab, are cleared with the game's own right-click handler when the pointer is over open terrain, so the arrow (Move) returns.
  - Never during an approach, a stab, a walk, a stop short of an unreachable point, a player choice or lock, or a pending click.
  - The user approved K1 as the default after the 4.5 manual validation (D72, D74). K1 is limited to the knife; no other item or order type is cleared automatically.

## 7. Combat Modifier (D144; implemented in Stage 6.4, D147; default key Space D150; Group Combat Mode D151: see `docs/stage6_4_batch.md`)
Holding a configurable modifier key (provisionally Left Alt) temporarily enters Combat Mode.
- **Press:** select the commando's default combat weapon even over ordinary terrain and during ordinary movement where the game permits it. Defaults: Green Beret pistol, Sniper rifle, Marine pistol, Sapper pistol, Driver SMG, Spy pistol.
- **While held:** the wheel cycles all available combat weapons regardless of the hovered context, and deliberate wheel choices persist while the key is held. Hovering never overrides the combat weapon.
- **Release:** the normal contextual controls return.
- **Never:** automatic attacks, grenade throws, movement cancellation or deployment. Keep the active-order safety, the carrying restrictions and the original controls.
- **Before implementation:**
  - interaction with pending equipment deployments (the sequencer);
  - native weapon selection during movement (D54: Move cannot be selected over an armed weapon without a cancel);
  - Alt conflicts (the game, Wine, Gamescope, KDE: Alt-drag, menu accelerators);
  - a configurable key.
- **Reuse:** the weapon tables (`cec_logic.c`), `OnCommand`/`Deselect`, wheel handling, availability (D119) and the D75 cursor refresh.
- Camera panning uses Z by default (D170; Left Ctrl until then, D111). Ctrl stays the game's own (Ctrl+click vehicle and machine-gun fire, SMG volleys, portrait grouping).
