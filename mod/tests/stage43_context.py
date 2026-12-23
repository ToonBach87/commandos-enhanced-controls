#!/usr/bin/env python3
"""Stage 4.3 in-game checks: automatic contextual selection through the game's own OnCommand / Deselect
(test game only: working copy, cec-test prefix, private display :73).

Needs a running Mission 1 with the Green Beret selected, started for example with
    tools/scripts/test_display.sh start; export DISPLAY=:73
    CEC_TEST_HOOKS=1 CEC_TARGET_DIAG=1 python3 -I mod/tests/ingame_session.py --stay
    python3 -I mod/tests/stage43_context.py [hover|classes|player|wheel|orders|moving|timing|
                                                                  other|life|all|disabled]

CEC_TARGET_DIAG=1 makes the DLL log every change of the contextual decision (the checks read those lines).
'disabled' is for a session started with CEC_CONTEXT=0 or CEC_INTERNAL=0: hovering must change nothing.
Never shoots: pistol clicks on soldiers or points are not used (a pistol click on a point aims/fires, Unknown);
knife orders are cancelled with the player's right-click straight away. Game memory is read through
/proc/<pid>/mem (read-only); input is posted to the game window (cec_sendkey). Because the game re-reads the real
cursor position (e.g. after a click), every hover also warps the PRIVATE display's pointer (refused elsewhere).
"""
import os, re, struct, subprocess, sys, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402  (Game helpers; appends tools/scripts itself)
from stage42_experiments import T, check, cs, log_mark, log_since, KY, ROOT  # noqa: E402

KNIFE, PISTOL = 0x07, 0x01
KNAP_KNIFE, KNAP_PISTOL = (545, 348), (600, 412)
CURSOR_REC = 0x7B3638
SENTRY, TRUCK, HUT, BARREL, FRIEND = 'VIGI_COM1', 'CAMION', 'ALBERGUE01', 'BARRIL1', 'LANCHERO'
notes = []


def ctx_lines(mark):
    return [l for l in log_since(mark).splitlines() if '] context:' in l]


def click_lines(mark):
    return [l for l in log_since(mark).splitlines() if '] click:' in l]


def calls(mark):
    return [l for l in ctx_lines(mark) if re.search(r'-> (select|deselect)', l)]


def stamp(line):
    m = re.match(r'\[\s*([0-9.]+)\]', line.strip())
    return float(m.group(1)) if m else None


def calls_before(mark, click_line):
    t = stamp(click_line) if click_line else None
    return [l for l in calls(mark) if t is not None and stamp(l) is not None and stamp(l) <= t]


def note(s):
    notes.append(s); print('  ' + s, flush=True)


if os.environ.get('DISPLAY') != ':73':
    sys.exit('run on the private test display (DISPLAY=:73): the test warps that display\'s pointer')


class G(X.Game):
    rest = (320, 240)  # where right-clicks and the parked pointer go (set to a ground point by setup)
    resends = 0        # hover moves sent again because the helper launch stalled (harness, not the DLL)

    def to_movement(self):
        for _ in range(4):
            if self.snap().get('state') == 2: return True
            T('seq', 0, f'W:{self.rest[0]},{self.rest[1]}', f'r:{self.rest[0]},{self.rest[1]}'); time.sleep(0.5)
        return self.snap().get('state') == 2

    def cursor(self):
        rec = self.m.u32(CURSOR_REC)
        np_ = self.m.u32(rec + 8) if rec else 0
        return self.m.cstr(np_, 24) if np_ else '?'

    def wait(self, cond, timeout=1.5):
        t = time.time()
        while time.time() - t < timeout:
            s = self.snap()
            if cond(s): return s, round((time.time() - t) * 1000)
            time.sleep(0.02)
        return self.snap(), None

    def hold(self, cond, secs=1.0):
        """cond stays true for secs"""
        t = time.time()
        while time.time() - t < secs:
            s = self.snap()
            if not cond(s): return False, s
            time.sleep(0.03)
        return True, self.snap()

    def on_screen(self, e):
        x, y = self.centre_client(e)
        return (x, y) if 20 < x < 500 and 70 < y < 400 else None

    def game_mouse(self):
        return struct.unpack('<ii', self.m.read(X.MOUSE_OBJ + 0x124, 8))  # client position as the game sees it (-2)

    def hover(self, x, y, wait=0.0, confirm=True):
        """pointer to (x, y); with confirm, returns only once the game's own mouse is there (the helper process can
        start seconds late). Interface/menu points: confirm=False (the game's world mouse does not follow there)"""
        x, y = int(x), int(y)
        for attempt in range(3 if confirm else 1):
            T('seq', 0, f'W:{x},{y}', f'v:{x},{y}')
            if not confirm: break
            t = time.time()
            ok = False
            while time.time() - t < 3:
                gx, gy = self.game_mouse()
                if abs(gx - (x - 2)) <= 1 and abs(gy - (y - 2)) <= 1: ok = True; break
                time.sleep(0.01)
            if ok: break
            G.resends += 1  # the Wine helper launch stalled (no move reached the game): moves are idempotent, resend
        else:
            if confirm: note(f'hover ({x},{y}) not confirmed by the game after 3 attempts')
        if wait: time.sleep(wait)

    def ground_near(self, e, mark_ok=None):
        """a client point near element e that the DLL classifies as ground (CEC_TARGET_DIAG=1 lines)"""
        r = self.rect(e); cx, cy = r[0] + r[2] // 2, r[1] + r[3] // 2
        for dx, dy in ((-110, 10), (110, 10), (0, 80), (-110, 80), (110, 80), (-60, -60), (60, -60), (-160, 40), (160, 40)):
            x, y = self.to_client(cx + dx, cy + dy)
            if not (40 < x < 480 and 80 < y < 380): continue
            mk = log_mark(); self.hover(x, y, 0.45)
            ln = [l for l in log_since(mk).splitlines() if '] target:' in l]
            if ln and re.search(r'target: ground \(live ground\)', ln[-1]): return x, y
            if not ln:  # unchanged class since the last line: ask the latest one
                last = [l for l in X.log_text().splitlines() if '] target:' in l]
                if last and 'target: ground (live ground)' in last[-1]: return x, y
        return None

    def sample_order(self, secs=0.7):
        """the order the click produced: first seen within secs, read again 0.3 s later (the knife shows a transient
        internal state right after the click, F.8)"""
        t = time.time()
        while time.time() - t < secs:
            s = self.snap()
            if s.get('action'):
                time.sleep(0.3)
                s2 = self.snap()
                return s2 if s2.get('action') else s
            time.sleep(0.005)
        return self.snap()

    def cancel(self):
        T('seq', 0, f'W:{self.rest[0]},{self.rest[1]}', f'r:{self.rest[0]},{self.rest[1]}'); time.sleep(0.35)
        self.to_movement()


