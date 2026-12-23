# Stage 2 testing

DLL under test: `builds/winmm.dll` SHA-256 `476d7d4c1c5d272d…` (version `0.2.0-stage2`). Environment: wine-staging 11.22, test prefix, Wine virtual desktop. Date: 2026-12-16.

## 1. Stage 2.1: synthetic keyboard input experiment (results)
Tool: `cec_sendkey.exe` running in the same Wine desktop. Selection is verified by reading game memory (`cec_state.py --watch`, 20 ms resolution).

| Question | Result |
|---|---|
| Do generated X / G select knife / pistol? | **Yes.** Posted `X` → knife (state 3, cursor id 2); posted `G` → pistol (cursor id 28). **Pistol hot key G verified** |
| Required key-press duration | **None.** Holds of 0, 50 and 200 ms behave the same. Item hot keys fire on MSG_KEYDOWN from the event queue (not polled) |
| Key-down vs key-up | Selection happens on key-down only (static `FUN_00600a90`, consistent with runtime) |
| Input polling | Letters are queued events. Only arrows/modifiers/space/numpad are `GetKeyState`-polled (the community's 40 ms limit) |
| Focus requirement | Posted messages are processed even when the game is minimised/unfocused. `SendInput` only reaches the focused window (it typed into Notepad). So the mod must check focus itself |
| Reliability under Wine | 100 % of posted keys in all runs (≈150 key events plus ≈70 wheel-driven selections) |
| Repeated inputs cancel? | **No** in state 3 (X ×3 within 60 ms keeps the knife). In state 4 (armed) the second X changes no panel state; whether it interrupts the walk was not determined, so the prototype never sends there |
| Mechanism chosen | `PostMessage` hot key from inside the game's window procedure. The internal command-dispatch alternative was not needed |

## 2. Automated tests (all run, all passing)
| Suite | Command | Result |
|---|---|---|
| Native unit tests: SHA-256 vectors, exe hash guard input, decision logic (14 cases incl. menu/armed/state-5/pending), wheel accumulation | `mod/run_tests.sh` | **25/25** |
| Wine forwarding: proxy loaded from app dir; `timeGetTime`, `timeBegin/EndPeriod`, `timeGetDevCaps`, waveOut open/prepare/write/reset/unprepare/close (Miles path), `mciSendStringA`, ordinal-2 `PlaySound` | `mod/run_tests.sh` | **15/15** |
| Compatibility guard: proxy inside a non-Commandos exe logs `UNSUPPORTED: mod disabled, forwarding only`; real winmm resolved lazily | `mod/run_tests.sh` | pass |
| Export table identical to the original list (189/189); imports only kernel32/user32/msvcrt | `mod/run_tests.sh` | pass |
| Reproducible build (two builds, identical hash) | `mod/build.sh` ×2 | pass |
| In-game wheel prototype (22 assertions, below) | `mod/tests/ingame_wheel_test.py` | **22/22** (3 runs: fresh mission; after save-load and mission restart; final end-to-end) |
| End-to-end: launch → menus → Mission 1 → select Green Beret → in-game test → quit via game menu → clean exit | `mod/tests/ingame_session.py` (default renderer) | pass |
| Removal: without the DLL Wine loads builtin `WINMM.dll`, no mod log, game runs | `mod/deploy_test.sh remove` + launch | pass |

In-game assertions (`ingame_wheel_test.py`):
- **Basic selection:** wheel up → knife; repeated up keeps the knife (no toggle); wheel down → pistol; repeated down keeps the pistol.
- **Rapid input:** alternation 15 ms apart ends on the last direction; a burst with no gaps ends on the last direction; one 3-notch message selects once; half-notches accumulate.
- **Modifiers:** Shift + wheel and Ctrl + wheel are ignored.
- **No execution:** scrolling never arms or executes anything.
- **Original controls:** G and X hot keys still work; right-click still deselects.
- **Other commandos:** the wheel does nothing for the Marine; it works again after reselecting the Green Beret.
- **Menus:** with the ESC menu open, the wheel sends nothing; gameplay resumes after closing the menu.
- **DLL log:** no warnings.

Also observed with the DLL loaded:
- Save (name typed in the menu), load and mission restart: the DLL follows the new objects.
- Quit through the menu: the window closes, the subclass is removed, the process exits.
- No Wine page faults in the run logs. The earlier Wine crash dialog was not seen in these runs.

Test-harness notes:
- The game ignores the first click after a menu transition, so the scripts repeat clicks.
- The game edge-scrolls if the *real* mouse pointer is outside the game window, because Wine reports an edge position. Keep the mouse inside the window during automated runs (it does not affect the mod).
- Screen capture of the game needs `WINE_D3D_CONFIG=renderer=gdi` (environment only).

## 3. Manual checklist: **performed by the user 2026-12-16, all 25 checks passed**
Results reported by the user (real mouse/keyboard, normal renderer):
- **Startup and presentation:** launch, main menu and mission start are normal; music and sound effects sound normal.
- **Mouse wheel:** Green Beret selection works. Wheel up = knife and wheel down = pistol, each with a cursor identical to the original X/G cursor. Repeated scrolling cancels nothing. Rapid alternation works. Scrolling alone never attacks. Left-click performs the selected action normally.
- **Original controls:** X/G, inventory clicks and right-click cancel all work, as does normal movement. The wheel does nothing with another commando selected and works again after returning to the Green Beret.
- **Compatibility and stability:** no interference with the ESC menu. Alt-Tab away and back, save/load, mission restart and game exit all work.

No additional issues were reported. Stage 2 approved by the user 2026-12-16.

The checklist as handed to the user:
Run `mod/deploy_test.sh status` (the proxy should be present), then `tools/scripts/run_test.sh`. Use the real mouse and keyboard with the normal renderer. Tick each item, and note anything odd plus the time; `game/working/cec_mod.log` will have the details.

| # | Check | Expected |
|---|---|---|
| 1 | Game startup | Intro videos, main menu as before |
| 2 | Main menu: scroll the wheel, click around | No effect from the wheel; menus work normally |
| 3 | Start Mission 1 (skip the intro with ESC) | Mission loads normally |
| 4 | Select the Green Beret (portrait or `1`) | Selected as usual |
| 5 | **Wheel up** | Knife selected, **knife cursor** shown |
| 6 | **Wheel down** | Pistol selected, **pistol cursor** shown |
| 7 | Wheel up several times | Knife stays selected (no cancel, no flicker) |
| 8 | Wheel down several times | Pistol stays selected |
| 9 | Spin the wheel quickly back and forth | Ends on the last direction; no errors |
| 10 | Scroll with the cursor over an enemy and over terrain | **Nothing is executed**: no stab, shot or walk |
| 11 | Press X and G | Original hot keys still work |
| 12 | Click knife / pistol in the knapsack | Original inventory clicks still work |
| 13 | Select knife, then right-click | Selection cancelled as before |
| 14 | Select the Marine or Sniper, scroll | Nothing happens to anyone |
| 15 | Back to the Green Beret, scroll | Works again |
| 16 | Move, stab an enemy with the knife, shoot with the pistol | Normal movement and combat |
| 17 | ESC menu → scroll inside menus and Save/Load name entry | Nothing typed, nothing selected |
| 18 | Restart mission (New Game → Restart Mission) | Wheel works after restart |
| 19 | Save, then load | Wheel works after load |
| 20 | Audio: music, speech, effects | As before |
| 21 | Alt-Tab / click outside the game, scroll elsewhere, come back | No input goes to the game while unfocused; works again after returning |
| 22 | Quit the game | Normal exit, no crash dialog |
| 23 | `mod/deploy_test.sh remove`, launch again | Original game, wheel does nothing, no `cec_mod.log` |
| 24 | `mod/deploy_test.sh install` | Restores the prototype |
