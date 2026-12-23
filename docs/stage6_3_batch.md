# Stage 6.3: remaining unique abilities (report; approved 2026-12-21, D145)

Exe `comandos.exe` SHA-256 `349fab97…0dd7` only. Test DLL `0.6.3-stage6.3-test1`, `builds/winmm_stage6.3_test1_2c40c9df.dll` (deployed in `game/working`). Static findings G.20, runtime F.24, decisions D140–D144. Stage 6.2 closed first (D139, commit `c42ad65`, tag `stage-6.2-complete`, approved DLL `builds/approved/winmm_stage6.2_94c947ec.dll`).

## 1. Done in this batch
| Item | Result |
|---|---|
| Zodiac: native boarding preserved (D140) | the 6.2 automatic Hand had replaced "use" on a deployed boat; now "use" stays the default, the wheel offers the Hand (fold) and back; verified: fold, board, other commandos (13/13) |
| Zodiac retrieval | verified (Hand by the wheel, the original fold) |
| Barrels (Green Beret) | same rule (native "use" default, Hand by the wheel); the click starts the original pickup; completion not validated (barrel unreachable in mission 13) |
| Insignia (Spy, disguised) | verified: wheel selection over a soldier, original order, talking persists (6/6) |
| Reusable test scenarios (D143) | Ctrl+S/Ctrl+L automated; 4 saved scenarios; test prefix's Documents isolated (it linked to `$HOME/Documents`) |
| Mission table | all 20 campaign missions mapped (`mission_codes.MISSIONS`); disguised Spy: 9, 11, 12, 17 |
| Combat Modifier | documented for after 6.3 (`controls_design.md` §7, D144) |

## 2. Blocked or retained (D142)
| Item | Why |
|---|---|
| Zodiac contextual deploy (move to the shore, deploy) | needs a sector-at-point lookup: a new read-only native call (0x612B50) or a reimplementation → approval |
| Pliers (Sapper, mission 3) | the real "this click cuts" rule is private to mission 3's logic class; the native cursor is broader → design decision (mission-specific rule) or keep W |
| Zodiac T, diving suit D, uniform U, crouch/stand, detonator A, decoy on/off I | act on selection (or remote): original keys |

## 3. Six-commando equipment coverage (BEL)
Legend: ✅ contextual, verified · 🟢 native contextual (original game) · ⌨ original control by design · ⛔ blocked / new mechanism · 🟡 implemented, positive validation pending.

| Commando | Equipment / ability |
|---|---|
| Green Beret | knife ✅, pistol ✅, decoy (move-and-deploy) ✅, decoy retrieval (Hand) ✅, decoy on/off ⌨, shovel (move-and-bury) ✅, Hand on bodies + carrying guard ✅, drop body ⌨, barrel Hand 🟡 (pickup completion), ice-axe walls 🟢, ladders 🟢, crouch/stand ⌨ |
| Marine | knife ✅, pistol ✅, harpoon ✅, Zodiac deploy ⌨ (contextual ⛔), Zodiac fold (Hand) ✅, boarding/driving 🟢 ✅, diving suit ⌨, diving-time clicks 🟢 (not exercised), crouch/stand ⌨ |
| Driver | pistol ✅, SMG ✅, first aid (friend/self) ✅, SMG ammunition Hand 🟡, vehicles 🟢, crouch/stand ⌨ |
| Sniper | pistol ✅, rifle ✅, first aid ✅, rifle ammunition Hand 🟡, crouch/stand ⌨ |
| Sapper | pistol ✅, grenade over enemies ✅ and on open ground (select + throw) ✅, trap ✅, time bomb ✅, remote bomb ✅ (move-and-deploy), retrieval (Hand) ✅, detonator ⌨, grenade-box Hand 🟡, pliers ⛔/⌨, crouch/stand ⌨ |
| Spy | syringe ✅, pistol ✅, insignia ✅, uniform (re-disguise) ⌨, uniform pickup 🟢 (not exercised), Hand on bodies ✅, first aid ✅ (mechanism verified with the Sniper; Spy kit not exercised), crouch/stand ⌨ |
| All | self-hover protection ✅, friendly-commando hover (selection; first aid when wounded) ✅, Move/run 🟢 |

## 4. Tests and time
- Offline: `test_native` 511/511, `run_tests.sh` 15/15.
- In-game (wine-staging, `stage63_batch.py`):
  - mission 13 boat 13/13; barrel 3/3 + 1 pending;
  - mission 12 insignia 6/6;
  - related regression: mission 6 deploy + pickup (6.2) 16/16.
- No GE-Proton run (reserved for 6.4). Exe hashes verified.
- **Validation gaps for 6.4:**
  - barrel pickup completion;
  - ammunition pickups (no scene found);
  - uniform pickup;
  - diving clicks;
  - Spy first aid;
  - the insignia cursor just after the wheel step.
- **Time (approx.):**
  - 6.2 closure ~10 min;
  - RE of Zodiac/diving, Spy and pliers (three parallel agents) ~5 min;
  - saves and isolation ~30 min;
  - boat/barrel/insignia implementation and tests ~70 min;
  - docs ~15 min.

## 5. Manual checks (at most 3)
1. **Mission 13, Marine:** walk into the shallow water below the start ledge and press T. Hover the boat: the "use" cursor. One wheel step gives the Hand and one more returns to "use". Click with "use": he boards. With the Hand: he folds it.
2. **Mission 12, Spy (disguised):** hover a soldier and wheel to the insignia. Click: he walks over, faces him and talks; the soldier stops. Right-click ends it.
3. **Any mission:** hover a boat or barrel with a commando who has no Hand case (e.g. the Sniper over the Zodiac): the wheel does nothing, and the original click still uses or boards.

## 6. Closure
User manual 2026-12-21: Zodiac T deployment, Use/Hand cycling, boarding and folding passed. Insignia and other-commando boarding / Use-only wheel protection: untested manually, accepted on the automated results; manual validation carried to the integrated milestone. Pliers stay on W by design (D146). Approved DLL `builds/approved/winmm_stage6.3_2c40c9df.dll` (D145).
