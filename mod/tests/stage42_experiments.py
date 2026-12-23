#!/usr/bin/env python3
"""Stage 4.2 experiments and checks (test game only: working copy, cec-test prefix, private display :73).

Needs a running Mission 1 with the Green Beret selected, started for example with
    tools/scripts/test_display.sh start; export DISPLAY=:73
    CEC_TEST_HOOKS=1 CEC_TARGET_DIAG=1 CEC_EXPERIMENT_PICK=1 python3 -I mod/tests/ingame_session.py --stay
    python3 -I mod/tests/stage42_experiments.py [race|pick|deselect|all]

race      Frame-timing hazard with ORIGINAL input only (posted key + click, as a fast player would produce):
          X and a left click on an enemy in the SAME message pass vs. ~150 ms apart. Reads the knife action's own
          state (+0x160: 2 = acting on a point, 3 = acting on an element) and target (+0x174). The order is
          cancelled right away with the player's right-click (state 4), as a player would.
pick      E1: the DLL's calls of the game's PickUnfiltered agree with the stored pick and the DLL's own
          re-evaluation; a moving soldier under a still pointer is seen by the fresh call (stored pick stale).
deselect  E2: internal Deselect in panel state 5 (test-triggered, never automatic): state 5 -> 4, the running
          order (same action object, same internal state and target) continues; refused in states 2/3/4.
select    E3: immediate internal item selection (the knapsack menu's OnCommand, test-triggered): selection changes
          within the same message; a click in the same pass now uses the NEW cursor's mask (act on the enemy);
          over a running knife order it gives state 5 without touching the order; refusals.
Reads game memory through /proc/<pid>/mem (read-only). Input: posted messages to the game window only.
"""
import os, re, struct, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, 'tools', 'scripts'))  # append: tools/scripts/re.py must not shadow the stdlib re
import cec_state as cs  # noqa: E402

LOG = os.path.join(ROOT, 'game', 'working', 'cec_mod.log')
MOUSE_OBJ, ELEMS_PTR = 0x7B7328, 0x7B72F0
KY = cs.CAM_KY
results = []


def T(*a):
    subprocess.run([os.path.join(ROOT, 'mod', 'wine_tool.sh'), 'cec_sendkey.exe', *map(str, a)], capture_output=True)


def check(ok, what):
    results.append(bool(ok)); print(('PASS  ' if ok else 'FAIL  ') + what, flush=True)


def log_text(): return open(LOG, errors='replace').read()


def log_mark(): return len(log_text())


