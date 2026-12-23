# Stage 6.4: Combat Modifier and contextual Zodiac (report; approved 2026-12-21, D152, tag `stage-6.4-complete`)

Exe `comandos.exe` SHA-256 `349fab97…0dd7` only. Test DLLs `0.6.4-stage6.4-test1` (`builds/winmm_stage6.4_test1_06d80c34.dll`) and, with the extension (§6), `0.6.4-stage6.4-test2` (`builds/winmm_stage6.4_test2_b2a79c4f.dll`, deployed in `game/working`). Static findings G.21–G.22, runtime F.25–F.26, decisions D145–D151; Overwatch study `docs/overwatch_feasibility.md`. Stage 6.3 closed first (D145, commit `ccf6464`, tag `stage-6.3-complete`, approved DLL `builds/approved/winmm_stage6.3_2c40c9df.dll`); pliers stay on W by design (D146).

## 1. Combat Modifier (D144, D147)
- **Key:** `CEC_COMBAT_KEY` = `LALT` (provisional default) | `RALT` | `CAPSLOCK` | `MOUSE4` | `MOUSE5` | a VK number. Ctrl is refused (reserved). `CEC_COMBAT=0` switches the modifier off.
- **Press:** selects the default combat weapon through the guarded original OnCommand:

  | Commando | Default | Wheel list while held |
  |---|---|---|
  | Green Beret | pistol | pistol, knife |
  | Sniper | rifle | rifle, pistol |
  | Marine | pistol | pistol, harpoon, knife |
  | Sapper | pistol | pistol, grenade (selected only, never thrown) |
  | Driver | SMG | SMG, pistol |
  | Spy | pistol | pistol, syringe |

  Unavailable weapons are skipped (no ammunition, not in the knapsack, button disabled).
- **During ordinary movement:** the weapon is selected over the walking Goto (4→5) and the walk continues. On release the Goto is restored (5→4).
- **While held:**
  - no automatic contextual change and no K1;
  - the wheel cycles only the combat list, whatever the pointer is over;
  - deliberate choices survive pointer moves.
