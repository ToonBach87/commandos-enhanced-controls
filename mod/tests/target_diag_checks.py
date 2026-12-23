#!/usr/bin/env python3
"""Stage 4.1 automated checks for the read-only target diagnostics (CEC_TARGET_DIAG=1).

Needs a running test game in Mission 1 with the Green Beret selected and the diagnostics on, e.g.:
    tools/scripts/test_display.sh start; export DISPLAY=:73
    mod/deploy_test.sh install
    CEC_TARGET_DIAG=1 python3 -I mod/tests/ingame_session.py --stay
    python3 -I mod/tests/target_diag_checks.py

Drives the game only with posted mouse moves, the original hot keys X/G and right-clicks (to return to movement
mode, as a player would), and arrow keys for the camera. Reads game memory through /proc/<pid>/mem (read-only).
Each check hovers an element (positions from the element's own map-pixel rectangle) and compares the DLL's logged
classification with the expected class, and checks that hovering alone never changed the panel state.
"""
import os, re, struct, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, 'tools', 'scripts'))  # append: tools/scripts/re.py must not shadow the stdlib re
import cec_state as cs  # noqa: E402

LOG = os.path.join(ROOT, 'game', 'working', 'cec_mod.log')
MOUSE_OBJ, ELEMS_PTR = 0x7B7328, 0x7B72F0       # F.10
KY = cs.CAM_KY
results = []


def T(*a):
    subprocess.run([os.path.join(ROOT, 'mod', 'wine_tool.sh'), 'cec_sendkey.exe', *map(str, a)], capture_output=True)