def setup(g):
    E = g.elems()
    if SENTRY not in E: sys.exit('sentry not found')
    s = g.snap()
    if s.get('token') != 'COMANDO': sys.exit('select the Green Beret first')
    if 'CEC_TARGET_DIAG=1' not in X.log_text() and 'target diagnostics timer on' not in X.log_text():
        sys.exit('needs CEC_TARGET_DIAG=1 (decision lines)')
    g.to_movement()
    g.centre_on(E[SENTRY])
    sp = g.on_screen(E[SENTRY]); gp = g.ground_near(E[SENTRY])
    if not sp or not gp: sys.exit(f'setup: sentry {sp} / ground {gp} not usable on screen')
    g.rest = gp; g.hover(*gp, 0.3)
    print(f'  sentry at {sp}, ground at {gp}', flush=True)
    return E, sp, gp


# ------------------------------------------------------------------------------------------------ hover

def hover(g, E, sp, gp):
    print('== hover: living soldier -> knife, ground -> Move', flush=True)
    g.to_movement(); g.hover(*gp, 0.5)
    s0 = g.snap()
    mk = log_mark(); g.hover(*sp)
    s, ms = g.wait(lambda s: s.get('state') == 3 and s.get('sel') == KNIFE)
    check(ms is not None and s0.get('action') == s.get('action'),
          f'hover {SENTRY} from movement mode -> knife selected automatically in {ms} ms (state 3), no order touched')
    time.sleep(0.25)
    check('CUCHILLO' in g.cursor(), f'the game draws its own knife cursor ({g.cursor()})')
    ok, _ = g.hold(lambda s: s.get('sel') == KNIFE, 1.0)
    c = calls(mk)
    check(ok and len(c) == 1 and 'OnCommand' in c[0] and 'enemy-alive VIGI_COM1' in c[0],
          f'one call only while the pointer stays on the soldier ({len(c)} call lines)')
    mk = log_mark(); g.hover(*gp)
    s, ms = g.wait(lambda s: s.get('state') == 2 and not s.get('sel'))
    check(ms is not None and any('deselect' in l and 'Deselect' in l for l in calls(mk)),
          f'back on ground -> the automatic knife is undone (Move, state 2) in {ms} ms')
    time.sleep(0.25)
    check('CUCHILLO' not in g.cursor() and 'PISTOLA' not in g.cursor(), f'movement cursor again ({g.cursor()})')
    # interface: never automatic
    g.hover(*sp); g.wait(lambda s: s.get('sel') == KNIFE)
    mk = log_mark()
    for p in KNAP_KNIFE, (320, 20):
        g.hover(*p, 0.6, confirm=False)
        ok, s = g.hold(lambda s: s.get('state') == 3 and s.get('sel') == KNIFE, 0.8)
        check(ok and not calls(mk), f'pointer on the interface {p}: no automatic change (knife kept, {len(calls(mk))} calls)')
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)


# ------------------------------------------------------------------------------------------------ classes

