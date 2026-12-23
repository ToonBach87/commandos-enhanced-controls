# Stage 3.2: armed-action investigation (2026-12-17)

Status: **investigation complete, no mod defect found, no code change to the DLL.** The DLL under test is unchanged: `0.3.1-stage3.1`, SHA-256 `11db0f2a45281a09…`. **Decision (user, 2026-12-17): Option A approved for Stage 3; A′, B and C not approved; Option D remains a Stage 4 candidate (D34). Wheel handling approved with the limitations in §6 (D35). Stage 3 approved (D36).**

Exe: `comandos.exe`, SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` (image base 0x400000). All function names below are Ghidra's `FUN_<va>`. Descriptive names are **analyst-assigned**. `ClassAU*` / `ClassBicho*` are RTTI names from the binary. Decompiler output is not source code.

## 1. Manual results (Stage 3.1 retest by the user)
- **25 of 26 passed.** The Stage 3.1 responsiveness and wheel-direction corrections are accepted.
- The only failure was checklist item 12 (`docs/stage3_testing.md` §0.3): "Let the stab complete (or right-click twice to cancel), then scroll → normal cycling from the current state".
- The user's observation, verbatim: "If I click the knife, then click somewhere on the map so he walks there (either the ground or an enemy), then while he is walking there, I can scroll down to change the mouse icon to the gun, but then I cannot change the icon to anything else until I right click, this then changes the icon to the knife, I can then scroll down/up to change it back to the gun, but it stays stuck on the gun until I right click and it changes to the knife. If I right click from that 'locked' gun state and change it to the knife, and I then right click again, it then changes the icon into the normal pointer icon and the scrolling behaviour returns to normal so I can scroll up or down and switch between the knife and the gun."
- The session's `cec_mod.log` is saved as `logs/stage32_user_retest_session.log` (2233 lines, `CEC_DEBUG=1`):
  - 725 wheel steps; 331 keys sent, 328 confirmed (median 49 ms); 0 rejected, 0 warnings;
  - 310 × `skip:armed-item-not-selectable`, always in state 5 with the knife armed (`ClassAUAcuchillar`);
  - the short "4 → 2" episodes in the log are ordinary moves: a plain click arms `ClassAUGoto` (panel state 4) and the game clears it on arrival.

## 2. Root cause of the failed check
**The check's expectation was wrong; the behaviour is the original engine's.** The knife command never ends by itself: after arrival on the ground, after an unreachable target and after a successful stab, the knife stays armed until it is cancelled. (Confirmed: static analysis plus runtime, with the mod disabled.) The wheel reproduces the original keys exactly in the resulting state. The checklist item assumed that "the attack finished" means "the armed item cleared"; that assumption was mine, and it was wrong.

### 2.1 Static evidence (Strongly supported; matches every runtime observation)
- **Automatic disarm.** `FUN_005e14b0` (panel update; reads `+0xDB4`; no direct callers, so probably a vtable slot: Hypothesis). In state 4 or 5 it disarms only if the unit has no active action or the action reports "finished":
  - test: `*(unit+0x33C) == 0` or the action's vtable `+0x2C` returns true (`FUN_0055eee0`; `FUN_0055ee00` clears `unit+0x33C`);
  - effect: state 4 → 2 (armed slot cleared, default cursor), state 5 → 3 (the selected item stays).
- **"Finished" test (vtable `+0x2C`, resolved through the incremental-link thunks):**

  | Class | Vtable | Slot `+0x2C` | Test |
  |---|---|---|---|
  | `ClassAUAcuchillar` (knife) | `0x6DC40C` | `0x40A24A` → `FUN_0041EDB0` | `action+0x160 == 0` |
  | `ClassAUGoto` (move) | `0x6DD1B4` | `0x4022D4` → `FUN_0042AAC0` | `action+0x160 == 0` |
  | `ClassAUDisparar` (pistol) | `0x6DCEBC` | `0x407BF3` → `FUN_00425C90` | `action+0x28 == 0` |
  | `ClassAUCamuflarse` (hide) | `0x6DC90C` | `0x40C3EC` → `FUN_004230B0` | `action+0x28 == 0` |
- **The knife's internal state `+0x160` (analyst-assigned "phase"):**
  - set to 3 with a target by `FUN_0041F180` (state 2 for a ground point);
  - 3 → 5 when the stab starts: `FUN_0041F570` plays `"SACACUCHILLO"`;
  - after the stab animation, `FUN_0041ED10` sets **1** and clears the target (`+0x174`);
  - it becomes **0 only in `FUN_0041F080`** (slot `+0x34`, the cancel method), which also sends `MSGA_ARMA_ENFUNDADA` ("weapon sheathed").
  - So the knife is never "finished" unless cancelled.
- **Right-click handler** (`FUN_005dff80`, panel slot 24):
  - state 3 or 5 → `FUN_005dfde0` (deselect; 5 → 4 restores the armed item's cursor; **nothing is cancelled**);
  - state 4 → if the action may be interrupted (`+0x28`), call its cancel (`+0x34`).
- **Item press** (`FUN_005e16e0`, F.7): in state 5 both the armed item's key and the selected item's key take the "same item" branch, which does nothing for the knife and pistol. The knapsack click sends the same `MSGW_COMMAND(0x47, 0x50000|type)` (Stage 1).

### 2.2 Runtime evidence (Confirmed)
- **Setup:** Mission 1, Green Beret, private Xephyr display, state sampled read-only every 20 ms.
- **Mod disabled:** the "pure original" runs used `CEC_DISABLE=1` (the DLL forwards only; log `logs/stage32_cec_mod_pure_original_session.log`, 0 wheel lines).
- **Successful stab:** used the user's method. The Green Beret waited at the inside corner of the lower wall foundation (world 691,3596). When sentry `VIGI_COM0` turned north at the south end of his route, the knife was selected and he was double-clicked. A screenshot confirmed the sentry dead.

| Scenario | Inputs | Original (keys/clicks) | Enhanced (wheel) | Log (`logs/`) |
|---|---|---|---|---|
| Knife walk to ground | X, click ground, G during the walk | Walk: 4 → 5 (pistol over knife), knife `/2`. **Arrival: stays 5, knife `/2`** (+3 s, and indefinitely) | Identical | `stage32_exp_knife_ground_PURE_ORIGINAL.txt`, `…_orig_modsession.txt`, `…_wheel.txt` |
| Knife on living enemy, stab succeeds | X, double-click sentry | 4, knife `/3` target `VIGI_COM0` → `/5` (stab) → **`/1`, target cleared, panel stays 4, knife cursor** | Wheel up, double-click, wheel down during the run: 5 throughout; **after the stab: stays 5, pistol cursor, knife `/1`** | `stage32_exp_stab_orig_X.txt`, `stage32_exp_stab_wheel.txt` |
| Ordinary move completes | click ground, G during the walk | 4 `ClassAUGoto/2` → 5 → **arrival: 3 (pistol kept), action none** | Identical (cycling continues) | `stage32_exp_goto_orig.txt`, `…_goto_wheel.txt` |
| Pistol armed, click on the ground | wheel to pistol, click | 4, `ClassAUDisparar` persists; the knife then cannot be chosen over it either (mirror case) | — | `stage32_exp_pistol_armed_wheel_mirror.txt` |

The post-stab input paths (state 5: pistol over the armed knife, knife action `/1`, sentry dead) are in `stage32_exp_poststab_orig_inputs.txt` and `stage32_exp_stab_wheel.txt`:

| Input in state 5 | Original | Wheel (mod) |
|---|---|---|
| X / knapsack knife | No change | Wheel either way: no change (`skip:armed-item-not-selectable`) |
| G / knapsack pistol | No change | — |
| **1st right-click** | 5 → 4: knife cursor, **command not cancelled** | Same (the user's right-click) |
| G or wheel in state 4 | 4 → 5 pistol | Same |
| **2nd right-click (state 4)** | Knife cancelled (`/0`), next frame auto-disarm 4 → 2, normal pointer | Same |
| Knapsack click in state 2 (control) | Knife: 3 knife; pistol: 3 pistol | — |

Right-clicks during an ongoing knife walk (pure original; `stage32_exp_rclick_during_walk_PURE_ORIGINAL.txt`, `…rclick2…`):
- the 1st right-click (state 5 → 4) leaves the walk going;
- the 2nd right-click (state 4) **cancels it: the commando stops where he is.**

### 2.3 The four things that are not the same
"Arrival", "animation complete", "action complete" and "armed item cleared" are different events:

| Event | Knife (ground) | Knife (stab) | Move (`ClassAUGoto`) |
|---|---|---|---|
| Arrival / animation complete | Walk ends; `/2` stays | `SACACUCHILLO` ends; `/5` → `/1` | Walk ends |
| Action "finished" (`+0x2C`) | Never (until cancel) | Never (until cancel) | Yes (`/0`) |
| Armed item cleared (4 → 2, 5 → 3) | Only after cancel (2nd right-click) | Only after cancel | Next frame after arrival |

## 3. Persistence of the armed state (§2 of the request)
| After… | Selected | Armed | Active action | Panel |
|---|---|---|---|---|
| Knife walk to ground (arrived) | — (or pistol if chosen) | Knife | `ClassAUAcuchillar` `/2` | 4 (5) |
| Knife walk to a living enemy (approaching) | — (or pistol) | Knife | knife `/3`, target set | 4 (5) |
| Successful knife attack | — (or pistol) | Knife | knife `/1`, no target | 4 (5) |
| Ordinary move completed | — (or pistol) | — | none | 2 (3) |
| Pistol selected during any of these | Pistol | unchanged | unchanged | 5 (or 3 for the move) |
| Command complete, pistol still selected | Pistol | Knife (knife commands) | knife `/1` or `/2` | 5: wheel and keys cannot select the knife |
| Try to select the knife (X, knapsack, wheel) | unchanged | unchanged | unchanged | no change |
| One right-click | — | Knife | unchanged (not cancelled) | 4, knife cursor |
| Two right-clicks | — | — | cancelled | 2, normal pointer |

The armed state persists after the command completes for knife commands. **This is original engine behaviour, not a mod defect** (identical with `CEC_DISABLE=1`).

## 4. Original input paths in the problem state (§3)
| Path | State 5 (pistol over armed knife) | Cancels / redirects? |
|---|---|---|
| X | No-op | No |
| Knapsack knife | No-op (same game command as X) | No |
| G | No-op | No |
| Knapsack pistol | No-op | No |
| Right-click (1st) | **5 → 4: knife again** | **No** (`FUN_005dfde0` only clears the selected slot; runtime: the walk continued) |
| Right-click in state 4 | 4 → 2 | **Yes**: cancels the command (stops the walk) |

**Only one original path selects the knife again without cancelling: a single right-click in state 5.** No key, knapsack click or other message does it. The global key table has no deselect key (F.7). Under the current restrictions the mod may not send right-clicks, write memory, or call internal functions. So the wheel cannot reach the knife from state 5, exactly like the original X.

## 5. Stage 4 implications (investigation only; nothing implemented)
### 5.1 What the game distinguishes
1. **Current command:** the unit's active action `unit+0x33C` (class, internal state, target). It runs independently of panel selection and ends only when it reports finished or is cancelled.
2. **Armed item:** panel `+0xDBC`, state 4. The item whose action is the current command. In state 4 the next world click re-issues that item's action at the new point or target.
3. **Selected item:** panel `+0xDC0`, state 3 or 5. The next world click replaces the current command with it (CanInterrupt → Cancel → new).
4. **Cursor:**
   - the game sets it on every selection change (`FUN_0055ee70` with the slot's cursor ids);
   - each frame it chooses the hover variant from state, selected/armed item and target (`FUN_005e0f10`);
   - it is drawn by the engine's own cursor element (`engine+0xBC`, `ClassElementoCursor`), not by Windows (Strongly supported).
5. **Next-click action:** state 3/5 → the selected item; state 4 → the armed item again; state 2 → move or the context default.

So today: cursor = next-click action = selected, else armed. The current command can differ from both.

### 5.2 A mod-level "intended action" (separate from the armed item)
The idea:
- the DLL keeps its own `intended` (e.g. pistol) while the game stays in state 4 (knife armed, command running);
- on the next world left-click it applies `intended` first with the original hot key (G), waits until the game has applied it (queue sync, one frame, about 50 ms), then forwards the held click.

Feasibility:

| Question | Finding |
|---|---|
| Synchronisation with original keys and knapsack clicks | Feasible. The mod already reads the authoritative state each message and knows its own pending key. Any selection change it did not cause (key, knapsack click, right-click) resets `intended` to the game's state. Same for unit change, panel recreation (load/restart), death (state 1), engine mode ≠ 0 |
| Apply on next click without the wrong action | **Feasible only for intended = an item the game can select from its current state.** From state 4 (knife armed) → pistol: G then click = an original sequence, nothing cancelled before the replacement (the click itself replaces it, as with original G + click). From state 5 → knife: impossible without a right-click (§4). So the design must never enter state 5 from the wheel: the wheel would only change `intended`, and the game's selection is changed only at click time |
| Cancel before a replacement is issued? | Not with G + click. With right-click + click: if the state were 4 instead of 5 when the right-click is applied, the command is cancelled first (runtime: the walk stops), and the click then issues the replacement. A visible stop or turn is possible |
| Click timing | Holding the click one frame (≈50 ms) adds latency to every click that changes action. **Unknown:** whether the game uses the message coordinates or the cursor position at processing time; if the latter, a click held while the mouse moves could land a few pixels off. Needs validation before any design is approved |
| Cursor shows `intended` independently of the armed item | **Not with original inputs.** The engine redraws its cursor from its own state every frame; showing a different action needs a memory write (excluded) or a drawn overlay in the DirectDraw path (new architecture). Without a cursor, `intended` is invisible: the cursor would show the knife while the next click fires the pistol. **Unacceptable for usability and safety** (the wrong action would appear to execute) |

### 5.3 Options for the post-completion state (decision needed)
| Option | Behaviour | Uses | Risk |
|---|---|---|---|
| **A (current, approved)** | Faithful. State 5: wheel does nothing; one right-click → knife; two → normal. Docs and checklist corrected | Original keys only | None; usability: "stuck on the gun" until right-click, as with the keyboard |
| A′ | While a knife command is armed (state 4), the wheel does nothing: never enter state 5 by wheel | Original keys only | No stuck state, but no pre-selecting the pistol during a knife walk (the original G can) |
| B | In state 5, wheel towards the armed item sends **one** right-click (deselect only) | Synthesised right-click (**currently forbidden**) | Safe only if the state is still 5 when the game applies it. If the player right-clicked in the same frame, it is a second right-click and **cancels the command**. The queue sync detects player input in the same pass and can drop the step, so the window is small but not zero |
| C | Treat a *completed* knife (internal state `/1` after a stab, or `/2` and not moving) as disarmable: the wheel sends right-click(s) to clear it | Synthesised right-clicks + reading the action's internal state | Same as B, plus "not moving" is a heuristic; misjudging cancels a live walk |
| D | Intended-action layer (§5.2) | Original keys + held clicks; needs a cursor indicator | Needs an overlay (architecture change) and click-timing validation; out of scope until Stage 4 |

### 5.4 Recommendation
- Keep **A** for Stage 3 (faithful, no new risk) and correct the checklist expectation (done: `docs/stage3_testing.md` §0.4). The behaviour is now documented as an engine rule: after any knife order the knife stays armed; right-click once to get the knife back, twice to put it away.
- If "stuck on the gun" is unacceptable for the release, **B** is the smallest change. It uses the one original path that does not cancel, and the existing queue synchronisation can block it whenever player input is in flight. It needs your explicit approval to lift the "no automatic right-click" restriction, plus a dedicated in-game test for the race.
- Defer **D** to Stage 4. Do not build an invisible intended action. First investigate read-only how the engine draws its cursor, to see whether a supported indicator exists.

## 6. Wheel-delta compatibility (§5)
Current rules (`cec_wheel_step`, Stage 3.1, D29):
1. One `WM_MOUSEWHEEL` gives at most one step.
2. A direction reversal drops any partial.
3. A message of |delta| ≥ 120 in the same direction within 8 ms of the last step is the rest of that detent (absorbed).
4. Otherwise `acc += delta`. Below ±120 the input is a partial and is kept; at or above, one step, and `acc = 0` (the excess is dropped).
5. Partials never expire.

| Input (separate messages, > 8 ms apart, same direction) | Steps |
|---|---|
| 30 | 1 per 4 messages |
| 60 | 1 per 2 messages |
| 120 | 1 per message |
| 180 | 1 per message (60 dropped) |
| 240, 360 (and the 480–720 in the user's log) | 1 per message |
| Negatives | Mirror |
| 120 + 120 within 8 ms | 1 (second absorbed) |
| 60 then 120 | 1 (partial consumed, excess dropped) |
| 30 × 4 within 8 ms | 1 (partials are never absorbed) |

- **Rapid scrolling:** one step per message (or per 120 of partials). Steps compute from the authoritative state plus one pending key, so fast spins on a 2-item list alternate correctly. Steps held behind player input are dropped if newer input arrives (D30).
- **Coalesced messages:** Wine merges queued wheel input (F.8). A message carrying several real detents counts as one step, so fast spins under-count. Intended (D29): on the user's system one physical detent arrives as 120, 240 or 360 (`ScrollFactor=1.5`), so delta size is not a detent count.
- **Standard Windows (not tested):**
  - one detent is one 120 message whatever the "lines to scroll" setting, so one step per detent;
  - high-resolution wheels send sub-120 deltas, which accumulate.
- **High-resolution support:** preserved for deltas that divide 120 (8, 15, 24, 30, 40, 60): exact. It is **slightly degraded** compared with Stage 3 (`0.3.0`, which carried the remainder and allowed several steps per message):
  - non-divisor sizes lose the excess at each step (50 → one step per 150; 90 → one per 180);
  - a genuine multi-detent single message counts once.
- **Physical notch vs scaled/coalesced:** **cannot be distinguished.** A `WM_MOUSEWHEEL` carries only the delta, key state, position and message time. Under XWayland the compositor applies `ScrollFactor` before Wine sees the event, and Wine merges queued events. Raw input under Wine comes from the same X events. Documented as a limitation. On Windows, raw HID input could carry the device's own counts (Unknown; not available under Wine; not pursued).
- **Configurable handling (documented, not implemented):**
  - `CEC_WHEEL_MODE=detent` (current) or `accumulate` (Stage 3 behaviour: carry the remainder, cap N steps per message);
  - "carry the remainder only for messages below 120": exact for non-divisor high-resolution wheels, no change for the user's system, which never sends partials;
  - `CEC_WHEEL_SAME_MS` (8).
  - Recommendation: keep the current default; if a high-resolution user reports sluggishness, add the sub-120 carry as the first option.

## 7. Defects corrected, tests
- **Mod (DLL):** none. No defect found. The DLL is unchanged (`11db0f2a…`).
- **Test tool:** `mod/tools/cec_sendkey.c` gained a `d:x,y` (double-click) token for `seq`, for the stab experiments (test helper only).
- **Checklist:** `docs/stage3_testing.md` §0.3 item 12 expectation corrected (§0.4).
- **Regression after the tool change:** `mod/run_tests.sh` ALL PASSED (native, forwarding, exports 189/189); in-game suite 65/65 plus clean quit and shutdown (`docs/stage3_testing.md` §0.4).
