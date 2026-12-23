#!/usr/bin/env python3
"""Stage 7 in-game tests: mouse camera panning (test game only, private display :73). Session:
  CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 [CEC_PAN_SENS=.. CEC_PAN_INVERT=.. CEC_PAN_INPUT=..] \
      ingame_session.py --stay [--mission N]
Real X input (xtest.py): a held pan key (default Z, D170; CEC_PAN_KEY=LCTRL etc.), Ctrl, Space and relative pointer
motion as a physical device produces them.
Groups:
  basic     cardinal and diagonal steps exactly as configured (sensitivity, inversion); the camera stops when the mouse
            stops; the pointer is held where it was
  bounds    continuous panning far past the screen size; the camera stops at the game's own map clamp (the same as the
            arrow keys') and comes back at once
  edge      a press at the left edge (the game's edge-scroll band): the pointer is moved inward, no edge scrolling
  release   after the release the pointer is free and moves no longer pan
  wheel     the wheel while panning selects nothing
  action    an automatic choice is decided again at the release; an explicit hot-key choice is kept; a pending decoy is
            kept while panning
  orders    an ordinary Move goes on while panning
  combat    Space Combat Mode and Ctrl panning in both orders (panning first; Combat Mode frozen, not ended)
  portraits the pan key over the portraits stays the game's own: no panning; Ctrl+click grouping works
  click     a pan-key click without motion is held back (no command while panning)
  life      focus loss, pause, quick save and quick load while panning
  cursor    the game's own move-camera cursor (CUR_DESPLAZA) centred while panning, no flicker, no trails, clipped to the
            world view; the arrow, an explicit pistol's and a pending decoy's cursor come back (screen captures)
  credraw   pointer moves while panning (the game's mouse-move redraw), per cursor: Move, pistol, knife, pending
            equipment: only the move-camera cursor is drawn, the cursor and selection come back (D159)
  nocursor  (CEC_PAN_INPUT=pointer) the game's own cursor stays
  clicks    left/right/double clicks held back while panning, a press spanning the release, a press before the key,
            focus loss with a held-back press; afterwards clicks are the game's own
  corders   a walk goes on when clicks are held back; cdeploy: an accepted decoy deployment goes on
  ctrlclick (D170) with the default pan key Z, Ctrl is the game's own: Ctrl + motion aims (no panning, the game sees
            its Ctrl flag), Ctrl+click on the ground is its Ctrl+click Move, the Driver's SMG Ctrl+click at a point is
            its shoot order (no walking: mission 1 is lost if he is seen); with CEC_PAN_KEY=LCTRL the documented conflict (panning, clicks held back)
  moving    (Stage 8.2) the key pressed and released during continuous mouse motion at several speeds: panning starts
            at once (no stationary pointer needed), no camera jump, the pointer is free again after the release;
            repeated transitions in one continuous motion; a press while moving over the portraits stays native
Names are analyst-assigned."""
import math, os, re, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage62_batch as P  # noqa: E402
import stage64_batch as C  # noqa: E402
import scenarios as SC  # noqa: E402
import stage63_batch as Q  # noqa: E402
import xtest as XT  # noqa: E402
from stage42_experiments import T, check, log_mark  # noqa: E402

note, lines, notes = P.note, P.lines, P.notes
SENS = float(os.environ.get('CEC_PAN_SENS', '1') or 1)
INV = os.environ.get('CEC_PAN_INVERT', '0').lower()
INVX, INVY = INV in ('1', 'x', 'xy', 'both', 'on'), INV in ('1', 'y', 'xy', 'both', 'on')
POINTER_MODE = os.environ.get('CEC_PAN_INPUT', '').lower() == 'pointer'
PANKEY = {'Z': 'z', 'V': 'v', 'LCTRL': 'lctrl', 'RCTRL': 'rctrl', 'CAPSLOCK': 'caps'}[os.environ.get('CEC_PAN_KEY', 'Z').upper() or 'Z']
PANKEYNAME = {'z': 'Z', 'v': 'V', 'lctrl': 'Left Ctrl', 'rctrl': 'Right Ctrl', 'caps': 'Caps Lock'}[PANKEY]
CTRL_PAN = PANKEY in ('lctrl', 'rctrl')


def ctrl_tap(k):
    """the game's own Ctrl+<k> (quick save S, quick load L) while the pan key may be held"""
    if CTRL_PAN: XT.tap(k); return
    XT.key('lctrl', True); time.sleep(0.1); XT.tap(k); time.sleep(0.1); XT.key('lctrl', False)


def view(g):
    eng = g.m.u32(0x7812B8); return g.m.u32(g.m.u32(g.m.u32(eng + 0x142C) + 0x14) + 0x99C)


def cam(g): return struct.unpack('<ff', g.m.read(view(g) + 0xA0, 8))


def exp(dx, dy): return dx * SENS * (-1 if INVX else 1), dy * SENS * (-1 if INVY else 1)


def ctrl(down, wait=0.35): XT.key(PANKEY, down); time.sleep(wait)


def last_pan(mk):
    l = [x for x in lines(mk, 'camera panning') if ' ON (' in x or ' OFF (' in x or 'not panning' in x]
    return l[-1] if l else ''


def on(mk): return ' ON (' in last_pan(mk)


def was_on(mk): return bool(lines(mk, 'camera panning ON ('))


def move_cam(g, dx, dy, n=1):
    c0 = cam(g); XT.rel(dx, dy, n); time.sleep(0.3); c1 = cam(g)
    return c1[0] - c0[0], c1[1] - c0[1]


def near(a, b, tol=0.6): return abs(a[0] - b[0]) <= tol and abs(a[1] - b[1]) <= tol


def ground(g):
    """a world point with nothing under it, in the middle of the view"""
    for x, y in ((300, 260), (250, 300), (350, 220), (200, 240), (400, 300)):
        g.hover(x, y, 0.3)
        if P.pick_index(g) < 0: return x, y
    g.hover(300, 260, 0.3); return 300, 260


def away_from_bounds(g):
    """pans (with panning itself) so the camera is not at a map bound"""
    ground(g); mk = log_mark(); ctrl(True)
    c = cam(g); dx = -150 if c[0] > 300 else 150; dy = -150 if c[1] > 300 else 150
    XT.rel(dx / 10 / SENS * (-1 if INVX else 1), dy / 10 / SENS * (-1 if INVY else 1), 10); time.sleep(0.3)
    ctrl(False)
    return on(mk)


# ------------------------------------------------------------------------------------------------ groups
def grp_basic(g):
    print(f'== basic: cardinal and diagonal steps (sensitivity {SENS}, inversion {INV})', flush=True)
    away_from_bounds(g); x, y = ground(g)
    mk = log_mark(); ctrl(True); p0 = XT.pointer()
    l = last_pan(mk)
    want = 'pointer re-centring (CEC_PAN_INPUT=pointer)' if POINTER_MODE else 'raw mouse input, pointer held (ClipCursor)'
    check(on(mk) and want in l, f'press over the world view: panning ON with {want} | {l[11:200]}')
    for dx, dy in ((-6, 0), (6, 0), (0, -6), (0, 6), (-5, -5), (5, 5), (5, -5), (-5, 5)):
        got = move_cam(g, dx, dy, 8); e = exp(dx * 8, dy * 8)
        tol = 0.6 if not POINTER_MODE else max(2.0, 0.25 * math.hypot(*e))
        check(near(got, e, tol), f'motion {dx * 8:+d},{dy * 8:+d}: camera {got[0]:+.1f},{got[1]:+.1f} (expected {e[0]:+.1f},{e[1]:+.1f})')
    c0 = cam(g); time.sleep(0.6); c1 = cam(g)
    check(c0 == c1, f'no mouse motion for 0.6 s: the camera stays ({c0} -> {c1}; no inertia)')
    p1 = XT.pointer()
    check(POINTER_MODE or p1 == p0, f'the pointer is held while panning ({p0} -> {p1})')
    ctrl(False)
    l = last_pan(mk)
    check(' OFF (key released)' in l and 'steps refused 0' in l, f'release: panning OFF | {l[11:220]}')


