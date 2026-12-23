# Stage 3: wheel action cycling

Status: **Stage 3 approved by the user on 2026-12-17** (including the 3.1 corrective pass and the 3.2 investigation; D34 Option A, D35 wheel handling, D36). Tag `stage-3-complete`. DLL version `0.3.1-stage3.1`. Stage 3 (`0.3.0`) failed 5 of 29 manual checks (`docs/stage3_testing.md` §0); the causes and fixes are in §7. Stage 2 baseline: tag `stage-2-complete` (commit `91ac4ec`).

## 1. Behaviour
The Green Beret's action list is **[Knife (X), Pistol (G)]**.

| Situation | Wheel up (forward) | Wheel down (backward) |
|---|---|---|
| Movement mode (nothing selected) | first available action (Knife) | last available action (Pistol) |
| Knife selected | Pistol | Pistol (wraps) |
| Pistol selected | Knife (wraps) | Knife |
| Only one action available and selected | nothing | nothing |
| No action available | nothing | nothing |
| Item outside the list selected (e.g. decoy) | first action | last action |
| Knife **armed** (after a click), nothing selected | Pistol (selected over the armed knife, state 5) | Pistol |
| Pistol selected over an armed Knife (state 5) | nothing, as the original X (see §4) | nothing |
| During a plain move | like movement mode; the walk continues | |
| Another commando, any menu, game not in foreground, Shift/Ctrl/Alt or a mouse button held | nothing (wheel passed to the game, which ignores it) | |

- **Movement:** it is not part of the list. Right-click keeps its original meaning: deselect, back to movement mode. A second right-click cancels an armed action.
- **Detents (changed in 3.1):** one physical wheel detent is one step, however Wine and the desktop deliver it:
  - one `WM_MOUSEWHEEL` message gives at most one step, whatever its delta (Wine merges queued wheel input; KDE `ScrollFactor` 1.5 makes one detent 1 or 2 notches);
  - a further whole-notch message in the same direction within 8 ms of a step (same input time) is the same detent and is absorbed;
  - partial deltas (high-resolution wheels) accumulate to 120; a direction change drops a partial remainder.
  Trade-off: if the game stalls long enough for several *separate* detents to be merged into one message, they count as one step. In tests a detent reached the game within one frame.
- **Never executes:** scrolling only selects. The next left-click performs the action as usual.

## 2. Architecture
| File | Content |
|---|---|
| `mod/src/cec_logic.h/.c` | Pure, unit-tested logic: action-list registry, generic cycle function, planning against game state, wheel accumulation |
| `mod/src/cec_main.c` | Game-thread glue: reads state, applies the plan, delivers hot keys, bookkeeping for in-flight keys and player input |

### Action lists
- **Registry:** a table `cec_action_list { token, actions[] }` (`cec_logic.c`); each action is `{item type, hot key, name}`.
- **Supported commandos:** only `"COMANDO"` (Green Beret) is registered. A later stage adds a commando by adding a row, after verifying its item types and keys against the game's item table.
- **Cycle function:** `cec_cycle(count, eligible[], current, steps)` is generic. It handles any list size (tested with 0, 1, 2, 3 and 5 entries and huge step counts), skips ineligible entries in both directions, wraps, and enters from movement mode at either end. It returns "nothing" if the result equals the current entry.

### Source of truth
The mod keeps **no selection index**. Every wheel event reads the game's own panel state:
- the **current action** = selected item if any, else the armed item (state 4);
- **eligible** = in the knapsack **and** `DISPONIBLE != 0` **and** reachable by its hot key. The armed item is not reachable while another item is selected over it (§4).

So original key presses, knapsack clicks, right-clicks, commando switches, mission restart, save loading and availability changes are all picked up automatically.

The only extra state is **pending**: the item whose hot key the mod just delivered, which the game applies at its next frame. Until the state shows it, pending counts as the current selection, so fast scrolling chains correctly.
- **Resolved when** the game has applied its input (one frame at most): confirmed or reported as rejected; also dropped when the panel object changes or the player gives selection-changing input (§ Synchronisation below).

