# Project scope

## Goal
A free, publicly distributable modification for **Commandos: Behind Enemy Lines** (GOG version first) that modernises its control scheme while preserving the original gameplay. The difficulty should come from solving tactical problems, not from fighting the interface.

## In scope
1. **Context-sensitive enemy interactions.**
   - Select a commando and hover an enemy. The cursor shows the default applicable action (non-lethal preferred where one exists).
   - The mouse wheel cycles the available actions in either direction. The wheel only *selects*; it never executes.
   - Left-click executes through the original game mechanics.
   - Actions that are unavailable (commando, inventory, target type, game state) are excluded. Original cursor graphics are reused.
2. **Context-sensitive terrain interactions.** The default is Move; the wheel cycles terrain actions the commando actually supports (e.g. bear trap, explosives, decoy).
3. **Move-and-perform commands.**
   - Example: select the Sapper, choose "bear trap", click a location. He walks there and places the trap.
   - Must respect original movement, pathfinding, animations, placement rules and equipment availability.
   - Pending actions are cancellable, and a replacement command never lets a stale queued action fire.
4. **Later:** contextual interactions with unconscious/dead enemies, friendly commandos, vehicles, buildings/doors, water, climbable and interactive objects. Determined from the game, not assumed.
5. **Backwards compatibility.** The original inventory UI and keyboard shortcuts keep working. The enhanced scheme will be optional and configurable.

## Explicitly out of scope (for now)
Higher resolutions, widescreen, camera zoom, graphics, texture replacement, enemy AI, mission changes, balancing, porting to the Commandos 2 engine, recreating the game in Godot or any other engine. Resolution work may be considered after the enhanced controls work.

## Constraints
- Retain the original engine wherever possible.
- Distribute only our own code. Operate on the user's legally obtained installation. Do not bypass DRM or licence restrictions (the GOG exe has no DRM).
- Must work under Wine/Proton on Linux. Windows compatibility is desirable.
- BEL first. Beyond the Call of Duty (different exe, different hot keys and extra actions such as knock-out) may follow.