def grp_bounds(g):
    print('== bounds: continuous panning beyond the screen, the game\'s own map clamp', flush=True)
    ground(g); mk = log_mark(); ctrl(True)
    sx, sy = (-1 if INVX else 1), (-1 if INVY else 1)   # motion that moves the camera up-left
    c0 = cam(g); XT.rel(-40 * sx, -40 * sy, 120, 0.01); time.sleep(0.5); lo = cam(g)
    check(lo == (0.0, 0.0), f'panning far up-left: the camera stops at the map origin {lo} (from {c0}; {4800:.0f} counts of motion)')
    XT.rel(40 * sx, 40 * sy, 120, 0.01); time.sleep(0.5); hi = cam(g)
    XT.rel(10 * sx, 10 * sy, 5); time.sleep(0.3); hi2 = cam(g)
    check(hi == hi2 and hi[0] > 600 and hi[1] > 400, f'panning far down-right: the camera stops at {hi} and stays there ({hi2})')
    got = move_cam(g, -5 * sx, 0, 2)
    check(near(got, exp(-10 * sx, 0)), f'back from the bound at once: {got} (no motion lost at the bound)')
    ctrl(False)
    # the arrow keys' clamp (the game's own scroll) reaches the same bound
    T('sendinput', 'RIGHT', 1200); T('sendinput', 'DOWN', 1200); time.sleep(0.6); ar = cam(g)
    check(abs(ar[0] - hi[0]) < 1 and abs(ar[1] - hi[1]) < 1, f'the arrow keys stop at the same bound {ar} (panning {hi})')
    check(' OFF (key released)' in last_pan(mk), 'release after the bounds: OFF')


def grp_edge(g):
    print('== edge: press in the game\'s edge-scroll band', flush=True)
    away_from_bounds(g); ground(g)
    if cam(g)[0] < 300: ctrl(True); XT.rel(30, 0, 10, 0.01); time.sleep(0.3); ctrl(False)   # well right of the left bound
    for _ in range(4):   # the game has applied the pointer at x=0 (the helper launch can stall: resend)
        g.hover(0, 300, 0.0, confirm=False); t0 = time.time()
        while time.time() - t0 < 1.5 and g.game_mouse()[0] > 0: time.sleep(0.01)
        if g.game_mouse()[0] <= 0: break
    c_a = cam(g); time.sleep(0.2); c_b = cam(g)
    note(f'edge: without the key the pointer at x=0 {"scrolls" if c_b != c_a else "does not scroll"} natively ({c_a} -> {c_b})')
    mk = log_mark(); ctrl(True, 0.3); t0 = time.time()
    while time.time() - t0 < 1.5 and not was_on(mk): time.sleep(0.05)
    l = last_pan(mk)
    if ' ON (' in l:
        c_p = cam(g); time.sleep(1.0); c0 = cam(g); time.sleep(0.8); c1 = cam(g)   # the edge scroll's momentum settles first
        note(f'edge: momentum of the native edge scroll after the press: {c_p} -> {c0}')
        check('moved inward' in l and c0 == c1 and c0[0] > 0, f'press at x=0: pointer moved inward, no edge scrolling while '
              f'held ({c0} -> {c1}, off the map bound) | {l[11:160]}')
    else:
        check(False, f'press at x=0: {l[11:240]}')
    ctrl(False); g.hover(300, 260, 0.3)


def grp_release(g):
    print('== release: the pointer is free again', flush=True)
    x, y = ground(g); mk = log_mark(); ctrl(True); move_cam(g, -3, 0, 3); ctrl(False)
    p0 = XT.pointer(); c0 = cam(g); XT.rel(10, 0, 3); time.sleep(0.4); p1 = XT.pointer(); c1 = cam(g)
    check(p1[0] - p0[0] >= 20 and c0 == c1, f'after the release: the pointer moves ({p0} -> {p1}), the camera does not ({c0} -> {c1})')
    gx, gy = g.game_mouse() if hasattr(g, 'game_mouse') else struct.unpack('<ii', g.m.read(X.MOUSE_OBJ + 0x124, 8))
    check(' OFF (key released)' in last_pan(mk), 'OFF logged')
    g.hover(x, y, 0.3)


def grp_wheel(g):
    print('== wheel while panning', flush=True)
    ground(g); g.to_movement(); time.sleep(0.4)
    s0 = C.sel(g); mk = log_mark(); ctrl(True)
    T('seq', 0, 'w:120'); time.sleep(0.4); T('seq', 0, 'w:-120'); time.sleep(0.4)
    s1 = C.sel(g); wl = lines(mk, 'ignored - camera panning')
    check(len(wl) == 2 and s1 == s0, f'two wheel steps while panning: ignored ({len(wl)}), selection unchanged ({s0:#x} -> {s1:#x})')
    ctrl(False)


def grp_action(g):
    print('== action: kept while panning, decided again at the release', flush=True)
    g.to_movement(); g.idle(5)
    # (a) an automatic choice: the knife over the sentry VIGI_COM1 (stands still), then panned off him
    E = g.elems(); e = E.get('VIGI_COM1')
    if e:
        g.centre_on(e); time.sleep(0.5); xy = g.on_screen(e)
        ok = bool(xy) and (g.hover(*xy, 0.1) or True) and C.wait_sel(g, 0x07, 2.0)
        if ok:
            mk = log_mark(); ctrl(True); XT.rel(-12, -12, 10); time.sleep(0.6)
            s_held = C.sel(g)
            check(s_held == 0x07, f'automatic knife over the sentry: kept while panning off him (sel {s_held:#x})')
            ctrl(False, 1.2); s_rel = C.sel(g)
            p = struct.unpack('<ii', g.m.read(X.MOUSE_OBJ + 0x124, 8)); px, py = p[0] + 2, p[1] + 2
            g.hover(px + 3, py, 0.5); g.hover(px, py, 1.0); s_ref = C.sel(g)
            check(s_rel == s_ref and s_rel != 0x07, f'release over ground: decided again for the new point ({s_rel:#x}; a '
                  f'fresh pointer move there gives {s_ref:#x})')
            # and back: panning onto the sentry selects the knife at the release
            mk = log_mark(); ctrl(True); XT.rel(12, 12, 10); time.sleep(0.6); s_held = C.sel(g)
            ctrl(False, 0.2); ok2 = C.wait_sel(g, 0x07, 1.5)
            check(s_held == s_rel and ok2, f'panned back onto the sentry: nothing during the pan ({s_held:#x}), the knife at the release')
        else: note(f'action (a): no automatic knife over VIGI_COM1 ({xy}); skipped')
    else: note('action (a): VIGI_COM1 not found; skipped')
    g.to_movement(); time.sleep(0.4)
    # (b) an explicit hot-key choice is kept
    x, y = ground(g); T('seq', 0, 'k:G'); C.wait_sel(g, 0x01, 1.5)
    mk = log_mark(); ctrl(True); XT.rel(10, 6, 10); time.sleep(0.5); s_held = C.sel(g)
    ctrl(False, 1.2); s_rel = C.sel(g)
    check(s_held == 0x01 and s_rel == 0x01, f'explicit pistol (G): kept while panning and after the release ({s_held:#x}, {s_rel:#x})')
    g.to_movement(); time.sleep(0.4)
    # (c) a pending ground item (decoy, or the shovel on snow) is kept while panning
    def pend():
        lt = X.log_text(); a = max(lt.rfind('Move -> Decoy'), lt.rfind('Move -> Shovel')); e_ = lt.rfind('sequencer: ended in state')
        return a > e_
    x, y = ground(g); mk = log_mark(); D.wheel(1); time.sleep(0.4)
    if pend():
        item = 'shovel' if lines(mk, 'Move -> Shovel') else 'decoy'
        ctrl(True); XT.rel(2, 1, 5); time.sleep(0.5)
        held = pend()
        ctrl(False, 1.0); after = pend(); ends = lines(mk, 'sequencer: ended in state')
        check(held and lines(mk, 'is kept while panning'), f'pending {item} kept while panning (pending {held})')
        note(f'action (c): after the release: {"still pending" if after else "ended: " + (ends[-1][11:160] if ends else "?")}')
        if pend(): g.to_movement(); time.sleep(0.3)
    else: note('action (c): the wheel made nothing pending here; skipped')
    g.to_movement()