### Delivering the selection (changed from Stage 2)
- **Stage 2:** the mod *posted* `WM_KEYDOWN`/`WM_KEYUP`.
- **Stage 3:** the mod calls the game's original window procedure with the same two messages while it is handling the wheel message (`CallWindowProc`, game thread).
- **Same game path:** the game's handler (`FUN_0063e8f0`) only reads the message id, the VK and the repeat count. It puts the key into the game's input queue exactly as for a physical key press.
- **Why:** a posted key is appended behind input already waiting in the message queue. Runtime test: wheel, wheel, X, wheel delivered in one batch made the mod's key land *after* the player's X and override it. Direct delivery keeps the wheel's position in the input order.
- **Safeguard kept:** still no internal game function calls and no memory writes.

### Synchronisation with the game (changed in 3.1: no fixed delay)
Runtime facts (F.8 in `research/reverse_engineering/F_runtime_validation.md`): the game handles all waiting window messages in one pass (its window procedure appends keys, clicks and mouse moves to an internal input queue), then applies and empties that queue, about every 50 ms. Input handled in one pass is therefore applied before the next pass starts. The game's frame counter is a separate 20 Hz clock that can tick in the middle of a pass, so it is not used.
- **"Applied" signal:** at the start of every message, before the game's window procedure sees it, the DLL reads the game's input queue. Empty there means that everything handed to the game earlier has been applied.
- **Our own key ("pending"):** delivered during the wheel message. It counts as the current selection until the game has applied it. Then it is resolved:
  - *confirmed* when the item shows up as selected (or armed with nothing selected);
  - *rejected* when it does not: logged once ("was not selected by the game … continuing from the game state"); the next wheel step simply starts from the real state. A refusal can no longer block later wheel input;
  - *panel changed* (other commando, load, restart): dropped;
  - a 1 s timeout remains only as a safety net (logged as WARNING; never seen in tests; the frame counter stops only while paused or in menus, where the wheel is inactive).
  Pending is resolved at the start of every message the subclass sees and on the 100 ms monitor timer.
- **Player input** (non-modifier keys, mouse button presses) is noted before the game sees it. A wheel step that arrives before the game has applied that input is held until it has (usually the very next pass; a `USER_TIMER_MINIMUM` timer and every message re-check it), and is applied **before** any newer message. If newer player input arrives while it is still held (same game frame), the held step is dropped and logged, because applying it after that input would reverse the order. A held step older than 300 ms (six frames; game stalled) is dropped as stale.
- **Without preceding input** the key is handed to the game in the same message pass as the wheel message.
- The game thread is never blocked: no sleeps, no waits; only non-blocking timers.

## 3. Safeguards (all Stage 2 safeguards retained)
- **Executable:** exact SHA-256 check; static data/RTTI check; forwarding-only fallback.
- **Memory:** read-only access with `VirtualQuery`-checked reads; no cached game pointers.
- **Gates (wheel acts only if all hold):**
  - the game's own gameplay predicate (blocks all menus);
  - foreground window;
  - no modifiers or mouse buttons held;
  - panel state 2–5 and no unit flags `0x8`/`0x10`;
  - supported commando only.
- **Selection only:** only original hot keys are delivered, and never the key of the selected or armed item, so the game's "same item" branch is never triggered.
- **Lifecycle:** the subclass is removed at `WM_NCDESTROY`; both timers are killed.

Nothing was weakened. The one mechanism change (direct delivery instead of posting) is documented above (§2) and validated: in-game suite and full regression.

## 4. Armed actions: Option A (approved by the user, Stage 3.1)
Details and evidence: F.7 and F.8 in `research/reverse_engineering/F_runtime_validation.md`. Summary:
- The original X and G **never cancel or redirect an ongoing command**. Pressing G while the commando walks to stab (knife armed) selects the pistol "over" the knife (state 5); the knife walk continues. Only the next world click replaces the action.
- In state 5 (pistol selected, knife armed), **the original X does nothing**. The only original way back to the knife is **right-click**.
- The wheel reproduces this exactly: down from an armed knife selects the pistol (same as G); up or down in state 5 sends nothing (same as X). It is logged once as `skip:armed-item-not-selectable` with the hint that right-click returns to the knife. Scrolling never cancels, redirects or sends right-clicks.
- Runtime comparison with a living enemy (F.8): original G, the wheel, and G-then-X give the same panel state, the same `ClassAUAcuchillar` action and target, and the same walk.

