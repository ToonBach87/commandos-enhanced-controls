# Stage 5.7: decoy retrieval and the shared targeted-weapon batch

Status: **approved and closed 2026-12-20** (D123; manual 3/3; tag `stage-5.7-complete`). Branch `stage-5.7`, based on `stage-5.6-complete`.
Exe SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`. Names are analyst-assigned unless RTTI or game strings.
Research: G.17 (static), F.21 (runtime). Decisions: D119–D122.

## 1. Completed

| Item | Commando | Mechanism (reused) | Result |
|---|---|---|---|
| Hand retrieval of the deployed decoy | Green Beret | 5.6 Hand context + the Hand's own element test (`+0x238 & unit +0x308`), D120 | Hover → Hand + `CUR_COGER`; the click is the original retrieval; the wheel keeps the Hand (D117) |
| Knife, pistol, harpoon | Marine (`LANCHERO`) | 4.3 wheel/context list, enemy default knife | Verified in Mission 1 |
| Pistol, SMG | Driver (`CONDUC`) | same, enemy default pistol | Verified in Mission 1 |
| Pistol, rifle (no hot key) | Sniper (`FRANCOT`) | same, default pistol | Listed, **off by default** (not in Mission 1) |
| Pistol | Sapper (`ARTIFIC`) | same | Listed, off by default |
| Lethal syringe, pistol | Spy (`ESPIA`) | same, default syringe | Listed, off by default |
| Availability guard | all | knapsack button `+0x3C` folded into availability; `cec_int_select` refuses a disabled item (D119) | Covers ammunition, dug in and any state the game greys out |

## 2. Shared mechanisms and differences
- **Shared:**
  - selection only, through the verified `OnCommand`/`Deselect` (option E). Execution is always the original click;
  - mechanisms are identified by the knapsack slot action: 0x28 shot (pistol, SMG, harpoon) and 0x25 knife (F.21.1);
  - the carrying guard (D114/D116), single-action contexts (D117), per-target wheel memory and the K1 knife rules all apply unchanged to every commando.
- **Differences:**
  - The rifle has no hot key, so in a network game (hot-key mode) it is never offered.
  - Only the Green Beret's Hand takes the decoy (`+0x308`: Green Beret 0x84, Marine 0x2, Driver 0).
  - No other commando gets the Hand on bodies (their `+0x304` lacks 0x20).
- **Enemy defaults (D121, for review):** the silent melee item where the commando has one (knife; the Spy's syringe), else the pistol.

## 3. Blockers
- **Decoy on/off (D120):** it is a remote switch that acts the moment it is selected (`FUN_00430ff0` → `MSG_SEGNUELO_ONOFF`, G.17.1).
  - On the wheel it would switch the decoy by scrolling, which §2 forbids.
  - A click over the decoy always performs the selected native action.
  - A contextual on/off therefore needs a new mechanism: click interception (not authorised) or a new interaction design.
  - The original I is unchanged and was tested.
- **Sniper, Sapper, Spy:** not present in Mission 1, so their knapsacks and actions cannot be verified at runtime.
  - Their lists come from the item table only; enable with `CEC_UNVERIFIED_COMMANDOS=1`.
  - Verification needs a mission where they appear (a save or the mission codes).
- **Not in this batch** (other families, need their own mechanism or review): grenade (area target), crossbow, flamethrower, trap/explosives, climbing.

## 4. Tests (wine-staging, private display `:73`; final build `3d3be821…`, deployed in `game/working/`)
- **Offline:** 484/484 (17 new: parameterised six-commando weapon checks, decoy rule/context), 15/15, exports 189/189.
- **Stage 5.6 closure:** `stage56_body.py stab hover` 28/29.
  - The three new body-wheel checks pass.
  - The one failure is the test's sampling of a very short Hand approach; the pickup itself passed.
- **`stage57_batch.py`:** 31/31.
  - weapons: Marine, Driver, Green Beret: default, full cycle up and down, nothing executed, leaving → Move;
  - decoy: Hand, `CUR_COGER`, hovering and scrolling never retrieve or switch, original I on/off, original retrieval, no Hand for the held decoy.
- **Harness fixes:**
  - `until()` returns 0 ms on immediate success, so it is now checked with `is not None`;
  - a retrieved decoy stays in the element list, held (F.21.2).

## 5. Manual checks (at most three)
1. **Dead-body wheel (5.6 correction, D117):** knife a sentry, hover the body (Hand), scroll both ways. The Hand must stay; nothing is picked up.
2. **Decoy:** drop it with Q, hover it (Hand cursor), scroll (Hand stays, the decoy is not switched or picked up), click. He walks over and retrieves it. I still switches it on and off.
3. **Marine and Driver:** select the Marine (3), hover a soldier (knife), scroll (pistol → harpoon → knife). Select the Driver (5), hover (pistol), scroll (SMG → pistol). Do not click on the soldier.

## 6. Related regression (wine-staging)

| Suite | Result | Notes |
|---|---|---|
| Stage 3 wheel (hot-key and internal modes) | 65/65 ×2 | The "other commando" check now expects the Marine's own list (D121). In the first run it failed ×4 on the old "does nothing" expectation |
| 4.3 context | 48/49 | Marine check updated (his knife). The failure is the known harness check "click after ≥ 150 ms" (recorded earlier, not re-investigated) |
| 4.4 intent / memory off | 26/26, 2/2 | |
| 5.3 decoy + 5 feature-off sessions | 47/47, all pass | |
| 5.5 shovel + 2 off sessions | 72/72, all pass | Disabled-button fold: dug-in behaviour unchanged |
| 5.6 body (full) | 59/60, then carry group 37/39 | See the notes below |
| 5.6 Hand off | 8/8 | |
| GE-Proton | not run | No runtime hook and no compatibility-sensitive change (efficiency policy); due at the integrated milestone |

- **5.6 ambush failures:**
  - Two full runs failed to produce a body (four ambush attempts): the double-click either preceded the knife hover or missed the moving patrol.
  - A control with the approved 5.6 DLL passed 19/19, and then the 5.7 build passed 19/19 under the same conditions. So this is patrol timing, not a regression.
- **5.6 carry group, two failures:**
  - "Walk goes on": he had already covered the whole 152-unit walk before the sample; the wheel-ignored part passed.
  - "Other commando": the old expectation was "no automatic call". The Marine, who is not carrying, now correctly gets his contextual knife over the sentry and his own wheel. The check was updated; the behaviour is confirmed in the DLL log; not rerun.
- **Cost:** a context evaluation went from about 248 to about 314 µs (knapsack-button reads). One read per button in the final build; still under 1% of a 50 ms frame.

## 7. Time (approximate)
- Stage 5.6 closure (fix test, docs, commit/tag): 25 min.
- RE (decoy on/off static, knapsack/weapon/decoy probes): 30 min.
- Implementation: 40 min.
- Testing: 2 h 45 min, mostly unattended runs on the private display. That includes about 45 min of reruns and the ambush control.
- Docs: 25 min.

## 8. Closure (2026-12-20)
- **Manual (user): 3/3 PASS.**
  - The dead-body Hand stays selected while scrolling.
  - Contextual decoy retrieval and the original I on/off work.
  - Marine and Driver weapon cycling and cursors work.
- The weapon defaults and wheel orders are approved. Decoy on/off stays the original I; a contextual on/off is deferred (no new hook or click interception).
- Approved DLL: `builds/approved/winmm_stage5.7_3d3be821.dll`.

