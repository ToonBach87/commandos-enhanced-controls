# Investigation A: mouse and keyboard input

Exe SHA-256 `349fab97…0dd7`. Static analysis, 2026-12-16. Conventions: see [README.md](README.md).

## Summary
| Question | Answer | Confidence |
|---|---|---|
| Input mechanism | Win32 window messages (`PeekMessageA`/`DispatchMessageA`) plus `GetKeyState` polling for a fixed set of held keys. **No DirectInput, no `GetAsyncKeyState`, no raw input** | Confirmed |
| Mouse coordinates | Taken from `lParam` of WM_MOUSE* messages (client coordinates) and stored in the internal event | Confirmed |
| Click processing | WM_xBUTTONxxx → internal event code → event queue → per-frame pump → message bus → UI/world handlers | Confirmed |
| **Mouse wheel** | **Not handled.** WM_MOUSEWHEEL (0x20A) falls through to `DefWindowProcA`. No 0x20A immediates anywhere in `.text` | Confirmed |
| Keyboard shortcuts | WM_KEYDOWN/KEYUP/CHAR/SYSKEYUP → internal events 0x3d/0x3c/0x3e/0x3b with a translated character. Then: (1) global hot-key table, (2) knapsack item hot keys (Investigation C) | Confirmed |
| UI vs battlefield | Interface widgets (`ClassBoton*`) get raw mouse events. The world view converts mouse events into "virtual" messages carrying a pick result (`MSG_MOUSEMOVEVIRTUAL`, `MSG_BOTON1VIRTUAL`, …) handled by `ClassEngineJuego` | Strongly supported |

## A.1 Window procedure chain (Confirmed)
- **Engine window:**
  - `FUN_0063f110` registers the window class via `RegisterClassExA` (struct at `this+0x308`).
  - `FUN_0063d7f0` creates it (`CreateWindowExA`, style 0xCF0000).
  - The window proc at **0x63d890** (not a Ghidra function) does `obj = GetWindowLongA(hwnd, 0)` and then `obj->vtbl[+0xC](msg, wParam, lParam)`.
  - The object is a **`ClassDxWin`**: vftable 0x6fd4a8 (4 slots), and slot 3 = **0x6418e0** (*analyst: ClassDxWin::OnWindowMessage*).
  - `ClassWin32` (vftable 0x6fcb40) is the base class. Its slot 3 = 0x63d8e0, which ends in `DefWindowProcA`.
- A second class, `COMWINWIN`, is registered at `0x5f6b30` with proc `0x5f66f0` (via ILT 0x40a899), which uses `vtbl[+0x10]`.
  - *Hypothesis:* this is the developer/editor window (the exe still contains about 50 editor dialogs). Not on the gameplay path.
- Message loop:
  - `FUN_0063d750`: `PeekMessageA(hwnd) → TranslateMessage → DispatchMessageA` until empty. It returns 1 on WM_QUIT (0x12).
  - Callers: `0x641830`.

### 0x6418e0 message switch (Confirmed, from disassembly and decompiler)
| Message | Handling |
|---|---|
| 0x100 WM_KEYDOWN, 0x101 WM_KEYUP, 0x102 WM_CHAR, 0x105 WM_SYSKEYUP | `FUN_0063e8f0` (*analyst: TranslateKeyMessage*) |
| 0x200–0x206 (MOUSEMOVE, L/R down/up/dblclk) | sets `this+0x3c8=1`, then `FUN_00640530` (*analyst: TranslateMouseMessage*), then `DefWindowProc` path |
| 0x20 WM_SETCURSOR | `SetCursor(NULL)` when the game draws its own cursor (`this+0x3cc`) |
| 0x10 WM_CLOSE | posts internal event 0x40 (MSG_PROGRAMCLOSE) |
| **0x207+ (incl. 0x20A WM_MOUSEWHEEL, 0x207–0x209 middle button)** | **default → `FUN_0063d8e0` → `DefWindowProcA`. Not handled** |

## A.2 Translation into internal events (Confirmed)
`FUN_00640530` maps mouse messages, then calls `FUN_006404a0` (button-capture bookkeeping) and **`FUN_0062c410(code, x, y)`**:

| WM_ | internal code | message name (table 0x76be68) |
|---|---|---|
| 0x200 MOUSEMOVE | 0x2a | MSG_MOUSEMOVE |
| 0x201 LBUTTONDOWN | 0x24 | MSG_BOTON1 |
| 0x202 LBUTTONUP | 0x26 | MSG_BOTON1RELEASE |
| 0x203 LBUTTONDBLCLK | 0x2b | MSG_BOTON1DBLCLK |
| 0x204 RBUTTONDOWN | 0x25 | MSG_BOTON2 |
| 0x205 RBUTTONUP | 0x27 | MSG_BOTON2RELEASE |
| 0x206 RBUTTONDBLCLK | 0x2c | MSG_BOTON2DBLCLK |

`x = LOWORD(lParam)`, `y = HIWORD(lParam)` (client coordinates).

`FUN_0063e8f0` maps keys:

| WM_ | internal code | name |
|---|---|---|
| WM_KEYDOWN | 0x3d | MSG_KEYDOWN (repeated `repeat-count` times) |
| WM_KEYUP | 0x3c | MSG_KEYUP |
| WM_CHAR | 0x3e | MSG_CHAR |
| WM_SYSKEYUP | 0x3b | MSG_SYSKEYUP |