**Alternative original selection path: none found.** The item hot key and the knapsack click are the same game command (`MSGW_COMMAND(0x47, 0x50000|type)`, Stage 1), and the press handler `FUN_005e16e0` treats the armed item as "same item" (no-op). The global key table has no deselect key. Only the right-click handler moves 5 → 4. Calling internal functions or writing memory is excluded.

**Alternatives for your review (not implemented):**

| Option | Behaviour | Trade-off |
|---|---|---|
| A (implemented, approved) | State 5: wheel does nothing; right-click returns to the armed knife | Faithful; cycling pauses in that one state until right-click |
| A′ | While an item action is armed (state 4), the wheel does nothing at all | No state 5 from scrolling, so no "stuck" feeling; but you cannot pre-select the pistol during a knife walk (the original G can) |
| B | The wheel sends the original right-click in state 5 | Smooth cycling; a right-click is a world input: if the action ends just before the game processes it, it cancels instead (automatic cancellation risk). Excluded by your §4 instruction |
| D | Feedback only: a short sound or log when a step is refused | No control change; needs a way to signal (out of scope now) |

**Stage 3.2 (D33):** the armed knife does not clear when its order completes (arrival, stab or unreachable target); only a cancel (the second right-click) clears it. A plain move does clear on arrival. So after a knife order with the pistol chosen, cycling stays paused until one right-click. Original rule, unchanged by the mod. Options and recommendation: `docs/stage32_armed_action_investigation.md` §5.

## 5. Known limitations
- Green Beret only. Fixed list (Knife, Pistol); no context sensitivity (Stage 4).
- State 5 with an armed knife: the wheel does nothing until right-click (original engine rule, §4). This includes after the knife order has completed: the knife stays armed until cancelled (Stage 3.2).
- Wheel-delta limitations (approved for Stage 3, D35; details in the Stage 3.2 report §6):
  - scaled and genuinely merged wheel messages cannot reliably be told apart;
  - a large message that may hold several physical notches gives one step;
  - some fractional increments lose their remainder (e.g. 50 or 90 per message);
  - very closely spaced messages (same direction, ≥ 120, within 8 ms) may be treated as one notch.
  Configurable handling, wider hardware testing and native Windows validation are deferred to the compatibility and release stages.
- Unit flags `0x8`/`0x10` (e.g. resync or special modes): the wheel does nothing.
- A wheel step held behind player input is dropped if newer player input arrives in the same game frame (about 50 ms), to keep the input order.
- Several separate detents merged by Wine into one message (only if the game stalls) count as one step.
- Automated walk checks need a stable camera: the private Xephyr display, or the real pointer inside the game window. Otherwise they are skipped.
- Tested under wine-staging 11.22 (test prefix) and GE-Proton (§6); not on Windows.

## 6. Compatibility: GE-Proton
See `docs/stage3_testing.md` §4.

## 7. Stage 3.1 corrective pass (root causes)
| Report | Root cause | Fix |
|---|---|---|
| Wheel up selects the pistol, down the knife (from movement mode) | KDE `ScrollFactor=1.5` + Wine merging: one detent arrived as 1 or 2 notches (deltas 120/240, also 360/720). The DLL counted each 120 as a step; on a 2-item list the extra notch flipped the result. The tests posted exactly 120 and could not see it | One detent = one step (§1); hardware-path tests through `SendInput` |
| Scrolling "stuck" while walking to a knife target | Not stuck in the mod or the game: after wheel-down the panel was in state 5, where the knife cannot be selected by its key (original rule). Every further step was `skip:no-change`. Nothing was rejected, nothing pending, nothing cancelled | Option A kept; the skip is now named `armed-item-not-selectable` and logged with the right-click hint; rejection handling added anyway (§2) |
| Scrolling right after a key or click feels slow | Fixed 150 ms settle window: 150–200 ms (3–4 frames) of delay after every key or click | State-based synchronisation (§2): the step follows within one frame |
