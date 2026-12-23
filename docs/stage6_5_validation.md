# Stage 6.5: integrated validation (report; approved 2026-12-22, D154, tag `stage-6.5-complete`)

Level 3 milestone: the complete contextual control system, all six commandos, wine-staging 11.22 and GE-Proton 11-9.
Test DLL `0.6.5-stage6.5-test1`, `builds/winmm_stage6.5_test1_13893db0.dll` (deployed in `game/working`). Decision D153, runtime F.27. Exe SHA-256 `349fab97…` verified in `game/working`, `game/original` and the Heroic install.

## 1. Defects found and corrected (D153)
An independent code review of the 6.4 Combat Modifier and Group Combat Mode found the following. All fixes use the approved calls only: no new hook, call or state write.

| # | Defect | Fix | Validated |
|---|---|---|---|
| 1 | Group Combat Mode → click on one member's portrait while held: Combat Mode for him was decided on the snapshot taken before the group release deselected his pistol ("already the current one"). He stayed unarmed. | Fresh snapshot after the exit | mission 13: his default selected again, the others deselected |
| 2 | Pause, ESC menu or focus loss while held in a group: the release could not call the game. Members' pistols and the game's group pistol mode stayed on after resuming, so an ordinary click on an enemy was still a group attack. | The release is completed when the same live group panel is in front in gameplay again; dropped after a load or a selection change | mission 13: pause, release, resume → group mode 0, all members deselected |
| 3 | The group release could call the game while it was in the background (the documented guard requires focus) | Foreground required (deferred as in 2) | code |
| 4 | The Driver's own pistol, chosen before the press, was replaced by his SMG and then deselected on release | A pistol the player selected stays | code; the runtime check was not testable (forming the group cleared his selection first) |

