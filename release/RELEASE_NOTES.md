# Commandos Enhanced Controls – release notes

## 0.9.0-beta.1 (public beta 1)

The first public beta. CEC gives *Commandos: Behind Enemy Lines* (GOG) modern, context-sensitive mouse controls. Missions, enemies, combat and balance are unchanged; every original key and the knapsack keep working.

### What CEC does
- **Pointing chooses the action:** the cursor shows the right action for what is under it (knife or pistol on an enemy, Move on open ground, the Hand on a body or on your own placed equipment).
- **The mouse wheel** switches between the other actions that make sense there.
- **Move-and-place:** ground equipment (decoy, shovel, trap, bombs, Zodiac) is placed where you click; the commando walks there first.
- **Combat Mode (hold Space):** the selected commando, or the whole selected group, readies the combat weapon; let go to stand down.
- **Camera Mode (hold Z):** move the mouse to move the camera in any direction.
- All six commandos are supported. Settings are in `cec.ini`.

### Changes since the private test builds
- **Camera panning is on Z** (was Left Ctrl). Ctrl is the game's own again: Ctrl + click fires tanks, vehicles and machine guns, and groups commandos on the portraits. Left Ctrl can still be chosen with `PAN_KEY = LCTRL`, but then that Ctrl + click is blocked over the map while you pan.
- Panning starts at once, even while the mouse is already moving.
- `cec.ini` now lists every setting as an active line with its default, so changing a setting means editing its value.
- An environment variable now always beats `cec.ini`, also when it uses the old name `CEC_DECOY_CONTEXT` for `GROUND_EQUIPMENT`.

### Upgrading from a private test build
- Replace `winmm.dll`.
- Replace `cec.ini` with the new one, unless you changed it. An older `cec.ini` keeps working: its commented lines are simply defaults. If you want the old Left Ctrl panning back, add `PAN_KEY = LCTRL` under `[Settings]`.
- No new settings were added.

### Compatibility
| System | Status |
|---|---|
| Windows 11, native | tested (GOG edition) |
| Linux, Wine 11 (wine-staging) | tested |
| Linux, GE-Proton 11 through Heroic | tested (needs `WINEDLLOVERRIDES=winmm=n,b`) |
| Windows 10, older Windows | not tested yet |
| Other editions of the game (not GOG), *Beyond the Call of Duty*, Commandos 2 | not supported: CEC detects them and switches itself off |

### Known limitations
- Single-player only: in network games the contextual controls stay off.
- One-key abilities stay on their original keys: decoy on/off I, detonate A, diving suit D, uniform U, pliers W.
- The original resolution is unchanged.
- Windows, game under *Program Files*: Windows may write `cec_mod.log` into the VirtualStore folder instead of the game folder.

### Files
| File | |
|---|---|
| `winmm.dll` | the mod, SHA-256 `2e02c73aed0a13f8b88854f86fa6af5b01ce113f17a9d163efb51c413ee812a9`, built with i686-w64-mingw32-gcc (GCC) 16.2.1 20261029 (Fedora MinGW 16.2.1-3.fc44) |
| `cec.ini` | settings |
| `CEC Player Guide.pdf`, `CEC_Player_Guide.md` | the player guide |
| `README.txt` | quick start |
| `LICENSE.txt` | MIT licence |

### Project home and bug reports
- Project home: https://github.com/ToonBach87/commandos-enhanced-controls
- Bug reports: GitHub Issues (https://github.com/ToonBach87/commandos-enhanced-controls/issues). Please attach `cec_mod.log` and `cec_mod.prev.log` from the game folder.

CEC is a hobby project, provided as is, with no guarantee of ongoing maintenance, technical support, bug fixes or compatibility updates. Community contributions and independent forks are welcome under the MIT licence.

CEC contains no game files or artwork; it works with your own copy of the game. Not affiliated with the publishers of Commandos.