def classes(g, E, sp, gp):
    print('== other target classes: original behaviour (no automatic selection, own knife undone)', flush=True)
    done = 0
    for name, cls in ((TRUCK, 'object'), (HUT, 'building'), (BARREL, 'object'), (FRIEND, 'friendly-commando'), ('COMANDO', 'selected-commando')):
        e = E.get(name)
        if not e: note(f'{name} not in this mission state: not checked'); continue
        p = g.on_screen(e)
        if not p:
            g.centre_on(e); p = g.on_screen(e)
            if not p: note(f'{name} not reachable on screen: not checked'); continue
            g.to_movement(); mk = log_mark(); g.hover(*p)
            ok, s = g.hold(lambda s: s.get('state') == 2 and not s.get('sel'), 1.0)
            lt = [l for l in ctx_lines(mk) if name in l]
            check(ok and not calls(mk), f'{name} ({cls}) from movement mode: nothing selected  {lt[-1][-120:] if lt else ""}')
            done += 1
            g.centre_on(E[SENTRY]); continue
        # on the same screen as the sentry: from the automatic knife, the element undoes it
        g.to_movement(); g.hover(*sp); g.wait(lambda s: s.get('sel') == KNIFE)
        mk = log_mark(); g.hover(*p)
        s, ms = g.wait(lambda s: s.get('state') == 2 and not s.get('sel'))
        lt = [l for l in ctx_lines(mk) if name in l]
        check(ms is not None and lt and cls in lt[0], f'{name} ({cls}) after the automatic knife: undone -> original behaviour ({ms} ms)')
        ok, _ = g.hold(lambda s: s.get('state') == 2, 0.6)
        check(ok, f'{name}: nothing selected while hovering it')
        done += 1
    if not g.on_screen(E[SENTRY]): g.centre_on(E[SENTRY])
    g.hover(*gp, 0.3)
    return done


# ------------------------------------------------------------------------------------------------ player input

def player(g, E, sp, gp):
    print('== player input is never overridden', flush=True)
    g.to_movement(); g.hover(*gp, 0.4)
    T('post', 'G'); s, _ = g.wait(lambda s: s.get('sel') == PISTOL)
    mk = log_mark(); g.hover(*sp)
    ok, s = g.hold(lambda s: s.get('sel') == PISTOL and s.get('state') == 3, 1.0)
    check(ok and not calls(mk), "player's G (pistol) kept over the soldier (no knife)")
    g.hover(*gp)
    ok, s = g.hold(lambda s: s.get('sel') == PISTOL, 0.8)
    check(ok and not calls(mk), "player's G kept over ground (not undone to Move)")
    T('seq', 0, f'W:{gp[0]},{gp[1]}', f'r:{gp[0]},{gp[1]}'); g.wait(lambda s: s.get('state') == 2)
    mk = log_mark(); g.hover(*sp)
    s, ms = g.wait(lambda s: s.get('sel') == KNIFE)
    check(ms is not None, f'after the right-click the next target is automatic again (knife on the soldier, {ms} ms)')
    T('rclick', *sp); time.sleep(0.2)
    ok, s = g.hold(lambda s: s.get('state') == 2 and not s.get('sel'), 1.2)
    check(ok, 'right-click on the soldier: the knife is not re-selected while the pointer stays on him')
    g.hover(*gp, 0.4); mk = log_mark(); g.hover(*sp)
    s, ms = g.wait(lambda s: s.get('sel') == KNIFE)
    check(ms is not None, f'leaving and returning to the soldier: knife again ({ms} ms)')
    # knapsack
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)
    T('click', *KNAP_PISTOL); s, _ = g.wait(lambda s: s.get('sel') == PISTOL)
    mk = log_mark(); g.hover(*sp)
    ok, s = g.hold(lambda s: s.get('sel') == PISTOL, 1.0)
    check(ok and not calls(mk), 'knapsack pistol kept over the soldier')
    g.to_movement()
    # X on ground kept
    g.hover(*gp, 0.4); T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE)
    mk = log_mark(); g.hover(gp[0] + 15, gp[1] + 5)
    ok, s = g.hold(lambda s: s.get('sel') == KNIFE, 1.0)
    check(ok and not calls(mk), "player's X on ground kept (not undone to Move)")
    g.to_movement()


# ------------------------------------------------------------------------------------------------ wheel

