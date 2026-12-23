COMMANDOS ENHANCED CONTROLS - PUBLIC BETA (version 0.9.0-beta.1)
=====================================================================

Modern, context-sensitive mouse controls for Commandos: Behind Enemy
Lines (GOG version). Missions, enemies and balance are untouched; the
original keys and knapsack still work.
Full instructions: "CEC Player Guide.pdf" (4 pages, also as
CEC_Player_Guide.md).

TESTED ON
  Windows 11 (native) and Linux (Wine 11, GE-Proton 11 through Heroic),
  with the GOG edition of the game. Windows 10 and other editions of
  the game have not been tested yet. CEC checks the game when it starts
  and switches itself off for any version it does not know.

CONTENTS
  winmm.dll              the mod
  cec.ini                settings (every setting, with its default)
  CEC Player Guide.pdf   how to install and play
  CEC_Player_Guide.md    the same guide as text
  RELEASE_NOTES.md       what is new, known limitations
  LICENSE.txt            MIT licence
  README.txt             this file

INSTALL (Windows)
  1. Open the game folder (the one with comandos.exe).
     GOG Galaxy: the game > Manage installation > Show folder.
  2. Copy winmm.dll and cec.ini into it.
  3. Start the game.

INSTALL (Linux: Heroic, Lutris, Wine, Proton)
  Copy the two files as above, then add the environment variable
      WINEDLLOVERRIDES=winmm=n,b
  (Heroic: game > Settings > Advanced > Environment variables).
  If WINEDLLOVERRIDES already has a value, add ;winmm=n,b to its end.

IS IT WORKING?
  After starting the game, the file cec_mod.log appears in the game
  folder. Near the top it should say "-> SUPPORTED".
  In a mission: point the Green Beret at an enemy - the cursor becomes
  the knife by itself. Hold Z and move the mouse - the camera moves.

CONTROLS IN ONE LINE
  Point = right action chosen for you, wheel = other actions,
  hold Space = Combat Mode, hold Z = move the camera.
  Ctrl stays the game's own (Ctrl + click fires vehicles and machine guns).

IF SOMETHING GOES WRONG - PLEASE SEND THE LOG
  1. Close the game.
  2. Find cec_mod.log (and cec_mod.prev.log) in the game folder.
     Game under "Program Files" and no log there? Paste this into the
     Explorer address bar and open the game's folder:
         %LOCALAPPDATA%\VirtualStore\Program Files (x86)
  3. Open an issue on the project's GitHub page and attach both files:
         https://github.com/ToonBach87/commandos-enhanced-controls/issues
     Say what happened, in which mission, roughly when, and your system.
  Copy the logs before playing again: each game start replaces the
  older one.

UNINSTALL
  Delete winmm.dll, cec.ini, cec_mod.log and cec_mod.prev.log from the
  game folder. CEC never changes the game's files or your saves.

PROJECT HOME
  https://github.com/ToonBach87/commandos-enhanced-controls
  Source code, new versions, and bug reports (GitHub Issues).

A HOBBY PROJECT, PROVIDED AS IS
  CEC is a hobby project. It comes with no guarantee of ongoing
  maintenance, technical support, bug fixes or compatibility updates.
  Community contributions are welcome, and anyone may fork CEC and
  continue it independently under the MIT licence.

LICENCE
  Free software under the MIT licence (LICENSE.txt). CEC contains no
  game files or artwork; it uses your own copy of the game. Not
  affiliated with the publishers of Commandos.
