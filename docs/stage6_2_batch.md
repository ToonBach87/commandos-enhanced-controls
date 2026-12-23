# Stage 6.2: shared interaction batch (report; approved 2026-12-21, D139; correction 2026-12-21: §8)

Exe `comandos.exe` SHA-256 `349fab97…0dd7` only.
- Test DLL `0.6.2-stage6.2-test1`: first build `builds/winmm_stage6.2_test1_687e1052.dll`; corrected build `builds/winmm_stage6.2_test2_94c947ec.dll` (deployed in `game/working`).
- Static findings G.19, runtime F.23, decisions D131–D137. Names are analyst-assigned unless RTTI or game strings.
- No new hook, click interception, state write or automatic cancellation.

## 1. Completed
| Item | Commandos | Mechanism | In-game |
|---|---|---|---|
| Cursor art palettes (trap, remote bomb glitch; decoy, shovel colours) | all equipment cursors | WAD record format (D131) | on-screen 100 % match |
| Time bomb | Sapper | terrain cycle + sequencer + H-2, cropped art (D131) | placed (mission 2) |
| Arrival within the native radius | shared sequencer | D132 | mission 3 6.1 failure spot now placed |
| Hand on placed objects (traps, bombs, Zodiac fold, ammunition, barrels) | every commando, per the game's bits | Hand architecture (D133) | trap and bomb pickup (missions 3, 6) |
| First aid by wheel; no weapon cycling over friends | Driver, Sniper, Spy (kit holders) | wheel over friend (D134) | refusal paths; wounded path offline only |
| Grenade on open ground | Sapper | terrain cycle, real selection (D135) | mission 4 |
| Insignia | Spy | targeted list (D136) | disabled-button path |

## 2. Cursor correction (user report: green pixels)
- **Cause:** the palette record was read from the wrong side of its name (G.19.1). The green was image data read as colours: an artefact, not original art.
- **Fix:** take the record the game itself assigns. The decoy and shovel used a wrong but plausible shared palette; they keep their shapes and become brighter.
- **Comparison sheet (local only, game art):** `logs/stage62_cursor_sheet.png`. It shows original art, the 6.1 cursor and the corrected cursor at 1× and 8× for decoy, shovel, trap, remote bomb and time bomb, plus time bomb alternative A.
- Arrow, hotspot, gap, 42×32 box and 16-row standard are unchanged.

## 3. Time bomb cursor options
- **B (built):** crop of the timer end, 16×16 at the standard height.
- **A:** the whole art at 7 rows (15×7), small but complete.
- Uncropped at 16 rows (35 px) does not fit the box (D127).

## 4. Deployment reliability
- The 6.1 refusal (mission 3, 10 units short) was the game's own completion rule, not an obstruction. The Goto's path follower completes within 10 units of its goal, and the base step accepts 1.2 × the unit radius (12) (G.19.2).
- The arrival flag natively excludes blocking and cancellation. The DLL accepts such an arrival only when the follower's goal is the accepted destination (positive native evidence).
- The 8-unit rule is unchanged otherwise.

## 5. Remaining equipment (BEL only)
| Item | Commando | Status |
|---|---|---|
| Pliers | Sapper (mission 3) | deferred: no game rule for where cutting works (only mission logic cuts fences) |
| Zodiac deploy | Marine | deferred: water condition/PARAM not established; the fold is done (Hand) |
| Diving suit, uniform, crouch/stand, detonator | Marine, Spy, all, Sapper | original keys: they act on selection |
| Remote detonation, decoy on/off | Sapper, Green Beret | original keys (remote, in place) |
| Dropping a carried body at a destination | carriers | not native (D115) |
| Vehicles, ladders, ice-axe walls | all / Green Beret | already native and contextual |
| Syringe, knife, pistol, harpoon, SMG, rifle, grenade, decoy, shovel, trap, both bombs, Hand, first aid, insignia | — | done |

## 6. Tests and time
- **Offline:** `test_native` 511/511, `run_tests.sh` 15/15.
- **In-game, wine-staging** (`stage62_batch.py`, missions 2, 3, 4, 6), last runs all pass:
  - mission 6: 26/28 (2 test-string failures, fixed);
  - mission 4: 17/17;
  - mission 3: 30/30.
  - Earlier failures were harness problems (button array reader, slow camera centring at the map edge) plus two DLL findings, now fixed: objects are never in VISIBLES, and the 1.2 × radius term.
- No GE-Proton run (not a milestone). Exe hashes verified.
- **Time (approx.):**
  - 6.1 closure ~10 min;
  - palette RE, fix and sheet ~10 min;
  - RE of the other families (parallel agents) and code ~25 min;
  - in-game ~50 min, of which ~35 min unattended runs (~15 min lost to the map-edge camera loop);
  - docs ~10 min.

## 7. Manual checks (at most 3)
1. **Cursor colours.** Mission 6 (Sapper): wheel over ground to Trap and Remote bomb; mission 2: Time bomb. No green noise; compare with the sheet. The decoy and shovel are brighter than in 6.1.
2. **Hand on objects.**
   - Mission 6: place a trap, select the Green Beret and hover it: arrow, no Hand.
   - Select the Sapper and hover it: Hand. The wheel does nothing; a click picks it up.
3. **First aid and grenade.**
   - With the Driver (mission 4) over a wounded commando, the wheel selects first aid and the click heals; over an unhurt one, the wheel does nothing.
   - Sapper in mission 4: Move by default over ground; the wheel reaches the grenade (its own cursor); one more step returns to Move.

## 8. Correction 2026-12-21 (user manual: art PASS incl. time bomb B, retrieval PASS, first aid FAIL)
- **First aid never selected:** the DLL's own guard refused item 0x45 (only weapon lists were allowed); the log blamed the game. First aid is now a contextual item; the log says "not called" for DLL refusals.
- **Weapon cycling over himself:** the selected commando fell through to the weapon wheel. He is now his own context (D138).

| Hover | Wheel |
|---|---|
| himself, healthy | nothing |
| himself, wounded + kit | first aid (self-treatment is native) |
| friend, healthy | nothing (click = original selection) |
| friend, wounded + kit | first aid ↔ back |
| open ground | never first aid |
| enemy | weapons, unchanged |

- **Cursor:** after the wheel selection the game drew `CUR_NBOTIQUIN` until the mouse moved; the approved D75 re-evaluation now also runs on the 6.2 wheel path.
- **Tests (wine-staging, Level 1):** offline 511/511 + 15/15. In-game, wounds through normal play (mission 6): friend 9/9, self 7/7 (both healed by the original click). Self-hover for all six commandos 10/10. Friend, grenade selection and throw (missions 3, 4) 23/23 + 4/4.
- **Time:** about 1 h 45 min, mostly making a wound happen reliably: grenades kill outright, the patrol's timing varies, and camera centring at the map edge let the pursuer kill the patient.

## 9. Closure
User manual checks 2026-12-21: all passed (self-hover, friendly first aid incl. immediate cursor, deselection and treatment, self-treatment; art and retrieval earlier). Approved DLL `builds/approved/winmm_stage6.2_94c947ec.dll` (D139).