def wheel(g, E, sp, gp):
    print('== wheel with the contextual selection', flush=True)
    g.to_movement(); g.hover(*sp); g.wait(lambda s: s.get('sel') == KNIFE)
    mk = log_mark(); T('wheel', -120, 1, 0, 0)
    s, ms = g.wait(lambda s: s.get('sel') == PISTOL)
    check(ms is not None and any('(OnCommand' in l for l in log_since(mk).splitlines() if '] wheel' in l),
          'automatic knife + wheel down -> pistol (OnCommand)')
    ok, s = g.hold(lambda s: s.get('sel') == PISTOL, 1.0)
    check(ok and not calls(mk), "the wheel's choice is kept on this soldier (no automatic return to the knife)")
    T('wheel', 120, 1, 0, 0); s, ms = g.wait(lambda s: s.get('sel') == KNIFE)
    check(ms is not None, 'wheel up -> knife')
    mk = log_mark(); g.hover(*gp)
    s, ms = g.wait(lambda s: s.get('state') == 2)
    check(ms is not None, f'leaving the soldier after the wheel: back to Move on ground ({ms} ms)')
    T('wheel', 120, 1, 0, 0); g.wait(lambda s: s.get('sel') == KNIFE)
    ok, s = g.hold(lambda s: s.get('sel') == KNIFE, 1.0)
    check(ok, 'wheel on ground -> knife, kept on ground (explicit choice)')
    # a wheel choice made where no automatic default applies is explicit like a hot key: a later target change
    # (here the soldier, then the commando and ground again) never undoes it (4.3.4 runtime finding)
    mk = log_mark(); T('wheel', -120, 1, 0, 0); g.wait(lambda s: s.get('sel') == PISTOL)
    g.hover(*sp); ok1, _ = g.hold(lambda s: s.get('sel') == PISTOL, 0.8)
    cp = g.on_screen(E['COMANDO']) if E.get('COMANDO') else None
    if cp: g.hover(*cp)
    else: note('Green Beret not on screen: the commando hover of the wheel-choice check was skipped')
    ok2, _ = g.hold(lambda s: s.get('sel') == PISTOL, 0.8)
    g.hover(*gp); ok3, s = g.hold(lambda s: s.get('sel') == PISTOL, 0.8)
    check(ok1 and ok2 and ok3 and not calls(mk), "wheel pistol on ground kept over a soldier, the commando and ground "
          f"(never undone automatically) {ok1, ok2, ok3}")
    g.to_movement()


# ------------------------------------------------------------------------------------------------ orders

def orders(g, E, sp, gp):
    print('== ongoing orders: never cancelled, redirected or interrupted', flush=True)
    c = E['COMANDO']
    g.to_movement()
    home = g.pos(c)
    # plain move (Goto): knife over it on the soldier, back to the walk on ground. One timed sequence (the helper
    # process can start seconds late); evidence: the DLL's before/after record of each call (same order object)
    far = (gp[0] + (150 if gp[0] < 260 else -150), gp[1] + 40)  # a walk of a few seconds
    mk = log_mark(); g.rest = far
    pos = []; stop = []
    def track():
        while not stop: pos.append((time.time(), g.pos(c))); time.sleep(0.05)
    th = threading.Thread(target=track); th.start()
    T('seq', 0, f'W:{far[0]},{far[1]}', f'c:{far[0]},{far[1]}', 'p:450', f'W:{sp[0]},{sp[1]}', f'v:{sp[0]},{sp[1]}',
      'p:450', f'W:{far[0]},{far[1]}', f'v:{far[0]},{far[1]}', 'p:300')
    stop.append(1); th.join()
    cl = calls(mk)
    sel = next((l for l in cl if 'enemy-alive VIGI_COM1 -> select' in l), None)
    des = next((l for l in cl if '-> deselect' in l and (sel is None or stamp(l) > stamp(sel))), None)
    moving_ = len(pos) > 4 and abs(pos[-1][1][0] - pos[0][1][0]) + abs(pos[-1][1][1] - pos[0][1][1]) > 5
    check(sel is not None and 'state=4->5' in sel and 'ClassAUGoto, same order object' in sel,
          f'walking + hover soldier -> knife over the walk (state 4->5), same order object  {(sel or "")[11:120]}')
    check(des is not None and 'state=5->4' in des and 'ClassAUGoto, same order object' in des and moving_,
          f'hover ground again -> back to the walk (Deselect 5->4), same order object, the walk went on  {(des or "")[11:120]}')
    g.rest = gp; g.cancel()
    g.to_movement()
    # knife order on a ground point: armed knife; ground cannot offer Move (limitation); wheel cycles over it
    g.hover(*gp, 0.3); mk = log_mark()
    T('seq', 0, f'W:{gp[0]},{gp[1]}', 'k:X', f'c:{far[0]},{far[1]}', f'W:{gp[0]},{gp[1]}', f'v:{gp[0]},{gp[1]}', 'p:300')
    s, _ = g.wait(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 1.0)
    act = g.m.u32(s['unit'] + cs.U_ACTION) if s.get('unit') else 0
    ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE and not s.get('sel'), 0.8)
    lt = [l for l in ctx_lines(mk) if 'move-not-selectable-over-armed-item' in l]
    check(ok and lt and not calls(mk), 'knife order + ground: armed knife kept, Move not selectable (limitation logged, nothing done)')
    g.hover(*sp)
    ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE and not s.get('sel'), 0.8)
    check(ok, 'knife order + soldier: knife already armed, nothing to do')
    T('wheel', -120, 1, 0, 0); s5, ms = g.wait(lambda s: s.get('state') == 5 and s.get('sel') == PISTOL)
    check(ms is not None and g.m.u32(s5['unit'] + cs.U_ACTION) == act, 'wheel down during the knife order -> pistol over it, same order')
    T('wheel', 120, 1, 0, 0); s4, ms = g.wait(lambda s: s.get('state') == 4 and not s.get('sel'))
    check(ms is not None and g.m.u32(s4['unit'] + cs.U_ACTION) == act, 'wheel up -> back to the armed knife (Deselect), same order')
    # idle armed state after arrival
    t0 = time.time()
    while time.time() - t0 < 12:
        a = g.pos(c); time.sleep(0.4); b = g.pos(c)
        if abs(a[0] - b[0]) + abs(a[1] - b[1]) < 0.5: break
    s = g.snap()
    if s.get('state') == 4 and s.get('armed') == KNIFE:
        T('wheel', -120, 1, 0, 0); s5, ms1 = g.wait(lambda s: s.get('state') == 5 and s.get('sel') == PISTOL)
        T('wheel', 120, 1, 0, 0); s4, ms2 = g.wait(lambda s: s.get('state') == 4 and not s.get('sel') and s.get('armed') == KNIFE)
        check(ms1 is not None and ms2 is not None, 'after arrival (idle armed knife): wheel -> pistol, wheel -> back to the knife')
    else:
        note(f'knife order ended differently after arrival: {cs.fmt(s)[:100]}')
    g.cancel()
    # back home
    g.hover(*gp, 0.3)
    hx, hy = g.to_client(int(home[0]), int(home[1] / KY))
    if 40 < hx < 480 and 80 < hy < 380:
        T('seq', 0, f'W:{hx},{hy}', f'c:{hx},{hy}'); time.sleep(3)
    g.to_movement()


