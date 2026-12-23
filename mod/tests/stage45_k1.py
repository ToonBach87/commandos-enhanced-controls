#!/usr/bin/env python3
"""Stage 4.5 K1 (idle knife disarm) and K0 checks, in-game (test game only: working copy, cec-test prefix, private
display :73). The session decides the mode. Stage 4.6: K1 is the default (D74); a session started with
CEC_IDLE_DISARM=0 runs the K0 checks (the original behaviour must be unchanged). A 4.5 DLL (K1 only with
CEC_IDLE_DISARM=1) is still recognised from its log line.

Needs a session started with CEC_TEST_HOOKS=1 CEC_TARGET_DIAG=1 [CEC_IDLE_DISARM=0] ... ingame_session.py --stay.

Geography (Mission 1): the ground around the sentry VIGI_COM1 cannot be reached from the Green Beret's side, and
walking towards it exposes him. All scenarios therefore use the Stage 3.2 ambush corner (691,3596), the inside corner
of the lower wall foundation, which the user identified as hidden: 'home' is a point a little back along the approach
path, the knife destination is the corner. The patrol VIGI_COM0 (who turns north near (312,3475)) is on the same
screen at times and is the living enemy the context selects the knife for.

An automatic knife order on a ground point is produced the way a player can: the knife is the context's selection
over the patrol, and the pointer move to the ground point and the click arrive in the same message pass (F.13: the
click then executes the knife's walk to the point).

Scenarios (default: all for the mode):
  K1: auto, nonterrain, explicit, state5, pause, commando, unreachable, climb, stab
  K0: k0-auto, k0-explicit, climb, k0-stab
Usage: stage45_k1.py [scenario ...]
"""
import math, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage42_experiments as X  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since, cs, KY, ROOT  # noqa: E402

KNIFE, PISTOL = C.KNIFE, C.PISTOL
PATROL = 'VIGI_COM0'
CORNER = (691.0, 3596.0)            # world
HOME = (CORNER[0] + 65, CORNER[1] - 15)   # world: back along the approach path from the start
notes = []
SAMPLES = []


def note(s): notes.append(s); print('note:', s, flush=True)


def k1_mode():
    lt = X.log_text()
    on = 'K1 idle knife disarm on (default)' in lt or 'CEC_IDLE_DISARM=1: experiment K1' in lt
    return on and 'CEC_IDLE_DISARM=0: K0' not in lt and 'K1 off' not in lt  # the K1 line itself names CEC_IDLE_DISARM=0


def startup_check(k1):
    """4.6: the startup diagnostics state the configuration"""
    lt = X.log_text()
    if k1:
        check('K1 idle knife disarm on (default)' in lt and 'code verified' in lt.split('K1 idle knife disarm (panel handler')[-1][:80],
              'startup: K1 on by default and its functions code-verified')
    else:
        check('CEC_IDLE_DISARM=0: K0' in lt, 'startup: CEC_IDLE_DISARM=0 restores K0 (logged)')


def k1_lines(mk): return [l for l in log_since(mk).splitlines() if '] K1:' in l]


def order(g):
    """the Green Beret's active order: class, knife phase, arrived, path handle, target"""
    s = g.snap(); u = s.get('unit') or 0
    a = g.m.u32(u + cs.U_ACTION) if u else 0
    if not a: return s, None
    return s, {'phase': g.m.u32(a + 0x160), 'arrived': g.m.u32(a + 0x168), 'target': g.m.u32(a + 0x174),
               'path': g.m.u32(a + 0x40), 'cls': s.get('action')}


def watch(g, secs, label, stop=None):
    """samples (t ms, state, armed, sel, knife phase, arrived, path, mode) every 20 ms; logs changes"""
    out = []; t0 = time.time(); last = None
    while time.time() - t0 < secs:
        s, o = order(g)
        kn = o and o['cls'] == 'ClassAUAcuchillar'
        row = (round((time.time() - t0) * 1000), s.get('state'), s.get('armed'), s.get('sel'),
               o['phase'] if kn else None, o['arrived'] if kn else None, bool(o['path']) if kn else None, s.get('mode'))
        out.append(row)
        if last is None or row[1:] != last[1:]:
            SAMPLES.append((label,) + row)
            print(f'    {row[0]:>5} ms state={row[1]} armed={row[2]} sel={row[3]} knife phase={row[4]} '
                  f'arrived={row[5]} path={row[6]} mode={row[7]}', flush=True)
        last = row
        if stop and stop(row): break
        time.sleep(0.02)
    return out


