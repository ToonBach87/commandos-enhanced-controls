# Implementation architecture options

Status: **decided 2026-12-16 (D17–D21): hybrid proxy `winmm.dll`, implemented as the Stage 2 prototype (`docs/stage2_proxy_dll.md`).** The comparison below is kept as the Stage 1 rationale. Runtime confirmations since then: app-directory `winmm.dll` loads without an override on wine-staging 11.22 (GE-Proton11-9's Wine needs `winmm=n,b`, D27); hot keys are reliable (since Stage 3 delivered via `CallWindowProc`, D24); the panel/unit state reads work. Evidence is in `research/reverse_engineering/` and `research/findings/feasibility_report.md`.

## Facts that constrain the choice
| Fact | Evidence | Confidence |
|---|---|---|
| GOG `comandos.exe` is unpacked, has no relocations (fixed base 0x400000), no DRM, rich RTTI | `game_baseline.md` | Confirmed |
| Only one DDRAW import (`DirectDrawCreate`) and one WINMM import (`timeGetTime`), so either is an easy proxy | `pe_info.py` | Confirmed |
| Input = Win32 messages; the **mouse wheel is ignored** by the game window procedure | A.1 | Confirmed |
| Item hot key and knapsack click produce the identical `MSGW_COMMAND(0x50000\|itemType)`; X selects the knife in practice | C.1–C.3, user test | Confirmed / gameplay-confirmed |
| Hot keys are queued events (not polled), so a posted WM_KEYDOWN/UP pair is not lost; only arrows/modifiers/space/numpad are `GetKeyState`-polled | A.3 | Strongly supported |
| Selection state is readable: interface controller `+0x380` → panel `+0xdb4` state, `+0xdc0` selected slot, `+0xdb8` unit, `unit+0x33c` active action | B, C | Strongly supported |
| Hover delivers a pick result to the panel's `OnHover` (slot 17) on every mouse move | D | Confirmed |
| Move-then-act is native for Goto-derived actions; trap/bomb/decoy are in-place | E | Confirmed / Strongly supported |
| Network games serialise commands in `0x5e6d40` | C.3 | Confirmed |

## Comparison (brief §11 criteria)
Scale: ++ very good, + good, 0 neutral, − poor, −− very poor.

| Criterion | External input remapping | Hot-key integration (as the selection mechanism) | External companion app | In-process DLL (injector) | Proxy DLL | Exe patching | **Hybrid: proxy DLL + hot keys + read-only state** |
|---|---|---|---|---|---|---|---|
| Reliability | 0 (focus, timing) | + (original path) | − (cross-process races) | + | + | + | **+** |
| Development complexity | ++ | ++ | − | − | 0 | −− (code caves) | 0 |
| Wine/Windows compatibility | − (Wayland injection is awkward) | ++ | − (`ReadProcessMemory` under Wine works but is awkward) | 0 (injector exe) | + (`WINEDLLOVERRIDES` / app-dir DLL) | + | + |
| Contextual target detection | −− (no game state) | n/a | 0 (polling memory) | ++ | ++ | + | ++ |
| Action selection | + (key only, blind) | ++ | 0 | ++ | ++ | + | ++ |
| Move-and-perform | −− | n/a | − | + | + | − | + |
| Cross-version compatibility | ++ | + (same keys in all versions) | − | − | − (hash-gated address table per build) | −− | − (same as proxy; mitigated by the gate) |
| Install / removal | + | n/a | 0 | − | ++ (one file) | − (exe modified, needs backup) | ++ |
| Public distribution (own code only) | ++ | ++ | ++ | + | ++ | −− (patching a proprietary file) | ++ |
| Regression risk | + | ++ (no new game logic) | 0 | 0 | + | − | + (game code untouched; window subclassing only) |

**External remapping** cannot answer "what is under the cursor" or "which commando is selected". Use it only as the optional zero-code PoC-0 check.

**Hot-key integration** is not an architecture by itself. It is the recommended *selection mechanism* inside the DLL, because it is the least invasive and the exact path the user already uses.

## Recommendation (for review, not yet a decision)
**Hybrid:** a 32-bit **proxy DLL** with these properties:
- **Loader:** `winmm.dll` (preferred: coexists with ddraw wrappers) or `ddraw.dll`.
- **Gate:** the exe SHA-256. On mismatch, the DLL is inert.
- **Input:** subclasses the game window for `WM_MOUSEWHEEL`.
- **Selection:** selects actions by posting the original item hot keys (fallback: `MSGW_COMMAND` via the bus on the game thread).
- **Context:** reads panel/unit state read-only.
- **Later stages:** adds a minimal hover hook for context and a mod-side sequencer for move-and-place.
- **Code patching:** no game code bytes are patched in Stage 2/3.

See D15 in `decisions.md` (proposed) and the PoC in the feasibility report §10.