# ------------------------------------------------------------------------------------------------ moving soldier

def moving(g, E, sp, gp, seconds=150):
    print('== a soldier walking under a still pointer', flush=True)
    pats = [n for n in E if n.startswith('PATR_') or n.startswith('pat_')]
    if not pats: check(False, 'no patrol found'); return
    g.to_movement()
    name = pats[0]; e = E[name]
    t0 = time.time(); sel = desel = None; tries = 0
    while time.time() - t0 < seconds and not (sel and desel):
        tries += 1
        g.centre_on(e)
        x0, y0 = g.pos(e); time.sleep(0.5); x1, y1 = g.pos(e)
        vx, vy = (x1 - x0) / 0.5, (y1 - y0) / 0.5
        if abs(vx) + abs(vy) < 1: time.sleep(2); continue
        r = g.rect(e); cx, cy = r[0] + r[2] // 2 + int(vx * 2.0), r[1] + r[3] // 2 + int(vy / KY * 2.0)
        px, py = g.to_client(cx, cy)
        if not (20 < px < 500 and 70 < py < 400): time.sleep(1); continue
        g.to_movement(); g.hover(px, py, 0.3); mk = log_mark()
        t = time.time()
        while time.time() - t < 12 and not (sel and desel):
            time.sleep(0.1)
            lines = ctx_lines(mk)
            if not sel:
                sel = next((l for l in lines if f'enemy-alive {name} -> select' in l), None)
            elif not desel:
                after = lines[lines.index(sel) + 1:] if sel in lines else []
                desel = next((l for l in after if '-> deselect' in l), None)
    check(sel is not None, f'{name} walks under the still pointer -> knife selected ({tries} placements)  {(sel or "")[:110]}')
    check(desel is not None, f'{name} walks away -> back to Move  {(desel or "")[:110]}')
    g.to_movement()
    g.centre_on(E[SENTRY])


# ------------------------------------------------------------------------------------------------ click timing