def grp_orders(g):
    print('== orders: an ordinary Move goes on while panning', flush=True)
    g.to_movement(); g.idle(5)
    p = g.unit_pos(); far = (p[0] - 160, p[1] + 60)
    x, y = g.client(far); g.hover(x, y, 0.3); T('seq', 0, f'c:{x},{y}'); time.sleep(0.4)
    s = g.snap(); a0 = s.get('action')
    if not a0: check(False, 'the Move did not start'); return
    mk = log_mark(); ctrl(True); q0 = g.unit_pos(); XT.rel(5, 0, 6); time.sleep(0.8); q1 = g.unit_pos(); a1 = g.snap().get('action')
    check(a1 == a0 and math.hypot(q1[0] - q0[0], q1[1] - q0[1]) > 10, f'the walk goes on while panning (same order, '
          f'{math.hypot(q1[0] - q0[0], q1[1] - q0[1]):.0f} units in 0.8 s)')
    ctrl(False); ok = g.idle(15); q2 = g.unit_pos()
    check(ok and math.hypot(q2[0] - far[0], q2[1] - far[1]) < 30, f'he arrives at the clicked point ({q2})')


def grp_combat(g):
    print('== combat: Space Combat Mode and Ctrl panning', flush=True)
    away_from_bounds(g); g.to_movement(); x, y = ground(g); time.sleep(0.3)
    # Space first, then Ctrl
    mk = log_mark(); XT.key('space', True); ok = C.wait_sel(g, 0x01, 1.5)
    check(ok, f'Space: Combat Mode, pistol ({C.sel(g):#x})')
    ctrl(True); got = move_cam(g, -4, 0, 4)
    check(on(mk) and C.sel(g) == 0x01 and abs(got[0]) > 1, f'Ctrl while in Combat Mode: panning ON, the pistol stays ({got})')
    check(not lines(mk, 'Combat Mode OFF'), 'Combat Mode not ended by panning')
    ctrl(False, 0.6)
    check(C.sel(g) == 0x01 and not lines(mk, 'Combat Mode OFF'), f'Ctrl released, Space still held: Combat Mode goes on ({C.sel(g):#x})')
    XT.key('space', False); time.sleep(0.8)
    check(lines(mk, 'Combat Mode OFF (key released)') and C.sel(g) == 0, f'Space released: Combat Mode OFF, back to Move ({C.sel(g):#x})')
    # Ctrl first, then Space: nothing until the pan ends
    mk = log_mark(); ctrl(True); XT.key('space', True); time.sleep(0.7)
    check(on(mk) and not lines(mk, 'Combat Mode ON') and C.sel(g) == 0, f'Space while panning: no Combat Mode yet ({C.sel(g):#x})')
    ctrl(False, 0.2); ok = C.wait_sel(g, 0x01, 1.5)
    check(ok and lines(mk, 'Combat Mode ON'), 'Ctrl released with Space held: Combat Mode starts (pistol)')
    XT.key('space', False); time.sleep(0.8)
    # Space released while panning: Combat Mode ends after the pan
    mk = log_mark(); XT.key('space', True); C.wait_sel(g, 0x01, 1.5); ctrl(True); XT.key('space', False); time.sleep(0.6)
    frozen = not lines(mk, 'Combat Mode OFF') and C.sel(g) == 0x01
    ctrl(False, 0.8)
    check(frozen and lines(mk, 'Combat Mode OFF (key released)') and C.sel(g) == 0,
          f'Space released while panning: Combat Mode frozen during the pan, OFF after it ({C.sel(g):#x})')


def grp_portraits(g):
    print('== portraits: Ctrl over the portraits stays the game\'s own (Ctrl+click grouping)', flush=True)
    T('seq', 0, 'k:1'); time.sleep(0.6)
    n = g.m.u32(C.ctl(g) + 0x36C)
    if n < 2: note('portraits: only one commando; skipped'); return
    g.hover(95, 22, 0.3, confirm=False); time.sleep(0.3)
    mk = log_mark(); ctrl(True); c0 = cam(g); XT.rel(8, 0, 3); time.sleep(0.3); c1 = cam(g)
    l = last_pan(mk)
    check('not panning' in l and 'portraits' in l and c0 == c1, f'Ctrl over the portraits: not panning, camera still | {l[11:200]}')
    if CTRL_PAN:
        g.hover(95, 22, 0.2, confirm=False); XT.click(1); time.sleep(0.8); ctrl(False)
    else:   # D170: the pan key is not Ctrl; the game's own Ctrl+click on the portrait, pan key released
        ctrl(False); g.hover(95, 22, 0.2, confirm=False); XT.key('lctrl', True); time.sleep(0.2); XT.click(1)
        time.sleep(0.8); XT.key('lctrl', False)
    ms = C.members(g)
    check(len(ms) >= 2, f'Ctrl+click on the second portrait: the game\'s own group ({[m[1] for m in ms]})')
    T('seq', 0, 'k:1'); time.sleep(0.6); g.hover(300, 260, 0.3)


def grp_click(g):
    print('== click: a Ctrl+click without motion over the ground', flush=True)
    g.to_movement(); g.idle(5)
    p = g.unit_pos(); w = (p[0] + 60, p[1] + 30); x, y = g.client(w); g.hover(x, y, 0.3)
    mk = log_mark(); ctrl(True); XT.click(1); time.sleep(0.5); a = g.snap().get('action'); ctrl(False)
    if os.environ.get('CEC_PAN_CLICKS') == '1':
        check(was_on(mk) and a, f'CEC_PAN_CLICKS=1: the click reaches the game (its Ctrl+click Move: {a})')
    else:
        check(was_on(mk) and not a and held_back(mk, 'left press'), f'held back: no Move ({a})')
    g.idle(10)