def failed(g):
    """mission lost / not in play (mode other than 0 and pause 4)"""
    return g.snap().get('mode') not in (0, 4)


def still(g, c, secs=40):
    t0 = time.time(); time.sleep(0.5)
    while time.time() - t0 < secs:
        a = g.pos(c); time.sleep(0.4); b = g.pos(c)
        if abs(a[0] - b[0]) + abs(a[1] - b[1]) < 0.3: return True
    return False


def centre_world(g, wx, wy, tol=25):
    """camera so that world point (wx, wy) is near the screen centre (same method as Game.centre_on)"""
    mx, my = int(wx) - 320, int(wy / KY) - 220
    for _ in range(10):
        g.move(320, 240, 0.25); cx, cy = g.cam(); dx, dy = mx - cx, my - cy
        if abs(dx) < tol and abs(dy) < tol: return
        if abs(dx) >= tol: T('sendinput', 'RIGHT' if dx > 0 else 'LEFT', max(50, int(abs(dx) / 0.428 * 0.9)))
        if abs(dy) >= tol: T('sendinput', 'DOWN' if dy > 0 else 'UP', max(50, int(abs(dy) * KY / 0.666 * 0.9)))
        time.sleep(0.3)


def scr(g, w):
    return g.to_client(int(w[0]), int(w[1] / KY))


def view(g):
    """camera: the corner at about x 420 (the patrol's turning point about 380 px to the left)"""
    centre_world(g, CORNER[0] - 100, CORNER[1] - 20)


def walk_to(g, c, w, secs=60):
    view(g); x, y = scr(g, w)
    if not (20 < x < 490 and 75 < y < 395): note(f'walk target {w} off screen at ({x},{y})'); return False
    g.to_movement(); T('seq', 0, f'W:{x},{y}', f'c:{x},{y}'); still(g, c, secs); g.to_movement()
    p = g.pos(c)
    return math.hypot(p[0] - w[0], p[1] - w[1]) < 14


def setup(g):
    E = g.elems(); c = E['COMANDO']
    if PATROL not in E: sys.exit('patrol VIGI_COM0 not found')
    g.to_movement()
    p = g.pos(c)
    if math.hypot(p[0] - CORNER[0], p[1] - CORNER[1]) > 120 and math.hypot(p[0] - HOME[0], p[1] - HOME[1]) > 30:
        g.centre_on(c); time.sleep(0.2)                       # from the mission start: towards the corner
        x, y = scr(g, CORNER)
        if not (20 < x < 490 and 75 < y < 395):
            centre_world(g, (p[0] + CORNER[0]) / 2, (p[1] + CORNER[1]) / 2); x, y = scr(g, CORNER)
        T('seq', 0, f'W:{x},{y}', f'c:{x},{y}'); still(g, c, 60); g.to_movement()
    if not walk_to(g, c, HOME):
        p = g.pos(c); sys.exit(f'setup: the Green Beret did not reach the home spot {HOME} (at {p[0]:.0f},{p[1]:.0f})')
    view(g)
    g.rest = scr(g, HOME)
    return E, c