def log_since(mark): return log_text()[mark:]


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

    def move(self, x, y, wait=0.35):
        # the game re-reads the real cursor position (e.g. after clicks, Stage 4.3 F.12): on the private display the
        # real pointer is warped too, so a parked pointer cannot pull the game's mouse elsewhere
        if os.environ.get('DISPLAY') == ':73': T('seq', 0, f'W:{int(x)},{int(y)}', f'v:{int(x)},{int(y)}')
        else: T('move', int(x), int(y))
        time.sleep(wait)

    def centre_on(self, e):
        x, y = self.pos(e); mx, my = int(x) - 320, int(y / KY) - 220
        for _ in range(8):
            self.move(320, 240, 0.25); cx, cy = self.cam(); dx, dy = mx - cx, my - cy
            if abs(dx) < 40 and abs(dy) < 40: return
            if abs(dx) >= 40: T('sendinput', 'RIGHT' if dx > 0 else 'LEFT', max(50, int(abs(dx) / 0.428 * 0.9)))
            if abs(dy) >= 40: T('sendinput', 'DOWN' if dy > 0 else 'UP', max(50, int(abs(dy) * KY / 0.666 * 0.9)))
            time.sleep(0.3)

    def centre_client(self, e):
        r = self.rect(e); return self.to_client(r[0] + r[2] // 2, r[1] + r[3] // 2)

    def snap(self): return cs.snapshot(self.m)

    def wait_state(self, want, timeout=3.0):
        t = time.time()
        while time.time() - t < timeout:
            if self.snap().get('state') == want: return True
            time.sleep(0.05)
        return False

    def to_movement(self):
        """back to panel state 2 the way a player does it: right-clicks (cancel in 4, deselect in 3/5)"""
        for _ in range(4):
            if self.snap().get('state') == 2: return True
            T('rclick', 320, 240); time.sleep(0.5)
        return self.snap().get('state') == 2


# ------------------------------------------------------------------------------------------------ race

def race(g):
    print('== race: selection key and click in the same message pass vs. later', flush=True)
    E = g.elems(); v = E.get('VIGI_COM1')
    if not v: print('skip: VIGI_COM1 not found'); return
    for label, toks, want in (('same pass', ['k:X'], 'point'), ('150 ms later', ['k:X', 'p:150'], 'element')):
        if not g.to_movement(): check(False, f'{label}: could not return to movement mode'); return
        g.centre_on(v); x, y = g.centre_client(v); g.move(x, y, 0.5)
        for attempt in (1, 2):
            s0 = g.snap()
            mark = log_mark()
            T('seq', 0, *toks, f'c:{x},{y}')
            time.sleep(0.35)
            s = g.snap()
            if s.get('action') or attempt == 2: break
            # the game ignored the click entirely (known: first click after a menu change); redo the whole sequence
            print(f'  {label}: click not applied by the game (state {s.get("state")}, no order); repeating once', flush=True)
            g.to_movement(); g.move(x, y, 0.5)
        astate, atgt = s.get('astate'), s.get('atarget')
        got = 'point' if astate == 2 else 'element' if astate == 3 else f'state {astate}'
        clicklog = [l for l in log_since(mark).splitlines() if '] click:' in l]
        print(f'  {label}: before state={s0.get("state")} cursor={s0.get("cursor")}; after state={s.get("state")} '
              f'action={s.get("action")} astate={astate} target={(atgt or 0):#x} (VIGI_COM1={v:#x})', flush=True)
        for l in clicklog: print('   ', l.strip()[:220])
        check(s.get('action') == 'ClassAUAcuchillar', f'{label}: the click armed the NEW selection (knife) - {s.get("action")}')
        check(got == want and (want == 'point' or atgt == v),
              f'{label}: knife received an act-on-{got} order (expected {want}: the click\'s pick was filtered with the '
              f'{"previous (ARROW) cursor mask" if want == "point" else "knife cursor mask"})')
        if want == 'point':
            check(any('selection change queued ahead' in l for l in clicklog), f'{label}: DLL click diagnostic flagged the stale-mask click')
        T('rclick', 320, 240); time.sleep(0.4)  # player cancel (state 4)
        g.wait_state(2, 3.0)
        g.to_movement()


# ------------------------------------------------------------------------------------------------ pick (E1)

def pick(g):
    print('== pick (E1): game PickUnfiltered called by the DLL', flush=True)
    txt = log_text()
    if 'experiment E1 (game pick call): code and vtable verified' not in txt:
        check(False, 'E1 enabled and verified (start with CEC_TARGET_DIAG=1 CEC_EXPERIMENT_PICK=1)'); return
    check(True, 'E1 code/vtable verification passed at runtime')
    E = g.elems()
    g.to_movement()
    for name in ('VIGI_COM1', 'COMANDO', 'CAMION', 'ALBERGUE01'):
        e = E.get(name)
        if not e: continue
        # Mark BEFORE moving the camera: lines are written on change only, and centring alone may already put the
        # element under the pointer. A line only counts if it was written during this probe AND its fresh point lies
        # inside the element's rectangle as read now (no stale or unrelated line can pass).
        mark = log_mark()
        g.centre_on(e); x, y = g.centre_client(e); g.move(x, y, 0.6)
        r = g.rect(e); ok = False; got = 'no pick line during this probe'
        for l in reversed([l for l in log_since(mark).splitlines() if '] pick:' in l]):
            m = re.search(r'call@stored=(\S+) stored=(\S+) live=(\S+) call@fresh=(\S+)', l)
            fp = re.search(r'fresh point \((-?\d+),(-?\d+)\)', l)
            if not (m and fp): continue
            fx, fy = int(fp.group(1)), int(fp.group(2))
            inside = r[0] <= fx < r[0] + r[2] and r[1] <= fy < r[1] + r[3]
            got = f'{m.groups()} fresh point ({fx},{fy}) inside {name} rect: {inside}'
            ok = inside and m.group(1) == m.group(2) == m.group(3) == m.group(4) and m.group(1).startswith(name)
            break
        check(ok, f'{name}: game call == stored pick == DLL re-evaluation ({got})')
    # ground beside the sentry
    v = E['VIGI_COM1']; g.centre_on(v); r = g.rect(v); mark = log_mark(); g.move(*g.to_client(r[0] - 40, r[1] + r[3] + 30), 0.6)
    lines = [l for l in log_since(mark).splitlines() if '] pick:' in l]
    m = re.search(r'call@stored=(\S+) stored=(\S+) live=(\S+)', lines[-1]) if lines else None
    check(m and m.group(1) == m.group(2) == m.group(3) == '-', f'ground: all three report no element ({m.groups() if m else "-"})')
    # statistics line
    st = re.findall(r'pick experiment: (\d+) calls, (\d+) differ from the game.s stored pick \(stale included\), '
                    r'(\d+) from the DLL re-evaluation; mean ([\d.]+) us', log_text())
    if st:
        n, d1, d2, us = st[-1]
        check(int(d2) == 0, f'statistics: {n} calls, {d2} disagreements with the DLL re-evaluation, {d1} differ from the stored pick (stale moments); mean {us} us')


def pick_moving(g, seconds=120):
    """still pointer on a patrol route: does the fresh game call see the soldier while the stored pick is stale?
    The pointer is placed ahead of the patrol and then left still; if the patrol does not cross within 12 s the
    pointer is re-placed ahead of it (only lines written after the latest placement count)."""
    print('== pick (E1): moving soldier under a still pointer', flush=True)
    E = g.elems()
    pats = [n for n in E if n.startswith('PATR_') or n.startswith('pat_')]
    if not pats: check(False, 'no patrol found'); return
    name = pats[0]; e = E[name]
    t0 = time.time(); seen = stale = 0; tries = 0
    while time.time() - t0 < seconds and not seen:
        tries += 1
        g.centre_on(e)
        x0, y0 = g.pos(e); time.sleep(0.5); x1, y1 = g.pos(e)
        vx, vy = (x1 - x0) / 0.5, (y1 - y0) / 0.5
        if abs(vx) + abs(vy) < 1: time.sleep(2); continue      # standing still (turning point): try again
        r = g.rect(e); cx, cy = r[0] + r[2] // 2 + int(vx * 2.0), r[1] + r[3] // 2 + int(vy / KY * 2.0)
        px, py = g.to_client(cx, cy)
        if not (5 < px < 630 and 50 < py < 400): time.sleep(1); continue
        g.move(px, py, 0.3); mark = log_mark()                 # pointer is still from here on
        t = time.time()
        while time.time() - t < 12 and not seen:
            time.sleep(0.25)
            for l in log_since(mark).splitlines():
                if '] pick:' not in l: continue
                if f'call@fresh={name}' in l: seen += 1
                if f'call@fresh={name}' in l and 'stored=-' in l: stale += 1
    check(seen > 0, f'{name} crossing a still pointer: seen by the game pick called now ({seen} lines, {tries} placements)')
    print(f'  stored pick did not see it while the call did: {stale} lines')


# ------------------------------------------------------------------------------------------------ deselect (E2)

def deselect(g):
    print('== deselect (E2): internal Deselect, state 5 only', flush=True)
    if 'CEC_TEST_HOOKS=1' not in log_text(): check(False, 'needs CEC_TEST_HOOKS=1'); return
    g.to_movement()
    # refused in state 2 and 3
    for setup, st in (([], 2), (['k:X'], 3)):
        if setup: T('seq', 0, *setup); time.sleep(0.4)
        s0 = g.snap(); mark = log_mark(); T('seq', 0, 'm:CEC_TEST_INTERNAL_DESELECT'); time.sleep(0.4); s1 = g.snap()
        ok = s0.get('state') == st and (s1.get('state'), s1.get('sel'), s1.get('armed')) == (s0.get('state'), s0.get('sel'), s0.get('armed'))
        check(ok and 'refused' in log_since(mark), f'refused in state {st}: panel unchanged ({s1.get("state")}, sel {s1.get("sel")})')
    g.to_movement()
    # armed knife walking to a ground point (state 4), then G -> state 5, then internal Deselect
    E = g.elems(); c = E['COMANDO']; g.centre_on(c)
    cx, cy = g.centre_client(c); tx, ty = max(60, cx - 220), cy  # west: the eastward walk failed in 4.1
    T('seq', 0, 'k:X', 'p:150', f'c:{tx},{ty}'); time.sleep(0.5)
    s4 = g.snap()
    if not (s4.get('state') == 4 and s4.get('action') == 'ClassAUAcuchillar'):
        check(False, f'setup: knife order on the ground (got state {s4.get("state")}, {s4.get("action")})'); return
    T('post', 'G'); time.sleep(0.4)
    s5 = g.snap()
    check(s5.get('state') == 5 and s5.get('sel') == 1 and s5.get('armed') == 7, f'setup: G gives state 5 over the armed knife ({s5.get("state")})')
    act5 = g.m.u32(s5['unit'] + cs.U_ACTION)
    p0 = g.pos(c); mark = log_mark()
    T('seq', 0, 'm:CEC_TEST_INTERNAL_DESELECT'); time.sleep(0.25)
    s = g.snap(); act = g.m.u32(s['unit'] + cs.U_ACTION); p1 = g.pos(c); time.sleep(0.3); p2 = g.pos(c)
    print('   ', [l.strip()[:200] for l in log_since(mark).splitlines() if 'E2' in l or 'deselect' in l.lower()])
    check(s.get('state') == 4 and s.get('armed') == 7 and s.get('sel') == 0, f'state 5 -> 4, knife still armed, nothing selected ({s.get("state")}, armed {s.get("armed")}, sel {s.get("sel")})')
    check(act == act5 and s.get('action') == 'ClassAUAcuchillar' and s.get('astate') == s5.get('astate') and s.get('atarget') == s5.get('atarget'),
          f'the running order is untouched (same action object {act:#x}, internal state {s.get("astate")}, target {s.get("atarget"):#x})')
    moved = abs(p2[0] - p1[0]) + abs(p2[1] - p1[1])
    check(moved > 2 or abs(p1[0] - p0[0]) + abs(p1[1] - p0[1]) > 2, f'the Green Beret is still walking ({moved:.1f} units in 0.3 s)')
    time.sleep(0.2)
    check(s.get('cursor') in (1, 2, 3) or g.snap().get('cursor') in (1, 2, 3), f'unit cursor set restored to the knife\'s ({g.snap().get("cursor")})')
    # refused in state 4
    mark = log_mark(); T('seq', 0, 'm:CEC_TEST_INTERNAL_DESELECT'); time.sleep(0.3)
    s = g.snap()
    check(s.get('state') == 4 and 'refused' in log_since(mark), f'refused in state 4 (would be the cancel branch of the right-click): state {s.get("state")}, order {s.get("action")}')
    g.to_movement()


def select(g):
    print('== select (E3): immediate internal item selection', flush=True)
    if 'CEC_TEST_HOOKS=1' not in log_text(): check(False, 'needs CEC_TEST_HOOKS=1'); return
    g.to_movement()
    mark = log_mark(); T('seq', 0, 'm:CEC_TEST_INTERNAL_SELECT,7'); time.sleep(0.4)
    l = [x for x in log_since(mark).splitlines() if 'test hook E3' in x]
    check(l and 'CALLED' in l[-1] and 'after state=3 sel=CUCHILLO' in l[-1],
          f'state 2: knife selected within the same message ({l[-1].split("): ", 1)[-1][:120] if l else "no log"})')
    mark = log_mark(); T('seq', 0, 'm:CEC_TEST_INTERNAL_SELECT,7'); time.sleep(0.3)
    check('refused (already selected or armed)' in log_since(mark) and g.snap().get('state') == 3, 'refused for the already selected item (toggle/cancel branch never used)')
    mark = log_mark(); T('seq', 0, 'm:CEC_TEST_INTERNAL_SELECT,5'); time.sleep(0.3)
    check('not allowed' in log_since(mark), 'refused for other items')
    g.to_movement()
    # the race again, with the immediate call instead of a queued hot key
    E = g.elems(); v = E.get('VIGI_COM1')
    g.centre_on(v); x, y = g.centre_client(v); g.move(x, y, 0.5)
    T('seq', 0, 'm:CEC_TEST_INTERNAL_SELECT,7', f'c:{x},{y}'); time.sleep(0.35)
    s = g.snap()
    check(s.get('action') == 'ClassAUAcuchillar' and s.get('astate') == 3 and s.get('atarget') == v,
          f'same pass, immediate selection: knife acts on the ENEMY (astate {s.get("astate")}, target {s.get("atarget") or 0:#x}; '
          f'the queued hot key gave act-on-point)')
    T('rclick', 320, 240); time.sleep(0.4); g.wait_state(2, 3.0); g.to_movement()
    # over a running knife order: state 5, order untouched, back with E2
    c = E['COMANDO']; g.centre_on(c); cx, cy = g.centre_client(c)
    T('seq', 0, 'k:X', 'p:150', f'c:{max(60, cx - 220)},{cy}'); time.sleep(0.5)
    s4 = g.snap()
    if not (s4.get('state') == 4 and s4.get('action') == 'ClassAUAcuchillar'):
        check(False, f'setup: knife order on the ground (state {s4.get("state")})'); return
    act = g.m.u32(s4['unit'] + cs.U_ACTION); p0 = g.pos(c)
    T('seq', 0, 'm:CEC_TEST_INTERNAL_SELECT,1'); time.sleep(0.3)
    s5 = g.snap(); p1 = g.pos(c)
    check(s5.get('state') == 5 and s5.get('sel') == 1 and s5.get('armed') == 7 and g.m.u32(s5['unit'] + cs.U_ACTION) == act
          and s5.get('astate') == s4.get('astate'), f'running knife order + pistol: state 5, same order object, order continues')
    check(abs(p1[0] - p0[0]) + abs(p1[1] - p0[1]) > 2, 'the Green Beret kept walking')
    T('seq', 0, 'm:CEC_TEST_INTERNAL_DESELECT'); time.sleep(0.3)
    s = g.snap()
    check(s.get('state') == 4 and s.get('armed') == 7 and g.m.u32(s['unit'] + cs.U_ACTION) == act, 'E2 returns to the knife order (state 4), order untouched')
    g.to_movement()


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else 'all'
    g = Game()
    s = g.snap()
    if s.get('token') != 'COMANDO': sys.exit('select the Green Beret first')
    if what in ('race', 'all'): race(g)
    if what in ('pick', 'all'): pick(g); pick_moving(g)
    if what in ('deselect', 'all'): deselect(g)
    if what in ('select', 'all'): select(g)
    n_ok = sum(results); print(f'{n_ok}/{len(results)} stage 4.2 experiment checks passed', flush=True)
    return 0 if n_ok == len(results) else 1


if __name__ == '__main__':
    sys.exit(main())