class Game:
    def __init__(self):
        self.pid = cs.find_pid()
        if not self.pid: sys.exit('no running comandos.exe')
        self.m = cs.Mem(self.pid)

    def elems(self):
        em = self.m.u32(ELEMS_PTR); n, arr = self.m.u32(em + 0x1DC), self.m.u32(em + 0x1E0)
        out = {}
        for i in range(min(n, 1000)):
            e = self.m.u32(arr + 4 * i)
            if e and e != 0xFFFFFFFF: out.setdefault(self.m.cstr(e + 0x14, 20), e)
        return out

    def rect(self, e): return struct.unpack('<4i', self.m.read(e + 0xE8, 16))
    def pos(self, e): return struct.unpack('<ff', self.m.read(e + 8, 8))

    def cam(self):
        vp = struct.unpack('<ii', self.m.read(MOUSE_OBJ + 0x11C, 8)); pt = struct.unpack('<ii', self.m.read(MOUSE_OBJ + 0x164, 8))
        return pt[0] - vp[0], pt[1] - vp[1]

    def to_client(self, mx, my):
        cx, cy = self.cam(); return mx - cx + 2, my - cy + 45 + 2

    def move(self, x, y, wait=0.35): T('move', int(x), int(y)); time.sleep(wait)

    def centre_on(self, e):
        """camera so that the element is near the view centre (arrow keys, like a player)"""
        x, y = self.pos(e); mx, my = int(x) - 320, int(y / KY) - 220
        for _ in range(8):
            self.move(320, 240, 0.25); cx, cy = self.cam(); dx, dy = mx - cx, my - cy
            if abs(dx) < 40 and abs(dy) < 40: return
            if abs(dx) >= 40: T('sendinput', 'RIGHT' if dx > 0 else 'LEFT', max(50, int(abs(dx) / 0.428 * 0.9)))
            if abs(dy) >= 40: T('sendinput', 'DOWN' if dy > 0 else 'UP', max(50, int(abs(dy) * KY / 0.666 * 0.9)))
            time.sleep(0.3)

    def hover(self, e, centre=True):
        if centre: self.centre_on(e)
        r = self.rect(e); self.move(*self.to_client(r[0] + r[2] // 2, r[1] + r[3] // 2))

    def panel(self):
        s = cs.snapshot(self.m); return (s.get('state'), s.get('sel'), s.get('armed'), s.get('action'))


def last_target():
    lines = [l for l in open(LOG, errors='replace').read().splitlines() if '] target: ' in l]
    if not lines: return None, ''
    body = lines[-1].split('] target: ', 1)[1]; mm = re.match(r'(\S+) \(live (\S+)\)', body)
    return (mm.group(1) if mm else None), body


def check(ok, what):
    results.append(bool(ok)); print(('PASS  ' if ok else 'FAIL  ') + what, flush=True)


def expect_hover(g, name, expected, tag=''):
    before = g.panel()
    g.hover(g.elems()[name])
    cls, body = last_target()
    after = g.panel()
    pick = re.search(r'unfiltered=(\S+?)[\[ ]', body)
    check(cls == expected, f'{name}{tag}: classified {cls} (expected {expected}); game pick {pick and pick.group(1)}')
    check(before == after, f'{name}{tag}: hovering did not change panel/selection/order {after}')


def main():
    g = Game()
    _, body = last_target()
    if 'CEC_TARGET_DIAG=1' not in open(LOG, errors='replace').read(): sys.exit('start the game with CEC_TARGET_DIAG=1')
    s = cs.snapshot(g.m)
    if s.get('token') != 'COMANDO': sys.exit('select the Green Beret first')
    if s.get('state') != 2: T('rclick', 320, 240); time.sleep(0.4)
    E = g.elems()
    for n in ('VIGI_COM1', 'COMANDO', 'LANCHERO', 'CAMION', 'ALBERGUE01', 'BARRIL1'):
        if n not in E: sys.exit(f'element {n} not found: run in Mission 1')
    # 1) the same enemy in movement mode, knife selected, pistol selected: class never depends on the action
    expect_hover(g, 'VIGI_COM1', 'enemy-alive', ' / movement mode')
    T('post', 'X'); time.sleep(0.4); expect_hover(g, 'VIGI_COM1', 'enemy-alive', ' / knife selected')
    T('post', 'G'); time.sleep(0.4); expect_hover(g, 'VIGI_COM1', 'enemy-alive', ' / pistol selected')
    r = g.rect(g.elems()['VIGI_COM1']); g.move(*g.to_client(r[0] - 40, r[1] + r[3] + 30))
    cls, _ = last_target(); check(cls == 'ground', f'ground beside VIGI_COM1 / pistol selected: {cls}')
    T('rclick', 320, 240); time.sleep(0.5)
    check(g.panel()[0] == 2, 'back to movement mode after the player right-click')
    # 2) other classes
    expect_hover(g, 'COMANDO', 'selected-commando')
    expect_hover(g, 'LANCHERO', 'friendly-commando')
    expect_hover(g, 'CAMION', 'object')
    expect_hover(g, 'BARRIL1', 'object')
    expect_hover(g, 'ALBERGUE01', 'building')
    # 3) interface: top bar and notebook strip (the game's world mouse does not follow there)
    for name, (x, y) in (('top bar', (300, 20)), ('notebook strip', (625, 150))):
        g.move(320, 240); g.move(x, y); cls, _ = last_target()
        check(cls == 'interface', f'{name}: classified {cls} (expected interface)')
    g.move(320, 240)
    # 4) performance line present and within budget
    perf = re.findall(r'target diag: \d+ evaluations .*?mean (\d+) us, max (\d+) us', open(LOG, errors='replace').read())
    if perf:
        mean, mx = map(int, perf[-1]); check(mean < 2000, f'evaluation cost: mean {mean} us, max {mx} us (budget: mean < 2000 us per 50 ms)')
    else:
        print('note: no performance line yet (written every 600 evaluations = 30 s)')
    n_ok = sum(results); print(f'{n_ok}/{len(results)} target diagnostic checks passed')
    return 0 if n_ok == len(results) else 1


if __name__ == '__main__':
    sys.exit(main())
