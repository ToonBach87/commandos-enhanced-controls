# Commandos Enhanced Controls – Player Guide

**Public beta, version 0.9.0-beta.1**

Modern, context-sensitive mouse controls for **Commandos: Behind Enemy Lines**. Missions, enemies and balance are untouched. The original keys and knapsack still work.

> **This is a beta.** CEC has been tested on **Windows 11** and on **Linux** (Wine and Proton). Windows 10 and other versions of the game have not been tested yet. If anything goes wrong, see [Sending a report](#sending-a-report).

## 1. What you need
- The **GOG version** of *Commandos: Behind Enemy Lines* (the original game, not *Beyond the Call of Duty*).
- Single-player missions. In network games CEC's contextual controls stay off.
- CEC checks your game when it starts. With any other version of the game, it switches itself off and the game runs normally.

## 2. Installation
### Windows
1. Open the game folder: the one that contains `comandos.exe`. In GOG Galaxy: game ▸ *Manage installation* ▸ *Show folder*.
2. Copy `winmm.dll` and `cec.ini` from this package into that folder. Windows may ask for permission if the game is under *Program Files*: allow it.
3. Start the game as usual.

### Linux (Heroic, Lutris, Wine, Proton)
1. Copy `winmm.dll` and `cec.ini` into the game folder, next to `comandos.exe`.
2. Add the environment variable `WINEDLLOVERRIDES=winmm=n,b`
   - **Heroic:** game ▸ Settings ▸ Advanced ▸ Environment variables.
   - **Lutris:** Configure ▸ System options ▸ Environment variables.
   - **Wine:** `WINEDLLOVERRIDES=winmm=n,b wine comandos.exe`
3. Already have a `WINEDLLOVERRIDES` value? Keep it and add `;winmm=n,b` to the end.

Without this setting Wine/Proton may ignore CEC. It is harmless where it is not needed.

## 3. Check that CEC is working
**In the game folder:** after starting the game, a new file `cec_mod.log` appears beside `comandos.exe`. Open it with any text editor. Near the top it should say `exe sha256=349fab97… -> SUPPORTED`.

Windows, game under *Program Files*: if the log is not in the game folder, Windows may have put it in `%LOCALAPPDATA%\VirtualStore\Program Files (x86)\…` (paste that into the Explorer address bar, then open the game's folder).

**In a mission (10-second test):**
1. Select the Green Beret (**1**) and point at an enemy: the cursor turns into the **knife** without pressing anything.
2. Roll the **mouse wheel**: it switches to the **pistol**.
3. Hold **Z** and move the mouse: the **camera moves**.

All three work? CEC is running.

**Nothing is changed permanently.** CEC does not modify the game's files or your saves. Its changes exist only while the game is running. Deleting the files removes it completely.

## 4. The three modes
CEC works with your normal mouse. Two held keys add two extra modes. Let go, and you are back in Normal Mode.

| Normal Mode (just point and click) | Combat Mode (hold **Space**) | Camera Mode (hold **Z**) |
|---|---|---|
| **Point:** the right action is chosen for what is under the cursor. The cursor shows it before you click. | The selected commando readies his **combat weapon** (see the table in section 5). | **Move the mouse:** the camera follows in any direction and stops when the mouse stops. |
| **Wheel:** switches between the actions that make sense there. It only chooses and never acts. | **Wheel** while holding: switch to his other combat weapons. | The cursor becomes the camera cursor. Clicks are ignored while you pan. |
| **Left click:** does it. Equipment for the ground (decoy, trap, Zodiac…): he walks there and uses it on arrival. | **Click an enemy** to attack. | Your commandos keep doing what you ordered; the selected action is kept. |
| **Right click:** as in the original game. | **Let go without attacking:** back to Normal Mode. | **Ctrl** stays the game's own: Ctrl + click fires vehicles and machine guns, and groups portraits. |

### What "pointing" chooses (Normal Mode)
| Under the cursor | Action chosen for you | Wheel offers also |
|---|---|---|
| An enemy | His silent weapon if he has one (knife, syringe), otherwise his pistol | His other weapons |
| Open ground | Move | His ground equipment (section 5) |
| A body | The Hand: pick up and carry (Green Beret and Spy) | – |
| His own placed equipment | The Hand: take back his decoy, a trap or a bomb | – |
| A wounded comrade | Unchanged | First aid, if he carries a kit (also over himself when wounded) |
| Vehicles, barrels, a placed Zodiac | The game's own action (drive, use, board), unchanged | The Hand, where he can pick it up |

A weapon you pick yourself (hot key, knapsack or wheel) stays selected while you aim. An armed knife puts itself away after he has finished an order on open ground.

### Group Combat Mode
Select several commandos (**Ctrl** + click their portraits, or drag a selection box as in the original game), then hold **Space**: **all of them** ready their pistols (the Driver his SMG). Click an enemy and every one of them fires. If any member cannot take part (for example one is carrying a body), nothing is prepared; the group stays as it was. Let go of **Space** to stand down.

### Intentional behaviour (not bugs)
- After you attack while holding **Space**, the weapon stays armed when you let go, until you right-click. This lets you keep shooting.
- Combat Mode does nothing while a commando is carrying a body, digging in with the shovel, or busy placing equipment.
- While carrying a body nothing changes automatically. Drop it with the original right-click.
- One-key abilities stay on their original keys: decoy on/off **I**, detonate **A**, diving suit **D**, uniform **U**, pliers **W**.

## 5. The six commandos
What CEC offers each commando. In each list the first item is the default; roll the wheel for the others. Equipment only appears when he actually has it and the game allows it.

| Commando | Pointing at an enemy | Open ground (wheel) | Combat Mode | Also |
|---|---|---|---|---|
| 1 Green Beret | Knife, pistol | Move, decoy; on snow: Move, shovel, decoy | Pistol, knife | Hand on bodies; Hand takes back his decoy |
| 2 Sniper | Pistol, sniper rifle | Move | Sniper rifle, pistol | – |
| 3 Marine | Knife, pistol, harpoon | Move; at the water: Move, Zodiac | Pistol, harpoon, knife | Wheel over his placed Zodiac: the Hand takes it back |
| 4 Sapper | Pistol, grenade | Move, trap, time bomb, remote bomb, grenade | Pistol, grenade | Hand takes back traps and bombs; detonate with A |
| 5 Driver | Pistol, SMG | Move | SMG, pistol | Vehicles: the game's own action |
| 6 Spy | Syringe, pistol; insignia when in uniform | Move | Pistol, syringe | Hand on bodies; uniform with U |

**Ground equipment:** point where you want it, roll the wheel to choose it, then click. He walks there and places it once he arrives. If you point somewhere unsuitable before clicking, the choice returns to Move.

## 6. Original game keys that still matter
All original keys and the knapsack work exactly as before. The most useful ones:

| Key | Action | Key | Action | Key | Action |
|---|---|---|---|---|---|
| 1–6 | select a commando | Esc | game menu | P | pause |
| Ctrl+S | quick save | Ctrl+L | quick load | arrow keys | scroll the map |
| C / S | crouch and stand | Tab | interface left/right | H | Hand |
| X | knife | G | pistol | M | SMG (Driver) |
| R | sniper rifle | J | harpoon / trap | E | grenade |
| L | syringe (Spy) | Q | decoy | I | decoy on/off |
| F | shovel | B | bombs | A | detonator |
| T | Zodiac | D | diving suit / insignia | U | uniform (Spy) |
| W | pliers | K | first aid | | |

**Tips**
- Watch the cursor: it always shows what a left click will do.
- Not what you want? Roll the wheel. Still not? Use the original key or the knapsack: CEC keeps your choice.
- Combat Mode is quickest for emergencies: hold **Space**, click the enemy, right-click when done.

## 7. Changing settings: `cec.ini`
`cec.ini` sits next to `winmm.dll`. Open it with Notepad or any text editor. **It explains every setting and lists every key name**, so you never need anything else.
- Every setting has its own line, already set to its default. To change one, **edit its value**.
- Lines starting with `;` are notes and examples and do nothing.
- Save the file and restart the game.
- A mistake is harmless: CEC keeps the default and `cec_mod.log` explains why.
- Windows, game under *Program Files*: if Notepad cannot save there, edit a copy on the Desktop and copy it back.

Example: Combat Mode on **V** instead of **Space**:
```ini
; before
COMBAT_KEY = SPACE           ; default and recommended
; after
COMBAT_KEY = V               ; default and recommended
```

More examples (edit the existing line):
```ini
PAN_KEY = V           ; pan with V instead of Z
PAN_SENS = 2          ; camera twice as fast
DISABLE = on          ; switch CEC off for a test
```

**Good free keys:** Space, Caps Lock, N, V, Y, Z and the mouse side buttons (`MOUSE4`, `MOUSE5`). Keys the game needs (its item letters, 1–6, Tab, Shift) are refused; `cec.ini` lists them all. The recommended keys are **Space** and **Z**. **Left Ctrl** (`PAN_KEY = LCTRL`) also works for panning, but then the game's own Ctrl + click (vehicle and machine-gun fire) is blocked over the map.

## 8. Troubleshooting
| Problem | What to do |
|---|---|
| No `cec_mod.log` appears | CEC did not load. Check that `winmm.dll` is next to `comandos.exe`. Linux: add the `WINEDLLOVERRIDES` setting (section 2). Windows under *Program Files*: also look in the VirtualStore folder (section 3). |
| The log says `UNSUPPORTED` | This copy of the game is a different version. CEC stays switched off and the game runs normally. |
| A key or setting is ignored | Search the log for `refused` or `NOT understood`. The same line says why. |
| Camera panning feels wrong | Try `PAN_SENS` (speed) or `PAN_INPUT = pointer` in `cec.ini`. |
| Something behaves oddly | Set `DISABLE = on` to compare with the original game, then send a report. |

### Sending a report
1. Close the game.
2. Find `cec_mod.log` in the game folder (see section 3 if it is not there). The previous session is kept as `cec_mod.prev.log`.
3. Open an issue on GitHub (`https://github.com/ToonBach87/commandos-enhanced-controls/issues`) and attach both files. Say what happened, in which mission, roughly when, and your system (Windows version, or Linux with Wine or Proton).

The log holds CEC's messages and the game folder's location, nothing else from your computer. Copy the logs before playing again: each game start replaces the older one.

### Uninstalling
Delete `winmm.dll`, `cec.ini`, `cec_mod.log` and `cec_mod.prev.log` from the game folder. On Linux you may also remove the `WINEDLLOVERRIDES` setting. Your game and saves are untouched.

### Known limitations
- Tested on Windows 11 and Linux (Wine, Proton); Windows 10 not yet.
- Original game only (GOG); no expansion support yet.
- Single-player only. The original resolution is unchanged.
- A hobby project, provided as is: no guarantee of maintenance, support, bug fixes or compatibility updates. Contributions and forks are welcome under the MIT licence.

---
Commandos Enhanced Controls · version 0.9.0-beta.1 · free software (MIT licence) · not affiliated with the game's publishers