Two edge cases were reviewed and left as they are (accepted, consistent with the context's own rules):
- **The player presses G himself while held, over the modifier's own pistol:** the release hands it back to the context.
- **Switching commando while held (single mode):** the old commando keeps the modifier's weapon, as for every other commando switch.

Several test expectations were older than approved decisions and were updated (no DLL change):

| Suite | Outdated expectation | Approved behaviour |
|---|---|---|
| Stage 3, F1/F3 | the wheel cycles after the walk | he arrives under the pointer: over himself the wheel is ignored (D138) |
| 5.6, Marine wheel | his knife | over open ground his wheel is the terrain cycle (D148) |
| 6.1, Sapper cycle | Trap → Move | Trap → Grenade → Move (D136); also with `CEC_DEPLOY_CONTEXT=0` |
| 5.6, 6.1–6.4 startup | version strings 0.5.x / 0.6.1 | any later version |
| 6.4, trap deployment | judged by the selection after 1 s | judged by the DLL's ordered log lines: a short walk can finish within that second (GE-Proton) |

## 2. Results by capability family and runner
The first full run (`b2a79c4f`, the approved 6.4 DLL) covered everything on both runners. After the fixes, every suite whose code or expectation changed was rerun on the final build (`13893db0`), on both runners for the 5.7–6.4 suites.

| Family | Suites | wine-staging | GE-Proton |
|---|---|---|---|
| Offline (logic, exports, unsupported exe) | `test_native`, `run_tests.sh` | 549/549, 15/15, 189/189 (final) | n/a |
| Wheel cycling, hot keys, internal selection | Stage 3 suite, 4 modes | 65/65 (hot keys, context on; final); first run: F1/F3 (D138 expectation), F2 known | 63/65 (first run, same F1/F3) |
| Contextual targeting, intent, motion rule | 4.1 21/21, 4.2 28/28, 4.3 49/49, 4.3 rule 49/49, 4.4 26/26 + 2/2 | pass | hover 8/8, intent 10/10 |
| Knife disarm (K1/K0) | 4.5 | 19/19, 8/8 | 8/8, 4/4 |
| Cursor accuracy | 4.6 refresh 5/5, H-1 4/4, norefresh 3/3, native 1/1, H-1 off 3/3, presented vs screen 12 agree / 0 disagree | pass | 5/5, 4/4 |
| Movement observer, sequencer | 5.1/5.2 | 33/33 | 22/22 |
| Decoy, shovel (move-and-perform) + feature-off/art-failure sessions | 5.3, 5.5 | 47/47, 72/72, all off sessions pass | 47/47, 72/72 |
| Bodies, carrying guard | 5.6 + Hand off | 60/60 + 8/8 (final) | 59/60 (first run; D148 expectation) |
| Targeted weapons, decoy Hand | 5.7 (mission 1) | 31/31 | 31/31 |
| Weapons of all six, ground equipment | 6.1 (missions 4, 6, off) | 36/36, 16/16, 5/5 | 36/36, 16/16 |
| Deployment, retrieval, first aid, grenade, self-hover | 6.2 (missions 6, 3) | 16/16, 34/34 | 11/12 (harness, below), 34/34 |
| Zodiac boarding/fold, barrel Hand, insignia | 6.3 (missions 13, 12) | 13/13, 6/6 | 13/13, 6/6 |
| Combat Modifier, Group Combat Mode, Zodiac | 6.4 (missions 13, 1, 12, 6) | 45/45, 17/17, 17/17, 18/18 | 45/45, 17/17, 13/15 (harness), 18/18 |
| Gaps and fixes (`stage65_gaps.py`) | missions 13, 1, 4, off sessions | 20/20, 23/23, 23/23, 4/4 + 6/6; beach 2/2 | not run (logic shared with the suites above) |

**Harness failures (not the mod):**

| Failure | Cause | Evidence |
|---|---|---|
| Stage 3 F2 | known since 4.3: the re-aimed soldier walks on | passed on rerun |
| perf "one call per change" | known since 4.4: late helper moves | 24 calls / 20 changes / 3 resends, as in r56 |
| GE-Proton 6.2 remote bomb | the test's click point lay on a friendly commando, so the pending bomb ended by D99 | DLL log; 16/16 on wine-staging |
| GE-Proton 6.4 insignia | the patrol had walked off the click point: the game's own `CUR_NINSIGNIA`, the order refused | the click was rated consistent; 17/17 in the first Proton run |

## 3. Positive validation gaps closed

| Gap | Result |
|---|---|
| Contextual Zodiac from a beach | ✅ mission 13: land point (1887,3574), Move → Zodiac, confirmed arrival, deployed once |
| Use-only boarding by other commandos | ✅ Green Beret and Driver: use cursor, the wheel changes nothing, the original click boards |
| Driver SMG, Sapper grenade in individual Combat Mode | ✅ mission 1 (SMG default, the wheel cycles SMG ↔ pistol); mission 4 (pistol ↔ grenade) |
| Combat Modifier during a knife order / digging in / dug in / carrying | ✅ nothing prepared, the wheel selects nothing, the release changes nothing (each logged with its reason) |
| Mission transitions, save/load, a load while held | ✅ quick loads m6 → m12 → m13 in one session: Combat Mode, the context and the wheel work after each; no Combat Mode left after a load while held |
| Feature-disable settings | ✅ `CEC_COMBAT=0`, `CEC_GROUP_COMBAT=0`, `CEC_ZODIAC_CONTEXT=0` (new); the existing ones in the regression |
| Unsupported executable | ✅ `run_tests.sh`: UNSUPPORTED, forwarding only |
| Spy insignia | ✅ 6/6 on both runners (wheel, `CUR_INSIGNIA`/`CUR_NINSIGNIA` from the game, the original conversation) |
| Barrel pickup | 🟡 mission 8 (`BARRIL_CAMION_1`, 298 units): native use default, Hand by the wheel, the original Hand order started; the Green Beret was spotted on the way (mission lost) before it completed |
| Uniform pickup | 🟡 mission 5 (`UNIFORME`, 896 units): the click under the game's `CUR_USAR` started the original use order; the Spy was spotted on the way |

## 4. Remaining limitations and untested cases
- **Diving:** no mission gives the Marine a usable diving suit at the start (scan of all his missions). Native, and the DLL's guards are the generic ones; untested in game.
- **Ammunition pickup:** only mission 4 has any (SMG and rifle ammunition), about 5000 units from the commandos. Same Hand rule as the barrel; untested in game.
- **Spy first aid:** nobody starts a mission wounded, and wounding is slow to arrange. The same mechanism is verified for the Sniper and the Driver.
- **Barrel and uniform:** pickup completion, as above.
- **Real keyboard and mouse:** Space auto-repeat and portrait clicks with a physical device (manual check).
- **Edge cases accepted in D153:** see §1.
- No mission was played start to finish; the tests use mission starts, saves and targeted scenarios.

## 5. Performance and compatibility
- Context evaluations take about 280 µs on average, at most 0.9 ms. Automatic changes take effect about 46 ms after the pointer move (as in 5.6).
- **H-1:** 0 ms median presentation lag on both runners.
- **H-2:** thousands of cursor draws per session, 0 refused.
- **GE-Proton 11-9:** every family passes, apart from the two harness timings in §2. Its Wine still needs `WINEDLLOVERRIDES=winmm=n,b`.
- **Integrity:**
  - no WARNING/FATAL in any DLL log;
  - exe SHA-256 unchanged;
  - saves only in `game/saves/` and the test prefixes;
  - the Heroic install untouched.

## 6. Manual checks (at most 3)
1. **Group, then one member (mission 13 or 1):** box-select the group, hold Space, click one commando's portrait while still holding. He alone has his weapon. Release, and right-click nothing. Nobody else keeps a pistol, and a click on an enemy is an ordinary single action.
2. **Pause while held:** hold Space with a group, press P, release Space, press P again. Then click an enemy: this must not be a group attack, and no member keeps a pistol.
3. **Physical Space key and mouse in ordinary play (any mission, about 5 minutes):** hover, wheel, Space held for a while (auto-repeat), deploy something, pick up a body. Report anything that looks wrong; automation cannot judge feel and timing on real input devices.

## 7. Time (approx.)
- 6.4 closure: 15 min.
- Runner and gap suite: 45 min.
- Code review (agent) and fixes: 40 min.
- Failure classification: 30 min.
- Docs: 20 min.
- Unattended runs: about 9 h in total (full regression ~6.5 h on both runners, gap sessions and scans ~1 h, reruns ~2 h).

## 8. Closure (D154)
User manual checks 2026-12-22, all PASS with no issues:
- the group-to-individual transition while holding Space;
- the Group Combat Mode cleanup after pause and resume;
- about five minutes of ordinary play with the integrated controls.

The gaps in §4 and the harness classifications in §2 remain as documented; no untested case is marked passed. Native Windows compatibility remains unvalidated (only Wine runners tested). Approved DLL `builds/approved/winmm_stage6.5_13893db0.dll`. Exe SHA-256 verified.