def grp_life(g):
    print('== life: focus loss, pause, quick save and quick load while panning', flush=True)
    away_from_bounds(g); x, y = ground(g)
    eng = lambda: g.m.u32(0x7812B8)
    # focus loss
    mk = log_mark(); ctrl(True); T('seq', 0, 'F:700'); time.sleep(1.2)
    l = last_pan(mk)
    check('OFF (the game window lost the focus)' in l, f'focus loss: panning OFF | {l[11:120]}')
    c0 = cam(g); XT.rel(-10, 0, 3); time.sleep(0.4); c1 = cam(g)
    check(c0 == c1, f'still held after the focus came back: no panning until a fresh press ({c0} -> {c1})')
    # the press after the focus came back: the game has not applied the pointer here (the test's focus helper leaves
    # the Wine desktop delivering no real pointer motion as mouse moves, a harness artefact): the press waits, and a
    # pointer move the game applies starts panning
    ctrl(False); mk = log_mark(); ctrl(True); px, py = XT.pointer()
    if g.game_mouse() != (px - 2, py - 2):
        w = lines(mk, 'waiting -')
        check(w and not was_on(mk), f'press while the game has not applied the pointer: waiting | {w[0][11:150] if w else "-"}')
        T('seq', 0, f'v:{px},{py}'); time.sleep(0.5)
    check(was_on(mk), 'fresh press: panning ON (once the game applied the pointer)')
    ctrl(False); g.hover(x, y, 0.3)
    # pause first (P), then the key: not panning; unpaused: a fresh press pans
    T('seq', 0, 'k:P'); time.sleep(0.6); paused = g.m.u32(eng() + 0x108) == 4
    mk = log_mark(); ctrl(True); c0 = cam(g); XT.rel(-10, 0, 3); time.sleep(0.4); c1 = cam(g); ctrl(False)
    check(paused and not was_on(mk) and c0 == c1, f'paused: the key does not pan ({c0} -> {c1}) | {last_pan(mk)[11:150]}')
    for _ in range(3):
        T('seq', 0, 'k:P'); t0 = time.time()
        while time.time() - t0 < 2 and g.m.u32(eng() + 0x108) != 0: time.sleep(0.05)
        if g.m.u32(eng() + 0x108) == 0: break
    check(g.m.u32(eng() + 0x108) == 0, 'unpaused')
    g.hover(x, y, 0.3)
    # the menu (ESC) while panning
    mk = log_mark(); ctrl(True); XT.tap('esc'); time.sleep(1.0)
    mode = g.m.u32(eng() + 0x108); l = last_pan(mk)
    if mode == 1:
        check(was_on(mk) and 'OFF (gameplay left' in l, f'menu (ESC) while panning: OFF | {l[11:120]}')
        c0 = cam(g); XT.rel(-10, 0, 3); time.sleep(0.4); c1 = cam(g)
        XT.tap('esc'); time.sleep(1.0)
        c2 = cam(g); XT.rel(-10, 0, 3); time.sleep(0.4); c3 = cam(g)
        check(g.m.u32(eng() + 0x108) == 0 and c0 == c1 and c2 == c3,
              f'in the menu and back in the game with the key still held: no panning ({c0}->{c1}, {c2}->{c3})')
    else:
        note(f'life: ESC with Ctrl held did not open the menu (mode {mode}): the game\'s own Ctrl+ESC; menu case not run')
        check(was_on(mk), 'panning went on (ESC with Ctrl is not the menu)')
    ctrl(False); time.sleep(0.3)
    if g.m.u32(eng() + 0x108) == 1: XT.tap('esc'); time.sleep(1.0)
    g.hover(x, y, 0.3)
    # quick save while panning (the game's own Ctrl+S), then quick load while panning (Ctrl+L)
    q = SC.qload_path(); t0 = os.path.getmtime(q) if os.path.exists(q) else 0
    mk = log_mark(); ctrl(True); ctrl_tap('s'); time.sleep(2.5)
    saved = os.path.exists(q) and os.path.getmtime(q) > t0
    check(was_on(mk) and saved, 'Ctrl+S while panning: the game\'s own quick save is written')
    note(f'life: after the quick save: {last_pan(mk)[11:140]}')
    ctrl(False); time.sleep(0.5); g.hover(x, y, 0.3)
    c_saved = cam(g)
    mk = log_mark(); ctrl(True); XT.rel(-10, -10, 5); time.sleep(0.3); c_moved = cam(g); ctrl_tap('l'); time.sleep(6)
    l = last_pan(mk)
    check(was_on(mk) and ' OFF (' in l, f'Ctrl+L while panning: panning OFF | {l[11:160]}')
    c_load = cam(g); XT.rel(-10, 0, 3); time.sleep(0.4); c_load2 = cam(g)
    check(c_load == c_load2, f'after the load, key still held: no panning ({c_load} -> {c_load2})')
    ctrl(False)
    note(f'life: camera at the quick save {c_saved}, panned to {c_moved}, after the quick load {c_load}')
    g.hover(x, y, 0.3); mk = log_mark(); ctrl(True); got = move_cam(g, -3, 0, 3); ctrl(False)
    check(was_on(mk) and abs(got[0]) > 1, f'after the load: panning works again ({got})')
    check(g.m.u32(eng() + 0x108) == 0, 'the game is left in gameplay (not paused)')


def grp_off(g):
    print('== off: CEC_PAN=0', flush=True)
    lt = X.log_text()
    check('camera panning (Stage 7): OFF' in lt, 'startup: camera panning OFF')
    x, y = ground(g); mk = log_mark(); c0 = cam(g); p0 = XT.pointer()
    ctrl(True); XT.rel(-6, 0, 5); time.sleep(0.4); c1 = cam(g); p1 = XT.pointer(); ctrl(False)
    check(c0 == c1 and p1 != p0 and not lines(mk, 'camera panning'), f'Ctrl held + motion: the camera stays, the pointer '
          f'moves ({c0} -> {c1}; pointer {p0} -> {p1}); nothing logged')
    g.hover(x, y, 0.3)


# ------------------------------------------------------------------------------------------------ cursor (H-2)
SW, SH = 648, 506


def image(g, img):
    """the game's own RLE image object decoded: {w, h, opaque: [(x, y, (r, g, b))]} (local test only)"""
    m = g.m
    w, h = struct.unpack('<ii', m.read(img + 0x4C, 4) + m.read(img + 0x48, 4))
    data, table, lut = m.u32(img + 0x20), m.u32(img + 0x28), m.u32(img + 0x2C)
    L = struct.unpack('<256H', m.read(lut, 512)); rows = struct.unpack(f'<{3 + h}I', m.read(table, (3 + h) * 4))
    D = m.read(data, m.u32(img + 0x34)); out = []
    for y in range(h):
        o = rows[3 + y]; x = 0
        while x < w and o < len(D):
            c = D[o]; o += 1
            if c == 0xFF: x += D[o]; o += 1
            elif c == 0xFE: k = D[o]; o += 1 + k; x += k
            else:
                for _ in range(c):
                    v = L[D[o]]; o += 1
                    out.append((x, y, (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31))); x += 1
    return {'w': w, 'h': h, 'px': out}


def cam_icon(g):
    rec = 0x7B3640 + 0xD4 * 0x22
    hot = struct.unpack('<ii', g.m.read(rec + 0x34, 8))
    return image(g, g.m.u32(rec + 0x78)), hot