def patrol_point(g, E, lead=0.25):
    """the patrol's on-screen point, led by his velocity; None when off screen"""
    v = E[PATROL]
    a = g.pos(v); time.sleep(0.1); b = g.pos(v)
    r = g.rect(v)
    x, y = g.to_client(r[0] + r[2] // 2 + int((b[0] - a[0]) / 0.1 * lead), r[1] + r[3] // 2 + int((b[1] - a[1]) / 0.1 / KY * lead))
    return (x, y) if 25 < x < 400 and 80 < y < 380 else None


def wait_patrol(g, E, secs=120):
    t0 = time.time()
    while time.time() - t0 < secs:
        p = patrol_point(g, E)
        if p: return p
        time.sleep(0.2)
    return None


def auto_knife_walk(g, E, dest, tries=4, after=None):
    """automatic knife (context, pointer on the patrol), then pointer move + click on dest in one pass -> knife walk;
    after: where the pointer goes 30 ms after the click"""
    for i in range(tries):
        g.to_movement()
        ap = wait_patrol(g, E)
        if not ap: note('the patrol did not come on screen'); return False
        tail = [f'p:30', f'W:{after[0]},{after[1]}', f'v:{after[0]},{after[1]}'] if after else []
        T('seq', 0, f'W:{ap[0]},{ap[1]}', f'v:{ap[0]},{ap[1]}', 'p:150', f'W:{dest[0]},{dest[1]}',
          f'v:{dest[0]},{dest[1]}', f'c:{dest[0]},{dest[1]}', *tail)
        t0 = time.time(); o = None
        while time.time() - t0 < 1.0:
            s, o = order(g)
            if o and o['cls'] == 'ClassAUAcuchillar' and o['phase'] == 2: return True
            time.sleep(0.02)
        print(f'    attempt {i + 1}: no knife walk ({o and o["cls"]}); back home', flush=True)
        g.to_movement(); walk_to(g, E['COMANDO'], HOME)
    return False


def explicit_knife_walk(g, dest):
    g.to_movement(); g.hover(*g.rest, 0.3)
    T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE)
    T('seq', 0, f'W:{dest[0]},{dest[1]}', f'c:{dest[0]},{dest[1]}')
    s, _ = g.wait(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 1.5)
    return s.get('state') == 4


def arrive(g, label, secs=15.0):
    return watch(g, secs, label, stop=lambda r: r[5] == 1 or r[1] == 2 or r[7] not in (0, 4))


# ------------------------------------------------------------------------------------------------ scenarios

def sc_auto(g, E, c, k1):
    print(f'== automatic knife walk to the corner; pointer moved to open ground (the home spot) ({"K1" if k1 else "K0"})', flush=True)
    dest, home = scr(g, CORNER), g.rest
    mk = log_mark()
    if not auto_knife_walk(g, E, dest, after=home):
        check(False, 'setup: automatic knife walk to the ground point (move + click in one pass)'); return
    rows = watch(g, 15.0, 'auto', stop=lambda r: (r[1] == 2 and k1) or (not k1 and r[5] == 1) or r[7] not in (0, 4))
    arrived_at = next((r[0] for r in rows if r[5] == 1), None)
    disarmed_at = next((r[0] for r in rows if r[1] == 2), None)
    walking = [r for r in rows if r[4] == 2 and r[5] == 0 and r[6]]
    time.sleep(0.4)
    check(walking and all(r[1] == 4 and r[2] == KNIFE for r in walking),
          f'knife walk under way (phase 2, path active, not arrived): knife stays armed ({len(walking)} samples)')
    ln = k1_lines(mk)
    if k1:
        check(arrived_at is not None and disarmed_at is not None and disarmed_at >= arrived_at,
              f'K1: cleared only after the arrival flag (arrived at {arrived_at} ms, state 2 at {disarmed_at} ms)')
        check(any('knife walk arrived' in l and 'automatic knife' in l and 'FUN_005dff80 called' in l for l in ln) and
              any('the game disarmed the knife' in l for l in ln),
              'K1: log names the idle reason, the origin, the function and the game\'s own 4 -> 2: '
              + next((l.strip()[11:170] for l in ln if 'knife order idle' in l), 'no disarm line'))
        check(any('knife walk still under way' in l for l in ln), 'K1: refusal "knife walk still under way" logged during the walk')
    else:
        ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 2.0)
        check(arrived_at is not None and ok and not ln,
              f'K0: after the knife walk arrived the knife stays armed over open ground (original) ({cs.fmt(s)[:70]})')
    g.to_movement()


