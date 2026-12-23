"""End-to-end automated session (Stage 2.5): launch the working copy with the proxy, navigate the menus
to Mission 1 by posted input only, select the Green Beret, run ingame_wheel_test.py, quit through the
game's own menu and check that the process exits cleanly.

Navigation is blind (no screenshots needed): progress is tracked through the engine mode field
(engine+0x108: 3 startup videos, 1 menu, 0x12 loading/briefing, 0 in game) read via /proc/<pid>/mem.
Menu coordinates are for the 640x480 GOG build. The first click after a menu transition is often
ignored by the game, so clicks are repeated until the mode changes.

Usage: python3 -I mod/tests/ingame_session.py [--gdi]
  --gdi  start the game with WINE_D3D_CONFIG=renderer=gdi (lets cec_snap.exe capture frames)
  --stay stop after selecting the Green Beret and leave the game running (for experiments)
  --mission N  start campaign mission N (2..20) through the game's own PASSWORD menu (mission_codes.py)
Note: keep the real mouse pointer inside the game window, or the game edge-scrolls (Wine reports the
pointer position outside the window as an edge position).
"""
import os, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.dirname(os.path.abspath(__file__)))
sys.path.append(os.path.join(ROOT, 'tools', 'scripts'))  # append: tools/scripts/re.py must not shadow the stdlib re
import cec_state as cs  # noqa: E402


def T(*a):
    try:
        subprocess.run([os.path.join(ROOT, 'mod', 'wine_tool.sh'), 'cec_sendkey.exe', *map(str, a)], capture_output=True,
                       timeout=60)
    except subprocess.TimeoutExpired:
        print(f'  note: helper {a} timed out (Wine launcher); continuing', flush=True)


def click(x, y):
    T('move', x, y - 1); time.sleep(0.3); T('click', x, y)


def mode(m):
    eng = m.u32(cs.ENGINE_PTR)
    return m.u32(eng + 0x108) if eng and m.u32(eng) == cs.VT_ENGINE else None


def main():
    env = dict(os.environ)
    if env.get('DISPLAY') == ':73' and not os.path.exists('/tmp/.X11-unix/X73'):
        sys.exit('private test display :73 is not running (tools/scripts/test_display.sh start)')
    if '--gdi' in sys.argv:
        env['WINE_D3D_CONFIG'] = 'renderer=gdi'
    if cs.find_pid():
        print('a game instance is already running; stop it first'); return 2
    subprocess.Popen([os.path.join(ROOT, 'tools', 'scripts', 'run_test.sh')], env=env,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    pid = None
    for _ in range(60):
        time.sleep(1)
        pid = cs.find_pid()
        if pid:
            break
    if not pid:
        print('FAIL game did not start'); return 1
    m = cs.Mem(pid)
    time.sleep(5)
    print('step: startup videos -> menu')
    for _ in range(20):
        if mode(m) == 1:
            break
        T('post', 'ESC'); time.sleep(2)
    time.sleep(1.5)
    mission = None
    if '--mission' in sys.argv:
        mission = int(sys.argv[sys.argv.index('--mission') + 1])
    if mission and mission > 1:
        # Stage 6.1: any campaign mission through the game's own NEW GAME -> PASSWORD menu (mission_codes.py, G.18)
        import mission_codes
        code = mission_codes.code(mission)
        print(f'step: NEW GAME -> PASSWORD {code} (mission {mission}), mode', mode(m))
        for _ in range(4):
            click(315, 162); time.sleep(1.5)
            for _ in range(3):
                click(245, 373); time.sleep(1.2)
                for ch in code: T('post', ch); time.sleep(0.15)
                time.sleep(0.4)
                if m.read(0x7AF550, 5) == code.encode(): break
            if m.read(0x7AF550, 5) == code.encode():
                T('post', 'RET'); time.sleep(3)
                if mode(m) != 1: break
        if mode(m) == 1:
            print(f'FAIL the PASSWORD menu did not start mission {mission} (buffer {m.read(0x7AF550, 5)!r})'); return 1
    else:
        print('step: NEW GAME -> SINGLE PLAYER, mode', mode(m))
        for _ in range(6):
            click(315, 162); time.sleep(1.5)
            click(262, 182); time.sleep(2.5)
            if mode(m) != 1:
                break
    print('step: skip mission video / briefing / in-game intro, mode', mode(m))
    for _ in range(25):
        s = cs.snapshot(m)
        if s.get('token') == 'COMANDO' and s.get('gameplay'):
            break
        md = mode(m)
        if md == 0:
            T('post', 1)          # try to select the Green Beret
            time.sleep(1.5)
            s = cs.snapshot(m)
            if s.get('token') == 'COMANDO':
                break
            T('post', 'ESC')      # still in the in-game intro: skip it
        elif md == 1:
            T('post', 'ESC')      # in-game menu opened by a surplus ESC: close it
        else:
            T('post', 'ESC')
        time.sleep(3)
    s = cs.snapshot(m)
    print('state:', cs.fmt(s))
    if s.get('token') != 'COMANDO':
        print('FAIL could not reach the Green Beret'); return 1
    T('restore'); time.sleep(0.5)
    if '--stay' in sys.argv:
        print('--stay: leaving the game running in Mission %d with the Green Beret selected (pid %d)' % (mission or 1, pid))
        return 0
    rc = subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'mod', 'tests', 'ingame_wheel_test.py')]).returncode
    print('step: quit through the game menu')
    T('post', 'ESC'); time.sleep(1.5)
    for _ in range(3):
        click(315, 390); time.sleep(1.5)
        click(272, 422); time.sleep(2.5)
        if not os.path.exists(f'/proc/{pid}'):
            break
    time.sleep(3)
    exited = not os.path.exists(f'/proc/{pid}')
    print(('PASS' if exited else 'FAIL') + '  game exited through its own Quit menu')
    log = open(os.path.join(ROOT, 'game', 'working', 'cec_mod.log'), 'rb').read().decode('latin1')
    print(('PASS' if 'subclass removed' in log else 'FAIL') + '  DLL saw the window close (clean shutdown)')
    return 0 if (rc == 0 and exited) else 1


if __name__ == '__main__':
    sys.exit(main())