def ratio(raw, im, sx, sy, keep=None, tol=14):
    n = ok = 0
    for x, y, c in im['px']:
        if keep and not keep(x, y): continue
        X_, Y_ = sx + x, sy + y
        if not (0 <= X_ < SW and 0 <= Y_ < SH): continue
        q = (Y_ * SW + X_) * 3; n += 1
        ok += all(abs(raw[q + k] - c[k]) <= tol for k in range(3))
    return ok / n if n else 0.0


def same(a, b, x0, y0, w, h, tol=10):
    """share of equal pixels of two captures in a screen rectangle"""
    n = ok = 0
    for y in range(max(0, y0), min(SH, y0 + h)):
        for x in range(max(0, x0), min(SW, x0 + w)):
            q = (y * SW + x) * 3; n += 1
            ok += all(abs(a[q + k] - b[q + k]) <= tol for k in range(3))
    return ok / n if n else 1.0


def win_offset(g, raw, x, y):
    """screen offset of the game's client area: the drawn Move arrow (hotspot 0,0) at the pointer"""
    arrow = image(g, g.m.u32(g.m.u32(g.m.u32(0x7B72E8) + 0x38) + 8))
    best = (0, 0, 0)
    for oy in range(-4, 40):
        for ox in range(-4, 12):
            r = ratio(raw, arrow, x + ox, y + oy)
            if r > best[0]: best = (r, ox, oy)
    return best, arrow


def pending_item():
    """the pending ground item according to the log (decoy or shovel), None if none"""
    lt = X.log_text(); a = lt.rfind('Move -> Decoy'); b = lt.rfind('Move -> Shovel'); e_ = lt.rfind('sequencer: ended in state')
    if max(a, b) <= e_: return None
    return 'decoy' if a > b else 'shovel'


def grp_cursor(g):
    print('== cursor: the game\'s own move-camera cursor while panning (H-2)', flush=True)
    icon, hot = cam_icon(g)
    check((icon['w'], icon['h'], hot) == (35, 35, (16, 17)), f'CUR_DESPLAZA = C_CAM2.RLE {icon["w"]}x{icon["h"]}, hotspot {hot}')
    away_from_bounds(g); g.to_movement(); x, y = ground(g); time.sleep(0.6)
    before = D.grab()
    if not before: return
    (r0, ox, oy), arrow = win_offset(g, before, x, y)
    check(r0 > 0.9, f'the Move arrow found at the pointer before panning ({r0:.0%}; window offset {ox},{oy})')
    at = lambda raw, keep=None: ratio(raw, icon, x + ox - hot[0], y + oy - hot[1], keep)
    outside = lambda X_, Y_: X_ < hot[0] or Y_ < hot[1]          # icon pixels outside the arrow's box (left/above the pointer)
    mk = log_mark(); ctrl(True, 0.5); held = D.grab()
    r1 = at(held)
    check(was_on(mk) and r1 > 0.9, f'panning, pointer still: the move-camera cursor centred on the pointer by its own hotspot '
          f'({r1:.0%} of its opaque pixels at pointer - (16,17))')
    rs = []
    for _ in range(4): time.sleep(0.12); rs.append(at(D.grab()))
    check(min(rs) > 0.9, f'no flicker: 4 captures while held still all show it ({", ".join(f"{r:.0%}" for r in rs)})')
    ctrl(False, 0.5); rel_ = D.grab()
    ra = ratio(rel_, arrow, x + ox, y + oy); ro = at(rel_, outside)
    fp = same(before, rel_, x + ox - hot[0], y + oy - hot[1], icon['w'], icon['h'])
    check(ra > 0.9 and ro < 0.3 and fp > 0.9, f'release without camera motion: the arrow back ({ra:.0%}), no trail of the '
          f'move-camera cursor outside the arrow box ({ro:.0%} of it left), its footprint as before panning ({fp:.0%})')
    # while the camera moves, and a release after motion
    mk = log_mark(); ctrl(True, 0.3); rm = []
    for _ in range(3): XT.rel(-4, 0, 5); rm.append(at(D.grab()))
    time.sleep(0.4); ctrl(False, 0.6); after = D.grab()
    check(min(rm) > 0.9, f'shown while the camera moves ({", ".join(f"{r:.0%}" for r in rm)})')
    check(ratio(after, arrow, x + ox, y + oy) > 0.9 and at(after, outside) < 0.3, 'release after motion: the arrow back, no trail')
    # near the top band and the right-hand strip: clipped to the world view, the interface untouched
    # near the top band (clipped there), the right-hand strip and the knapsack (both drawn over the world view; the
    # cursor is drawn on top of them like every native cursor): nothing left behind after the release
    for name, px, py in (('top band', 300, 50), ('right strip', 597, 260), ('knapsack edge', 508, 400)):
        g.hover(px, py, 0.5); time.sleep(0.3); b = D.grab()
        mk = log_mark(); ctrl(True, 0.5); hcap = D.grab(); ctrl(False, 0.5); a = D.grab()
        region = (px + ox - 20, oy, 40, 47) if name == 'top band' else (px + ox - 18, py + oy - 18, 38, 38)
        s_held, s_after = same(b, hcap, *region), same(b, a, *region)
        shown = at(hcap) if name != 'top band' else None
        if name == 'top band':
            check(was_on(mk) and s_held > 0.97 and s_after > 0.97, f'top band: the interface above the pointer untouched while '
                  f'panning ({s_held:.0%}) and after ({s_after:.0%}): clipped to the world view')
        else:
            r_icon = ratio(hcap, icon, px + ox - hot[0], py + oy - hot[1], lambda X_, Y_: px - hot[0] + X_ < 600 and py - hot[1] + Y_ < 470)
            check(was_on(mk) and s_after > 0.97, f'{name}: shown while panning ({r_icon:.0%} of its pixels inside the world '
                  f'view), the area exactly as before after the release ({s_after:.0%}): no trail')
        g.hover(x, y, 0.3)
    # an explicit weapon's cursor and a pending decoy's cursor come back
    g.hover(x, y, 0.3); T('seq', 0, 'k:G'); C.wait_sel(g, 0x01, 1.5); time.sleep(0.5)
    name0 = g.cursor(); b = D.grab(); hx, hy = struct.unpack('<ii', g.m.read(g.m.u32(0x7B72E8) + 0x4C, 8))
    mk = log_mark(); ctrl(True, 0.5); hcap = D.grab(); ctrl(False, 0.6); a = D.grab(); name1 = g.cursor()
    box = struct.unpack('<4i', g.m.read(g.m.u32(0x7B72E8) + 0x3C, 16))
    check(at(hcap) > 0.9 and name1 == name0 and C.sel(g) == 0x01 and same(b, a, box[0] + ox, box[1] + oy, box[2], box[3]) > 0.9,
          f'pistol (G, cursor {name0}, hotspot {hx},{hy}): the move-camera cursor centred while panning ({at(hcap):.0%}), '
          f'the pistol cursor back after ({name1})')
    g.to_movement(); time.sleep(0.4); x, y = ground(g); mk0 = log_mark(); D.wheel(1); time.sleep(0.6)
    if pending_item():
        item = pending_item(); b = D.grab(); mk = log_mark(); ctrl(True, 0.5); hcap = D.grab(); ctrl(False, 0.8); a = D.grab()
        box = struct.unpack('<4i', g.m.read(g.m.u32(0x7B72E8) + 0x3C, 16))
        check(at(hcap) > 0.9 and pending_item() == item and same(b, a, box[0] + ox, box[1] + oy, box[2], box[3]) > 0.9,
              f'pending {item}: the move-camera cursor while panning ({at(hcap):.0%}), the {item} cursor back after (still pending)')
        g.to_movement()
    else: note('cursor: nothing pending after the wheel here; pending-cursor check skipped')
    l = [x_ for x_ in X.log_text().splitlines() if 'camera panning cursor:' in x_]
    check(l and "the game's own move-camera cursor" in l[0], f'cursor validated once | {l[0][11:160] if l else "-"}')


