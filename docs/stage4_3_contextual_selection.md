# Stage 4.3: contextual action selection through the game's own functions (option E)

Status: **implemented on branch `stage-4.3`; awaiting the user's manual validation. Not committed, not tagged.**
Stage 4.4 has not been started.

- Supported exe: `comandos.exe` SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` only.
- Approval: D48 (option E).
- Static evidence: `research/reverse_engineering/G_frame_selection_cursor.md` G.9.
- Runtime evidence: `F_runtime_validation.md` F.12.
- Names of game functions are analyst-assigned unless they are RTTI names.

## 1. What changed for the player (Green Beret, single player)

| Situation | Before (Stage 3) | Stage 4.3 |
|---|---|---|
| Wheel over an armed order (state 5, wheel towards the armed item) | nothing; only a right-click returned to it | wheel returns to the armed item through `Deselect`; the order keeps running |
| Wheel in general | hot keys X/G delivered to the game | `OnCommand` (what the knapsack calls) / `Deselect`, applied in the same message; same cycle, wrap, availability and delta rules |
| Pointer on a living soldier (nothing selected, or movement) | nothing | knife selected (the game's own knife cursor) |
| Pointer back on open ground | nothing | the automatic knife is undone (Move) |
| Pointer on a friendly commando, body, building, object, decoy, dog or unknown | nothing | nothing; an automatic selection is undone (original behaviour) |
| Pointer on the interface, menus | nothing | nothing |
| Player's own selection (key, knapsack, wheel), or an armed weapon | kept | kept: automatic selection never replaces it |

Hovering and scrolling never execute, cancel, redirect or interrupt anything. Only the player's click acts, and it acts with the game's own rules.

## 2. Architecture

- **Wheel (4.3.1).** `cec_main.c` `wheel_apply` → `cec_plan_wheel` with `v.internal = 1` → `cec_int_select` (`OnCommand(ctl, 5, type, 0)`) or `cec_int_deselect` (`Deselect(panel)`).
  - Ordering is unchanged from Stage 3.1: if the player's selection-relevant input has not been applied yet, the step is deferred and applied at the start of the next message after the game has applied it.
  - Fallback: if the code check fails or `CEC_INTERNAL=0` is set, the Stage 3 hot keys are used (with Stage 3 semantics).
- **Context (4.3.2/4.3.3).**
  - Timer `CEC_TIMER_CONTEXT` (15 ms), handled only in `WM_TIMER`. Windows generates `WM_TIMER` only when no posted or input message is waiting, i.e. at the end of the game's message pass, before the frame that resolves and draws the cursor (G.1).
  - At most one evaluation per game frame, plus one after a pointer move.
  - Steps:
    1. read the live target (the Stage 4.1 re-evaluation `cls_live`: unfiltered rule, frontmost, conservative body rule, no pathfinding);
    2. `cec_ctx_observe` / `cec_ctx_target` / `cec_ctx_decide` (`cec_context.c`, pure, unit-tested);
    3. guarded call;
    4. `cec_ctx_after_call`.
- **Clicks** are never delayed, intercepted, changed or synthesised. `click_consistency` (read-only) compares the cursor the game drew last with the item the click will execute.
- **No code patches, overlays, game-state writes or synthetic right-clicks.** The only effects on the game are the two original functions, called on the game thread.

## 3. Production safeguards (`cec_internal.c` `cec_int_guard`, `cec_context.c` `cec_view_guard`)

| Guard | How |
|---|---|
| Executable | the DLL's SHA-256 gate (whole exe) before anything is enabled |
| Function code | 16 bytes at `0x5EB370`, 16 bytes at `0x5DFDE0` and the 5-byte thunk `0x405DF3` compared with the original; mismatch → internal calls off for the session (hot-key fallback, no context) |
| Engine / interface objects | engine vtable `0x6F3828`; controller; current panel vtable `0x6F8AE4` (`ClassSubInterfaceAliado`); all reads `VirtualQuery`-checked |
| Selected commando | panel token in the supported list (Green Beret `COMANDO`); panel unit present; unit id (`unit+4`) == engine selected id (`engine+0x64`) |
| Item / selection state | panel state 2..5; no blocking unit flags (`0x18`); `+0xF84` none / selected / armed (G.9.2); item in the commando's list and DISPONIBLE; never the selected or the armed item (that is `OnItemPressed`'s toggle/cancel branch); `Deselect` only in states 3/5 |
| Thread | `GetCurrentThreadId()` == the window's thread (recorded at the first subclassed message) |
| Active gameplay | `engine+0x108 == 0` and `engine+0x110 != 1` (menus 1, videos 3, pause 4, loading 0x12, unknown 0x11 excluded) |
| Focus | game window is the foreground window |
| Multiplayer / network | `engine+0xF4 == 0` and mode != 0xE (§4) |
| Player input first | automatic calls only with the game's input queue empty, no key/button message waiting (`GetQueueStatus`), no button held; never while a wheel step is deferred or player input is unapplied |
| Transitions, load, restart, lifetime | every evaluation re-reads all pointers; a new panel object resets the context (`cec_ctx_observe`); its current selection is treated as the player's |

## 4. Multiplayer exclusion

Static evidence is in G.9.1:
- `OnCommand`'s default branch serialises commands through the network session when `engine+0x108 == 0xE && engine+0xF4 != 0`;
- `Deselect` has no such branch.

Rule: internal calls (wheel and context) only in single-player gameplay (`cec_mode_allows_internal`). In any other gameplay mode (network game 0xE, unknown 0x11):
- there is no automatic selection;
- the wheel falls back to the Stage 3 hot keys (the original input path, which the game serialises itself), so Stage 3 behaviour is unchanged there.

Runtime: single-player Mission 1 has `engine+0xF4 = 0`. A network game was not started (out of scope); the network branch is **untested** and stays excluded until separately investigated and approved.

## 5. Context model (`cec_context.c`; extensible per commando)

- Owners of the current selection:
  - `auto` (made by the DLL);
  - `wheel` (the player's wheel choice, for the current target). When the player moves the pointer to another target (a soldier walking under or away from a still pointer does not count, 4.3.4):
    - a wheel step made on a living soldier adjusted his automatic default, so it becomes `auto` (leaving him returns to Move);
    - a wheel step made anywhere else (ground, a commando, objects) is an explicit choice like a hot key, so it becomes `player` (kept until consumed or cleared). This was corrected in 4.3.4 after a run in which the Green Beret walked under a still pointer and his wheel-selected knife was undone;
  - `player` (key / knapsack, or unknown origin at panel creation);
  - `none`.
- Locks:
  - `until-consumed`: a player selection blocks automatic selection until a click arms it or it is cleared;
  - `target`: a right-click clear blocks automatic selection until the player moves the pointer (more than 4 px from the right-click) and the target changes. A soldier walking under a still pointer does not end it (4.3.4).
- **Automatic selection only ever replaces nothing or its own selection.**

| Context (live class) | Decision |
|---|---|
| living hostile soldier (`enemy-alive`) | the commando's `enemy_default` (Green Beret: knife) if DISPONIBLE; never a guessed alternative; not over an armed weapon the player chose (`player-armed-another-weapon`); over a walk (armed Goto) → knife over it (state 5) |
| ground | Move: state 3 → `Deselect` (own selection only); state 5 over a walk → `Deselect`; armed weapon → **not reachable** (§7); own selection over an armed weapon → `Deselect` back to it |
| friendly / selected commando, dead enemy/commando, building, object, decoy, dog, unknown | original behaviour: nothing; an own selection is undone |
| interface, not gameplay | nothing (no automatic call at all) |

Minimum transition behaviour only:
- one decision per target change;
- no repeated calls on the same target;
- a refused call is not repeated for that target.

Hysteresis, dwell times and persistence are Stage 4.4.

## 6. Armed-item cycling (4.3.1)

Results are in §11. The wheel cycles knife ↔ pistol while a knife order runs:
- pistol over it: `OnCommand`, 4 → 5;
- back to the knife: `Deselect`, 5 → 4.

In both cases the order is untouched: same action object, internal state and target, and the walk continues. This also holds after the order reaches the idle armed state.

## 7. Can Move be selected without cancelling? No (architectural limitation)

The evidence is in G.9.3:
- movement is the panel's embedded slot `+0xDC4`, reachable only through `FUN_005de440`, which cancels the current action first;
- there is no "Move selected over an armed item" state.

With the knife armed, the approved architecture can show the knife (the original behaviour: a ground click makes the knife walk there) but cannot make the next click a plain move without cancelling or disarming.

Alternatives (none implemented):
- **(A) Original behaviour (in effect).** With a weapon armed, a ground click is the weapon's act-on-point walk. For the knife this is a Goto-derived walk, so the commando moves there. The limitation is logged as `move-not-selectable-over-armed-item`.
- **(B) Approved automatic disarm of an idle armed weapon.** Only when the order is finished/idle (knife `+0x160 == 0`), through the original right-click path or `FUN_005de440`. This cancels the (idle) order, so it needs explicit approval; it is Stage 4.4 material.
- **(C) Cursor-only hook** showing a move cursor while the knife stays armed. This needs a code hook and would make the cursor disagree with what the click does. Not recommended.

## 8. Cursor/click consistency (§9 of the authorisation)

Results are in §11.

1. **New selection with the previous cursor's mask.** The click's pick is filtered with the cursor mask resolved at the start of the previous frame. Stage 4.2 E3 showed that `OnCommand` changes the selection within the same message, and that the next frame's `ResolveCursor` uses it.
   - Automatic changes happen at the end of a message pass, so the frame that follows resolves the new cursor before any later click is applied.
   - A wheel step applied in the same pass as a click still uses the old mask (as the original X+click does, Stage 4.2 race test).
2. **Click after the selection changed but before the new cursor was drawn.** This can happen for up to about one frame (≤ 50 ms at 20 fps, plus display latency). The DLL detects:
   - (a) a click in the same message pass as an automatic change (impossible for posted input, because `WM_TIMER` runs only on an empty queue; possible when the click arrives between the timer and the end of the drain);
   - (b) a click whose input time (`GetMessageTime`) precedes the first message after the frame that drew the change (an upper bound for "the player clicked while the old cursor was shown").

   Both are logged and counted (`context stats`). The hazard is not dismissed. A fix would need one of:
   - **(i) Roll back an undrawn automatic change before forwarding the click.** In the subclass, before passing a left click on: if the click's input time precedes the drawn time of an automatic change, call `Deselect`/`OnCommand` to restore the previous selection first. The click itself is not delayed or altered. This is a click-synchronisation mechanism and **needs approval**: it is designed here, not implemented.
   - **(ii) Dwell time before automatic changes** (Stage 4.4 hysteresis). This makes the window rarer but does not close it.

**Measured** (hover onto the sentry, then a click after a delay; repeated in four runs):

| Delay hover → click | What the click did | DLL verdict |
|---|---|---|
| 0–60 ms (same or next pass) | original action (the automatic change had not happened yet) | consistent |
| 100 ms | knife on the soldier; knife cursor already resolved | **EARLY** (made within the frame that drew it) |
| 150–200 ms | knife on the soldier | consistent |
| wheel + click in the same pass (player's explicit choice) | knife (the wheel's choice) on the soldier | MISMATCH (drawn pistol); same class as the original X + click |
| hot key / knapsack + click | the player's item | no automatic change in between |

- No click executed an item different from the cursor the game had resolved because of an automatic change.
- The two `MISMATCH` clicks per run come from the player's own input in the same pass (the wheel, and the original X key).

## 9. Switches

- `CEC_INTERNAL=0`: Stage 3 hot keys, no context.
- `CEC_CONTEXT=0`: wheel through the internal functions, no automatic selection.
- `CEC_TARGET_DIAG=1`: logs every contextual decision change and every click's consistency.
- `CEC_TEST_HOOKS=1`: enables `CEC_TEST_CONTEXT_STATS`.
- Unchanged: `CEC_DISABLE=1`, `CEC_WHEEL=0`, `CEC_DEBUG=1`.

## 10. Files

- New:
  - `mod/src/cec_internal.c/.h` (guards and calls);
  - `mod/src/cec_context.c/.h` (decision model);
  - `mod/tests/stage43_context.py`;
  - `mod/tests/stage43_life.py`;
  - this document.
- Changed:
  - `mod/src/cec_main.c` (wheel path, context timer, click diagnostic, switches, version `0.4.3-stage4.3-test`);
  - `cec_game.c/.h` (snapshot: network session, selected id, unit id, armed ACCION, `+0xF84`);
  - `cec_logic.c/.h` (`internal`, `op`, `enemy_default`);
  - `cec_experiment.h` (addresses now from `cec_internal.h`);
  - `mod/build.sh`;
  - `mod/tests/test_native.c` (+85 checks);
  - `mod/tests/ingame_wheel_test.py` (4.3 expectations; Stage 3 expectations kept for `CEC_INTERNAL=0`);
  - `mod/tools/cec_sendkey.c` (`v:x,y`, `W:x,y`);
  - `mod/wine_tool.sh` (waits for the helper to start).
- Research: `G_frame_selection_cursor.md` G.9, `F_runtime_validation.md` F.12, `README.md` index.
- Docs: `decisions.md` D48–D54, `roadmap.md`, `handover.md`, `toolchain.md`, `CLAUDE.md`.

## 11. Results (build `0.4.3-stage4.3-test`, DLL sha256 `5e7555b1…`, Mission 1, private display `:73`)

Regression recipe: build, then the scratch regression script. Its steps (all reproducible by hand):
1. `mod/run_tests.sh`.
2. `ingame_session.py` four times: `CEC_INTERNAL=0`, `CEC_CONTEXT=0`, default, and `CEC_TARGET_DIAG=1`.
3. A `--stay` session with `CEC_CONTEXT=0`, then `target_diag_checks.py` and `stage42_experiments.py all`.
4. A `--stay` session with `CEC_TEST_HOOKS=1 CEC_TARGET_DIAG=1`, then `stage43_context.py all`.
5. A `--stay` session, then `stage43_context.py perf`.
6. Three `--stay` sessions (`CEC_CONTEXT=0` / `CEC_INTERNAL=0` / `CEC_DISABLE=1`), then `stage43_context.py disabled`.
7. GE-Proton: the same with `CEC_WINE`/`CEC_PREFIX=cec-proton`/`CEC_DLLOVERRIDES=winmm=n,b`.

| Suite | Result |
|---|---|
| Native unit tests (`test_native`) | **215/215** (130 before 4.3; +85: internal wheel planning, `cec_plan_to`, mode guard, `+0xF84` rule, context sequences incl. the delayed right-click, right-click lock and wheel-choice scope) |
| Forwarding / exports | 15/15; 189/189 exports |
| Stage 3 suite, `CEC_INTERNAL=0` (exact Stage 3 behaviour) | **65/65**, clean quit and shutdown; no WARNING/FATAL in any mode |
| Stage 3 suite, 4.3.1 (`CEC_CONTEXT=0`) | **65/65** (Stage 3 expectations updated only where 4.3.1 changes them: state 5 + wheel → `Deselect`) |
| Stage 3 suite, context on | **65/65** (0 automatic calls: the suite's pointer never rests on a soldier, so this shows non-interference) |
| Stage 3 suite, context on + diagnostics | **65/65** |
| Stage 4.1 target checks (context off) | **21/21** |
| Stage 4.2 experiments (context off) | **28/28** |
| Stage 4.3 context checks (`stage43_context.py all`) | **49/49** (hover, classes, interface, player input, wheel, orders, §9 timing, moving soldier, camera, other commando, menu, restart, load). 41 automatic calls, 0 refused. In that run the commando hover inside the wheel-choice check was skipped (Green Beret off screen); it is covered by unit tests and by the Stage 3 suite's F3 walk |
| Performance / responsiveness (`perf`, diagnostics off) | **3/3**: 20 automatic changes for 20 pointer moves. Pointer move → change **48 ms mean, 49 ms max** (one game frame at 20 fps). Deciding evaluation incl. the call: 307 µs mean, 341 µs max. All evaluations: 233 µs mean, 448 µs max; at most one per frame plus one per pointer move, i.e. ≈0.5 % of a 50 ms frame. Single spikes up to 3.6 ms with diagnostics logging on |
| Feature disabled: `CEC_CONTEXT=0`, `CEC_INTERNAL=0`, `CEC_DISABLE=1` | hovering a soldier changes nothing, no context lines, no warnings (2/2 each) |
| GE-Proton 11-9 (isolated `prefixes/cec-proton`, `winmm=n,b`) | exe SUPPORTED, functions code-verified; Stage 3 suite **65/65** with walk checks; context hover **8/8** |
| Original exe hashes (Heroic, `game/original`, `game/working`) | `349fab97…0dd7` unchanged; no mod files in the Heroic folder |

**Closure regression** (after the user's approval, before the commit; same DLL `5e7555b1`): every suite above passed again.
- Unit tests 215/215; Stage 3 suite 65/65 in all four modes; 4.1 checks 21/21; 4.2 experiments 28/28.
- Context checks 49/49 (37 calls, 0 refused); perf 3/3 (48 ms mean, 49 ms max; 313 µs mean).
- Disabled checks all pass; GE-Proton 65/65 + 8/8.

DLL corrections made during 4.3.4:
- **Wheel choice undone after a target change.** In one Stage 3 suite run (context and diagnostics on):
  - the player had wheeled the knife over a plain walk on ground;
  - the Green Beret then walked under the still pointer, which changed the target to "selected commando";
  - the context then undid the knife with `Deselect` (5→4; the walk was unaffected).
  
  Undoing a wheel choice made away from a soldier overrode an explicit command (§8). It is now treated like a hot-key choice (§5); unit-tested and checked in game ("wheel pistol on ground kept over a soldier, the commando and ground").
- **Delayed right-click.** The game applies a right-click a pass or more after the button-down. The context used to consume its "right-click seen" flag before the deselect appeared, and in one run it re-selected the knife on the soldier the player had just right-clicked. The flag is now kept until the change is observed (max 600 ms); unit-tested (F.12).

- **Right-click lock ended by the world moving.** In one Stage 3 suite run (context on):
  - the player's right-click on patrol soldier 1 cleared the knife;
  - 150 ms later soldier 2 of the same patrol walked under the still pointer, and the knife was selected again automatically, overriding the explicit right-click (§8).
  
  The lock now ends only after the player moves the pointer away (§5); unit-tested.
- **Wheel choice ended by the world moving.** In one Stage 3 suite run (context and diagnostics on):
  - the player wheeled to the pistol over his running knife approach while the pointer rested on a soldier;
  - the soldier walked away from under the still pointer, and 6.4 s after the last pointer move the context undid the pistol with `Deselect` (5→4; the order was untouched).
  
  The wheel's scope now also ends only after a player pointer move of more than 4 px from where the wheel was used; unit-tested.

Harness corrections made during 4.3.4 (none affected the DLL's behaviour):
- **The game re-reads the real cursor.** A test pointer parked on the sentry pulled the game's mouse back onto him, so the tests now warp the private display's pointer with each hover (`seq W:x,y`).
- **Helper start-up race.** `mod/wine_tool.sh` could return before the helper started, so the tests continued while their input arrived seconds later. The wrapper now waits for the helper to start, and `hover()` confirms the position in game memory.
- **Short walks.** The plain-walk check now uses a single timed sequence and the DLL's own before/after record.
- **Lost helper launches.** About one Wine launch in a few hundred never starts; once this dropped a wheel detent. `wine_tool.sh` now reports it, and the Stage 3 test retries once (safe: the helper prints before it sends anything).
- **F2 patrol aim.** The test now clicks only once the game's own pick shows the soldier, and only below the top band of the view (clicks there gave act-on-point knife orders, also in Stage 3 hot-key mode). "Walk continues after the wheel" now compares movement before and after the wheel, so a game-paused approach is not reported as a mod fault.

## 12. Manual gameplay validation checklist (Green Beret, Mission 1)

**Result (user, 2026-12-17): 37 passed, 1 failed, 0 skipped, 0 untested. Approved as a development milestone (D55).**
- Overall responsiveness feels natural; no noticeable performance problems.
- **Failed:** "Quickly move the mouse from an enemy to terrain and click: observe action and cursor consistency". The user's observation, verbatim: "Quickly moving cursor off the enemy, the knife remains briefly and then changes to the normal movement cursor shortly, but it isn't immediate. It doesn't seem to be a big issue."
  This was a brief cursor-transition delay. An incorrect executed command was not established by the observation. It stays recorded as a failed check and is investigated in Stage 4.4.
- **The manual session log** (`logs/manual_stage43_20261217_1934_cec_mod.log`, 13.7 min, git-ignored, read-only):
  - 108 automatic calls, none refused; 7929 evaluations (mean 198 µs, max 553 µs); 88 clicks; no warnings;
  - one click flagged EARLY: made 12 ms after an automatic `Deselect` (enemy → ground while walking); the cursor drawn was the arrow and the item executed was none (Move), so it was consistent in effect;
  - no `MISMATCH`;
  - automatic changes came 48–51 ms after the **last** pointer move in 93 of 108 cases. In 8 more it was 2–4 frames; the remaining 7 came 0.5–2.6 s later (soldiers moving under a still pointer).
  
  No change happened less than 48 ms after a pointer move. While the pointer is moving, moves arrive every few ms, so the change waited until the pointer had stopped for about one frame. That fits the delay the user observed (analysed in Stage 4.4).

Checklist as given to the user:

Install: `mod/deploy_test.sh install` (already deployed to `game/working/`). Start with `tools/scripts/run_test.sh`. The log is `game/working/cec_mod.log`.

Wheel (4.3.1):
1. Idle, wheel up → knife cursor; again → pistol; again → knife; wheel down reverses. One detent = one step.
2. X/G keys and knapsack clicks still select as before; the wheel continues from what they selected.
3. Knife-click on a far ground point (knife walk). While walking: wheel → pistol cursor over the knife; wheel → knife cursor again. The walk never stops or changes direction.
4. Same as 3, but after he arrives (knife still armed): wheel → pistol, wheel → back to knife; nothing is cancelled.
5. Knife-click on a patrol soldier; while he approaches: wheel → pistol, wheel → knife; the approach continues to the same soldier.
6. Scrolling never stabs, shoots, walks or cancels.

Contextual selection (4.3.3):

7. Idle, move the pointer onto a living soldier → knife cursor appears by itself (about 1 frame); move to open ground → normal arrow.
8. Rest the pointer on a soldier: the cursor does not flicker or re-select.
9. Pointer over a friendly commando, a hut, the truck, a barrel, a dead soldier → nothing automatic; an automatic knife is undone over them.
10. Pointer over the knapsack, the top bar, or menus → nothing changes.
11. Press G (pistol), move over a soldier → stays pistol; over ground → stays pistol. Right-click → arrow; the next soldier gets the knife again.
12. Right-click while on a soldier (cursor knife) → arrow. It is not re-selected while the pointer stays still, even if another soldier walks under it; move to another soldier (or away and back) → knife.
13. On a soldier: wheel to pistol → stays pistol while the pointer stays on him or stays still (even if he walks away); move the pointer to ground → arrow.
13a. On ground (or while walking): wheel to knife or pistol → it stays when the pointer passes soldiers, your commando or ground, until you click or right-click.
14. Plain walk (no item), then pass the pointer over a soldier → knife cursor while walking; back on ground → arrow; the walk continues throughout.
15. Knife walk to the ground (knife armed): pointer over ground → still the knife cursor (limitation §7, a ground click is the knife's walk).
16. A soldier walking under a still pointer → knife cursor while he is under it; arrow when he has gone.
17. Scroll the map with the arrow keys under a still pointer → the cursor follows what is now under it.
18. Click on a soldier right after moving onto him (fast flick and click): note which action happened and whether the cursor you saw matched. The log flags such clicks (`click: … EARLY/MISMATCH`). Please report how it feels.
19. Select another commando: no automatic changes for him. Back to the Green Beret: works.
20. Save, load, restart the mission: works afterwards. Pause (P) and menus: nothing changes.
21. `CEC_CONTEXT=0` → wheel only, no automatic selection; `CEC_INTERNAL=0` → exactly Stage 3.
22. GE-Proton (Heroic's runner) needs `WINEDLLOVERRIDES=winmm=n,b` for the game (not applied to your Heroic config).

## 13. Unresolved limitations

1. **Move over an armed weapon:** not selectable without a cancel (§7, D54). Decision needed on option B.
2. **Click within about one frame of an automatic change** may execute the new item before its cursor is on screen. It is detected and logged (EARLY) but not prevented. The rollback design (§8 i) needs approval.
3. **Wheel or key plus click in the same pass** uses the previous cursor's mask. This is original game behaviour, flagged MISMATCH by the diagnostic.
4. **Network games:** excluded; their branch is untested (D53).
5. **Evaluation cost:** about 0.25 ms per frame (the full element walk with `VirtualQuery`). It could be reduced (cached region checks) if needed.
6. **Windows:** untested; no compatibility claimed.
7. **Dead enemies** are classified only by the conservative 4.2 body rule and never get an automatic action (original behaviour).

## 14. Recommended Stage 4.4 plan (not started)

1. **Hysteresis and dwell:**
   - a short dwell (e.g. 1–2 frames) before an automatic change, and before undoing one when the pointer leaves a target briefly;
   - measure the effect on the EARLY rate from §8.
2. **Persistence:** keep a wheel choice per target class (e.g. pistol for soldiers) rather than per target, if the user wants it.
3. **Click-safety decision:** approve or reject the rollback-before-click design (§8 i), with a measured rate from manual play.
4. **Option B decision** (automatic disarm of an idle armed knife so ground shows Move), with its exact preconditions.
5. **Cost reduction** of the target read (cache `VirtualQuery` regions per frame).
6. **Further classes** (dead bodies, decoys, dogs) only with evidence of what the player expects; other commandos are Stage 4.5/5 scope.
