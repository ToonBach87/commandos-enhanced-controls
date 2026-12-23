# Stage 6.1: shared equipment batch (report; approved 2026-12-20, D130)

Exe `comandos.exe` SHA-256 `349fab97…0dd7` only. Test DLL `0.6.1-stage6.1-test1`. Static findings G.18, runtime F.22, decisions D124–D129. Names are analyst-assigned unless RTTI or game strings.

## 1. Completed
| Area | Commandos | Result |
|---|---|---|
| Targeted weapons (wheel, enemy default, native cursors) | all six: Green Beret, Marine, Driver, Sniper, Sapper, Spy | verified in-game, on by default (D124) |
| Sniper rifle `MIRILLA` 0x0C (R), grenade 0x06 (E) | Sniper, Sapper | added to the shared targeted-weapon family (action 0x28) |
| Hand on bodies + carrying guard | every commando whose unit carries (game bit `+0x304 & 0x20`: Green Beret, Spy) | generic (D125) |
| Ground-deployed equipment: trap 0x05, remote bomb 0x04 | Sapper | terrain cycle + sequencer + H-2, move-and-deploy verified in-game (D126) |
| Time bomb 0x49 | Sapper | mechanism ready, **not offered: cursor art does not fit** (D127) |
| Test infrastructure | — | any campaign mission by the game's PASSWORD menu (D128) |

Crossbow and flamethrower: not in any BEL mission (no `IT_BALLESTA`/`IT_LANZALLAMAS` in the .MIS files).

## 2. Shared mechanisms (reused, no new hook, no new call type)
- **Targeted weapons:** the existing lists in `cec_logic.c` (one row per item), the same wheel, context, availability (D119), carrying (D114/D116) and single-action (D117) rules. Selection stays the game's own `OnCommand(5, item)`; the game draws its own cursor and executes the click.
- **Body Hand:** the 5.6 rule (the game's body finder, visibility, not carried) was already per unit; every list now names the Hand as body default and the unit bit decides.
- **Ground-deployed items:** the decoy's path end to end. One table `cec_deploy_def` (`cec_move.c`: item, commando, slot action, the action's vtable, phase field, start phase, put-down phases) and one terrain cycle per commando (`terrain_items` in `cec_main.c`: Green Beret Move/Shovel/Decoy; Sapper Move/Trap/Time bomb/Remote bomb). Offer = 5.4 ground rules + the game's slot rules (DISPONIBLE, ACCION, BEMPIEZAACTIVA 1, PARAM `SUELTA`, button enabled). Pending = DLL state; H-2 shows the item's 16-row art (`cec_art.c` rows from the item table); the click is the original Move; the sequencer calls `OnCommand(5, item, 0)` once after the confirmed arrival and revalidation; the result is read from the game's own action (start phase, put-down phases, finished).
- **Code checks** of both new actions (vtable slots and function bytes) run once per session; a mismatch disables only that item.

## 3. Item-specific differences
- **Trap** (`ClassAUManejaCepo`): Activate acts only on PARAM `SUELTA` (phase 2 → put down 5 → animation 6). Picking a trap up is a separate path (`MSG_SOY_UN_CEPO`), never reached from the knapsack.
- **Bombs** (`ClassAUManejaBomba`, shared by the time bomb and the remote bomb): `SUELTA` puts a held bomb down at once (phase 4 → 5); `ACTIVA` detonates remotely; any other PARAM picks a bomb up. The DLL checks PARAM `SUELTA` before offering and before the call; detonation (`ACTIVADOR` A) stays original.
- **Art:** the item table's palette names for both bombs are wrong (hyphen/underscore swapped); the DLL uses the names the WADs hold. The remote bomb's art is narrow (6×16).
- **Enemy defaults:** pistol for the Sniper and the Sapper (rifle and grenade only by the wheel); syringe for the Spy.

## 4. Blockers / deferred
- **Time bomb cursor** (D127): needs a design decision (smaller height for wide art, the larger box, or original B only).
- **Hand retrieval of placed traps/bombs, contextual detonation, grenade at ground points** (D129): deferred (new design or mechanism).

