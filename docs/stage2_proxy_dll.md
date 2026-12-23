# Stage 2: proxy `winmm.dll` (proof of concept)

Status: **prototype, test environment only** (2026-12-16). Version string `0.2.0-stage2`. Approved by the user 2026-12-16 (tag `stage-2-complete`).

> **Stage 3 update:** the fixed directions were replaced by an action-list cycle, and hot keys are now handed to the game's window procedure directly instead of being posted. See `docs/stage3_wheel_cycling.md`. Loader, forwarding, safeguards, build and deploy described here are unchanged.

## 1. Supported executable
| Field | Value |
|---|---|
| Game | Commandos: Behind Enemy Lines, GOG build |
| File | `comandos.exe`, 3,715,072 bytes |
| SHA-256 | `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7` (full hash compared at start-up) |
| Extra in-memory check | Knapsack item-table records at `0x771DE0` (G/type 1) and `0x771E08` (X/type 7), plus the RTTI names of the `ClassEngineJuego` / `ClassSubInterfaceAliado` vtables |

Any other executable (or a failed check): mod-specific code stays off and the DLL only forwards `winmm` calls.

## 2. Why `winmm.dll` (verified for this exe and environment)
- **Imports:** `comandos.exe` imports exactly one WINMM function (`timeGetTime`). `MSS32.DLL` (Miles audio, in the game folder) imports 27 more (`waveOut*`, `midiOut*`, `mixer*`, `aux*`, `mciSendCommandA`). The proxy forwards **all 189 exports** of the system `winmm.dll` (186 by name + noname ordinals 2/3/4), so the audio paths keep working.
- **Load order:** with wine-staging 11.22's **default load order** the game directory copy is loaded (`+loaddll`: `game\working\WINMM.dll … native`). **No DLL override is needed.** The system copy is then loaded by full path (`C:\windows\system32\winmm.dll … builtin`).
- **On Windows:** `winmm.dll` is not a KnownDLL, so the application-directory copy is used. *Not yet tested on Windows.*
- **ddraw.dll stays free** for graphics wrappers (cnc-ddraw, DDrawCompat, dgVoodoo).

## 3. Architecture
```
comandos.exe ──imports──▶ winmm.dll (ours, game dir)
MSS32.DLL   ──imports──▶      │  189 export stubs: jmp *slot[i]
                              │  first call: slot[i] = GetProcAddress(<SystemDirectory>\winmm.dll, name|ordinal)
                              ▼
                        system winmm.dll (Wine builtin / Windows)

DllMain (loader lock): remember HMODULE, DisableThreadLibraryCalls, pin module, CreateThread(worker). Nothing else.
worker thread: open log → SHA-256 of host exe → static data check → find game window (class WNDPROC 0x63D890)
               → SetWindowLongPtr subclass → every 250 ms: re-attach only if the window proc was reset to 0x63D890
game thread (subclassed WndProc):
   WM_TIMER (100 ms): read-only snapshot, log on change, confirm in-flight selections
   WM_MOUSEWHEEL: wheel prototype (below); otherwise everything goes to the original procedure unchanged
```

| Source | Role |
|---|---|
| `mod/src/winmm_exports.txt` → `gen_proxy.py` | Generates `winmm.def`, `winmm_stubs.S`, `winmm_names.c` (in `builds/gen/`) |
| `proxy.c` | Lazy resolution. Recursion guard: refuses if the "system" winmm resolves to the proxy itself. Fatal message box if an export is missing |
| `cec_main.c` | DllMain, worker, subclass, monitor, wheel handler |
| `cec_game.c/.h` | All addresses/offsets; VirtualQuery-checked reads; RTTI class names; static check |
| `cec_logic.c/.h` | Pure decision logic (unit-tested natively) |
| `cec_log.c/.h` | Logger: one-time init, thread-safe, 20,000-line cap |
| `sha256.c/.h` | Own SHA-256 |

- **Dependencies:** `kernel32`, `user32`, `msvcrt` only (static libgcc).
- **Size:** 43.5 KB.
- **Build:** reproducible (timestamps removed).

## 4. Input-selection mechanism (Stage 2.4)
Wheel up = knife, wheel down = pistol, **by posting the original hot key** (`WM_KEYDOWN`+`WM_KEYUP` for `X`/`G`) to the game window from inside its own window procedure. The game then runs its unmodified hot-key → `MSGW_COMMAND` → item-selection path, with its own cursor feedback.