def grp_credraw(g):
    """D159: the game's mouse-move redraw (FUN_00637390, into its temporary buffer) while panning draws the move-camera
    cursor, never the current cursor's own image; parameterised over the cursors the panning can start from"""
    print('== credraw: pointer moves while panning, per cursor (mouse-move redraw path)', flush=True)
    icon, hot = cam_icon(g)
    def setup_move(): g.to_movement(); return True
    def setup_key(k, item):
        def f():
            g.to_movement(); time.sleep(0.3); T('seq', 0, f'k:{k}'); return C.wait_sel(g, item, 1.5)
        return f
    def setup_pending():
        g.to_movement(); time.sleep(0.4); D.wheel(1); time.sleep(0.6)
        if pending_item() is None: return False
        return True
    cases = (('Move arrow', setup_move), ('pistol (G)', setup_key('G', 0x01)), ('knife (X)', setup_key('X', 0x07)),
             ('pending equipment (wheel)', setup_pending))
    for name, setup in cases:
        x, y = ground(g); time.sleep(0.3)
        if not setup(): note(f'credraw: {name} could not be set up here; skipped'); continue
        time.sleep(0.5); cur0 = g.cursor(); pend0 = pending_item(); sel0 = C.sel(g)
        disp = g.m.u32(0x7B72E8); own = image(g, g.m.u32(g.m.u32(disp + 0x38) + 8))
        ohot = struct.unpack('<2i', g.m.read(disp + 0x4C, 8))
        mk = log_mark(); ctrl(True, 0.4); caps = []
        for k in range(16):
            px = x + (k % 2); T('seq', 0, f'v:{px},{y}')
            if k % 4 == 3:
                raw = D.grab()
                caps.append((ratio(raw, icon, px - hot[0], y - hot[1]),
                             ratio(raw, own, px - ohot[0], y - ohot[1], lambda X_, Y_: not (px - ohot[0] + X_ - (px - hot[0]) in range(icon['w']) and y - ohot[1] + Y_ - (y - hot[1]) in range(icon['h'])))))
        T('seq', 0, f'v:{x},{y}'); time.sleep(0.2)
        ctrl(False, 0.7); cur1 = g.cursor()
        off = lines(mk, 'camera panning OFF'); mm = re.search(r'mouse-move redraws (\d+), none drawn (\d+)', off[-1]) if off else None
        rd, empty = (int(mm.group(1)), int(mm.group(2))) if mm else (0, -1)
        check(rd >= 8 and empty == 0 and min(c[0] for c in caps) > 0.9 and max(c[1] for c in caps) < 0.3 and
              cur1 == cur0 and pending_item() == pend0 and C.sel(g) == sel0,
              f'{name} ({cur0}): {rd} mouse-move redraws while panning, every one with the move-camera cursor (none with '
              f'its own image: {empty} empty); captures: move-camera {min(c[0] for c in caps):.0%}, own image outside it '
              f'{max(c[1] for c in caps):.0%}; after the release {cur1}, selection/pending kept')
        g.to_movement(); time.sleep(0.3)
    l = [x_ for x_ in X.log_text().splitlines() if 'first mouse-move redraw' in x_]
    if l: note(l[0][11:200])


def grp_nocursor(g):
    print('== nocursor: pointer re-centring mode keeps the game\'s own cursor', flush=True)
    x, y = ground(g); mk = log_mark(); ctrl(True); XT.rel(-3, 0, 3); time.sleep(0.4); ctrl(False)
    off = [l for l in lines(mk, 'camera panning OFF')]
    check(off and 'move-camera cursor draws 0' in off[-1], f'no move-camera cursor without the held pointer | {off[-1][11:80] if off else "-"}')


# ------------------------------------------------------------------------------------------------ clicks
def held_back(mk, what): return [l for l in lines(mk, 'held back') if what in l]


def grp_clicks(g):
    print('== clicks: left/right clicks held back while panning', flush=True)
    g.to_movement(); g.idle(5); x, y = ground(g)
    # a left click on open ground: no Move
    mk = log_mark(); ctrl(True); XT.click(1); time.sleep(0.6); a = g.snap().get('action'); ctrl(False)
    check(not a and held_back(mk, 'left press') and held_back(mk, 'left release'),
          f'left click while panning: no order ({a}), press and release held back')
    # right click with an explicit pistol: stays selected (natively a right-click would put it away)
    T('seq', 0, 'k:G'); C.wait_sel(g, 0x01, 1.5)
    mk = log_mark(); ctrl(True); XT.click(3); time.sleep(0.6); s_ = C.sel(g); ctrl(False, 0.8)
    check(s_ == 0x01 and C.sel(g) == 0x01 and held_back(mk, 'right press') and held_back(mk, 'right release'),
          f'right click while panning: the pistol stays ({s_:#x}, after the release {C.sel(g):#x})')
    g.to_movement(); time.sleep(0.4)
    # double click: no run order
    mk = log_mark(); ctrl(True); XT.click(1, 0.03); time.sleep(0.05); XT.click(1, 0.03); time.sleep(0.6); a = g.snap().get('action'); ctrl(False)
    check(not a and len(held_back(mk, 'left')) == 4, f'double click while panning: no order ({a}); {len(held_back(mk, "left"))} messages held back')
    # a click spanning the release: the release after panning is held back too, then clicks work
    mk = log_mark(); ctrl(True); XT.button(1, True); time.sleep(0.2); ctrl(False, 0.4); XT.button(1, False); time.sleep(0.5)
    a = g.snap().get('action')
    check(not a and held_back(mk, 'panning has ended'), f'press while panning, released after the key: release held back, no order ({a})')
    p = g.unit_pos(); w = (p[0] + 70, p[1] + 20); cx, cy = g.client(w); g.hover(cx, cy, 0.3)
    mk = log_mark(); XT.click(1); time.sleep(0.6); a = g.snap().get('action')
    check(a and not lines(mk, 'held back'), f'the next ordinary click is the game\'s own Move ({a}): no orphaned button')
    g.idle(10)
    # a press before the key: not panning for that hold
    x, y = ground(g); mk = log_mark(); XT.button(3, True); time.sleep(0.2); ctrl(True, 0.5)
    l = last_pan(mk); XT.button(3, False); time.sleep(0.2); ctrl(False)
    check('not panning' in l and 'button' in l and not held_back(mk, 'right'), f'button held at the press: the key stays the '
          f'game\'s own, the right release reaches the game | {l[11:150]}')
    # focus loss with a held-back press: the next press goes to the game
    g.to_movement(); x, y = ground(g)
    mk = log_mark(); ctrl(True); XT.button(1, True); time.sleep(0.2); T('seq', 0, 'F:700'); time.sleep(1.2)
    XT.button(1, False); ctrl(False); time.sleep(0.3)
    off = [l for l in lines(mk, 'camera panning OFF')]
    check(off and 'lost the focus' in off[-1], 'focus loss while a press is held back: panning OFF')
    p = g.unit_pos(); w = (p[0] - 60, p[1] + 20); cx, cy = g.client(w)
    T('seq', 0, f'W:{cx},{cy}', f'v:{cx},{cy}'); time.sleep(0.4)
    mk = log_mark(); T('seq', 0, f'c:{cx},{cy}'); time.sleep(0.6); a = g.snap().get('action')
    check(a, f'after the focus came back a click is the game\'s own Move ({a})')
    g.idle(10)


