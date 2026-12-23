# Game baseline: Commandos: Behind Enemy Lines (GOG)

Established 2026-12-16. All facts below were observed directly on the files unless marked otherwise.

## Installation and copies

| Item | Value |
|---|---|
| Original install (user's, untouched) | `~/Games/Heroic/Commandos/` (Heroic Games Launcher, GOG product `1207662193`, "Commandos - Behind Enemy Lines", English) |
| Baseline copy | `game/original/`: 246 files, made with `cp -a --reflink=never` (independent data blocks on btrfs, separate inodes, link count 1, no symlinks), then made **read-only** (`chmod -R a-w`) |
| Working copy | `game/working/`: same method, writable |
| Integrity | SHA-256 of all 246 files identical across original install, baseline and working copy. Manifest: `research/findings/game_file_manifest.sha256` |
| Git | `game/original/*` and `game/working/*` are ignored (`.gitignore`, verified with `git check-ignore`) |

## Main executable

| Property | Value |
|---|---|
| File | `comandos.exe` (GOG `playTasks` path `Comandos.exe`) |
| Size | 3,715,072 bytes (matches community-reported "GOG Ammo Pack v1.1") |
| **SHA-256** | **`349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`** |
| Format | PE32, i386 (machine 0x14C), GUI subsystem (2), OS version 4.0 |
| Image base | `0x00400000`; **no relocation directory**, so the exe always loads at 0x400000. RVA = VA − 0x400000 |
| Entry point | RVA `0x256B31` (VA `0x656B31`) |
| Linker | 8.0 (Visual Studio 2005 toolchain) |
| PE timestamp | `1251985093` = 2009-09-03 13:38:13 UTC. This is a 2009 rebuild of the 1998 game, which explains the size difference from 1998 retail (~2.47 MB) |
| Debug directory | CodeView RSDS, GUID `88F9E54F-5ABA-49E8-91B1-0708454EEA67`, age 2, PDB path `c:\WARGAME\COMANDO\FUENTES\Comandos\Final\Comando.pdb` (PDB not shipped) |
| Version resource | none (no `VS_VERSIONINFO`); registry key `SOFTWARE\Pyro\Commandos\1.0` |
| Packing / protection | **None detected.** `.text` entropy 5.80 (normal code), standard MSVC import table, intact strings and RTTI. No GOG Galaxy / DRM references in the binary |

### Sections

| Name | VA | VSize | Raw offset | Raw size | Flags | Entropy |
|---|---|---|---|---|---|---|
| .text | 0x401000 | 0x2D9040 | 0x1000 | 0x2DA000 | code, RX | 5.80 |
| .rdata | 0x6DB000 | 0x74AD9 | 0x2DB000 | 0x75000 | R | 4.32 |
| .data | 0x750000 | 0x84D24 | 0x350000 | 0x27000 | RW | 2.56 |
| .idata | 0x7D5000 | 0x2464 | 0x377000 | 0x3000 | RW | 3.85 |
| .rsrc | 0x7D8000 | 0x10259 | 0x37A000 | 0x11000 | R | 3.25 |

For `.text` and `.rdata`, file offset = RVA (raw offset equals VA − image base). This does not hold for `.idata` and `.rsrc`.

### Imports (complete DLL list)

| DLL | Count | Relevant functions |
|---|---|---|
| DDRAW.dll | 1 | `DirectDrawCreate` → **graphics API: DirectDraw** (classic, pre-DX7 interface obtained via `DirectDrawCreate`) |
| WINMM.dll | 1 | `timeGetTime` |
| mss32.dll | 41 | Miles Sound System (`AIL_*`), incl. redbook (CD audio) |
| WSOCK32.dll | 18 | multiplayer TCP |
| SHLWAPI.dll | 2 | `PathFileExistsA`, `PathAppendA` |
| KERNEL32.dll | 111 | standard CRT + `LoadLibraryA`/`GetProcAddress`, `QueryPerformanceCounter` |
| **USER32.dll** | 72 | **Input-relevant:** `PeekMessageA`, `TranslateMessage`, `DispatchMessageA`, `GetKeyState`, `MapVirtualKeyA`, `GetCursorPos`, `SetCursorPos`, `SetCapture`, `ReleaseCapture`, `ShowCursor`, `SetCursor`, `LoadCursorA`, `ClientToScreen`, `GetClientRect`, `WindowFromPoint`, `GetForegroundWindow`, `GetFocus`, `SetFocus`. **Editor-related:** `CreateDialogParamA`, `DialogBoxParamA`, `TrackPopupMenu`, `LoadMenuA`, `GetMenu`, dialog item functions |
| GDI32.dll | 13 | text/debug drawing |
| ADVAPI32.dll | 4 | registry read |
| SHELL32.dll | 5 | `SHGetFolderPathA` (Documents path), `DragAcceptFiles`/`DragQueryFileA` |
| ole32.dll | 3 | `CoCreateInstance` (very likely DirectShow for AVI videos) |

**Input API conclusion (confirmed from imports):**
- There is **no DirectInput** (`DINPUT.dll` is not imported, and the string is absent).
- There is no `GetAsyncKeyState` and no `RegisterRawInputDevices`.
- Input must therefore come from **Win32 window messages** (`PeekMessageA` loop → WndProc) plus `GetKeyState` / `GetCursorPos` polling.
- Which of these is used for which purpose is a Stage 1 question.

Dynamically loaded: `MPLAYER.DLL` (string "MPlayer.DLL not found"; legacy Mplayer.com multiplayer; not shipped).

### Embedded resources (developer tooling left in the binary)
- ~50 dialog templates of the **original internal mission editor**:
  - `D_EDITOR`, `D_EDIT_BICHO` (unit editor), `D_EDIT_MISSION`, `D_EDIT_MOCHILA` (backpack editor), `D_EDITOR_DE_PATRULLA`, `D_DEBUG_INFO`;
  - `D_EA_*` / `D_EO_*` (per-action / per-organ property editors);
  - `D_E_MSGVIEWER`, …
- Menu 241, cursor groups (resource type 12, IDs 151–222), 33 cursor images, icon `IDI_GAME`.
- The class names `WinEditor*`, `ClassEdit*` in RTTI match these dialogs.
- **Interpretation (unverified):** the editor code may be reachable (cf. the `.DEVELOP 1` cfg flag reported by the community). This could provide internal debug views useful in Stage 1/2.

### RTTI (major finding)
- The executable contains **591 MSVC RTTI type descriptors with the original Spanish class names**.
- Examples relevant to this project (names are the developers', not ours):
  - **User actions** (`ClassAcUsuario` subclasses, "AU" = *Acción de Usuario*): `ClassAUAcuchillar` (knife), `ClassAUDisparar` (shoot), `ClassAUManejaCepo` (handle bear trap), `ClassAUManejaBomba` (handle bomb), `ClassAUManejaSegnuelo` (handle decoy), `ClassAUManejaItem`, `ClassAUCoger` (pick up), `ClassAUCogeBarril` (pick up barrel), `ClassAUJeringuilla` (syringe), `ClassAUBotiquin` (first-aid kit), `ClassAUAlicate` (pliers), `ClassAUDisfraz` (disguise), `ClassAUInsignia` (spy distract), `ClassAUCamuflarse` (shovel/hide), `ClassAUEscalar` (climb), `ClassAUGarfio` (grapple/climbing axe), `ClassAuBucear` (dive), `ClassAULanzallamas` (flamethrower), `ClassAUUsar` (use), `ClassAUUsarVehiculo`, `ClassAUAgacharse` (crouch), `ClassAUGoto`, `ClassAcUsuarioGoto`, `ClassAUBeAtHome`, `ClassAUQuietorrr`.
  - **Base classes:** `ClassAccion`, `ClassAcUsuario`.
  - **World actions / objects:** `ClassAcCepo` (trap), `ClassAcSegnuelo` (decoy), `ClassAcBomba`, `ClassAcMina`, `ClassAcGranada`, …
  - **Units:** `ClassBicho` (generic unit/"creature"), `ClassBichoAliado` (friendly unit), `SimPeaton`, `MotorAliado`, `MotorAndante`.
  - **UI:** `ClassBotonMochila` (backpack button), `ClassBotonInterface`, `ClassElementoCursor`, `ClassElementoListaAcciones`, `ClassVisorComandos`, `ClassVisorMundo`, `ClassEngineJuego`, `ClassProgramaJuego`, `ClassLineaSpeedRaton` (mouse-speed menu line).
  - **Pathfinding:** `BuscadorPuntoAPunto`, `GridSeek`, `GridSeekAroundObstacles`, `SeekToPoint`.
- **No class name suggests a punch/knock-out user action** (e.g. *golpe*, *puñetazo*, *noquear*). This is consistent with knock-out being a BCD addition (see `research/community/community_research.md`). Absence of a class name is strong but not conclusive evidence; to be confirmed via vtable/dispatch analysis.

## Supporting files

| File | SHA-256 (prefix) | Notes |
|---|---|---|
| `MSS32.DLL` | `c71c9df1…` | Miles Sound System, 1997-12-02 build; loaded at 0x20000000 under Wine |
| `MSS16.DLL`, `mssb16.tsk` | see manifest | 16-bit Miles components (unused on modern systems) |
| `mpserver.exe` | `c0f09cdd…` | 1998 console multiplayer server |
| `goggame-1207662193.dll` | `9e208133…` | GOG Galaxy stub (2015); **not imported or loaded by `comandos.exe`** |
| `GameuxInstallHelper.dll` | `b07ffcd0…` | Microsoft Game Explorer installer helper |
| `unins000.exe` | `7fc6a113…` | Inno Setup uninstaller |
| `WARGAME.DIR` | see manifest | 55.9 MB main data archive |
| `DATOS/` | — | `BRIEFING/WAVE`, `MUSICA`, `RECURSOS` (loose data) |
| `VIDEO/` | — | AVI videos (`H_INTRO.AVI`, `TUT_1..7.AVI`, …) |
| `OUTPUT/Comando.cfg`, `OUTPUT/USER.CFG` | — | default config templates |
| `Manual.pdf` (17 pp.), `MANUAL/Manual.pdf` (36 pp. UK manual) | — | the 36-page manual has the complete hot-key table |

## Configuration and saves
- Text configs use a bracketed key format, e.g. `.SONIDO [ .VOLUMEN 0.748031 .ACTIVO 1 ]`, `.SIZE [ .INITSIZE 2 ]`, `.PROFILE [ .USER 1 ]`. Files: `COMANDO.CFG` and `USER.CFG`.
- Save files: `SAVE0001.SAV` (index) and `000100x.SAV`. Strings in the exe: `QLOAD.SAV`, `PARTIDAGRABADA`, `PARTIDATEMPORAL`.
- **Location:** `%USERPROFILE%\Documents\Pyro Studios\Commandos\OUTPUT\` (exe string `Pyro Studios\Commandos\` + `SHGetFolderPathA`). In the Heroic prefix this is `drive_c/users/steamuser/Documents/Pyro Studios/Commandos/OUTPUT/`, which already holds your saves (untouched).
- Registry: `HKLM\Software\Wow6432Node\Pyro\Commandos\1.0` with `DirIns` (install dir) and `Type=3`.

## Running under Wine

| Environment | Status |
|---|---|
| Heroic (your setup) | GE-Proton11-9, prefix `…/Prefixes/default/Commandos - Behind Enemy Lines`; you have played it (saves exist). AppCompat flags `~WIN95 DISABLETHEMES DISABLECICERO HIGHDPIAWARE RUNASADMIN`. Not modified |
| Project test prefix | `prefixes/cec-test`, system wine-staging 11.22, launched via `tools/scripts/run_test.sh` (Wine virtual desktop 1024×768) |

### Observed launch of the unmodified working copy (2026-12-16, wine-staging 11.22, virtual desktop)
- `comandos.exe` loaded at 0x400000 (native).
- `mss32.dll` loaded at 0x20000000.
- DirectDraw initialised via wined3d.
- The process stayed alive and stable for 30 s (≈466 MB RSS) until stopped.
- Log notes (`logs/launch_test3.log`):
  - `ddraw7_WaitForVerticalBlank … stub` (harmless, known);
  - `quartz: mpeg_splitter … Unsupported subtype`: the AVI/MPEG intro likely fails to play in this prefix (cosmetic);
  - `surface_cpu_blt_plane Filter WINED3D_TEXF_LINEAR not supported` (software blit fallback).
- **Gameplay validated by the user (2026-12-16)** with `tools/scripts/run_test.sh` (unmodified working copy, test prefix). All passed:
  - main menu appears; missions start;
  - character selection works;
  - **X selects the knife** and the knife cursor appears; attacks work;
  - movement and inventory actions work;
  - the game exits normally.
- **Side issue during that run: Wine crash dialog** ("Can't attach process 00fc: error 87" + "Program Error … WineDbg was unable to attach").
  - Log `logs/run_20261216_175609.log` contains one line: `wine: Unhandled page fault on execute access to 00007FF666863DB0 at address 00007FF666863DB0 (thread 0100), starting debugger...`
  - **Observed:** the faulting address is a 64-bit user-space address (above 4 GiB). `comandos.exe` is a 32-bit PE whose code lives below 0x80000000, so **the crashing process is a 64-bit Wine process, not the game**. Error 87 (`ERROR_INVALID_PARAMETER`) from winedbg attaching is consistent with that process already being gone or not debuggable.
  - **Hypothesis (not verified):** the crash is in a 64-bit helper launched by Wine. The most likely is `explorer.exe /desktop=CEC,…` (the virtual-desktop host, which is 64-bit under new-WoW64) or a service such as `services.exe` / `plugplay.exe` / `winedevice.exe`. Alternatives: a 64-bit graphics or Vulkan layer.
  - **Impact:** none on gameplay (the user confirmed normal play and exit). It does not interfere with static RE.
  - **Validation procedure (optional, no runner change):** run once with `CEC_WINEDEBUG=+seh,+process tools/scripts/run_test.sh` and read which process/thread 0100 belongs to. Optionally compare with `tools/scripts/run_test.sh --native` (no virtual desktop). The crash dialog alone can be suppressed in our own test prefix only via `HKCU\Software\Wine\WineDbg` `ShowCrashDialog=0`. Not done: it would hide evidence and needs your OK.
- Pitfall found and fixed: the first prefix was created while a Wine-Mono install dialog was open. Stopping it left `syswow64` empty ("could not load kernel32.dll, c0000135"). The prefix was recreated with `WINEDLLOVERRIDES="mscoree,mshtml="`.