- **Release:** the weapon the modifier selected goes back to the automatic context, so the contextual default returns (Move over ground, knife over a soldier). A weapon the player armed or changed meanwhile keeps its ordinary ownership.
- **Restricted (nothing prepared; retried while held):**
  - carrying a body;
  - the shovel;
  - an accepted deployment (after the click, until it is placed);
  - an armed non-combat order (e.g. the insignia conversation);
  - an active knife or syringe order;
  - a native block (e.g. mission 12's start: disabled buttons).

  A pending (not clicked) deployment is replaced. Nothing is executed, thrown or cancelled, and the key is neutral for the sequencer.
- **Key repeat, focus loss, commando switch, restart and load:** the key state is read at each message pass, so repeats are ignored. Focus loss or leaving gameplay ends Combat Mode and needs a fresh press. A commando switch re-applies his own default.

## 2. Modifier conflicts
| Where | Left Alt | Caps Lock / mouse side buttons |
|---|---|---|
| The game (G.21.1) | **Conflict:** while either Alt key is held the game's camera-tracking mode takes every world left click (tracks a unit or moves the camera instead of using the weapon), every right click, and the cursor (`CUR_CAMARA`). Real letter hot keys are ignored. Alt+Enter toggles the display mode; Alt+F4 closes. | Not used by the game; the weapon's own cursor stays (runtime: `CUR_NPISTOLA` over a distant soldier) |
| Wine | Alt alone: no system-menu stall (the game swallows WM_SYSKEYUP) | none found |
| KDE Plasma 6.8 (this system) | only combinations: Alt+Tab, Alt+\`, Alt+F1, Alt+F3, Alt+F4, Ctrl+Alt+Del; window drag uses Meta | no binding; no xkb option |
| Gamescope | its shortcuts use Super | none |

With Left Alt the modifier can prepare and cycle weapons but cannot fire them while held. Releasing restores the contextual default, so the prepared weapon is undone before the click. **The key choice is yours (D147).** Caps Lock (or a mouse side button) keeps the specified behaviour intact.

## 3. Contextual Zodiac (D148)
- **Terrain cycle:** the Marine gets Move ↔ Zodiac, offered only where the game's deploy rule, replicated conservatively with the authorised read-only sector lookup `0x612B50`, passes from the clicked point:
  - the point is walkable and not deep water;
  - in at least one of 32 directions, 41 units away (his radius + the boat's + 1), there is a type 1/3 sector without flag 4 within 20 height;
  - the line to it and the boat's outline lie in unblocked sectors at that height.
- **Cursor:** original art (`BALSA.WAD`/`BOTE.RLE`, 14×16), 2 px gap, 42×32 box.
- **Execution:** the click is the original Move. After confirmed arrival the rule is checked again from his position, then one OnCommand(5, 3) (T's own path). Placement is confirmed when the boat leaves his container. A native refusal (voice 3) is detected and not retried.
- **Unchanged:** T, boarding ("use" stays the default, D140) and folding.
- **Not replicated:** collisions with objects, so the game may still refuse in rare cases. Never seen after the rule was tightened.
- **Capacity:** H-2 now holds six item cursors (D149: capacity only, the same hook; a compile-time check).

## 4. Pliers
The original W, by design (D146).

## 5. Tests and time
- **Offline:** `test_native` 549/549 (+38: combat lists, defaults, cycling, unavailable weapons, release ownership); `run_tests.sh` 15/15. Exe hashes verified.
- **In-game, wine-staging (`stage64_batch.py`):**

  | Mission | Groups | Result |
  |---|---|---|
  | 13, Left Alt | combat, moving, switch, enemy, zodiac | 34/34 |
  | 13, Caps Lock | combat, moving, enemy | 26/27; the failure was the test expecting `CUR_PISTOLA` where the game showed its own `CUR_NPISTOLA`; check corrected |
  | 6 | combat, deploy | 18/18 |
  | 12 | combat | 8/8 (Green Beret and Sniper natively blocked at the start) |
  | 12 | talk | 9/9 |

- **Directly related regression:** 6.3 boat/barrel 13/13; 6.2 deploy/pickup 16/16 on a fresh mission (one earlier run after my deploy group: 5/7, a test-order interaction: the trap was already used).
- **Test fixes during the run** (harness, not the DLL):
  - posted pointer moves while a synthetic key is held (Wine releases it on warps, arrow SendInput and focus changes);
  - the insignia test's soldier filter (it once took a building);
  - points at the map edge.
- **DLL fixes found by the tests:**
  - commando switch while held (retry after the panel settles);
  - H-2 capacity (the sixth cursor had disabled every terrain item);
  - a too-permissive Zodiac rule (ledge refused by the game);
  - the end-of-sequence text.
- No GE-Proton run and no full regression (6.5).
- **Validation gaps:**
  - real-keyboard behaviour (Alt, Caps Lock lock state, side buttons);
  - an active knife attack while held (logic only);
  - carrying and shovel while held (existing guards, not exercised);
  - a shore point on land in a mission with an open beach;
  - the Driver's SMG and the Sapper's grenade in combat (not in these knapsacks).
- **Time (approx.):** 6.3 closure 10 min; RE (two parallel agents) 6 min; Combat Modifier 55 min; Zodiac 40 min; in-game runs and fixes 45 min; docs 15 min; about 2 h in total.

## 6. Extension (same batch): modifier key, Group Combat Mode, Overwatch study
The three manual checks of the first 6.4 build passed (user). Left Alt and Caps Lock were rejected as defaults.

### 6.1 Modifier key (D150; G.22.4, F.26)
- **Default is now Space.** The world view never uses it; only videos and text fields do, and Combat Mode is off there. Its auto-repeat is harmless (simulated: the wheel applied 38 ms after its input during repeats).
- **Alternatives:** `CEC_COMBAT_KEY=MOUSE4` (side button, unused by the game, but missing on many mice) or `V` (a free letter).
- **Rejected:**

  | Key | Why |
  |---|---|
  | Tab | interface left/right |
  | F1–F7 | help, screen layouts |
  | PgUp/PgDn | network chat |
  | Windows key | KDE launcher, window drag |
  | middle button | awkward with the wheel; the DLL treats it as a held button |
  | item letters | auto-repeat would fire the hot key |

### 6.2 Group Combat Mode (D151; G.22, F.26)
- **Mechanism:** the game already has a group pistol attack. With several commandos selected (box or Ctrl+portraits), pressing the key gives the game's own group pistol command:
  - every member's pistol is selected, with no cancel (an ordinary group move goes on);
  - the game's group pistol mode passes the player's own next click on an enemy to every member;
  - each member fires with his own range, ammunition and line-of-sight checks.
- **Defaults:** pistol for everyone; the Driver's SMG through the same original command on his panel; nothing special.
- **No new mechanism:** no hook, no click interception, no state write by the DLL. New native calls (code-verified like OnCommand):
  - the member command `0x5E6D40` (OnCommand's own inner call);
  - Deselect on a member's panel;
  - the group panel's own mode reset `0x5E1B30`: one UI field (`+0xDCC`), the same reset the game makes on every group reselection. **Authorised by the user (2026-12-21):** it writes only that field, so group membership (`+0xD7C` list) and every member's order are preserved (runtime: same members, walking members' Goto unchanged).
- **All or nothing:** if any member cannot prepare a firearm, nothing is prepared and the reason is logged. Excluding a member natively would mean changing the selection, and an unarmed member would walk to the clicked enemy.
- **Release:** members' selected firearms are deselected (walks go on) and the group mode is reset. After a group attack the members stay armed and the game's group pistol mode stays, as natively (the original right-click ends it).
- **Shared cursor:** the native group pistol cursor (`CUR_PISTOLA` when at least one member can fire, else `CUR_NPISTOLA`). The SMG crosshair (`CUR_PTOMIRA`) has another hotspot (8,8 vs 0,3) and size: swapping it in H-2 would misplace the aim point or leave trails, and writing the group's cursor pair is a state write. **Not used.**
- **Tests:**

  | Mission | What | Result |
  |---|---|---|
  | 13 | mixed group of five: defaults, no cycling, cursor, release, preparation during a group move | 12/13 |
  | 13, 6 | actual group attack | the click dispatched the game's shoot order to every member, but no shot: out of range or line of sight; mission 6 group spotted |
  | 1 | portrait group with the Driver's SMG | 5/5 |
  | 12 | unavailable members (native start state) | 5/5 |
  | 13 | single-commando regression with Space | 31/31 |

- **`CEC_GROUP_COMBAT=0`** turns Group Combat Mode off.

### 6.3 Overwatch (research only; stays exploratory, not to be implemented: user 2026-12-21)
`docs/overwatch_feasibility.md`. **Feasible only with new mechanisms that need approval:**
- Target evaluation could reuse the native range/LOS test `0x426CF0` and the element list.
- Firing without a click needs direct order calls (`0x560100` plus the target message) that change game state and cancel orders.
- It changes balance and is outside "controls only".
- The group pistol mode above is the controls-only alternative.

## 7. Manual checks (at most 3)
1. **Space, single commando:** hold Space with the Green Beret near a soldier. The pistol is selected and its cursor shown; the wheel cycles pistol ↔ knife; a click shoots; release returns to the context. Watch for anything odd while Space auto-repeats.
2. **Group attack** (e.g. mission 6, Green Beret + Sniper + Sapper by right-drag, or Ctrl+click on portraits): hold Space. Everyone gets pistols, the group cursor is the pistol, and the wheel does nothing. Click an enemy in range: does every member in range shoot? Release: the members stay armed until the original right-click.
3. **Group move, then Space while walking:** the walk goes on. Release: still walking, and a ground click is the ordinary formation move again.

## 8. Closure (D152)
Manual validation (user, 2026-12-21), all PASS with no issues reported:
- individual Combat Mode with Space;
- Group Combat Mode, including actual firing by several commandos;
- group movement preserved, and ordinary movement restored;
- the earlier individual Combat Modifier and contextual Zodiac checks.

All 6.4 decisions are approved (D147–D151). Approved DLL `builds/approved/winmm_stage6.4_b2a79c4f.dll` (`0.6.4-stage6.4-test2`). Exe SHA-256 verified (`349fab97…` in `game/working`, `game/original` and the Heroic install).