def grp_ctrlclick(g):
    """D170: Ctrl stays the game's own (vehicle and machine-gun fire, SMG volleys) unless it is the pan key"""
    print(f'== ctrlclick: native Ctrl with the pan key {PANKEYNAME}', flush=True)
    ic = C.ctl(g)
    g.select_tok('COMANDO'); g.to_movement(); g.idle(5); away_from_bounds(g)
    # 1. Ctrl + motion over the world view (aiming)
    ground(g); mk = log_mark(); c0 = cam(g)
    XT.key('lctrl', True); time.sleep(0.3); p0 = XT.pointer(); XT.rel(6, 3, 8); time.sleep(0.4)
    flag = g.m.u32(ic + 0x2F0); c1 = cam(g); p1 = XT.pointer()
    XT.key('lctrl', False); time.sleep(0.4)
    if CTRL_PAN:
        check(was_on(mk) and p1 == p0 and c1 != c0, f'PAN_KEY = {PANKEYNAME}: Ctrl + motion pans (the documented conflict) | {last_pan(mk)[11:120]}')
    else:
        check(not lines(mk, 'camera panning') and p1 != p0 and c1 == c0 and flag & 0x30,
              f'Ctrl + motion: no panning, the pointer moves ({p0} -> {p1}), camera still, the game\'s own Ctrl flag '
              f'(controller +0x2F0) = {flag:#x}')
    # 2. Ctrl+click on open ground: the game's own Ctrl+click Move
    g.to_movement(); g.idle(5)
    p = g.unit_pos(); w = (p[0] + 60, p[1] + 30); x, y = g.client(w); g.hover(x, y, 0.3)
    mk = log_mark(); XT.key('lctrl', True); time.sleep(0.25); XT.click(1); time.sleep(0.5)
    XT.key('lctrl', False); time.sleep(0.3)
    started = [l for l in lines(mk, 'move #') if 'Move order' in l and 'started' in l]
    clicked = [l for l in lines(mk, 'click: left') if 'will execute' in l]
    if CTRL_PAN:
        check(not started and held_back(mk, 'left press'), f'PAN_KEY = {PANKEYNAME}: Ctrl+click on the ground held back (the documented conflict)')
    else:
        check(started and clicked and not held_back(mk, 'press') and not lines(mk, 'camera panning'),
              f'Ctrl+click on the ground reaches the game: its own Move | {started[0][11:150] if started else "no Move order"}')
    g.idle(10)
    # 3. the Driver's SMG: Ctrl+click at a point beside him (no walking: walking toward soldiers loses mission 1)
    if g.select_tok('CONDUC') is None: note('ctrlclick: no Driver in this mission; SMG case skipped'); return
    g.to_movement(); g.idle(5)
    unit = g.m.u32(C.cur_panel(g) + 0xDB8)
    T('seq', 0, 'k:M')
    if not C.wait_sel(g, 0x20, 1.5): note(f'ctrlclick: SMG not selected ({C.sel(g):#x}); SMG case skipped'); return
    p = g.pos(unit); P.S.K.centre_world(g, *p); ux, uy = g.client(p, recentre=False)
    w = (p[0] + (70 if ux < 320 else -70), p[1] + (20 if uy < 240 else -20)); x, y = g.client(w, recentre=False)
    if not (40 < x < 600 and 60 < y < 420): note(f'ctrlclick: point beside the Driver not on screen ({x},{y}); SMG case skipped'); return
    g.hover(x, y, 0.4); cur = g.cursor()
    mk = log_mark(); XT.key('lctrl', True); time.sleep(0.3); flag = g.m.u32(ic + 0x2F0); XT.click(1); time.sleep(0.4)
    a = g.m.u32(unit + 0x33C); name = g.m.rtti(a) if a else None
    seen = set(); t0 = time.time()
    while time.time() - t0 < 1.5 and a:
        seen.add(g.m.u32(a + 0x28)); time.sleep(0.05)
    XT.key('lctrl', False); time.sleep(0.3)
    clicked = [l for l in lines(mk, 'click: left') if 'will execute' in l]
    if CTRL_PAN:
        check(not a and held_back(mk, 'left press'), f'PAN_KEY = {PANKEYNAME}: the SMG Ctrl+click is held back (the documented conflict)')
    else:
        check(a and clicked and not held_back(mk, 'press') and not lines(mk, 'camera panning') and flag & 0x30,
              f'Driver\'s SMG ({cur}), Ctrl+click at a point: the game\'s own order {name} with its Ctrl flag {flag:#x}, '
              f'phases {sorted(seen)}, nothing held back')
    g.to_movement()


def grp_corders(g):
    print('== corders: orders go on when clicks are held back during panning', flush=True)
    for dx, dy in ((-120, 40), (100, 50), (-60, -80), (90, -60)):
        g.to_movement(); g.idle(5)
        p = g.unit_pos(); dest = (p[0] + dx, p[1] + dy)
        x, y = g.client(dest)
        if not (60 < x < 560 and 80 < y < 420): continue
        g.hover(x, y, 0.3); mk = log_mark(); T('seq', 0, f'c:{x},{y}'); time.sleep(0.4)
        a0 = g.snap().get('action')
        if not a0: continue
        ctrl(True); XT.rel(5, 0, 4); XT.click(1); XT.click(3); time.sleep(0.5); a1 = g.snap().get('action'); ctrl(False)
        g.idle(15); time.sleep(0.5)
        arr, fail = lines(mk, 'arrived at step'), lines(mk, ': failed at step')
        if fail and not held_back(mk, 'left press'):
            note(f'corders: destination {dest} not reached ({fail[-1][11:90]}); next point'); continue
        check(a1 == a0 and held_back(mk, 'left press') and held_back(mk, 'right press') and arr and not fail,
              f'a walk with a left and a right click while panning: the same order, arrived | {arr[-1][11:110] if arr else (fail[-1][11:110] if fail else "-")}')
        return
    check(False, 'corders: no reachable destination found')


def grp_cdeploy(g):
    print('== cdeploy: an accepted decoy deployment goes on (pan + click during the walk)', flush=True)
    gd = D.G(); gd.to_movement(); gd.idle()
    if gd.slots() != (1, 0, 0): note(f'cdeploy: decoy not held ({gd.slots()}); skipped'); return
    def pan_click(x, y):
        ctrl(True); XT.rel(-3, 0, 4); XT.click(1); time.sleep(0.2); ctrl(False)
    # on snow the terrain cycle is Move -> Shovel -> Decoy (5.5): wheel on to the decoy
    w = gd.farther(); x, y = gd.client(w); gd.hover(x, y, 0.3); mk = log_mark()
    for _ in range(2):
        D.wheel(1); time.sleep(0.3)
        if gd.dll_pending(): break
    e = None
    if not gd.dll_pending(): note(f'cdeploy: decoy not offered at {w}')
    else:
        T('seq', 0, f'W:{x},{y}', f'c:{x},{y}'); D.M.wait_line(mk, lambda l: 'bound to move' in l, 3); pan_click(x, y)
        D.M.wait_line(mk, lambda l: 'sequencer: ended in state' in l, 40); time.sleep(0.5)
        el = lines(mk, 'sequencer: ended in state'); e = el[-1] if el else ''
    check(e and 'decoy placed' in e and held_back(mk, 'left press') and gd.slots() == (0, 1, 0),
          f'decoy deployed after the confirmed arrival; panning and a held-back click during the walk | {e[11:140] if e else "-"}')