A key is posted only if **all** of the following hold (otherwise the wheel message goes to the original window procedure, which ignores it):
1. The game is in gameplay mode: the game's own `FUN_00594590` predicate (`engine+0x110 != 1`, `engine+0x108 ∈ {0, 0xE, 0x11}`). **This blocks all menus, including save-name text entry.**
2. The current panel is a `ClassSubInterfaceAliado` with token `COMANDO` (Green Beret).
3. Panel state is 2–5 and unit flags `& 0x18 == 0`.
4. The game window is the foreground window.
5. No Shift/Ctrl/Alt and no mouse button is held.
6. The target item exists in the knapsack with `DISPONIBLE != 0`.
7. **The target is neither the selected nor the armed item.** This mirrors the game's own "same item" test in `FUN_005e16e0`, so the prototype can never trigger the toggle/cancel branch.
8. The same key is not already in flight. An in-flight key counts as the current selection until the monitor sees it in game state (≤ 1 s).

Wheel deltas are accumulated in 120-unit notches (high-resolution wheels work). A reversal drops the stale remainder. One wheel message posts at most one key pair. **Scrolling never clicks**, so it cannot execute an attack or a move.

Not used: direct calls into game functions, writes to game memory, `SendInput` (focus-dependent; would also type into other windows).

## 5. Build, deploy, remove (exact commands, from the project root)
```bash
mod/build.sh                     # builds/winmm.dll + tests + helper tools
mod/run_tests.sh                 # automated tests (no game window needed)
mod/deploy_test.sh install       # copy builds/winmm.dll -> game/working/winmm.dll
tools/scripts/run_test.sh        # play (test prefix, Wine virtual desktop)
mod/deploy_test.sh remove        # delete game/working/winmm.dll and cec_mod*.log
mod/deploy_test.sh status
```

| Topic | Details |
|---|---|
| Overrides | **None** in the test prefix. If a Proton build ever prefers its builtin winmm, the documented fallback is `WINEDLLOVERRIDES="winmm=n,b"` for this game only (not needed so far) |
| Switches | `CEC_DISABLE=1`: forwarding only. `CEC_WHEEL=0`: monitor/log only |
| Log | `game/working/cec_mod.log` (previous run: `cec_mod.prev.log`). Example lines below |

Example log:
```
exe sha256=349fab97…0dd7 (12 ms) -> SUPPORTED
static check ok: item table and RTTI vtables match
game window 00010086 found (orig wndproc 0063D890); subclassed, wheel prototype ON
state phase=mission/ally mode=0x0 token=COMANDO state=2 sel=- armed=- action=- uflags=0x0 …
slots[9] (type/DISPONIBLE): PISTOLA/1 CUCHILLO/1 0xf/1 0x25/1 0x26/0 0x27/0 0x21/1 0x46/1 0x47/0
wheel: delta=120 notches=1 -> CUCHILLO: SEND (state=2 sel=- armed=- pending=-)
wheel: confirmed CUCHILLO selected after 50 ms
wheel: delta=120 notches=1 -> CUCHILLO: skip:already-selected (state=3 sel=CUCHILLO …)
```

## 6. Known limitations (Stage 2)
- **Gap after G while armed:** when the knife is *armed* and the pistol then selected (panel state 5), wheel-up is skipped. *Correction (Stage 3):* the original `X` does **not** re-arm the knife there either (it is a no-op); only right-click returns to the armed knife. See `research/reverse_engineering/F_runtime_validation.md` §F.7.
- **Unknown game behaviour, avoided:** whether `X` while the knife is armed interrupts the walk. The prototype never sends in that case.
- **Modifiers and focus:** the wheel does nothing while a modifier or mouse button is held, or while the game is not the foreground window.
- **Fixed directions:** wheel up = knife, wheel down = pistol. This is not the final cycling; wrap-around comes in Stage 3.
- **Supported scope:** GOG exe only; Green Beret only; tested under wine-staging 11.22 only (not Windows, not GE-Proton/Heroic yet).
- **Log location:** the log is written next to the game. The game directory must be writable (it is for GOG/Heroic installs).
- **In-flight heuristic:** a stale state read can confirm a key early. This is harmless: the queue always ends with the last posted key, which is what is observed (see testing doc).
- **Wine ddraw subclass:** ddraw also subclasses the window. Re-attachment is only attempted when the procedure is reset to the game's own, to avoid double subclassing.