## 5. Test infrastructure (§2, about 40 min)
- `mod/tests/mission_codes.py`: codes computed from the exe (the game's decoder inverted, G.18.1). `ingame_session.py --mission N`: NEW GAME → PASSWORD → code → RET → briefing skipped; about 50 s to a running mission with no saves and no file or state changes.
- `stage61_batch.py` is parameterised over the commandos of whatever mission runs (keys 1–6, lists from one table) and picks targets at runtime (nearest soldier brought on screen by the camera, free ground beside the commando): no patrol timing, no fixed element names.
- Quick save: the code paths are known (`QLOAD.SAV`), the key binding is not; not needed.

## 6. Test results (wine-staging 11.22, private display :73)
Deployed DLL `0.6.1-stage6.1-test1`, `builds/winmm_stage6.1_test1_94e64d68.dll` (= `game/working/winmm.dll`). Exe hashes (working, original, Heroic) `349fab97…`; Heroic has no mod files. GE-Proton not run (no compatibility-sensitive change; no new hook).
| Suite | Result |
|---|---|
| Offline (`run_tests.sh`) | 485/485, 15/15, exports 189/189 |
| 6.1 mission 4: weapons (Green Beret, Sniper, Marine, Sapper, Driver) | 28/28 |
| 6.1 mission 4: deploy (trap) | all passed (first run 11/16: the 5 weapon fails were a test bug, fixed and rerun above) |
| 6.1 mission 3: weapons (Green Beret, Marine, Sapper, Spy) + deploy | 28/30: trap refused by the 8-unit arrival rule at one snowy spot, reproducible; the game stopped 10 units short (F.22.3, nothing called) |
| 6.1 mission 6: deploy (trap, remote bomb) | 16/16 |
| 6.1 `CEC_DEPLOY_CONTEXT=0` (mission 4) | 5/5 |
| Regression 5.3/5.4 decoy (+ `CEC_DECOY_CONTEXT=0` session) | 47/47, 3/3 |
| Regression 5.5 shovel (+ `CEC_SHOVEL_CONTEXT=0`) | 69/72 (one late test-helper click, then two follow-on failures; the negative group rerun 13/13), 5/5 |
| Regression 5.7 (weapons, decoy Hand; mission 1) | 31/31 |

## 7. Manual checks (at most 3): user result 3/3 passed, no further issues (D130)
Codes for NEW GAME → PASSWORD: mission 3 `DQIG1`, mission 4 `QN9GN`, mission 6 `BSK8J`. Install `game/working/winmm.dll` (already deployed).
1. **Sapper trap and remote bomb (mission 6, `BSK8J`; Sapper = key 4 or his portrait):** over open ground scroll: Move → Trap → Remote bomb → Move, each with its small knapsack picture beside the arrow (the remote bomb's is narrow). Nothing happens while scrolling. Click with the trap cursor: he walks there and puts the trap down on arrival. Repeat with the remote bomb; detonate it yourself with the original A if you like (the mod never detonates).
2. **Sniper and Sapper weapons (mission 4, `QN9GN`):** hover a soldier: the pistol is selected; scroll: rifle (sniper cursor) / grenade (grenade cursor) and back. A click fires with the selected item, as with the original keys.
3. **Spy Hand on a body (mission 3, `DQIG1`):** after a kill, hover the body with the Spy: the Hand cursor appears; click picks it up (original); the wheel does nothing while he carries; right-click drops it (original). The Marine or Sapper over the same body: no Hand (they do not carry).

## 8. Time breakdown (approximate)
| Part | Time |
|---|---|
| 5.7 closure (records, integrity, commit, tag) | ~10 min |
| Test infrastructure (password decoder, `mission_codes.py`, `--mission`) | ~30 min |
| Weapons and Hand (knapsack probes, lists, parameterised suite) | ~20 min |
| Ground-deployed RE and implementation (trap/bomb actions, art, table, terrain cycle) | ~35 min |
| In-game tests (missions 3, 4, 6) and the related regression | ~60 min (mostly unattended) |
| Docs | ~15 min |
