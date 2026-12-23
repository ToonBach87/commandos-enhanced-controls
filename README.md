# Commandos Enhanced Controls (CEC)

Modern, context-sensitive mouse controls for **Commandos: Behind Enemy Lines** (1998, Pyro Studios), on the game's original engine. Missions, enemies, combat and balance are **not** changed; the original keys and knapsack keep working.

- **Pointing chooses the action:** the cursor shows the right action for what is under it (knife or pistol on an enemy, Move on open ground, the Hand on a body).
- **The mouse wheel** switches between the other actions that make sense there; it never executes one.
- **Move-and-perform:** ground equipment (decoy, shovel, trap, bombs, Zodiac) goes where you click; the commando walks there first.
- **Combat Mode** (hold Space) for one commando or a whole group, and **camera panning** (hold Z).
- All six commandos are supported.

## Status
**Public beta `0.9.0-beta.1`.** Tested on Windows 11 and on Linux (Wine, GE-Proton through Heroic) with the GOG edition. Windows 10 has not been tested yet.

## For players
Download the release package from the Releases page. It contains `winmm.dll`, `cec.ini`, the player guide (PDF and Markdown), the release notes and a README. Installation in short: copy `winmm.dll` and `cec.ini` into the game folder; on Linux also set `WINEDLLOVERRIDES=winmm=n,b`. The full guide: [`release/player_guide.md`](release/player_guide.md).

CEC checks the game executable when it starts (GOG `comandos.exe`, SHA-256 `349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7`). With any other version it switches itself off and the game runs normally.

Bug reports: [GitHub Issues](https://github.com/ToonBach87/commandos-enhanced-controls/issues). Please attach `cec_mod.log` and `cec_mod.prev.log` from the game folder.

## A hobby project, provided as is
CEC is a hobby project. There is no guarantee of ongoing maintenance, technical support, bug fixes or compatibility updates. Contributions are welcome, and anyone may fork CEC and continue it independently under the MIT licence.

## For developers
CEC is a proxy `winmm.dll` written in C, built with MinGW on Linux and tested under Wine and GE-Proton. Start with [`docs/BUILDING.md`](docs/BUILDING.md) (build, tests, test setup, conventions) and [`docs/README.md`](docs/README.md) (where each part is documented). The reverse-engineering notes are in [`research/reverse_engineering/`](research/reverse_engineering/README.md).

| Path | Content |
|---|---|
| `mod/` | DLL sources (`src/`), tests (`tests/`), test helpers (`tools/`), build and test scripts, the example `cec.ini` (`config/`) |
| `release/` | Player documents: guide (HTML source of the PDF, and Markdown), README, release notes |
| `docs/` | Developer guide, design, architecture and the per-feature technical reports |
| `research/` | Reverse-engineering findings (addresses and behaviour, no game code) |
| `tools/` | Build, test and analysis helpers |
| `game/`, `builds/`, `logs/` | Local only (git-ignored): your own game copy, build outputs, logs |

## Legal
- This repository contains only the project's own code and documentation. It contains no game files, game code or artwork; CEC reads what it needs from your own copy of the game at runtime.
- You need your own legally obtained copy of the game. The GOG version has no DRM, and nothing here bypasses licence restrictions.
- Not affiliated with Pyro Studios, Eidos, Kalypso Media or GOG.

## Licence
MIT, see [`LICENSE`](LICENSE).