def sc_nonterrain(g, E, c, k1):
    print('== automatic knife walk; the pointer stays on the destination (the Green Beret arrives under it), then open ground', flush=True)
    dest, home = scr(g, CORNER), g.rest
    if not auto_knife_walk(g, E, dest, after=(dest[0], dest[1] - 12)):
        check(False, 'setup: automatic knife walk'); return
    arrive(g, 'nonterrain')
    mk = log_mark(); time.sleep(0.3)
    ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 1.2)
    ln = k1_lines(mk) or k1_lines(0)[-3:]
    check(ok and any('pointer not over open terrain' in l for l in ln),
          f'K1: idle knife kept while the pointer is on the commando, not open terrain ({cs.fmt(s)[:60]})')
    g.hover(*home, confirm=False)
    s, ms = g.wait(lambda s: s.get('state') == 2, 1.5)
    check(ms is not None, f'K1: pointer then moved onto open ground -> cleared ({ms} ms)')
    g.to_movement()


def sc_explicit(g, E, c, k1):
    print('== explicit knife (X) walk to the corner; pointer on open ground', flush=True)
    dest, home = scr(g, CORNER), g.rest
    mk = log_mark()
    if not explicit_knife_walk(g, dest):
        check(False, 'setup: explicit knife walk'); return
    g.hover(*home, confirm=False)
    arrive(g, 'explicit')
    ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 2.0)
    ln = k1_lines(mk)
    if k1:
        check(ok and any('explicit choice' in l for l in ln) and not any('knife order idle' in l for l in ln),
              f'K1: the player\'s knife choice is kept after the walk (not consumed by a stab) ({cs.fmt(s)[:60]})')
    else:
        check(ok and not ln, f'K0: the knife stays armed after the explicit knife walk ({cs.fmt(s)[:60]})')
    g.to_movement()


def sc_state5(g, E, c, k1):
    print('== automatic knife walk; wheel to the pistol during the walk (state 5); right-click after arrival', flush=True)
    dest, home = scr(g, CORNER), g.rest
    if not auto_knife_walk(g, E, dest, after=home):
        check(False, 'setup: automatic knife walk'); return
    mk = log_mark()
    T('seq', 0, 'h:-120x1'); s, ms = g.wait(lambda s: s.get('state') == 5, 1.0)
    if s.get('sel') != PISTOL and s.get('state') == 5:
        T('seq', 0, 'h:-120x1'); s, ms = g.wait(lambda s: s.get('state') == 5 and s.get('sel') == PISTOL, 1.0)
    if ms is None or s.get('sel') != PISTOL:
        check(False, f'setup: wheel -> pistol over the armed knife ({cs.fmt(s)[:60]})'); g.to_movement(); return
    arrive(g, 'state5')
    ok, s = g.hold(lambda s: s.get('state') == 5 and s.get('sel') == PISTOL and s.get('armed') == KNIFE, 1.5)
    check(ok and any('state 5' in l for l in k1_lines(mk)),
          f'K1: pistol selected over the idle knife: nothing cleared ({cs.fmt(s)[:60]})')
    mk = log_mark()
    T('seq', 0, f'W:{home[0]},{home[1]}', f'r:{home[0]},{home[1]}')
    g.wait(lambda s: s.get('state') == 4, 1.0)
    ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 1.5)
    check(ok and any('player choice or right-click lock' in l for l in k1_lines(mk)),
          f'K1: the player\'s right-click back to the armed knife is respected, not cleared ({cs.fmt(s)[:60]})')
    g.to_movement()


def sc_pause(g, E, c, k1):
    print('== automatic knife walk arrives with the pointer on the commando; pause; pointer to open ground; unpause', flush=True)
    dest, home = scr(g, CORNER), g.rest
    if not auto_knife_walk(g, E, dest, after=(dest[0], dest[1] - 12)):
        check(False, 'setup: automatic knife walk'); return
    arrive(g, 'pause'); time.sleep(0.3)
    T('post', 'P'); s, _ = g.wait(lambda s: s.get('mode') == 4, 1.5)
    if s.get('mode') != 4: check(False, f'setup: pause (mode 4) ({s.get("mode")})'); g.to_movement(); return
    mk = log_mark()
    g.hover(*home, confirm=False)
    ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 1.5)
    check(ok and not any('knife order idle' in l for l in k1_lines(mk)), 'K1: nothing cleared while the game is paused')
    T('post', 'P'); g.wait(lambda s: s.get('mode') == 0, 1.5)
    g.hover(home[0] + 3, home[1] + 2, confirm=False)
    s, ms = g.wait(lambda s: s.get('state') == 2, 2.0)
    check(ms is not None, f'K1: after unpausing, the idle automatic knife is cleared over open ground ({ms} ms)')
    g.to_movement()


