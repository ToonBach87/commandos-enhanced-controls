# Reverse-engineering notes: index and conventions

Applies to: **`comandos.exe` SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`** (GOG v1.1, 3,715,072 bytes).

Address conventions:
- PE32, ImageBase 0x400000, **no relocations**, so VA = 0x400000 + RVA.
- For `.text`/`.rdata`, file offset = RVA.
- `.data` is file-backed only up to VA 0x777000. Everything above that (e.g. 0x7AF978, 0x7B72D8, 0x7812B8) is zero-initialised and filled at runtime.

Analysis date: 2026-12-16. Method: static only (Ghidra 12.2 headless + REA 7.1.0 MCP + capstone). The game was not run under a debugger in Stage 1.

## Documents
| File | Investigation |
|---|---|
| [A_input.md](A_input.md) | A: mouse and keyboard input |
| [B_selection.md](B_selection.md) | B: commando selection, abilities, inventory representation |
| [C_action_selection.md](C_action_selection.md) | **C: inventory action selection (key question)** |
| [D_target_detection.md](D_target_detection.md) | D: object under the cursor, validity, cursor feedback |
| [E_execution_movement.md](E_execution_movement.md) | E: execution, movement, cancellation, move-then-act |
| [F_runtime_validation.md](F_runtime_validation.md) | **Stage 2/3 runtime validation** of the A–E model (read-only): engine mode field, gameplay gate, object lifetimes; **F.7 armed-action investigation** (selected vs armed vs active, X/G comparison, input timing); F.8–F.10 Stage 3.1–4.1; **F.11 Stage 4.2 experiments** |
| [G_frame_selection_cursor.md](G_frame_selection_cursor.md) | **G (Stage 4.2): frame order, click path, selection functions, cursor, picks, visibility lists, walkability; G.9 (Stage 4.3): network branch, `+0xF84` highlight, Move over an armed weapon** |
| `../findings/feasibility_report.md` | Summary, feasibility, architecture, first PoC |

## Naming rules used in these notes
- **`ClassXxx`** names come from MSVC RTTI type descriptors inside the binary. They are the original developers' class names (Spanish).
- **`MSG_*` / `MSGA_*` / `MSGW_*` / `CUR_*` / `IT_*`** are strings inside the binary or game data. They are also the developers' names.
- Names written as *`analyst: Something`* are **analyst-assigned** (invented by us during analysis). They do not exist in the binary.
- Ghidra auto-names such as `FUN_005e16e0` are the tool's placeholders.
- Pseudocode excerpts are Ghidra decompiler output, **not original source code**.

Confidence labels:

| Label | Meaning |
|---|---|
| **Confirmed** | Read directly from instructions/data; unambiguous |
| **Strongly supported** | Consistent static evidence, not yet runtime-verified |
| **Hypothesis** | Plausible, limited evidence |
| **Unknown** | Not established |

## Important structural facts (apply to all notes)
- **Incremental-link thunks (Confirmed):** almost every game function is reached through a 5-byte `jmp rel32` stub in 0x401000–0x40F000 (ILT). Examples:
  - `0x40a899 → 0x5f66f0`;
  - vtables hold ILT stub addresses, not function bodies.
  - The engine library code at ~0x62xxxx–0x64xxxx is called directly (no ILT).
  - Our `tools/ghidra_scripts/CallGraph.java` resolves callers through these stubs.
- **Message bus (Confirmed):**
  - Global object pointer `DAT_007b72d8`.
  - `FUN_00616480` (thiscall) has the shape `Send(from, to, msg, a, b)`: it looks up the receiver object by index `to` and calls its **vtable slot 0** handler `(from, to, msg, a, b)`.
  - Almost all UI and game communication uses this bus.
- **Message names (Confirmed):**
  - A static table at `0x76be68` holds 580 `{int id, char* name}` pairs (`MSG_*`, `MSGA_*`, `MSGO_*`, `MSGW_*`).
  - `FUN_005b3c60(name)` returns the id.
  - The full list is dumped to `analysis/dumps/messages.txt` (git-ignored).
  - Ids used below:

    | Id | Name |
    |---|---|
    | 0x24 | MSG_BOTON1 |
    | 0x25 | MSG_BOTON2 |
    | 0x26 | MSG_BOTON1RELEASE |
    | 0x27 | MSG_BOTON2RELEASE |
    | 0x2a | MSG_MOUSEMOVE |
    | 0x2b | MSG_BOTON1DBLCLK |
    | 0x2c | MSG_BOTON2DBLCLK |
    | 0x2d | MSG_BOTON1VIRTUAL |
    | 0x2e | MSG_BOTON2VIRTUAL |
    | 0x3b | MSG_SYSKEYUP |
    | 0x3c | MSG_KEYUP |
    | 0x3d | MSG_KEYDOWN |
    | 0x3e | MSG_CHAR |
    | 0x41 | MSGW_SHORTCUT |
    | 0x47 | MSGW_COMMAND |
    | 0x51 | MSG_SELECCIONAALIADO |
    | 0x106 | MSGA_ACTUASOBREPUNTO |
    | 0x107 | MSGA_ACTUASOBREELEMENTO |
    | 0x108 | MSGA_ACTUASOBREPUNTODBLCLK |
    | 0x109 | MSGA_ACTUASOBREELEMENTODBLCLK |
    | 0x164 | MSGA_ACTUAITEMMOCHILA |

## Address index (most important items)
| VA | Ghidra name / RTTI | Analyst-assigned meaning | Confidence | Doc |
|---|---|---|---|---|
| 0x63d890 | (window proc, not a Ghidra function) | *analyst: EngineWndProc*, forwards to `this->vtbl[3]` | Confirmed | A |
| 0x6418e0 | `ClassDxWin` vtable slot 3 | *analyst: ClassDxWin::OnWindowMessage* | Confirmed | A |
| 0x640530 | FUN_00640530 | *analyst: TranslateMouseMessage* (WM_ → internal event) | Confirmed | A |
| 0x63e8f0 | FUN_0063e8f0 | *analyst: TranslateKeyMessage* | Confirmed | A |
| 0x62c410 | FUN_0062c410 | *analyst: PostInputEvent(code, a, b)* | Confirmed | A |
| 0x62bba0 | FUN_0062bba0 | *analyst: PumpInput*: GetKeyState polling + event dispatch | Confirmed | A |
| 0x616480 | FUN_00616480 | *analyst: MessageBus::Send* | Confirmed | all |
| 0x602320 | `ClassVentanaEngine` vtable slot 0 | handles MSG_KEY*, MSGW_COMMAND | Confirmed | A, C |
| 0x600a90 | FUN_00600a90 | *analyst: HandleGlobalHotkeys* (table 0x772438) | Confirmed | A, B |
| 0x772438 | data | global hot-key table (0x18-byte rows) | Confirmed | A, B |
| 0x771868 | data | knapsack item table (0x28-byte rows: hot key, name, token, type, …) | Confirmed | C |
| 0x5ebd60 | FUN_005ebd60 | *analyst: InterfaceCtl::OnLetterKey* | Confirmed | C |
| 0x605a00 | FUN_00605a00 | *analyst: MenuUsar::DispatchHotkey* (≤ 40 buttons) | Confirmed | C |
| 0x564ed0 | FUN_00564ed0 | *analyst: Button::OnHotkey*, compares `+0x128` and posts MSGW_COMMAND | Confirmed | C |
| 0x631400 | `ClassBoton` vtable slot 0 | button click → MSGW_COMMAND | Confirmed | C |
| 0x5eb370 | FUN_005eb370 | *analyst: InterfaceCtl::OnCommand(code, id, flag)* | Confirmed | C |
| 0x5e6d40 | FUN_005e6d40 | *analyst: InterfaceCtl::ForwardCommand* (network-aware) | Confirmed | C |
| 0x5e0520 | `ClassSubInterfaceAliado` slot 4 | *analyst: OnCommand* | Confirmed | C |
| 0x5e16e0 | `ClassSubInterfaceAliado` slot 23 | *analyst: OnItemPressed(itemType)* | Confirmed | C |
| 0x5dfeb0 | FUN_005dfeb0 | *analyst: SelectItemSlot(itemType)* | Confirmed | C |
| 0x5dfde0 | FUN_005dfde0 | *analyst: DeselectItemSlot* | Strongly supported | C |
| 0x5de2b0 | FUN_005de2b0 | *analyst: ArmSelectedAction* | Strongly supported | C, E |
| 0x5de440 | FUN_005de440 | *analyst: ArmDefaultGoto* (action id 0x23) | Strongly supported | E |
| 0x55ee70 | FUN_0055ee70 | *analyst: ClassBichoAliado::SetUserCursorSet(cur, alt, nr, altNr)* | Confirmed | C, D |
| 0x55ff90 | FUN_0055ff90 | *analyst: ClassBichoAliado::FindAction(typeId)* | Confirmed | C |
| 0x560090 | FUN_00560090 | *analyst: ClassBichoAliado::SetActiveUserAction(typeId)* | Confirmed | C |
| 0x5e0570 | `ClassSubInterfaceAliado` slot 9 | *analyst: OnWorldMessage* (act-on / right-click) | Confirmed | C, E |
| 0x5e0f10 | `ClassSubInterfaceAliado` slot 17 | *analyst: OnHover(pickInfo)* | Confirmed | D |
| 0x5de170 | `ClassSubInterfaceAliado` slot 16 | *analyst: IsHoverInvalid* | Strongly supported | D |
| 0x5dff80 | `ClassSubInterfaceAliado` slot 24 | *analyst: CancelOrDeselect* | Strongly supported | E |
| 0x5eb880 | FUN_005eb880 | *analyst: InterfaceCtl::OnWorldLeftClick* | Confirmed | D, E |
| 0x5eba90 | FUN_005eba90 | *analyst: InterfaceCtl::OnWorldDoubleClick* | Strongly supported | E |
| 0x5ebc60 | FUN_005ebc60 | *analyst: InterfaceCtl::OnWorldRightClick* | Strongly supported | E |
| 0x5e5470 | FUN_005e5470 | *analyst: InterfaceCtl::OnMouseMoveWorld* | Confirmed | D |
| 0x5eb270 | FUN_005eb270 | *analyst: InterfaceCtl::ResolveCursor* | Strongly supported | D |
| 0x603ae0 | FUN_00603ae0 | *analyst: SetGameCursor(id)* | Strongly supported | D |
| 0x594d10 | `ClassEngineJuego` slot 0 | engine message handler (MOUSEMOVEVIRTUAL, BOTON1VIRTUAL, SELECCIONAALIADO) | Confirmed | A, B, D |
| 0x41f180 | `ClassAUAcuchillar` slot 4 | knife: on ACTUASOBRE* → goto then stab | Confirmed | E |
| 0x41d220 | FUN_0041d220 | `ClassAcUsuarioGoto` constructor (base of every `ClassAU*`) | Confirmed | E |
| 0x5c0b50 | FUN_005c0b50 | *analyst: CreateActionByName* (registry at 0x7af978) | Confirmed | B, E |
| 0x6cf7b0… | static initialisers | fill the action registry (name, factory, type id) | Confirmed | B |

## Reproducing the analysis
All helpers are read-only and work on git-ignored dumps:
```bash
# one-off dumps (≈2 min total) from the analysed Ghidra project
export JAVA_HOME=${JAVA_HOME:-$PWD/tools/vendor/jdk}          # a JDK 25+
GH=${GHIDRA_HOME:-tools/vendor/ghidra}/support/analyzeHeadless   # Ghidra 12.2+
$GH analysis/ghidra commandos -process comandos.exe -noanalysis -readOnly -scriptPath tools/ghidra_scripts \
    -postScript DecompileAll.java "$PWD/analysis/dumps/all.c" -postScript DumpIndex.java "$PWD/analysis/dumps/index.txt"
$GH analysis/ghidra commandos -process comandos.exe -noanalysis -readOnly -scriptPath tools/ghidra_scripts \
    -postScript CallGraph.java "$PWD/analysis/dumps/calls.txt"
# queries
PY="python3 -I"
$PY tools/scripts/re.py fn 0x5e16e0          # decompiled function
$PY tools/scripts/re.py callers 0x5dfeb0     # callers through ILT stubs
$PY tools/scripts/vtfind.py game/original/comandos.exe 0x5e0f10   # which RTTI vtable/slot
$PY tools/scripts/dwords.py game/original/comandos.exe 0x6dc40c 27 # vtable dump
$PY tools/scripts/itemtable.py game/original/comandos.exe 0x771868 60
$PY tools/scripts/disasm.py game/original/comandos.exe 0x564ed0 22
```
