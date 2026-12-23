# Stage 4.2: architectural investigation for contextual controls

Status: **approved 2026-12-17: option E is the architecture (D48)**. Committed on `stage-4.2`, local tag `stage-4.2-complete`; Stage 4.3 continues on `stage-4.3`.
- Branch `stage-4.2`, created from tag `stage-4.1-complete` (`3addd17`). Nothing pushed.
- Exe SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` (Heroic, `game/original`, `game/working`: identical).
- Evidence:
  - static: [`research/reverse_engineering/G_frame_selection_cursor.md`](../research/reverse_engineering/G_frame_selection_cursor.md);
  - runtime: `F_runtime_validation.md` §F.11;
  - decisions D42–D47.
- Function names in *italics* or marked *analyst* are analyst-assigned. Decompiler output is not source code.

## 1. Stage 4.1 commit and tag
- Committed `3addd17` "Stage 4.1: read-only target detection and classification (approved)" on `stage-4.1`, local tag **`stage-4.1-complete`**.
- Before committing:
  - the user's manual log was preserved read-only (`logs/stage41_manual_validation_cec_mod.log`, SHA-256 `6aac41a4…`);
  - nothing proprietary was tracked (exe, DLLs, dumps, prefixes, Ghidra, logs are all git-ignored; only `.gitkeep` files are tracked under ignored folders);
  - all three exe hashes were verified;
  - the full regression passed: native 121/121, forwarding 15/15, exports 189/189, in-game 65/65 with diagnostics off and 65/65 with them on, target checks 21/21.
- Approval recorded in D41. Nothing pushed.

## 2. Stage 4.2 branch and files changed
Branch `stage-4.2` (from `stage-4.1-complete`; uncommitted):

| File | Change |
|---|---|
| `mod/src/cec_experiment.c/.h` (new) | E1 game pick call, E2 internal Deselect, E3 internal item selection. Each is code-verified at runtime, refuses on mismatch, and is off unless enabled |
| `mod/src/cec_main.c` | E1 tick (`CEC_EXPERIMENT_PICK=1`, needs `CEC_TARGET_DIAG=1`); click-timing diagnostic; test messages `CEC_TEST_INTERNAL_DESELECT` / `CEC_TEST_INTERNAL_SELECT` (`CEC_TEST_HOOKS=1` only); target line gains sector, walk class, TIP pick, rejected bodies. Version `0.4.2-stage4.2-exp` |
| `mod/src/cec_target.c/.h` | Reads terrain sector, list membership `+0x38`, compartment `+0x138`, TIP pick `+0x134`; body scan split into eligible/rejected |
| `mod/src/cec_logic.c/.h` | Pure rules: `cec_walk_class` (direct / redirected / unknown), `cec_body_eligible` |
| `mod/tests/test_native.c` | +9 checks (130 total) |
| `mod/tests/stage42_experiments.py` (new) | Runtime checks `race`, `pick`, `deselect`, `select`, `all` |
| `mod/tools/cec_sendkey.c` | `m:NAME[,wparam]` posts a registered test message |
| `mod/build.sh` | builds `cec_experiment.c` |
| `research/reverse_engineering/G_frame_selection_cursor.md` (new), `F_runtime_validation.md` §F.11, `README.md` | Evidence |
| `docs/stage4_2_architecture.md` (this file), `decisions.md` (D42–D47), `roadmap.md`, `handover.md`, `toolchain.md`, `CLAUDE.md` | Documentation |

Default behaviour is unchanged: with no `CEC_*` variable set, the DLL behaves exactly as approved for Stage 3/4.1. The experiments run only on the supported exe hash; E2/E3 also need `CEC_TEST_HOOKS=1` and an explicit test message.

The approved 4.1 DLL is kept read-only as `builds/approved/winmm_stage4.1_6c155148.dll` (git-ignored). Restore with `cp builds/approved/winmm_stage4.1_6c155148.dll game/working/winmm.dll` or `git checkout stage-4.1-complete && mod/build.sh && mod/deploy_test.sh install`.

## 3. Live target-picking findings (G.5, F.11)
- **The function:** `FUN_005985f0` (*analyst: PickUnfiltered*), `ClassEngineJuego` vtable slot +0x28 (thunk `0x402E46`).
  - **Convention:** `__thiscall(engine, int map_x, int map_y)`, callee pops 8. `ECX` is not used.
  - **Returns** an index into the "1 TODOS" list (`elemMgr+0x1E0`), or −1.
- **Rule:** iterate "4 SELECCIONABLES" (`elemMgr+0x240`). The element's rectangle `+0xE8..+0xF4` must contain the map point; the largest world y `+0xC` wins (frontmost). Index via `FUN_00618f00` (lookup).
- **Side effects:** none.
  - It reads only (static: no stores to non-locals; runtime: every result equalled the stored pick and the DLL's own re-evaluation).
  - It does **not** update the stored results (`0x7B7328+0x12C/+0x130`); only the game's mouse-event path writes those.
- **Thread:**
  - called from our window procedure during the game's own message drain, i.e. the game's main thread, between frames, with the input queue empty. This is the same context in which the game itself updates the stored pick;
  - the exe itself creates no threads (static: it imports neither `CreateThread` nor `_beginthread`; only `GetCurrentThread`/`GetCurrentThreadId`). Threads it runs come from DirectX, Miles or Wine and do not run game logic (Strongly supported);
  - E1 never calls from the DLL's worker thread.
- **Visibility and frontmost:** no line-of-sight or "seen by player" test. What is pickable = membership in SELECCIONABLES (§5). Frontmost = largest world y, like the game's filtered pick, which drives the original cursor.
- **Safety measures in E1:**
  - verified once per session: the engine vtable pointer, the slot value, the thunk bytes `e9a5571900` and 16 code bytes at `0x5985F0`. On mismatch it is disabled for the session;
  - list pointer non-null and count ≤ 1000;
  - gameplay mode only.

## 4. Stationary-mouse detection results (E1, Confirmed)

| Measure | Result |
|---|---|
| Agreement with the DLL's read-only re-evaluation (4.1) | **0 disagreements** in 1200 + 5400 + 8400 calls over three sessions, including after a save-game load and a mission restart |
| Agreement with the game's stored pick when it is fresh | equal on every probe: VIGI_COM1, COMANDO, CAMION, ALBERGUE01, ground |
| Moving soldier under a still pointer | PATR_NORTE_0001/0002 were reported by the call (and the DLL re-evaluation) while the stored pick still said `-` |
| Camera scrolling with a still mouse | the stored map point is stale until a mouse event; E1 is called at a fresh point (cursor + camera) and follows |
| Cost | mean 11–13.5 µs for two calls (stored and fresh point); the whole 4.1 evaluation is about 0.2 ms per 50 ms |
| Lifetime | load and restart replace the element manager's objects; the call re-reads everything per call, kept working (§13) |

- **Conclusion:** the DLL's own re-evaluation and the game's function give identical answers. The live target can be known with the mouse still, with no synthetic mouse movement and no selection change.
- **Recommendation:** keep the **read-only re-evaluation** as the production source: no code execution, already approved in 4.1. Keep E1 only as a diagnostic oracle. Calling the game's function adds no accuracy here.

## 5. Visibility and dead-body findings (G.6, F.11)
- **Interior units:**
  - entering a building or vehicle (`FUN_005375c0`) sets `+0x138` and removes the unit from SELECCIONABLES (and VISIBLES unless the compartment is flagged visible);
  - **the game's pick cannot return them, and neither can our re-evaluation** (it walks the same list). Static Strongly supported; not exercised on Mission 1;
  - the manned machine gun's soldier (`ART_AMETRALLADORA`, `+0x138 != 0`, membership `0xC`) is a related case: he is "inside" the gun but still in SELECCIONABLES.
- **Living units behind scenery:**
  - the pick has no occlusion test; the original cursor uses the same rule (filtered pick, frontmost by y). So the original player already gets this information from the knife/pistol cursor;
  - Commandos has no fog of war: enemies on screen are drawn.
  - The enhanced classification therefore reveals nothing the original cursor would not.
- **Bodies:**
  - the game's picks never return them (death removes them from SELECCIONABLES), so 4.1 scanned the "1 TODOS" list;
  - that scan **could expose bodies inside buildings or vehicles**, which the player cannot see (death adds a body to VISIBLES only if `+0x138 == 0` and `+0x134 == 0`).
  - **New conservative rule `cec_body_eligible`** (unit-tested; runtime Confirmed on a stabbed sentry, membership `0x10`, compartment 0): a body is offered only if:
    - FL_MUERTO is set;
    - it is in VISIBLES;
    - compartment `+0x138 == 0`;
    - the game's FL_VIS_ALEMANMUERTO (enemy) or FL_VIS_ALIADOMUERTO (ally) flag is set.
  - Everything else is logged as `body rejected (4.2 rule)` and never classified.
- **Recommended restrictions for 4.3:**
  - classify only what the game's own pick returns, plus bodies passing the rule above;
  - never use the TODOS list for living units;
  - never read hidden state (alert levels, vision cones, interior contents) to choose an action.

## 6. Movement-validity findings (G.7, F.11)
- **D.1 correction:** `FUN_005dffe0` / `FUN_005704d0` is the climbable-wall test. It feeds the original `CUR_PIOLET` (0x20) cursor. It is not a walkability test.
- **The original cursor never shows walkability.** There is no "cannot move there" cursor for ground.
- **Goto to a point:**
  - checks the terrain sector under it (`FUN_00570d60`, pure): valid iff `(flags & 0xC) == 0 && type != DEEPWATER`;
  - otherwise **snaps to the nearest valid sector** (`FUN_00570ea0`). A click on a hut, a wall or deep water is redirected, not refused.
- **Reachability:** unreachable-but-valid destinations are decided by the path search (`FUN_0048d910`): Unknown, not investigated (would require recreating or calling pathfinding).
- The DLL now reports the sector and a walk class (`direct` / `redirected`) for diagnostics only.
- **Recommendation:**
  - do not present walkability in 4.3. The original game does not, and Goto handles invalid points itself;
  - never call or recreate pathfinding;
  - the walk class may be used only to avoid *suggesting* an action at a point the engine will redirect (e.g. "move here").

## 7. Internal action-selection architecture (G.2, G.3)
- **Two layers:**

  | Layer | What it holds |
  |---|---|
  | Interface panel `ClassSubInterfaceAliado` | the selection (`+0xDC0`, state 3/5), the armed slot (`+0xDBC`, state 4), the cursor set |
  | Order system | the unit's active action `+0x33C` (`ClassAU*`) and its internal state |

- **Selecting never touches the order:**
  - `OnItemPressed` → `SelectItemSlot` gives 2→3, 3→3, 4→5, 5→5;
  - `Deselect` gives 3→2, 5→4.
- **Only a click or the right-click handler in state 4 cancels:**
  - click: `ArmSelected` cancels the running action, then arms the selection;
  - right-click in state 4 calls CanInterrupt then Cancel.
- **The click never reads the cursor:**
  - it executes the panel's selection (or the armed item);
  - its target comes from the **filtered pick using the cursor mask `engine+0x78`** as it was set at the start of that frame.
- **Pistol over an armed knife (state 5):**
  - G gives 4→5 without touching the knife order;
  - X is a no-op because `OnItemPressed` treats "pressed item == armed item" as the toggle/cancel branch, and the knife's BITDESACTIVA is 0;
  - a right-click gives 5→4 via `Deselect`.
  - **This restriction is in the interface layer, not the order system.**
- **Can an internal function change the selection without changing or cancelling the order? Yes (runtime Confirmed):**
  - **E3 `FUN_005eb370`** (*InterfaceCtl::OnCommand*, what the knapsack button and the hot key reach):
    - selects immediately;
    - over a running knife order it gives state 5 with the same action object, internal state and target, and the Green Beret keeps walking.
  - **E2 `FUN_005dfde0`** (*Deselect*):
    - 5→4, the running order untouched (same object, state, target; still walking), the knife's cursor set restored;
    - this is the non-cancelling half of the right-click handler, called directly. No right-click is sent.

## 8. Cursor-selection and rendering architecture (G.4)
- **Ids and records:** cursor id → record in table `0x7B3640` (stride 0xD4: name, up to 5 frames, hotspots, frame durations, sprite object, target mask). Built by static initialisers. Ids are the developers' `CUR_*` names.
- **Every frame**, `InterfaceCtl` update:
  1. animates the current record;
  2. ***ResolveCursor***: replays the panel's UI command list (OK/NR pair from the unit's cursor set), then asks the armed/selected action whether the action is possible (NR variant);
  3. ***SetGameCursor***: record + mask.
- Rendering draws the record's current frame as a sprite.
- **Valid/invalid variants:** pairs such as CUR_PISTOLA / CUR_NPISTOLA and CUR_CUCHILLO / CUR_CUCHILLO_ACT, chosen by the action's `+0x38`/`+0x3C` checks against the filtered pick.
- **Can the cursor change without changing game state?**
  - not by memory writes: any record set between frames is overwritten by ResolveCursor before rendering, and the cursor set lives in the unit object (game state);
  - the options are:
    - (i) change the **selection** (UI state, original functions);
    - (ii) a **code hook** on the ResolveCursor → SetGameCursor call (not installed; §12);
    - (iii) an **overlay** (not approved).
  - (i) uses only the game's own artwork and logic.
- No artwork was extracted or copied.

## 9. Feasibility of separating intent from orders
- **The original design already separates them:**
  - selection (states 3/5) = "what the next click does";
  - armed slot and active action (state 4) = "the current order".
  - The panel draws the cursor from the selection when there is one, otherwise from the armed item.
- **So "intent = the game's selection" satisfies the requirements without any new state in the game:**
  - hover and scroll change only the selection (E3 / hot keys), never the order;
  - the cursor reflects it with the game's own artwork and validity logic;
  - only an explicit click replaces the order, by the original rules (`ArmSelected`);
  - the F.9 dead-end (state 5, X no-op) is solved by E2 (5→4 without a right-click and without a cancel).
- **The 50 ms question (user's 4.1 observation): Confirmed.**
  - The game applies key and mouse input at the **end** of a frame, after the cursor has been resolved and drawn. A selection made in frame N is drawn in frame N+1 (the ~50 ms the log showed).
  - A click always executes **the panel's selection** at the time the click is applied, never "what the cursor shows".
  - When a selection key and a click are applied in the **same** frame, the click executes the **new** action with a target picked through the **old** cursor's mask.
  - Runtime race test: X + click on an enemy in one pass → the knife **walked to the point** (astate 2, no target) instead of attacking. 150 ms later the same click attacked the enemy (astate 3, target set).
  - The original game has this race too, with real key presses: the 4.1 log shows real input arriving while the previous input was pending (1279 of 1800 samples).
- **How the recommended design removes the stale state:**
  - (1) With E3 the DLL selects **during the message drain, before the frame**. The same frame resolves the new cursor and mask before any click queued later is applied. Runtime: scroll-select + click in one pass now **attacked the enemy** (astate 3, target set).
  - (2) The DLL changes the selection only when the game's input queue is **empty** (E3 refuses otherwise). A click that is already queued is therefore never executed with a selection it did not see.
  - (3) **Residual case:** a click that the player makes after scrolling, in the same ~50 ms frame before the new cursor reaches the screen, executes the newly scrolled action. This is the action the player just chose, and the original hot keys behave the same way. Removing it entirely needs a click hold (option H, restricted).
- **Preserving the clicked target:** the recommended design never delays a click, so the game picks the target itself at click time. No stored target, no invalidation problem.
  - If a hold (H) were ever approved, it would have to store the element index and re-validate it at release: same TODOS slot and pointer, still in SELECCIONABLES, not FL_MUERTO, and its rectangle still contains the click point under the current camera. Otherwise drop the click.
  - It must also drop the held click if newer input arrived.
- **Rule kept: never execute an action different from the one communicated.** In this design the communicated action *is* the game's selection.

## 10. Full option comparison
The four options from 4.1 §13 are (A)–(D); (E)–(H) are the internal-function and hook approaches.
- **A** Right-click only in state 5 (5→4 is non-cancelling): an automatic right-click. Rejected as A′ in Stage 3.
- **B** Leave state 5 as is (status quo, D34 Option A).
- **C** Click-time translation: deliver the hot key just before the forwarded click in the same pass.
- **D** Separately approved indicator (overlay) for the intent.
- **E** **Selection-as-intent through original functions:**
  - E3 *OnCommand* for selection on hover/scroll, E2 *Deselect* for 5→4;
  - a selection is changed only with an empty input queue;
  - hot keys remain the fallback.
- **F** Code hook on ResolveCursor/SetGameCursor (cursor from a DLL intent, independent of the selection).
- **G** Code hook on the click path (*OnLeftClick*): select the intended item inside the frame, then let the click run.
- **H** One-frame click hold (guard) after a DLL selection change.

| Criterion | A | B | C | D | **E** | F | G | H |
|---|---|---|---|---|---|---|---|---|
| Changes required | synth. right-click | none | key before click | overlay renderer | 2 internal calls, guards | patch 1 call site | patch handler entry | intercept clicks |
| exe file untouched | yes | yes | yes | yes | **yes** | yes | yes | yes |
| In-memory code modification | no | no | no | no (ddraw wrap) | **no** | **yes** | **yes** | no |
| Direct game-state writes | no | no | no | no | **no** | no | no | no |
| Reuses original functions | yes | yes | yes | no | **yes** | partly | partly | yes |
| Cursor accuracy | ok | wrong in state 5 | **wrong** (cursor never shows the action) | ok if drawn | **game's own** | DLL-chosen | game's | game's |
| Latency to visible cursor | 1 frame | — | n/a | 1 frame | **same frame** | same frame | n/a | +1 frame on click |
| Risk of cancelling an order | right-click in wrong state = cancel | none | none | none | **none** (refuses states/items that could cancel) | none | click semantics | none |
| Keyboard / knapsack compatible | yes | yes | yes | yes | **yes** (same path) | may disagree with keys | may disagree | yes |
| Wine / GE-Proton / Windows | yes | yes | yes | ddraw quirks | **yes** (no API dependence) | yes | yes | yes |
| Reversibility | remove DLL | — | remove DLL | remove DLLs | **remove DLL** | restore bytes / remove DLL | restore bytes / remove DLL | remove DLL |
| Maintenance (one exe) | low | — | low | high | **low** (code verified) | medium | medium | medium |
| Other commandos | per-item | — | per-item | generic | **generic** (any knapsack item) | generic | generic | generic |
| Permitted now? | rejected (D34) | approved | restricted | needs approval | experiments only; production needs approval | needs approval | needs approval | restricted |

Notes:
- **C:** the click would execute an action the cursor did not show, and the target would be filtered with the old mask (race test). This violates the core rule.
- **F:** the cursor would show an action the panel will not execute unless the selection follows too. It still needs E for the click, so it adds risk for no gain.
- **G:** works inside the frame, but changes what a click means (the original click executes the selection).
- **D:** only useful if the game's own cursor cannot express the intent. With E it can.

## 11. Evidence for the recommendation
**Recommendation: E.** Selection-as-intent, using the game's own selection functions, with:
- no code patches;
- no game-state writes;
- no right-clicks;
- no cancellation;
- no delayed clicks.
- **Least invasive:**
  - E calls two verified UI functions the game itself calls for knapsack buttons and right-clicks;
  - it adds no hook, no overlay and no input synthesis beyond what Stage 3 already does.
- **Cursor accuracy:** the game draws its own cursor from its own selection, including the "not possible" variants.
  - Runtime: E3 selection gives the matching cursor in the next drawn frame. E2 restores the armed item's cursor set.
- **Order safety:**
  - E3 over a running knife order: state 5, same order;
  - E2: 5→4, same order;
  - the refusal checks hold in states 2/3/4 and for the selected or armed item (the only branch that could cancel).
- **Click consistency:** E3 removes the stale-mask race that the original hot-key path has: X+click in one pass walked to the point; E3+click attacked.
- **Compatibility:**
  - keys and knapsack still go through the same `OnCommand`;
  - the game's input queue is never bypassed while it holds player input;
  - it works under wine-staging (tested). The same code path is used under GE-Proton (D27 override) and Windows. 4.3 should re-test there.
- **Cost:** a direct function call during the drain, no extra frame.

## 12. Proposed runtime hooks requiring approval
**None are needed for the recommendation, and none were installed.** For completeness, the two candidate hooks, if E ever proves insufficient:

| | F: cursor hook | G: click hook |
|---|---|---|
| Where | the `call SetGameCursor` at `0x5EB30B` inside ResolveCursor (5-byte `E8 rel32`) | entry of `FUN_005eb880` (*OnLeftClick*) via its thunk in the incremental-link table |
| Purpose | substitute the DLL's intended cursor id | apply the intended selection inside the frame just before the click is processed |
| Risks | cursor ≠ executed action unless the selection follows; mask (`engine+0x78`) then changes click targets; another mod or a different exe build breaks it | changes click semantics; reentrancy with the panel; network path |
| Restoration | save the 5 original bytes, verify the expected bytes before patching, restore with `VirtualProtect` + write + `FlushInstructionCache` on `DLL_PROCESS_DETACH` and on any error or gameplay exit; hash-gated | same; thunk target restored |

## 13. Experimental test results
`mod/tests/stage42_experiments.py`, private Xephyr display `:73`, test prefix, Mission 1. Logs: `logs/stage42_*` (git-ignored).

| Test | Result |
|---|---|
| Race: X + click in one pass vs 150 ms later | 5/5: same pass → knife act-on-point (old mask), flagged by the click diagnostic; later → act on the enemy |
| E1 game pick call | 8/8: agrees on 5 targets; statistics; moving patrol seen while the stored pick is stale |
| E2 internal Deselect | 8/8: refused in 2/3/4 (panel unchanged); 5→4, order object/state/target unchanged, unit still walking, cursor set restored |
| E3 internal selection | 7/7: selects within the same message; refused for the selected item and for other items; **E3 + click in one pass attacks the enemy**; over a running knife order → state 5 with the same order, still walking; E2 back to 4 |
| Lifetime | after a save-game load and a mission restart (new panel, unit, element objects): E1 continued, then race/E1/E2 = 21/21 again |
| Dead body (stabbed sentry) | in VISIBLES only (`0x10`), compartment 0 → eligible; hover → `enemy-dead body=VIGI_COM0`; standing on it → `selected-commando` (living unit wins, as in 4.1) |
| Pistol click on open ground | panel 3→4 armed pistol, `ClassAUDisparar` internal state 1, unit at rest. Whether a shot is fired is Unknown (G.8) |
| Combined `all` run on a fresh session | 27/28, see §14 (patrol timing) |

No crash, no unexpected order or selection change, no game-state write. The game was left unpaused, and was stopped after each session.

## 14. Regression results
Final build `0.4.2-stage4.2-exp` (`bc87f54c…`), deployed to `game/working/`. Logs `logs/stage42_final_*` (git-ignored).

| Suite | Result |
|---|---|
| `mod/run_tests.sh`: native unit tests (incl. 9 new), forwarding, exports | 130/130, 15/15, 189/189 |
| In-game suite (Stage 2/3 incl. save/load/restart, wheel, races, quit), **no switches** (experiments off) | 65/65, clean quit, clean shutdown |
| Same with `CEC_TARGET_DIAG=1` | 65/65, clean |
| Same with `CEC_TARGET_DIAG=1 CEC_EXPERIMENT_PICK=1` (E1 running throughout, incl. load/restart) | 65/65, clean |
| Stage 4.1 target diagnostics (all switches on) | 21/21; mean 235 µs, max 342 µs per evaluation |
| Stage 4.2 experiments, same session (`all`) | 27/28. The one failure: the north patrol did not cross the still pointer in the 40 s window (0 sightings) |
| Rerun of `pick` in a fresh session | 7/8: patrol seen 287 times. The one failure, CAMION, was a test-harness artefact: the agreeing line was written before the probe's log mark (lines are written on change only). Fallback fixed in the test; not re-run |
| Exe hashes (Heroic, `game/original`, `game/working`) | all `349fab97…0dd7`; no mod files in the Heroic folder |

- **Responsiveness:** the wheel step is applied 1 game frame after input in every suite.

  | Input before the wheel | Measured (ms) |
  |---|---|
  | key G | 49.5–50.9 |
  | right-click | 31.8–47.1 |

- **E1 cost:** mean 12.1 µs, max 82 µs for two calls per 50 ms tick.
- **Agreement:** 0 disagreements with the DLL re-evaluation in 5400 calls (19 differ from the stored pick: stale moments).
- **Stability:** no crash, no `VERIFICATION FAILED`, no unexpected selection or order change in any log.

## 15. Uncertainties and risks
- **Residual same-frame click** after a scroll (§9 (3)): it executes the scrolled action before its cursor is drawn. Same as the original keys; removing it needs H (restricted).
- E3 uses the single-player branch of `OnCommand`. The network branch (serialised commands) is untested and must be excluded (`engine+0xF4`).
- E2/E3 are verified by code bytes for this exe only. Any other build disables them.
- The pistol's point-click behaviour is Unknown; reachability of valid destinations is Unknown.
- Visibility rules for compartments are static only (Mission 1 has no enterable building with occupants).
- The wheel → E3 path changes the Stage 3 delivery (keys via `CallWindowProc` → direct call). This needs the full Stage 3 regression and the user's manual check.
- Hover-driven selection (contextual) means the selection changes as the mouse moves. If a click arrives while the queue holds player input, the selection waits for that input. It must also never select while the player holds a modifier, or while the panel is not the Green Beret's.

## 16. Recommended Stage 4.3 plan (needs approval)
1. **Approval items:**
   - production use of E3 (*OnCommand*) for selection and E2 (*Deselect*) for 5→4;
   - both run only on the supported exe, are code-verified, and are refused outside their guards;
   - no hooks, no overlay, no clicks held.
2. **Intent model in the DLL:**
   - hovered target (4.1 classification, live, conservative body rule);
   - scroll position in the Green Beret's list (Knife, Pistol);
   - mapping (target, scroll) → intended item or "none" (movement). Move remains the default over terrain (D12).
3. **Apply the intent only through the game's selection:**
   - E3 to select;
   - E2 to return 5→4 when the intended item is the armed one;
   - nothing when the intent is already the game state;
   - never with the input queue non-empty, never in states or items where the original branch would cancel;
   - debounced on the live target.
4. **Cursor:** the game's own, from the selection. No hook, no artwork changes.
5. **Tests:**
   - race tests (hover change + click, scroll + click), all Stage 3/4.1 suites, experiments-off behaviour;
   - GE-Proton re-test;
   - a manual checklist for the user.
6. 4.4 (intent preservation across context transitions) and 4.5 (integration) stay separate.

## 17. Closure after approval (2026-12-17)
- **Test corrections** before committing (`mod/tests/stage42_experiments.py`):
  - **E1 probes:** the log mark is now taken *before* the camera moves. A probe passes only on a `pick:` line written during that probe whose fresh point lies inside the element's rectangle as read at the end of the probe. A stale or unrelated line cannot pass. The earlier fallback to the latest line anywhere in the log was removed.
  - **Patrol check:** the pointer is placed ahead of the moving patrol and then left still. Only lines written after the latest placement count. Up to 120 s with re-placement every 12 s.
  - **Race test:** if the game ignores the click entirely (the known first-click-after-menu behaviour; no order at all), the whole sequence is repeated once and this is reported. A click that *is* applied is never retried.
- **Incident, fixed:** during one rerun the private Xephyr display had exited (cause unknown).
  - With `DISPLAY=:73` unreachable and `WAYLAND_DISPLAY` set, Wine started the test game on the user's Wayland desktop. Pointer moves had no effect there, so the tests failed rather than passing.
  - No pointer was moved; posted test input reached only the test-game window.
  - `tools/scripts/run_test.sh` and `ingame_session.py` now refuse to start when `:73` is requested but not running, and hide `WAYLAND_DISPLAY` from a game started for `:73`.
- **Corrected combined run** (fresh session, private display, all switches): **28/28**. Patrol seen after 1 placement; CAMION and the other probes each matched a line from their own probe with the point inside the target. Log `logs/stage42_close_experiments.txt`.
- **Complete regression before the commit:** see D48 and `logs/stage42_close_*`.