def sc_commando(g, E, c, k1):
    print('== automatic knife walk arrives (pointer on the commando); another commando and back; pointer to open ground', flush=True)
    dest, home = scr(g, CORNER), g.rest
    if not auto_knife_walk(g, E, dest, after=(dest[0], dest[1] - 12)):
        check(False, 'setup: automatic knife walk'); return
    arrive(g, 'commando'); time.sleep(0.3)
    mk = log_mark()
    T('click', 95, 20); time.sleep(1.0)
    s = g.snap()
    if s.get('token') == 'COMANDO': check(False, 'setup: another commando selected'); g.to_movement(); return
    g.hover(*home, confirm=False); time.sleep(1.0)
    check(not any('knife order idle' in l for l in k1_lines(mk)), f'K1: nothing done while another commando ({s.get("token")}) is selected')
    mk = log_mark()
    T('post', 1); g.wait(lambda s: s.get('token') == 'COMANDO', 1.5)
    view(g); home = g.rest = scr(g, HOME)
    g.hover(home[0] + 4, home[1] + 2, confirm=False)
    ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 1.5)
    ln = k1_lines(mk)
    if ok:
        check(not any('knife order idle' in l for l in ln),
              f'K1: back on the Green Beret, the order\'s origin is unknown, treated like an explicit choice: kept ({cs.fmt(s)[:60]}; '
              + (ln[-1].strip()[11:120] if ln else 'no K1 line') + ')')
    else:
        check(False, f'K1: after a commando change the knife was cleared or the state changed ({cs.fmt(s)[:60]}; '
              + (ln[-1].strip()[11:150] if ln else 'no K1 line') + ')')
    g.to_movement()


def sc_unreachable(g, E, c, k1):
    """a knife walk to a point the path cannot reach: the ground right of the sentry VIGI_COM1 is not connected to the
    Green Beret's side. Run from the mission start (safe area): the walk starts and moves towards the barrier with
    phase 2, arrived 0, path handle 0 (F.14/F.15); after 4 s the player's right-click cancels it."""
    print('== automatic knife walk to a point the path cannot reach (from the start position)', flush=True)
    g.to_movement(); g.centre_on(E[C.SENTRY]); time.sleep(0.3)
    sp = g.on_screen(E[C.SENTRY])
    dest = (sp[0] + 150, sp[1] + 90) if sp else None
    if not dest or not (20 < dest[0] < 490 and 75 < dest[1] < 395):
        note('unreachable: sentry or destination off screen (skipped)'); return
    mk = log_mark(); ok = False
    for _ in range(3):
        g.to_movement(); sp = g.on_screen(E[C.SENTRY]) or sp
        g.hover(*sp); s, ms = g.wait(lambda s: s.get('sel') == KNIFE and s.get('state') == 3, 1.5)
        if ms is None: continue
        T('seq', 0, f'W:{dest[0]},{dest[1]}', f'v:{dest[0]},{dest[1]}', f'c:{dest[0]},{dest[1]}')
        g.wait(lambda s: s.get('state') == 4, 1.0); _, o = order(g)
        if o and o['cls'] == 'ClassAUAcuchillar' and o['phase'] == 2: ok = True; break
        g.to_movement()
    if not ok: note('unreachable: no automatic knife walk could be produced (skipped)'); return
    p0 = g.pos(c)
    rows = watch(g, 4.0, 'unreachable', stop=lambda r: r[1] == 2 or r[5] == 1 or r[7] not in (0, 4))
    p1 = g.pos(c); moved = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
    ln = k1_lines(mk)
    check(rows and all(r[1] == 4 and r[2] == KNIFE and r[4] == 2 and r[5] == 0 for r in rows) and
          not any('knife order idle' in l for l in ln),
          f'K1: knife walk towards an unreachable point (phase 2, arrived 0, moved {moved:.0f} with path handle '
          f'{"0" if not any(r[6] for r in rows) else "set"}): never cleared over open ground')
    check(any('stopped without arriving' in l or 'still under way' in l for l in ln), 'K1: refusal logged (not arrived)')
    g.to_movement()