class Circle:
    """continuous real pointer motion: one relative step of `speed` px every ~16 ms, turning 15 degrees per step (a
    circle of radius ~3.8 * speed around the start, so the pointer stays well inside the world view)"""
    def __init__(self, speed): self.speed, self.a = speed, 0.0

    def step(self, n=1):
        pts = []
        for _ in range(n):
            XT.rel(round(self.speed * math.cos(self.a)), round(self.speed * math.sin(self.a)), 1, 0.016)
            self.a += math.pi / 12; pts.append(XT.pointer())
        return pts


def settled(pts):
    """index from which the pointer no longer moves (len(pts) if it never stops)"""
    k = len(pts)
    while k > 0 and pts[k - 1] == pts[-1]: k -= 1
    return k if k < len(pts) - 2 else len(pts)


def moved(pts): return len(set(pts)) > 1


MAX_STEPS = 8   # ~8 motion steps of ~17 ms: one game frame (50 ms) plus the 15 ms timer, with margin


def moving_cycle(g, speed, pre=12, held=24, post=12):
    x, y = ground(g); time.sleep(0.2)
    c, mk = Circle(speed), log_mark()
    c.step(pre)
    XT.key(PANKEY, True); t0 = time.time()
    hp = c.step(held); c0 = cam(g)
    XT.key(PANKEY, False); time.sleep(0.1)
    c1 = cam(g); pp = c.step(post); time.sleep(0.3); c2 = cam(g)
    k = settled(hp); ms = round((time.time() - t0) * 1000 * k / max(1, held))
    ons, offs = lines(mk, 'camera panning ON ('), lines(mk, 'camera panning OFF (')
    waits, nat = lines(mk, 'waiting -'), lines(mk, 'not panning')
    mot = lines(mk, 'pressed during mouse motion')
    fs = lines(mk, 'camera panning: first step')
    m = re.search(r'first step ([+-]\d+),([+-]\d+)', fs[-1]) if fs else None
    first = (int(m.group(1)), int(m.group(2))) if m else None
    dll_ms = re.search(r'(\d+) ms after the press', mot[-1]).group(1) if mot else '0'
    check(len(ons) == 1 and not waits and not nat and k <= MAX_STEPS,
          f'speed {speed} px/step ({speed * 60} px/s): panning ON at once during motion - pointer held after {k} step(s) '
          f'(~{ms} ms), DLL decision {dll_ms} ms after the press, waiting lines {len(waits)}, native {len(nat)}')
    check(first is not None and abs(first[0]) <= 4 * speed + 2 and abs(first[1]) <= 4 * speed + 2,
          f'speed {speed}: no camera jump at the start (first step {first}, at most ~4 motion steps of {speed})')
    check(len(offs) == 1 and 'key released' in offs[0] and 'steps refused 0' in offs[0] and moved(pp) and c2 == c1,
          f'speed {speed}: release during motion: OFF, the pointer moves freely again ({pp[0]} -> {pp[-1]}), camera '
          f'still ({c1} -> {c2})')
    return k


def grp_moving(g):
    print('== moving: the pan key pressed and released during continuous mouse motion', flush=True)
    away_from_bounds(g)
    for speed in (2, 6, 15):
        for _ in range(3): moving_cycle(g, speed)
    # repeated transitions in one continuous motion (no pause between them)
    x, y = ground(g); time.sleep(0.2)
    mk = log_mark(); n = 8; ks, frees = [], []
    for i in range(n):
        c = Circle(3 if i % 2 else 10); c.a = i * 0.7
        c.step(15) if i == 0 else None
        XT.key(PANKEY, True); ks.append(settled(c.step(15)))
        XT.key(PANKEY, False); frees.append(moved(c.step(15)))
    time.sleep(0.3)
    ons, offs = lines(mk, 'camera panning ON ('), lines(mk, 'camera panning OFF (')
    waits, nat = lines(mk, 'waiting -'), lines(mk, 'not panning')
    check(len(ons) == n and len(offs) == n and not waits and not nat and max(ks) <= MAX_STEPS and all(frees),
          f'{n} transitions in one continuous motion: ON {len(ons)}, OFF {len(offs)}, pointer held after {ks} steps, '
          f'free after each release {frees}, waiting {len(waits)}, native {len(nat)}')
    # moving over the portraits: the key stays the game's own (Ctrl+click grouping)
    g.hover(150, 25, 0.3); mk = log_mark()
    XT.rel(4, 0, 10); XT.key(PANKEY, True)
    pts = [XT.pointer()]; XT.rel(4, 0, 10); pts.append(XT.pointer())
    XT.key(PANKEY, False); time.sleep(0.3)
    nat = lines(mk, 'not panning')
    check(not lines(mk, 'camera panning ON (') and nat and 'portraits' in nat[-1] and moved(pts),
          f'moving over the portraits: no panning, the key stays the game\'s own | {nat[-1][11:120] if nat else "-"}')


def main():
    which = sys.argv[1:]
    lt = X.log_text()
    if which == ['off']:
        g = P.G(); grp_off(g); XT.release_all()
        r = X.results; print(f'\n{sum(r)}/{len(r)} checks passed', flush=True); sys.exit(0 if all(r) else 1)
    check(re.search(r'0\.[7-9]\.\d-stage[7-9]', lt) and 'camera panning (Stage 7): on' in lt and
          'camera setter (FUN_0061d4d0, the world view\'s own SetCameraPos): code verified' in lt,
          'startup: version 7, camera panning on, camera setter verified')
    m = re.search(r'camera panning \(Stage 7\): on, key ' + PANKEYNAME + r', sensitivity ([\d.]+), inversion (\w+)', lt)
    check(m and abs(float(m.group(1)) - SENS) < 1e-3, f'configured key {PANKEYNAME}, sensitivity {SENS} ({m.group(0)[24:] if m else "-"})')
    g = P.G()
    XT.rel(2, 0, 2); XT.rel(-2, 0, 2); time.sleep(0.3)   # the one-time raw input probe sees motion
    if not POINTER_MODE:
        check('relative raw mouse input available' in X.log_text(), 'raw mouse input seen (probe)')
    # 'life' last: the focus helper (cec_sendkey F:) stops real X input reaching the game (harness, F.28)
    for name in ('basic', 'moving', 'bounds', 'edge', 'release', 'wheel', 'action', 'orders', 'combat', 'portraits', 'click',
                 'cursor', 'credraw', 'nocursor', 'corders', 'cdeploy', 'clicks', 'ctrlclick', 'life'):
        if name in which:
            try: globals()['grp_' + name](g)
            except Exception as ex:
                import traceback; traceback.print_exc(); check(False, f'{name}: exception {ex!r}')
            finally: XT.release_all(); time.sleep(0.3)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