- The key value is translated by `FUN_0063da40`: first an override table at `0x772fe0` (`{vk, code}` pairs; static data, Confirmed): ESC→−1 (0xFF), F1…F12 → −2…−13 (0xFE…0xF3), ScrollLock (0x91) → −15, VK 0xDC → `~`. Otherwise `MapVirtualKeyA(vk, 2)`, i.e. the character. So letters arrive as `'A'..'Z'`.

`FUN_0062c410` (*analyst: PostInputEvent*):
- If input is enabled (`DAT_007b72dc`), it calls `FUN_0062c140`. This appends `{code, a, b}` to a 100-entry ring buffer in the input object.
- Mode `+0x74c == 2` additionally records `{time, code, a, b}` into a list. *Strongly supported:* this is the demo/replay recorder.
- `FUN_0062ba60` reads the ring buffer back. In mode 4 it **replays** recorded events and calls `SetCursorPos` for mouse events.
- *Strongly supported:* this is a built-in input record/playback facility, which proves the event layer is a clean abstraction.

## A.3 Per-frame pump and held-key polling (Confirmed)
`FUN_0062bba0` (*analyst: PumpInput*):
- Called from about 22 game-loop/menu functions, e.g. `0x5939a0…0x594330`, `0x490990`, `0x4937f0`.
- Calls **`GetKeyState`** for a fixed list and sets/clears an internal held-key bit (`FUN_00646e70` / `FUN_00646eb0`):

  | Keys | VK codes |
  |---|---|
  | Arrows | VK 0x25–0x28 |
  | Ctrl / Shift / Alt | 0x11, 0x10, 0x12 (each twice) |
  | Space | 0x20 |
  | **Numpad + − \*** | 0x6B, 0x6D, 0x6A |
  | Home / End | 0x24, 0x23 |

- Then drains the event queue and forwards each event through `MessageBus::Send (FUN_00616480)`. The target is the focused/captured window id. Key events also carry modifier bits computed from an internal state byte (`*DAT_007b72e0`).
- **Consequence (Strongly supported):** zoom (numpad +/−) and scrolling are *level-polled* once per pump call, not edge-triggered. This explains the community observation that synthetic taps shorter than about 40 ms (one logic frame at about 20–25 fps) are missed. It applies only to the polled keys above. Letter hot keys are delivered as queued events and are not lost.

## A.4 Keyboard shortcut processing (Confirmed)
`ClassVentanaEngine` handler `FUN_00602320` (vtable 0x6fb01c slot 0) receives MSG_KEYUP/KEYDOWN/SYSKEYUP/CHAR and calls `FUN_00600a90` (*analyst: HandleGlobalHotkeys*):
1. It scans the **global hot-key table at 0x772438**. Rows are 0x18 bytes: `{devOnly, modifiers, key, descr*, handler, arg}`. The full dump is in `analysis/dumps/keytable.txt`. Developer descriptions (Spanish) include:
   - `P` = "Pausa";
   - `0`–`9` = "Seleccion Comandos" (handler `0x601530`, arg = number);
   - Ctrl+B "Briefing", Ctrl+S "Salvar la partida", Ctrl+L "Cargar la partida";
   - Shift+S/D/A mouse "Sensibilidad";
   - F-keys "Formato Escritorio", ESC "Ir Al Menu".
   - Rows with `devOnly=1` ("Teletransportacion", "Invencibilidad de los comandos", "TRACE USUARIO", …) only fire when `this+0x9bc` is set. That flag is set by `FUN_005bfdc0` on key-up. *Hypothesis:* it is the cheat-code detector (cf. the community's "1982GONZO").
2. If nothing matched and the key is an **unmodified letter A–Z** on MSG_KEYDOWN, it calls `FUN_005ebd60(0x3c, key)` → knapsack/item hot keys (Investigation C).

## A.5 UI vs battlefield (Strongly supported)
- Interface buttons (`ClassBoton` handler `0x631400`) consume raw MSG_BOTON1/RELEASE/MOUSEMOVE events delivered to them. Captured button = `DAT_007d1104`.
- The world view produces **virtual** messages with a pick result:
  - `ClassEngineJuego` handler `0x594d10` (vtable 0x6f3828 slot 0) handles `MSG_MOUSEMOVEVIRTUAL`, `MSG_MOUSEMOVEVIRTUALSELECCION`, `MSG_BOTON1VIRTUAL`, `MSG_BOTON2VIRTUAL`, `MSG_BOTON1DBLCLKVIRTUAL`, `MSG_SELECCIONAALIADO`, …
  - It forwards them to the interface controller (`engine+0x1428`): hover → `0x5e5470`, left click → `0x593f20 → 0x5eb880`.
- Unknown: the exact function that converts screen→world and produces the pick struct (see D).

## Implications for the mod
- A wheel handler must be **added**, because the game has none. It can run before the original window procedure (`ClassDxWin` slot 3, or the window proc via `SetWindowLongPtr` subclassing) and swallow WM_MOUSEWHEEL. Nothing in the game would conflict.
- Injecting a letter key via `PostMessage(WM_KEYDOWN/WM_KEYUP)` or via `PostInputEvent(0x3d,'X',0)` reproduces the exact user path for item hot keys.

## Unknowns / validation
- **Runtime confirmation** of the chain. Validation: a debugger breakpoint (winedbg/gdb) on `0x62c410` while pressing X, or the Stage 2 PoC log.
- Whether `PumpInput` runs once per logic frame or more often. Validation: count calls per second at runtime.