def sc_climb(g, E, c, k1):
    """the native climbing cursor appears in state 2; K1 acts only in state 4 and the context is unchanged from 4.4.
    No climbable wall is on screen near the corner, and a pointer scan of other views is too slow with the helper
    launches; this stays a manual check (4.5 checklist). Here: K1 lines never appear while the panel is in state 2."""
    print('== state 2 (where the native climbing cursor appears): K1 inactive', flush=True)
    g.to_movement(); mk = log_mark()
    for p in ((g.rest[0] - 40, g.rest[1] - 20), g.rest, (g.rest[0] - 80, g.rest[1] + 10)):
        g.hover(*p, 0.3, confirm=False)
    check(not any('knife order idle' in l for l in k1_lines(mk)), 'K1: no call while no knife is armed (state 2)')


def sc_stab(g, E, c, k1, explicit=False):
    """the Stage 3.2 ambush (user's method): wait at the corner; when VIGI_COM0 turns north near (312,3475),
    double-click him with the knife. The mission is restarted afterwards."""
    label = ('explicit ' if explicit else 'automatic ') + 'knife stab'
    print(f'== completed attack: {label} on VIGI_COM0 ({"K1" if k1 else "K0"})', flush=True)
    v = E[PATROL]
    if not walk_to(g, c, CORNER, 30):
        p = g.pos(c); note(f'stab: the Green Beret did not reach the ambush corner ({p[0]:.0f},{p[1]:.0f})'); return 'skip'
    view(g)
    gx, gy = scr(g, HOME); g.rest = (gx, gy)
    g.hover(gx, gy, 0.2, confirm=False)
    t0 = time.time(); fired = False
    while time.time() - t0 < 150:
        vx0, vy0 = g.pos(v); time.sleep(0.15); vx1, vy1 = g.pos(v)
        if math.hypot(vx1 - 312, vy1 - 3475) < 70 and vy1 - vy0 < -0.3:
            fired = True; break
        if failed(g): break
    if not fired:
        note('stab: VIGI_COM0 did not turn north near (312,3475) within 150 s'); return 'skip'
    dvx, dvy = (vx1 - vx0) / 0.15, (vy1 - vy0) / 0.15
    r = g.rect(v)
    ax, ay = g.to_client(r[0] + r[2] // 2 + int(dvx * 0.25), r[1] + r[3] // 2 + int(dvy / KY * 0.25))
    mk = log_mark()
    if explicit:
        T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE, 0.6)
        T('seq', 0, f'W:{ax},{ay}', f'd:{ax},{ay}', f'W:{gx},{gy}', f'v:{gx},{gy}')
    else:
        T('seq', 0, f'W:{ax},{ay}', f'v:{ax},{ay}', 'p:120', f'd:{ax},{ay}', f'W:{gx},{gy}', f'v:{gx},{gy}')
    seen5 = []
    rows = watch(g, 15.0, 'stab', stop=lambda r: (seen5.append(r[4] == 5) or (any(seen5) and r[4] == 1)) or r[1] == 2 or r[7] not in (0, 4))
    stabbed = any(r[4] == 5 for r in rows)
    dead = bool(g.m.u32(v + 0x228) & 0x1000)
    if not stabbed:
        note(f'stab: no stab happened ({label}); last {rows[-1] if rows else None}'); return 'restart'
    ended = next((r[0] for r in rows if r[4] == 1), None)
    if k1:
        s, ms = g.wait(lambda s: s.get('state') == 2, 2.0)
        ln = k1_lines(mk)
        if explicit:
            check(ended is not None and ms is not None and any('attack completed' in l for l in ln),
                  f'K1: explicit {label} completed (purpose consumed; VIGI_COM0 dead={dead}): cleared over open ground ({ms} ms)')
        else:
            check(ended is not None and ms is not None and any('attack completed' in l for l in ln),
                  f'K1: {label} completed (VIGI_COM0 dead={dead}): cleared over open ground after the stab ({ms} ms); '
                  + next((l.strip()[11:170] for l in ln if 'knife order idle' in l), 'no disarm line'))
        check(all(r[1] == 4 for r in rows if r[4] in (3, 5)) and not any('knife order idle' in l and ('phase 3' in l or 'phase 5' in l) for l in ln),
              'K1: nothing cleared during the approach (phase 3) or the stab animation (phase 5)')
    else:
        ok, s = g.hold(lambda s: s.get('state') == 4 and s.get('armed') == KNIFE, 2.0)
        check(ended is not None and ok and not k1_lines(mk),
              f'K0: after a completed {label} (VIGI_COM0 dead={dead}) the knife remains armed until the player clears it ({cs.fmt(s)[:60]})')
        T('seq', 0, f'W:{gx},{gy}', f'r:{gx},{gy}'); s, _ = g.wait(lambda s: s.get('state') == 2, 1.0)
        check(s.get('state') == 2, 'K0: the player\'s right-click then clears it (original behaviour)')
    return 'restart'


