# Community research — Commandos: Behind Enemy Lines (BEL) / Beyond the Call of Duty (BCD)

Research date: 2026-12-16. Method: web search and page fetches only (performed by a research sub-agent, then
cross-checked locally where possible). **No community binaries were downloaded or executed.**

Verification convention: *"not verified by us"* unless a second independent source agreed or we checked it
ourselves against our own GOG executable (SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`).
Content of web pages is treated as untrusted research material.

## Local cross-checks we performed (2026-12-16)

| Community claim | Our check | Result |
|---|---|---|
| GOG Ammo Pack BEL v1.1 `comandos.exe` = 3,715,072 bytes (otenko) | `stat` of our copy | **Confirmed**: 3,715,072 bytes |
| GOG exe is not packed/encrypted | PE section entropy (.text 5.80), normal imports, intact RTTI | **Confirmed** for our copy |
| Unknown whether C1 exe carries Spanish class names like C2 (`CJuego`, …) | `strings` RTTI scan | **Answered**: 591 MSVC RTTI type descriptors, Spanish names (`ClassAccion`, `ClassAUAcuchillar`, `ClassEngineJuego`, …). See `research/findings/game_baseline.md` |
| Unknown whether BEL uses DirectInput | PE import table | **Answered**: no `DINPUT.dll` import. USER32 only (`PeekMessageA`, `GetKeyState`, `GetCursorPos`, `SetCursorPos`, `SetCapture`…). `GetAsyncKeyState` is *not* imported |
| Official hot-key list (community list, Appendix A) | `MANUAL/Manual.pdf` (36-page UK manual) table | **Confirmed/authoritative**: see `docs/controls_design.md` §2 |
| Mouse-wheel support | Immediate-operand scan for `0x20A` | No `WM_MOUSEWHEEL` constant found by linear scan (indicative, not conclusive) |
| `COMANDO.CFG` syntax `.SIZE [ .INITSIZE n ]` | Our prefix's `OUTPUT/COMANDO.CFG` | **Confirmed** |

## Summary

1. **No published reverse-engineering, memory map, function list or Cheat Engine table exists for the BEL/BCD
   executable.** Input, selection, cursor/action and command-queue internals are undocumented. We must do this ourselves.
2. **Executable-level knowledge comes from two hex patches and one patcher**:
   - Resolutions are hard-coded `push imm32` pairs in a switch (stevenh's *CommandosResolutionHack*).
   - Zoom keys are hard-coded Windows VK codes written to stack locals (GOG forum). This is the only public lead into the keyboard code.
3. **Asset/format tooling exists** (WARGAME.DIR, WAD, RLE, VOL, SEC, MIS): Kaitai specs (CC0), WargameLib (MIT), and many closed tools. Canonical format documents are now offline.
4. **GOG is the right target**: GOG BEL is v1.1, unpacked, patchable. The Steam exe is reportedly encrypted.
5. **Runtime behaviour relevant to input design** (several independent reports):
   - Game logic is tied to frame rate (~16–20 fps).
   - High mouse polling rates stall the game.
   - Fast synthetic key taps are unreliable; a ~40 ms hold works. This suggests per-frame key-state polling; our inference, consistent with the `GetKeyState` import.
6. **No control, wheel or context-action mods exist for BEL/BCD.** The only wheel support is AutoHotkey wheel→numpad scripts. Hot keys are not customisable in-game.
7. **Closest technical analogue: Commandos 2 ModernPatch (MIT)**, a `ddraw.dll` proxy with hash-gated in-memory hooks for *Commandos 2*. It is a different engine build, so useful as an architecture template only.
8. **Wine/Proton**: ProtonDB Platinum for Steam app 6800. Lutris uses `DirectDrawRenderer=gdi` and winetricks `amstream quartz_feb2010 devenum` for the videos. cnc-ddraw, DDrawCompat and DxWnd are the common wrappers.

## Findings table

| # | Source | Author | Licence | Versions | Key technical content | Source code | Usefulness | Verified |
|---|---|---|---|---|---|---|---|---|
| 1 | http://modelrail.otenko.com/electronics/commandos-behind-enemy-lines-resolution-fix | stevenh (Steven Hoefel) | none stated | BEL demo/DE/ES/RU/Sold Out, **GOG v1.1 3,715,072 B**, Ultimate Fix, **BCD GOG 3,133,440 B**, SINP | Resolutions are `push` constants in a switch; selected index saved in cfg `.SIZE [ .INITSIZE n ]`; identifies exe by size; Steam exe "encrypted" | .NET source zip linked (not downloaded) | High: version pinning, patching precedent | Size **confirmed by us**; rest not verified |
| 2 | https://sites.google.com/site/commandosmod/tutorials/bel_widescreen | anonymous | n/a | unspecified | Pattern `68 58 02 00 00 68 20 03 00 00` (push 600; push 800) at file offset 0xA6290 "in my version" | n/a | Medium: anchor into video-mode code | Opcode semantics checked; offset not verified |
| 3 | https://www.gog.com/forum/commandos_series/zoom_with_a_laptop | forum users | n/a | BEL (probably GOG) | Zoom keys as VK codes: `C7 44 24 6C 6B 00 00 00` (`mov [esp+6Ch],VK_ADD`), `…74 6D…` (VK_SUBTRACT), `C7 84 24 8C 00 00 00 6A…` (VK_MULTIPLY). AHK wheel→numpad needs a 40 ms hold | inline scripts | **High: only public lead into key handling** | Encoding checked; one poster says patch works |
| 4 | https://github.com/YamamotoKaderate/ksy | YamamotoKaderate | CC0-1.0 | BEL | Kaitai specs for WARGAME.DIR and WAD (sprites/palettes) | yes | Medium: reuse cursor/icon art | Not verified |
| 5 | https://github.com/michi84o/WargameLib | michi84o | MIT | BEL | C# DIR/WAD/RLE/VOL/map readers; abandoned | yes | Medium: format reference | Not verified |
| 6 | https://sites.google.com/site/commandosmod/downloads (+ /tutorials) | herbert3000 et al. | closed | BEL/BCD | Extractors, WadCreator, SecEditor, MapEditor, MIS syntax files; many doc links 404 | mostly no | Medium (assets) | Not verified |
| 7 | https://sites.google.com/site/commandosmod/tutorials/extract-wargame-dir | site author | n/a | BEL/BCD | With WARGAME.DIR extracted/removed the game loads loose files from `DATOS\` | n/a | Medium: ship modified UI assets without repacking | Corroborated by #1 |
| 8 | https://github.com/TweenzY-Y/Commandos2-ModernPatch (docs/TECHNICAL.md) | TweenzY-Y | MIT | **Commandos 2 only** | ddraw.dll proxy; exe-hash-gated hooks; `GetCursorPos` IAT hook; WindowFromPoint; window subclass; `CJuego`/`CVentanaVisorMundo` | yes | **High as architecture template**; addresses don't apply | Not verified |
| 9 | https://gog.com/forum/commandos_series/commandos_stuttering_gameplay_windows_10_widescreen_patch | forum users | n/a | BEL GOG | cfg lines incl. **`.DEVELOP 1`** (undocumented; possibly a developer/debug switch) | n/a | Medium: `.DEVELOP` worth investigating (the exe still contains editor dialogs) | Syntax corroborated; `.DEVELOP` single source |
| 10 | https://gog.com/forum/commandos_series/mouse_cursor_doesnt_function_properly_in_behind_enemy_lines ; https://steamcommunity.com/app/6800/discussions/0/3002172678262342241 | forum users | n/a | BEL/BCD | Mouse movement freezes the game; 1000 Hz polling stutters, 125 Hz fixes it | n/a | **High: input path/timing** | Corroborated across sources |
| 11 | GOG threads on fps cap / game speed / speed governor | forum users | n/a | BEL/BCD | Logic tied to ~20 fps; GOG build has a governor; speedrun data: GOG ~16 fps fullscreen / 20 windowed | n/a | High: synthetic input must respect frame tick | Corroborated |
| 12 | https://steamcommunity.com/app/6800/discussions/0/627457521164694485 | Steam user | n/a | BEL | Per-commando hot-key list | n/a | High | **Confirmed against the official manual** |
| 13 | https://www.gogdb.org/product/1207662193 | GoGDB | n/a | GOG BEL | v1.1, build 2018-08-22, publisher Merge Games, part of Ammo Pack | n/a | Medium | Not verified |
| 14 | https://discmaster.textfiles.com/file/22666/cd%20joystick%20no99%20decembre%201998.iso/Data/patches/Commandos.exe/readme.rtf | Eidos/Pyro | n/a | EU BEL 1.0→1.1 | 12 bug fixes (save/load, quick-load drift, …) | n/a | Low–medium | Not verified |
| 15 | https://gog.com/forum/commandos_series/direct_x_5_not_found/page5 | forum users | n/a | BEL/BCD GOG | Renaming `comandos.exe` avoids "DirectX 5 not found" on Windows (AppCompat DB); BCD exe is `coman_mp.exe` | n/a | Medium: keep original name under Wine | Corroborated; cause not verified |
| 16 | https://lutris.net/games/install/434/view | Lutris | n/a | GOG | Wine, `DirectDrawRenderer=gdi`, winetricks `amstream quartz_feb2010 devenum` | n/a | High: baseline prefix ideas | Not verified |
| 17 | https://bugs.winehq.org/show_bug.cgi?id=26262 | WineHQ | n/a | BEL/BCD | Black screen; fixed in 1.7.47 | n/a | Low | Not verified |
| 18 | https://www.github.com/FunkyFr3sh/cnc-ddraw/issues/241 | FunkyFr3sh | cnc-ddraw MIT | BEL/BCD | Software cursor + borderless = cursor delay; use "Fullscreen upscaled" | n/a | Medium: a ddraw proxy must coexist with wrappers | Not verified |
| 19 | https://www.protondb.com/api/v1/reports/summaries/6800.json | ProtonDB | n/a | Steam BEL | Platinum, 23 reports | n/a | Low–medium | Rating fetched |
| 20 | https://steamcommunity.com/app/6800/discussions/0/412448158145535374/?ctp=2 | Steam users | n/a | Steam 2016 | New build + `Legacy` folder | n/a | Low (we target GOG) | Not verified |
| 21 | https://en.wikipedia.org/wiki/Commandos:_Beyond_the_Call_of_Duty | Wikipedia/GameSpot | n/a | BCD | BCD **adds** knock-out, handcuffs, stone/cigarette lures, capture at gunpoint; hot keys changed from BEL | n/a | **Medium: confirms knock-out is a BCD addition, not BEL** | Consistent with our RTTI scan (no punch/knock-out action class in BEL) |
| 22 | https://sites.google.com/site/commandosmod/sinp | C5 Studios | n/a | BEL | Fan expansion (data level) | n/a | Low | Not verified |
| 23 | IanusInferus/cmdt, dakk/opencmd2, martinstarman/rtte | various | BSD-3 / ? / MIT | not C1 | No C1 support | yes | Low | n/a |
| 24 | Ultimate Fix (Garga), gry-online listing | Garga | closed | BEL | Replacement exe, same size as GOG (3,715,072 B): possibly the same binary | no | Low–medium | Not verified |

## Detailed notes on the most useful sources

### #1 CommandosResolutionHack (otenko)
- Download links on the page (not downloaded): `https://www.otenko.com/commandos/CommandosResolutionHack.zip` and `…Source.zip`.
- Multiplayer default resolution: `push 1E0h / push 280h / push 10h`.
- Three patch points per resolution. Only the 4th resolution slot is customisable.
- The author used IDA Free and OllyDbg. No addresses are published.
- Limitations: crashes after videos at some resolutions; artefacts above 1024 px width.

### #3 Zoom-key patch: entry point for key handling
- The patterns show key bindings stored as VK codes in a stack-local table (`[esp+6Ch]`, `[esp+74h]`, … `[esp+8Ch]`).
- That function is very likely the hot-key table initialiser or the per-frame key poll. It is the best static anchor for finding the per-commando action keys (X, G, Q, J, …).
- **Next step (Stage 1):** locate these byte patterns in our exe and analyse the surrounding function in Ghidra.

### #8 Commandos 2 ModernPatch (architecture template)
- Uses a `ddraw.dll` proxy (the game imports only `DirectDrawCreate`; the same is true of our BEL exe).
- An exe-hash check gates all hooks, which patch call sites, vtable slots and function entries.
- Input is intercepted via a window subclass plus `GetCursorPos` / `WindowFromPoint` hooks.
- Bundles cnc-ddraw.

### #10/#11 Timing
- Any injected input must persist at least one game tick (~50–60 ms) to be seen by a per-frame poll.
- A hook at the per-frame input poll is safer than flooding window messages. This is our inference, to be validated dynamically.

## Gaps: nothing documented by anyone

1. Any address in BEL/BCD: main loop, WndProc, input poll, cursor state, selection, unit structures, action dispatch, pathfinding, item use.
2. How mouse clicks become commands; inventory click handling; right-click cancel.
3. Whether actions can be queued (move, then use item).
4. Mouse-wheel handling: no evidence it exists.
5. The extracted hot-key table from the exe (only the manual and community lists exist).
6. What `.DEVELOP 1` enables.
7. Exact differences between GOG 3.7 MB exe, retail 1.1 (2.48 MB), `comandos_w10.exe` and Ultimate Fix. Our exe is a 2009 VS2005 (linker 8.0) rebuild, which may explain the size.
8. Format specs: the canonical documents are offline.
9. Wine-specific input issues: no root-cause analysis exists.

## Searches that found nothing useful / inaccessible sites

- Nothing relevant from:
  - "Commandos Behind Enemy Lines reverse engineering github"
  - "cheat engine table" (only cheat-code sites and Origins)
  - Ghidra/IDA disassembly queries
  - fearlessrevolution
  - `"comandos.exe"` on GitHub/GitLab/Codeberg (Spanish "commands" repositories)
  - XeNTaX/ResHax/ZenHax WAD
  - "mouse wheel" mods
  - `.DEVELOP` cfg
  - BELloader
  - cnc-ddraw `comandos` profile
  - VOGONS
  - herbert3000 GitHub
  - Russian/Spanish/Polish modding communities (same English sources only)
  - 2016 Steam patch notes
- Inaccessible to the fetcher:
  - PCGamingWiki (403)
  - WSGF (403)
  - ModDB (403)
  - forums.revora.net (503)
  - commandoshq.net (TLS error)
  - Commandos fandom wikis (402)
  - StrategyWiki (403)
  - speedrun.com (403)
  - manualmachine.com (403)
  - steamdb (403)
  - ProtonDB report pages (JavaScript-only)
  - belcommandos Google Site files (404)
  - rewiki.regengedanken.de (DNS gone)
- **Follow-up for the user (optional):** PCGamingWiki and ModDB pages could be checked manually in a browser.

## Appendix: built-in cheat (from cheat sites, not verified)

Typing `1982gonzo` (or `gonzo1982`) in game reportedly enables cheat keys (e.g. Ctrl+I invincibility, Shift+X teleport). This may help testing in Stage 2, but has not been verified by us.
