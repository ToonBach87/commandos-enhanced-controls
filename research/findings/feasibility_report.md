# Stage 0–1 feasibility report: Commandos Enhanced Controls

Date: 2026-12-16. Target: GOG *Commandos: Behind Enemy Lines*, `comandos.exe` SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`.

All Stage 1 work was **read-only static analysis**: no executable was modified, nothing was injected, and no game state was written. Detailed evidence is in `research/reverse_engineering/` (A–E plus an index with every address). Names written *analyst: …* are ours. `Class*`, `MSG*`, `CUR_*`, `IT_*` names are the developers' own strings from the binary or data. Decompiler output is not source code.

---

## 1. Development environment status
- Nobara Linux 44 (kernel 7.3.4, x86_64, 16 CPUs, 31 GiB RAM), btrfs `/home`.
- wine-staging 11.22 (new WoW64) plus the GE-Proton builds already used by Heroic.
- Missing for Stage 2: a 32-bit Windows C compiler (`mingw32-gcc`, needs sudo) and full `gdb` (optional).
- Details: `docs/environment.md`.

## 2. Installed tools and versions (project-local, `tools/vendor/`, all checksum-verified)
- Ghidra 12.2.
- Temurin JDK 25.0.5.1+2.
- Node 26.15.0 LTS (GPG-verified).
- REA (`rea-agents`) 7.1.0, MCP server `rea` registered at user scope.
- Python venv: pefile, capstone, pypdf.
- New Stage 1 helpers:
  - `tools/ghidra_scripts/` `DecompileAll.java`, `DumpIndex.java`, `CallGraph.java`;
  - `tools/scripts/` `re.py`, `disasm.py`, `dwords.py`, `ptrs.py`, `vtfind.py`, `itemtable.py`.
- See `docs/toolchain.md`.

## 3. Verified Ghidra and REA functionality
| Check | Result |
|---|---|
| Ghidra headless + native decompiler | ✅ `comandos.exe` fully analysed in 81 s; all 16,494 functions decompiled in about 100 s (1 failure) |
| REA recognises the Ghidra provider | ✅ `rea doctor`: healthy |
| **Claude Code can call REA MCP tools** | ✅ verified after the restart: `binary_session`, `open_binary`, `list_procedures`, `procedure_pseudo_code`, `procedure_assembly`, `xrefs`, `procedure_callers` |
| REA on a locally compiled test binary | ✅ `rea_probe`: correct decompilation of `cycle_action`; xrefs to `set_action` include the call from `main` at 0x4004ec |
| REA on the real PE | ✅ `open_binary comandos.exe`; `RegisterClassA` caller 0x5f6b30; WndProc decompiled |

## 4. Community research findings (summary of `research/community/community_research.md`)
- No public reverse-engineering addresses or control mods exist for BEL.
- Useful leads:
  - the stevenh resolution patcher;
  - zoom-key byte patterns;
  - the AutoHotkey observation that keys must be held about 40 ms (now explained, see A.3);
  - the Commandos 2 ModernPatch (MIT) as a `ddraw.dll` proxy template;
  - Kaitai/WargameLib for data formats.
- Knock-out is a BCD feature, not BEL. You decided Knife is the Green Beret's default against living enemies.

## 5. Identified game executable and checksum
- `comandos.exe`, 3,715,072 bytes, SHA-256 `349fab97…0dd7`.
- PE32 i386, VS2005 rebuild (2009-09-03), base 0x400000, **no relocations**, unpacked, no DRM.
- 591 RTTI classes; PDB path `c:\WARGAME\COMANDO\FUENTES\Comandos\Final\Comando.pdb`.
- The baseline and working copies match the install (246 files, SHA-256).
- **You validated gameplay** in the project test prefix: menu, missions, selection, X selects the knife, knife cursor, attacks, movement, inventory, normal exit.
- A Wine crash dialog seen during that run comes from a 64-bit Wine helper process, not the game. It is non-blocking (`game_baseline.md`).

## 6. Confirmed reverse-engineering discoveries (highlights)
| # | Discovery | Confidence | Doc |
|---|---|---|---|
| 1 | Input = Win32 messages into `ClassDxWin` (0x6418e0) → internal event queue (`PostInputEvent` 0x62c410) → per-frame pump 0x62bba0 → **message bus** `Send(from,to,msg,a,b)` 0x616480. Arrows, modifiers, space and numpad ± are additionally polled with `GetKeyState` | Confirmed | A |
| 2 | **The mouse wheel is not handled at all** (falls to `DefWindowProcA`) | Confirmed | A |
| 3 | 580 developer-named messages in a static table (`MSGW_COMMAND`=0x47, `MSGA_ACTUASOBREELEMENTO`=0x107, …) | Confirmed | index |
| 4 | Global hot-key table 0x772438 with developer descriptions (keys 0–9 select commandos via `MSG_SELECCIONAALIADO`; dev-only teleport/invincibility rows) | Confirmed | A, B |
| 5 | Static knapsack item table 0x771868: hot key, token, type id (knife `X`/0x07, pistol `G`/0x01, trap `J`/0x05, decoy `Q`/0x25, …) | Confirmed | B, C |
| 6 | **Item hot key and knapsack click both post `MSGW_COMMAND(0x47, 0x50000\|itemType)`**; from there one code path selects the item | Confirmed (static) + gameplay-confirmed for X | C |
| 7 | Item selection = `ClassSubInterfaceAliado` panel state machine. Panel state at +0xdb4: 2 none, 3 selected, 4 armed, 5 re-selecting. Selected slot +0xdc0 | Strongly supported | C |
| 8 | Selection sets the commando's cursor set (`ClassBichoAliado+0x328..0x334`); the next world click arms the action (`unit+0x33c` = action object found by type id) and forwards the click to it | Strongly supported | C, E |
| 9 | Action type ids are constants in static initialisers (AuGoto 0x23, AuAcuchillar 0x25, AuDisparar 0x28, AuManejacepo 0x34, …) | Confirmed | B |
| 10 | Hover: every mouse move delivers a pick result (element pointer or ground point) to the panel's `OnHover` (slot 17, 0x5e0f10), which asks the selected action whether the target is valid and chooses OK/NR cursors | Confirmed (chain), Strongly supported (semantics) | D |
| 11 | Move-then-act is native for Goto-derived actions (knife, pliers, injection, first aid, use, pick up, climb, …), including run on double-click | Confirmed (knife) / Confirmed (class derivation) | E |
| 12 | Trap, time bomb and decoy are **in-place** actions (drop at the commando's feet), so move-and-place needs mod-side sequencing (Goto, then item) | Strongly supported (+ manual) | E |
| 13 | Cancel: right-click deselects (state 3→2) or cancels an interruptible armed action. Switching items disarms the previous one first | Strongly supported | C, E |

## 7. Important unknowns
1. **Runtime confirmation** that a key or command *injected by our code* behaves like a real key press. This is the purpose of the PoC.
2. Runtime addresses of the singletons: engine object (candidate `DAT_007812b8`), interface controller (`engine+0x1428`), bus (`DAT_007b72d8`). All are in zero-initialised `.data`, so they must be read at runtime.
3. **Enemy / dead / object classification** of the hovered element (needed for "Knife on living enemy, Move on terrain"). Element kind (`vtbl[+8]`) and `ClassBicho` state/side fields are not mapped yet.
4. Screen→world picking function (we can consume its result, so this is not blocking).
5. Arrival/idle detection for a Goto (needed for move-and-place sequencing).
6. Where per-item `ACCION`/`LCURSOR*` defaults are defined. Not needed if we drive selection by item type.
7. Behaviour while paused, in vehicles, during cut-scenes, and in multiplayer (commands are serialised there).

## 8. Is the enhanced control scheme technically feasible?
| Feature | Feasibility | Basis |
|---|---|---|
| Wheel cycles actions, never executes | **Feasible, high confidence.** The wheel is unused by the game; cycling = sending the original item-selection command (hot key / `MSGW_COMMAND`) for the next item in the list. Selection never executes. Execution still needs the left click through the original path | C.1–C.3, A.1 |
| Left click executes via original mechanics | **Already the case:** the mod does not touch the click path | E.1 |
| Knife ↔ Pistol for the Green Beret on enemies | **Feasible:** `X`/`G` items (types 0x07/0x01) exist for the Green Beret (mission data) | B.4, C.5 |
| Move as default on terrain | **Feasible:** "no item selected" (state 2) is the original move mode. Deselect via the original right-click/deselect path | C.4, E.2 |
| Context-sensitive default on hover | **Feasible in principle, medium confidence.** The hover hook point and pick result exist; an enemy-vs-terrain classifier must still be built (unknown 3) | D |
| Move-and-perform for weapons/tools | **Already native** for Goto-derived actions | E.3 |
| Move-and-place (trap/bomb/decoy) with cancellation | **Feasible, medium confidence.** Sequence the original Goto, then the original item press, and discard on any new command. Needs arrival detection (unknown 5) | E.4 |
| Original inventory UI and hot keys keep working | **Yes by construction:** we reuse, not replace, those paths | C |

**Conclusion: the enhanced controls are technically feasible without modifying game data, missions or balance.** Action selection (the critical risk) is answered positively. The remaining risk is concentrated in hover classification and move-and-place sequencing, which are later stages.

## 9. Recommended implementation architecture (evidence-based, for your review)
**Hybrid: an in-process proxy DLL that is hash-gated to this exe and drives the game only through its own input/command paths.**
- **Loader:** a proxy `ddraw.dll` or `winmm.dll` placed next to `comandos.exe`. Each imports exactly one function (`DirectDrawCreate` / `timeGetTime`), so forwarding is trivial.
  - `winmm.dll` avoids clashing with ddraw wrappers (cnc-ddraw, DDrawCompat, dgVoodoo) that users may already use. Wine needs `WINEDLLOVERRIDES=winmm=n,b`; Windows loads it from the app directory.
  - The final choice of `winmm` vs `ddraw` is part of the PoC.
- **Gate:** on load, SHA-256 the exe (or check size/timestamp plus a few code bytes). On any mismatch, do nothing and stay transparent. Addresses live in one table per supported exe.
- **Input:** subclass the game window (`SetWindowLongPtrA(GWLP_WNDPROC)` on the `ClassDxWin` HWND) to receive `WM_MOUSEWHEEL`, which the game ignores. No game code bytes are patched for this.
- **Action selection:** post the item's original hot key (`WM_KEYDOWN`/`WM_KEYUP` to the game window). Fallback: send `MSGW_COMMAND(0x50000|itemType)` through the game's message bus **from the game thread**.
- **Context (later stages):** read-only observation of the panel/unit state (`+0xdb4`, `+0xdc0`, `unit+0x33c`) and, for hover, a small hook or a per-frame read of the pick result.
- **Move-and-place (later):** a mod-side state machine that issues the original Goto click, waits for arrival, then presses the item; any new user command clears it.

Why not the alternatives (full comparison in `docs/architecture_options.md`):
- External remapping cannot see context or state. AutoHotkey-style wheel→key is useful only as a throwaway experiment.
- A companion process has cross-process races and is awkward under Wine.
- Exe patching means distributing changes to a proprietary file.
- A separate injector adds a launcher.

## 10. Proposed first proof-of-concept experiment (not implemented)
**Goal (brief):** select an existing Green Beret action programmatically without clicking the inventory.

**PoC-0 (zero-code baseline, optional, 5 minutes, no build tools):** with the game running in the test prefix, send the key from outside, e.g. `xdotool` to the Wine virtual-desktop window (X11/XWayland) or a 10-line `PostMessage` helper. Select the Green Beret and confirm the knife cursor appears. This isolates "is an injected X equivalent to a pressed X".

**PoC-1 (the real one, needs `mingw32-gcc`):**
1. Build `winmm.dll` (32-bit) that forwards `timeGetTime` to the system winmm. On attach it checks the exe SHA-256 and logs to `logs/cec_poc.log`.
2. Find the game window (`FindWindow` for the engine window class or the process's top-level window). Subclass it and log every `WM_MOUSEWHEEL`; no game memory access.
3. On wheel-up post `'X'`; on wheel-down post `'G'` (`WM_KEYDOWN` + `WM_KEYUP`, 50 ms apart as a precaution). Swallow the wheel message.
4. Read-only probe, a stretch goal: after posting, read `InterfaceCtl+0x380 → +0xdc0 → +0x20` (selected slot item type) and log it. This verifies the state model in C.3 without writing anything.
5. Test in `prefixes/cec-test` with `WINEDLLOVERRIDES=winmm=n,b`, on the working copy only.

**Success criteria:**
- The wheel switches the knife ↔ pistol cursor for the Green Beret.
- The wheel never triggers an attack or move.
- Clicking afterwards behaves exactly as after pressing X/G.
- Original hot keys and knapsack clicks still work.
- Removing the DLL restores the original game.

## 11. Risks and limitations
- **Version lock:** addresses apply only to this exe (GOG 1.1). Other builds (Steam, CD, BCD) need their own tables. The hash gate makes mismatches inert, not broken.
- **Thread safety:** calling internal functions or the bus from a non-game thread could corrupt state. The recommended approach posts window messages, which are processed on the game thread; direct calls must happen inside the game loop.
- **Hot-key toggling:** re-sending the item that is already selected takes the "same item" branch (cancel/toggle). The mod must read the current selection or track it carefully.
- **Classification gap:** "Knife on a living enemy" needs enemy/alive detection that is not yet mapped (unknown 3).
- **Wine specifics:** DLL override configuration; Wayland input tooling for external tests; the unrelated 64-bit helper crash dialog.
- **Multiplayer:** commands are serialised in network games. Hot-key injection stays compatible; direct calls would not. Multiplayer is out of scope for testing.
- **Static-only evidence:** most items are *Strongly supported*, not runtime-confirmed. The PoC and later debugger sessions must confirm the state fields before any state is read in production code.

## 12. Files created or modified
**Stage 1 (this session):**
- `research/reverse_engineering/README.md`, `A_input.md`, `B_selection.md`, `C_action_selection.md`, `D_target_detection.md`, `E_execution_movement.md`
- `research/findings/feasibility_report.md` (this file)
- `tools/ghidra_scripts/DecompileAll.java`, `DumpIndex.java`, `CallGraph.java`
- `tools/scripts/re.py`, `disasm.py`, `dwords.py`, `ptrs.py`, `vtfind.py`, `itemtable.py`
- Updated:
  - `docs/toolchain.md` (MCP verification rows: PASS; new helpers);
  - `docs/architecture_options.md` (evidence-based comparison);
  - `docs/controls_design.md` §4 (your decisions);
  - `docs/decisions.md` (D11–D15);
  - `research/findings/game_baseline.md` (gameplay validation, crash note);
  - `docs/roadmap.md`, `docs/handover.md`, `README.md`, `CLAUDE.md`.
- Git-ignored local outputs: `analysis/dumps/` (`all.c` full decompilation, `index.txt`, `calls.txt`, `messages.txt`, `keytable.txt`, `action_registry.txt`), `analysis/rea_checkpoints/…`, logs.

**Stage 0:** see `docs/handover.md` (environment, toolchain, baseline, community research, `.gitignore`, project docs). Outside the project: `~/.claude.json` (`mcpServers.rea`, backup kept) and `~/.claude/skills/reverse-engineer-anything/`.

No git commits. The executable, the Heroic install, the Heroic prefix and the baseline copy are untouched.

## 13. Actions required from you
1. **Review this report** and decide whether to proceed to Stage 2 (PoC-0 and/or PoC-1 as above).
2. **For PoC-1 (needs your approval, sudo):** `sudo dnf install mingw32-gcc mingw32-gcc-c++`. Optional: `sudo dnf install gdb` for runtime validation of the state fields.
3. **Loader choice preference:** `winmm.dll` (recommended, coexists with ddraw wrappers) or `ddraw.dll`.
4. Optional: whether to investigate the Wine crash dialog further (one run with `CEC_WINEDEBUG=+seh,+process`). It is non-blocking.
5. Remaining small design questions (`docs/controls_design.md` §4):
   - wrap-around for longer lists;
   - whether a modifier key restores original behaviour.