def restart():
    py = os.path.join(ROOT, 'tools', 'vendor', 'venv', 'bin', 'python')
    out = subprocess.run([py, '-I', os.path.join(HERE, 'stage43_life.py'), 'restart'], capture_output=True, text=True).stdout
    print('  restart: ' + (out.strip().splitlines()[-1][:100] if out.strip() else 'no output'), flush=True)


def main():
    k1 = k1_mode()
    default = (['unreachable', 'auto', 'nonterrain', 'explicit', 'state5', 'pause', 'commando', 'climb', 'stab']
               if k1 else ['k0-auto', 'k0-explicit', 'climb', 'k0-stab'])
    which = sys.argv[1:] or default
    print(f'mode: {"K1 (default)" if k1 else "K0 (CEC_IDLE_DISARM=0)"}; scenarios: {" ".join(which)}', flush=True)
    if 'K1 idle knife disarm on (default)' in X.log_text() or 'CEC_IDLE_DISARM=0: K0' in X.log_text(): startup_check(k1)
    g = C.G()
    if failed(g) or 'unreachable' in which: restart(); g = C.G()
    if 'unreachable' in which:
        E = g.elems(); sc_unreachable(g, E, E['COMANDO'], k1); which = [n for n in which if n != 'unreachable']
    E, c = setup(g)
    print(f'  home {g.rest}, corner {scr(g, CORNER)}', flush=True)
    table = {'auto': sc_auto, 'nonterrain': sc_nonterrain, 'explicit': sc_explicit, 'state5': sc_state5,
             'pause': sc_pause, 'commando': sc_commando, 'climb': sc_climb,
             'k0-auto': sc_auto, 'k0-explicit': sc_explicit}
    for n in which:
        if n in ('stab', 'k0-stab', 'stab-explicit'):
            r = sc_stab(g, E, c, k1, explicit=n == 'stab-explicit')
        elif n in table:
            table[n](g, E, c, k1); r = None
        else:
            print('unknown scenario', n); continue
        if r == 'restart' or failed(g):
            if failed(g) and r != 'restart': note(f'{n}: the mission was lost (mode {g.snap().get("mode")}); restarted')
            restart(); g = C.G()
        E, c = setup(g)
    if k1:
        lt = X.log_text()
        called = len(re.findall(r'K1: knife order idle', lt)); conf = len(re.findall(r'the game disarmed the knife', lt))
        check(called == conf, f'K1: every disarm call was followed by the game\'s own 4 -> 2 ({called} calls, {conf} confirmed)')
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'DLL logged no WARNING/FATAL')
    with open(os.path.join(ROOT, 'logs', 's45_k1_samples.txt'), 'a') as f:
        for r in SAMPLES: f.write(repr(r) + '\n')
    n_ok = sum(X.results)
    print(f'{n_ok}/{len(X.results)} stage 4.5 {"K1" if k1 else "K0"} checks passed', flush=True)
    if C.G.resends: notes.append(f'{C.G.resends} hover move(s) resent: the Wine helper launch stalled (harness)')
    for n in notes + C.notes: print('note:', n)
    return 0 if n_ok == len(X.results) else 1


if __name__ == '__main__':
    sys.exit(main())