def timing(g, E, sp, gp):
    print('== cursor/click consistency (section 9)', flush=True)
    c = E['COMANDO']
    home = g.pos(c)

    pts = {'sp': sp, 'gp': gp}

    def go_home():
        """the trials walk the Green Beret a little towards the sentry: walk him back, re-centre on the sentry"""
        g.to_movement()
        if abs(g.pos(c)[0] - home[0]) + abs(g.pos(c)[1] - home[1]) > 8:
            g.centre_on(c)
            hx, hy = g.to_client(int(home[0]), int(home[1] / KY))
            if 20 < hx < 500 and 70 < hy < 400:
                g.rest = (hx, hy); T('seq', 0, f'W:{hx},{hy}', f'c:{hx},{hy}'); time.sleep(0.4)
                t0 = time.time()
                while time.time() - t0 < 10:
                    a = g.pos(c); time.sleep(0.3); b = g.pos(c)
                    if abs(a[0] - b[0]) + abs(a[1] - b[1]) < 0.5: break
            else:
                note(f'home {hx},{hy} off screen after centring on the Green Beret; not walked back')
            g.to_movement()
            g.centre_on(E[SENTRY])
            pts['sp'] = g.on_screen(E[SENTRY]) or pts['sp']
            pts['gp'] = g.ground_near(E[SENTRY]) or pts['gp']
            g.rest = pts['gp']

    def trial(label, toks, settle=None):
        go_home(); g.hover(*pts['gp'], 0.35)
        if settle: settle()
        mk = log_mark(); T('seq', 0, *[t.format(**{'sx': pts['sp'][0], 'sy': pts['sp'][1], 'gx': pts['gp'][0], 'gy': pts['gp'][1]}) for t in toks])
        s = g.sample_order(0.7)
        res = (s.get('action'), s.get('astate'), s.get('atarget'), s.get('armed'), s.get('sel'), s.get('state'))
        cl = [l for l in click_lines(mk) if 'cursor drawn=' in l]
        before = calls_before(mk, cl[0] if cl else None)
        g.cancel()
        return res, cl, before

    v = E[SENTRY]
    # hover transition then click, at increasing delays
    rows = []
    for d in (0, 10, 25, 40, 60, 100, 150, 200):
        toks = (['W:{sx},{sy}', 'c:{sx},{sy}'] if d == 0 else ['W:{sx},{sy}', 'v:{sx},{sy}', f'p:{d}', 'c:{sx},{sy}'])
        res, cl, cc = trial(f'hover+click {d} ms', toks)
        knife = res[0] == 'ClassAUAcuchillar'
        # the record-based verdict field ('| MISMATCH', '| EARLY'); 4.5 adds 'seen=... SEEN-MISMATCH', a separate rating
        mism = [l for l in cl if '| MISMATCH' in l or '| EARLY' in l]
        rows.append((d, res[0], res[1], knife, bool(mism), bool(cc), bool([l for l in cl if '| MISMATCH' in l])))
        print(f'  hover then click after {d:>3} ms: order={res[0]} astate={res[1]} target={"sentry" if res[2] == v else res[2]} '
              f'auto-call-before-click={bool(cc)} click-line={re.search(r"\| (consistent|EARLY|MISMATCH)", cl[0]).group(1) if cl else "-"}', flush=True)
        for l in cl: print('     ', l.strip()[:230])
    same_pass = rows[0]
    check(not same_pass[3] and not same_pass[5] and not same_pass[4],
          'hover + click in the same message pass: no automatic change before the click; the click executes what was '
          f'drawn (original: walk towards the soldier, {same_pass[1]})')
    # Stage 4.4 (D59): EARLY covers the two renders before a new cursor shape is on screen; with the Stage 4.3 timing
    # rule (CEC_CTX_MOTION=0) the change comes about one frame later, so a 150 ms click may still be flagged EARLY
    late = [r for r in rows if r[0] >= 150]
    check(all(r[3] and r[2] == 3 for r in late) and all(not r[4] for r in late if r[0] >= 200),
          'hover, then click after >= 150 ms: knife executed on the soldier; from 200 ms rated consistent (no EARLY/MISMATCH)')
    check(not any(r[6] for r in rows), 'no automatic hover click executed an item different from the cursor the game had resolved (mask consistency)')
    note(f'hover->click delays (ms) whose click the DLL flagged EARLY (made within the frame that drew the automatic change): {[r[0] for r in rows if r[4] and not r[6]]}')
    # wheel then immediate click (player's G first, so the soldier keeps the pistol; never fires)
    def g_then_settle():
        g.hover(*pts['sp'], 0.3); T('post', 'G'); g.wait(lambda s: s.get('sel') == PISTOL)
    res, cl, cc = trial('wheel+click', ['w:120', 'c:{sx},{sy}'], g_then_settle)
    check(res[0] == 'ClassAUAcuchillar' and res[1] == 3 and res[2] == v,
          f'G, then wheel up and click in the same pass: the knife (the wheel choice) acts on the soldier ({res[0]}/{res[1]})')
    print('     ', (cl[0].strip()[:230] if cl else 'no click line'))
    note('wheel then click in the same pass: ' + ('flagged MISMATCH (drawn ' + re.search(r'cursor drawn=(\S+)', cl[0]).group(1)
         + ', executed knife: the wheel choice, before its cursor was drawn)' if cl and '| MISMATCH' in cl[0] else 'consistent'))
    # rapid wheel direction changes then click (on ground: knife walk to the point)
    res, cl, cc = trial('wheel burst+click', ['w:120', 'w:-120', 'w:120', 'c:{gx},{gy}'])
    check(res[0] == 'ClassAUAcuchillar' and res[1] == 2, f'wheel up, down, up then click on ground: knife act-on-point ({res[0]}/{res[1]})')
    # hot key then click (ground: knife walk), no automatic change in between
    res, cl, cc = trial('X+click', ['k:X', 'c:{gx},{gy}'])
    check(res[0] == 'ClassAUAcuchillar' and res[1] == 2 and not cc, f'X then click on ground: knife act-on-point, no automatic change ({res[0]}/{res[1]})')
    # inventory then click
    def knap(): T('click', *KNAP_KNIFE); g.wait(lambda s: s.get('sel') == KNIFE)
    res, cl, cc = trial('knapsack+click', ['W:{gx},{gy}', 'c:{gx},{gy}'], knap)
    check(res[0] == 'ClassAUAcuchillar' and not cc, f'knapsack knife, then click on ground: knife order, no automatic change ({res[0]}/{res[1]})')
    # camera movement with the pointer still: the target under the pointer changes
    go_home(); g.hover(*pts['sp']); g.wait(lambda s: s.get('sel') == KNIFE)
    mk = log_mark(); T('sendinput', 'RIGHT', 600); time.sleep(0.5)
    s, ms = g.wait(lambda s: s.get('state') == 2, 1.5)
    lt = ctx_lines(mk)
    check(ms is not None or any('-> deselect' in l for l in lt), 'camera scrolled away under a still pointer: the automatic knife follows the new target (Move)')
    g.centre_on(E[SENTRY]); go_home()


# ------------------------------------------------------------------------------------------------ other commando, menu

def other(g, E, sp, gp):
    print('== other commando, menu', flush=True)
    g.to_movement()
    T('click', 95, 20); time.sleep(1.0); s = g.snap()
    if s.get('token') == 'COMANDO' or s.get('phase') != 'mission/ally':
        check(False, f'select another commando via the portrait ({cs.fmt(s)[:80]})'); return
    before = (s.get('state'), s.get('sel'))
    g.centre_on(E[SENTRY]); p = g.on_screen(E[SENTRY])
    mk = log_mark()
    if p: g.hover(*p, 1.0)
    s = g.snap()
    # Stage 5.7 (D121): the Marine's default over a living enemy is his knife, the Driver's the pistol
    own = {'LANCHERO': 0x07, 'CONDUC': 0x01}.get(s.get('token'))
    if own and p:
        s, ms = g.wait(lambda s: s.get('sel') == own)
        check(ms is not None and calls(mk), f"other commando ({s.get('token')}): his own default 0x{own:x} ({ms} ms)")
        g.to_movement()
    else:
        check((s.get('state'), s.get('sel')) == before and not calls(mk), f"other commando ({s.get('token')}): no automatic selection")
    T('post', 1); time.sleep(1.0)
    s = g.snap(); check(s.get('token') == 'COMANDO', 'back to the Green Beret')
    g.centre_on(E[SENTRY]); sp2 = g.on_screen(E[SENTRY])
    if sp2:
        g.hover(*sp2); s, ms = g.wait(lambda s: s.get('sel') == KNIFE)
        check(ms is not None, f'Green Beret again: contextual knife works ({ms} ms)')
    g.to_movement()
    T('post', 'ESC'); time.sleep(1.5)
    mk = log_mark()
    for p in ((200, 200), (320, 300)): g.hover(*p, 0.5, confirm=False)
    check(not calls(mk), 'menu open: no automatic call')
    T('post', 'ESC'); time.sleep(1.5)


def life(g, E, sp, gp, what):
    print(f'== after {what}', flush=True)
    py = os.path.join(ROOT, 'tools', 'vendor', 'venv', 'bin', 'python')
    out = subprocess.run([py, '-I', os.path.join(HERE, 'stage43_life.py'), what], capture_output=True, text=True).stdout
    print('  ' + out.strip().replace('\n', '\n  '))
    g2 = G(); s = g2.snap()
    if s.get('token') != 'COMANDO': check(False, f'{what}: Green Beret selected again'); return g2
    E2 = g2.elems(); g2.centre_on(E2[SENTRY]); p = g2.on_screen(E2[SENTRY]); q = g2.ground_near(E2[SENTRY])
    g2.to_movement()
    if q: g2.hover(*q, 0.4)
    ok = False
    if p:
        g2.hover(*p); s, ms = g2.wait(lambda s: s.get('sel') == KNIFE); ok = ms is not None
    check(ok, f'after {what}: new panel object, contextual knife works ({cs.fmt(g2.snap())[:70]})')
    if q: g2.hover(*q); g2.wait(lambda s: s.get('state') == 2)
    return g2


def perf(g, n=20):
    """responsiveness without diagnostics: pointer alternates between the sentry and a ground point next to him;
    the DLL logs each automatic change with the time since the pointer move (ms) and its own cost (us)"""
    print('== performance / responsiveness (diagnostics off)', flush=True)
    E = g.elems(); g.to_movement(); g.centre_on(E[SENTRY]); sp = g.on_screen(E[SENTRY])
    r = g.rect(E[SENTRY]); gp = None
    for dx, dy in ((-110, 10), (110, 10), (0, 80), (-110, 80), (110, 80)):
        q = g.to_client(r[0] + r[2] // 2 + dx, r[1] + r[3] // 2 + dy)
        if not (40 < q[0] < 480 and 80 < q[1] < 380): continue
        g.hover(*sp); g.wait(lambda s: s.get('sel') == KNIFE)
        g.hover(*q); s, ms = g.wait(lambda s: s.get('state') == 2)
        if ms is not None: gp = q; break
    if not sp or not gp: check(False, f'perf setup: sentry {sp} ground {gp}'); return
    g.rest = gp
    mk = log_mark(); lat = []; r0 = G.resends
    for i in range(n):
        g.hover(*(sp if i % 2 == 0 else gp))
        want = (lambda s: s.get('sel') == KNIFE) if i % 2 == 0 else (lambda s: s.get('state') == 2)
        s, ms = g.wait(want, 2.0)
        lat.append(ms)
        time.sleep(0.3)
    cl = calls(mk)
    after = [int(m.group(1)) for l in cl for m in [re.search(r'(\d+) ms after the last pointer move', l)] if m]
    cost = [int(m.group(1)) for l in cl for m in [re.search(r'\| (\d+) us', l)] if m]
    print(f'  perf: {len(cl)} automatic calls for {n} pointer moves; DLL: pointer move -> change '
          f'mean {sum(after) / max(1, len(after)):.0f} ms, max {max(after or [0])} ms; '
          f'cost of a deciding evaluation incl. the call mean {sum(cost) / max(1, len(cost)):.0f} us, max {max(cost or [0])} us', flush=True)
    seen = sum(x is not None for x in lat)
    if seen < n:
        note(f'perf: {n - seen} of {n} pointer moves were not observed in time (the helper process started late, its moves then '
             'arrived together; a pointer that only passes over a target correctly gives no change)')
    # a stalled helper launch makes hover() resend its move; the late original can then arrive out of order, so the
    # pointer really visits the other point for a few ms and the DLL correctly reacts to it (one extra call per resend,
    # logged a few ms after that late pointer move). Extra calls beyond the resends are DLL faults.
    rs = G.resends - r0
    if rs: note(f'perf: {rs} hover move(s) resent during the measurement (harness); up to {rs} extra call(s) allowed')
    check(seen >= n // 2 and seen <= len(cl) <= seen + rs,
          f'one automatic call per observed change; extra calls only from resent (late) pointer moves ({len(cl)} calls, {seen} changes, {rs} resends)')
    check(after and max(after) <= 150, f'pointer move -> automatic change within 150 ms (3 game frames) (max {max(after or [0])} ms)')
    g.to_movement()


def disabled(g):
    print('== feature disabled (CEC_CONTEXT=0 or CEC_INTERNAL=0)', flush=True)
    E = g.elems(); g.to_movement(); g.centre_on(E[SENTRY]); p = g.on_screen(E[SENTRY])
    mk = log_mark()
    g.hover(*p) if p else None
    ok, s = g.hold(lambda s: s.get('state') == 2 and not s.get('sel'), 1.5)
    check(p and ok and not ctx_lines(mk), 'hovering the soldier changes nothing (no context lines)')


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else 'all'
    g = G()
    if what == 'disabled':
        disabled(g)
    elif what == 'perf':
        perf(g)
    else:
        E, sp, gp = setup(g)
        if what in ('hover', 'all'): hover(g, E, sp, gp)
        if what in ('classes', 'all'): classes(g, E, sp, gp); E = g.elems(); g.centre_on(E[SENTRY]); sp = g.on_screen(E[SENTRY]); gp = g.ground_near(E[SENTRY]) or gp
        if what in ('player', 'all'): player(g, E, sp, gp)
        if what in ('wheel', 'all'): wheel(g, E, sp, gp)
        if what in ('orders', 'all'): orders(g, E, sp, gp)
        if what in ('timing', 'all'): E = g.elems(); g.centre_on(E[SENTRY]); sp = g.on_screen(E[SENTRY]); gp = g.ground_near(E[SENTRY]) or gp; timing(g, E, sp, gp)
        if what in ('moving', 'all'): moving(g, E, sp, gp)
        if what in ('other', 'all'): other(g, E, sp, gp)
        if what in ('life', 'all'):
            g = life(g, E, sp, gp, 'restart')
            g = life(g, g.elems(), sp, gp, 'load')
    mk = log_mark(); T('seq', 0, 'm:CEC_TEST_CONTEXT_STATS'); time.sleep(0.4)
    st = [l for l in log_since(mk).splitlines() if 'context stats' in l]
    if st: print('  ' + st[-1].strip())
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'DLL logged no WARNING/FATAL')
    n_ok = sum(X.results); print(f'{n_ok}/{len(X.results)} stage 4.3 context checks passed', flush=True)
    if G.resends: notes.append(f'{G.resends} hover move(s) resent: the Wine helper launch stalled (harness)')
    for n in notes: print('note:', n)
    return 0 if n_ok == len(X.results) else 1


if __name__ == '__main__':
    sys.exit(main())
