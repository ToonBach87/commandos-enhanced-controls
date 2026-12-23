#!/usr/bin/env python3
"""Stage 5.6 contextual Hand on bodies and the carrying guard for the Green Beret, in-game (test game only: working
copy, cec-test or cec-proton prefix, private display :73).

Needs a session started with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 ... ingame_session.py --stay.
Mission 1 has no body at the start: the suite makes one with the Stage 3.2 ambush on VIGI_COM0 (stage45_k1; up to
about 5 minutes; the mission is restarted first). Evidence: the DLL's 'hand:', 'carry:', 'context:', 'K1' log lines;
the panel, the unit's order and fields, the body list (engine +0x14C8) and the game's cursor record, read through
/proc/<pid>/mem (read-only). Names of fields are analyst-assigned (G.16).

Groups run in this order on the one body (default: all):
  stab        knife ambush with the pointer left on the victim: nothing selected during the approach and the stab;
              afterwards the Hand over the finished knife (4 -> 5); the click is the original pickup
  carry       carrying: buttons, no automatic knife over a living enemy; the wheel selects nothing while carrying
              (D116): stationary, walking, rapid input, over a living enemy / the carried body / snow / ordinary
              ground; movement afterwards; the player's knapsack knife (original) and the wheel over it; switching
              commandos and back
  refuse      opportunistic: a right-click drop at the top of the forest notch north of the start (the only enclosed
              spot the sector survey found); if the game refuses it, the guard must stay on; otherwise noted
  drop        original right-click drop; the commando standing on the body is not a Hand target; afterwards the
              wheel and the contextual selection work again
  hover       Move over the body -> Hand + CUR_COGER; hovering never picks up; leave -> Move; return -> Hand; the wheel
              over the body keeps the Hand (D117)
  edges       grid over the body rectangle: the DLL offers the Hand only where the game's own Hand shows CUR_COGER
  pending     a pending decoy ends over the body and is not restored on ground
  xcarry      X while carrying, then a ground click: the original knife order replaces the carry (body dropped)
  life        mission restart while carrying; the wheel works again afterwards
Separate session: hand_off (CEC_HAND_CONTEXT=0): no Hand over the body, original H pickup, carrying guard (automatic
selection and wheel) kept.
Usage: stage56_body.py [group ...] | hand_off
"""
import math, os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage43_context as C  # noqa: E402
import stage45_k1 as K  # noqa: E402
import stage51_move as M  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage55_shovel as S  # noqa: E402
import xwarp  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since  # noqa: E402

ENG = 0x7812B8
VT_HAND, VT_CARRY, VT_KNIFE = 0x6DCB9C, 0x6DD0AC, 0x6DC40C
HAND, KNIFE, DECOY = 0x0F, 0x07, 0x25
PATROL, SENTRY = 'VIGI_COM0', 'VIGI_COM1'
notes = []


def note(s): notes.append(s); print('note:', s, flush=True)


def lines(mk, key): return [l for l in log_since(mk).splitlines() if key in l]


def selects(mk, item='HAND'): return [l for l in lines(mk, 'context:') if f'-> select {item}' in l]


def auto_calls(mk): return [l for l in lines(mk, 'context:') if '(OnCommand)' in l or '(Deselect)' in l]


WHEEL_RE = re.compile(r'\] (terrain )?wheel [+-]\d')


def wheel_acts(mk):
    """wheel log lines that did something (a selection, a pending action, a skip) - not the carrying guard's"""
    return [l for l in log_since(mk).splitlines() if WHEEL_RE.search(l) and 'ignored - carrying a body' not in l]


def wheel_ignored(mk): return lines(mk, 'ignored - carrying a body')


NOTCH = (1196.0, 3438.0)   # top of the forest notch north of the start (map 1196,2210; sector survey 2026-12-20)


class G(S.G):
    def bodies(self):
        e = self.m.u32(ENG); n, arr = self.m.u32(e + 0x14D4), self.m.u32(e + 0x14D8); out = []
        for i in range(min(n, 200)):
            b = self.m.u32(arr + 4 * i)
            if b == 0xFFFFFFFF: break
            if b: out.append(b)
        return out

    def body(self):
        return next((b for b in self.bodies() if self.m.cstr(b + 0x14, 20) == PATROL), None)

    def unit(self): return self.snap().get('unit') or 0

    def order(self):
        """(vtable, phase, field) of the commando's order: knife target +0x174, Hand body +0x17C, carry body +0x170"""
        u = self.unit(); a = self.m.u32(u + 0x33C) if u else 0
        if not a: return None, None, None
        vt = self.m.u32(a)
        f = {VT_KNIFE: 0x174, VT_HAND: 0x17C, VT_CARRY: 0x170}.get(vt)
        return vt, self.m.u32(a + 0x160), self.m.u32(a + f) if f else None

    def carrying(self):
        """the commando carries the body: carry order phase 3 and the body's +0x134 = his +0x130"""
        vt, ph, b = self.order(); u = self.unit()
        return vt == VT_CARRY and ph == 3 and b and self.m.u32(b + 0x134) == self.m.u32(u + 0x130)

    def lying(self, b):
        """the body lies on the ground: not carried, in VISIBLES"""
        return self.m.u32(b + 0x134) == 0 and self.m.u32(b + 0x38) & 0x10

    def dist(self, b):
        p, q = self.pos(b), self.unit_pos(); return math.hypot(p[0] - q[0], p[1] - q[1])

    def free_point(self, b):
        """client point inside b's rectangle and outside every other living element's rectangle (the commando's
        above all), nearest the rectangle's centre; None if there is none"""
        r = self.rect(b); E = self.elems(); live = []
        for n, e in E.items():
            if e != b and not (self.m.u32(e + 0x228) & 0x1000): live.append(self.rect(e))
        cx, cy = r[0] + r[2] / 2, r[1] + r[3] / 2; best = None
        for mx in range(r[0] + 2, r[0] + r[2] - 1, 2):
            for my in range(r[1] + 2, r[1] + r[3] - 1, 2):
                if any(q[0] <= mx < q[0] + q[2] and q[1] <= my < q[1] + q[3] for q in live): continue
                d = (mx - cx) ** 2 + (my - cy) ** 2
                if best is None or d < best[0]: best = (d, mx, my)
        return self.to_client(best[1], best[2]) if best else None

    def feet_point(self, v):
        """client point where v's body will lie: a lying body's rectangle is centred on its position (F.20.1), a
        standing one lies above it; the nearest point to v's position outside the commando's rectangle"""
        x, y = self.pos(v); mx, my = int(x), int(y / K.KY)
        cr = self.rect(self.elems()['COMANDO'])
        for d in sorted(((dx, dy) for dx in range(-10, 11, 2) for dy in range(-10, 11, 2)), key=lambda t: t[0] ** 2 + t[1] ** 2):
            px, py = mx + d[0], my + d[1]
            if not (cr[0] <= px < cr[0] + cr[2] and cr[1] <= py < cr[1] + cr[3]): return self.to_client(px, py)
        return None

    def body_client(self, b):
        """a free client point on the body, the camera moved onto the body first if needed"""
        p = self.free_point(b)
        if not p or not (40 < p[0] < 470 and 90 < p[1] < 390):
            self.centre_on(b); p = self.free_point(b)
        return p

    def wait_cursor(self, name, secs=0.8):
        t0 = time.time()
        while time.time() - t0 < secs:
            if self.cursor() == name: return True
            time.sleep(0.03)
        return self.cursor() == name

    def until(self, cond, secs):
        t0 = time.time()
        while time.time() - t0 < secs:
            if cond(): return round((time.time() - t0) * 1000)
            time.sleep(0.03)
        return None

    def walk_off(self, b, d=(100.0, 100.0)):
        """walk the commando to a point beside the body (clear of it), back in Move"""
        p = self.pos(b); w = (p[0] + d[0], p[1] + d[1])
        self.to_movement(); self.click_world(w); self.idle(20); self.to_movement()


def restart(g): g = M.restart(g); g = G(); g.to_movement(); g.idle(); return g


# ------------------------------------------------------------------------------------------------ the ambush
def ambush(g, pointer_stays=True):
    """the Stage 3.2 ambush on VIGI_COM0 (stage45_k1). pointer_stays: the pointer is left at the click and moved onto
    the body when he dies (Hand over the finished knife); else it goes back to ground (K1 clears the knife first).
    Returns (rows, mk, point) or None."""
    try:
        E, c = K.setup(g)
    except SystemExit as e:
        note(f'ambush setup: {e}'); return None
    v = E[PATROL]
    if not K.walk_to(g, c, K.CORNER, 30): note('ambush: the Green Beret did not reach the corner'); return None
    K.view(g)
    gx, gy = K.scr(g, K.HOME); g.rest = (gx, gy)
    g.hover(gx, gy, 0.2, confirm=False)
    t0 = time.time(); fired = False
    while time.time() - t0 < 150:
        vx0, vy0 = g.pos(v); time.sleep(0.15); vx1, vy1 = g.pos(v)
        if math.hypot(vx1 - 312, vy1 - 3475) < 70 and vy1 - vy0 < -0.3: fired = True; break
        if K.failed(g): break
    if not fired: note('ambush: VIGI_COM0 did not turn north near (312,3475) within 150 s'); return None
    dvx, dvy = (vx1 - vx0) / 0.15, (vy1 - vy0) / 0.15
    r = g.rect(v)
    ax, ay = g.to_client(r[0] + r[2] // 2 + int(dvx * 0.25), r[1] + r[3] // 2 + int(dvy / K.KY * 0.25))
    mk = log_mark()
    tail = [] if pointer_stays else [f'W:{gx},{gy}', f'v:{gx},{gy}']
    T('seq', 0, f'W:{ax},{ay}', f'v:{ax},{ay}', 'p:120', f'd:{ax},{ay}', *tail)
    if pointer_stays:
        # the patrol walks on during the approach (about 6 s) and the stab often happens off screen: camera onto him
        # now (arrow keys are camera-only; the pointer parks on ground, where nothing clears an approaching knife)
        time.sleep(0.4); g.centre_on(v)
    rows = []; moved = None; t0 = time.time(); dead_t = None; warned = False
    gm = g.game_mouse(); px, py = xwarp.pointer(); off = (px - (gm[0] + 2), py - (gm[1] + 2))  # X screen - client
    while time.time() - t0 < 15:
        s = g.snap(); vt, ph, _ = g.order(); dead = bool(g.m.u32(v + 0x228) & 0x1000)
        rows.append((round((time.time() - t0) * 1000), s.get('state'), s.get('sel'), s.get('armed'),
                     ph if vt == VT_KNIFE else None, dead, g.cursor()))
        if dead and dead_t is None: dead_t = time.time()
        # from the stab on, the pointer follows the spot where the body lies (then: the body itself), clear of the
        # commando, with direct X pointer moves on the private display (a Wine helper launch takes about 1 s, longer
        # than the stab animation, about 0.8 s)
        if pointer_stays and ((vt == VT_KNIFE and ph == 5) or (dead and s.get('sel') != HAND)):
            p = g.free_point(v) if dead else g.feet_point(v)
            if p and 5 <= p[0] <= 500 and 50 <= p[1] <= 400:
                if p != moved: xwarp.warp(p[0] + off[0], p[1] + off[1]); moved = p
            elif not warned:
                warned = True; note(f'ambush: the victim/body is not on screen ({p}); pointer not moved')
        if s.get('sel') == HAND or (dead_t and time.time() - dead_t > 4) or K.failed(g): break
        time.sleep(0.02)
    return rows, mk, moved


def grp_stab(g):
    print('== stab: knife ambush, then the Hand over the finished knife; the click is the original pickup', flush=True)
    res = None
    for attempt in range(2):
        res = ambush(g)
        if res and any(r[4] == 5 for r in res[0]) and g.body(): break
        note(f'ambush attempt {attempt + 1} did not produce a body (harness: patrol timing); restarting'); g = restart(g); res = None
    if not res: check(False, 'stab: a body for the suite (two ambush attempts)'); return g, None
    rows, mk, pt = res
    b = g.body()
    check(b is not None and g.m.u32(b + 0x228) & 0x1000, f'stab: VIGI_COM0 dead and in the game\'s body list ({len(g.bodies())} bodies)')
    busy = [r for r in rows if r[4] in (3, 5)]
    check(busy and all(r[2] in (0, None) for r in busy) and all(r[1] == 4 for r in busy),
          f'stab: nothing selected over the knife during the approach / stab ({len(busy)} samples in phases 3/5)')
    k1 = [l for l in lines(mk, 'K1: knife order idle') if 'phase 3' in l or 'phase 5' in l]
    check(not k1, 'stab: the knife order was not cleared during the approach or the stab')
    h = next((r for r in rows if r[2] == HAND), None)
    if h is None:
        s, ms = g.wait(lambda s: s.get('sel') == HAND, 2.0); h = (None, s.get('state'), s.get('sel'), s.get('armed'), None, True, g.cursor()) if ms is not None else None
    sl = selects(mk)
    over_knife = h is not None and h[1] == 5 and h[3] == KNIFE
    check(h is not None, f'stab: the Hand selected once the victim is a body | {sl[0][11:170] if sl else "no select line"}')
    if over_knife:
        check(any('state=4->5' in l for l in sl), 'stab: the Hand was selected over the armed knife (4 -> 5, no cancel)')
        pre = [r for r in rows if r[2] == HAND]
        check(all(r[4] in (1, None) for r in pre), 'stab: ... only after the knife order finished (phase 1)')
    else:
        note(f'stab: the Hand came after K1 cleared the knife (pointer reached the body late): {h}')
    check(g.wait_cursor('CUR_COGER'), f'stab: the game shows its own Hand cursor ({g.cursor()})')
    if h is None:
        # not the transition under test (harness: the pointer did not reach the body): still pick the body up by
        # hovering so that the carrying groups run
        if pick_up(g, b): note('stab: body picked up through the hover path instead (carry/drop groups still run)')
        return g, b
    if not pt: pt = g.body_client(b)
    mk2 = log_mark()
    T('seq', 0, f'W:{pt[0]},{pt[1]}', f'c:{pt[0]},{pt[1]}')
    seen = set(); t0 = time.time()
    while time.time() - t0 < 10 and not g.carrying():
        seen.add(g.order()[0]); time.sleep(0.03)
    ok = g.carrying()
    check(ok and VT_HAND in seen, f'stab: click -> original Hand order (approach) -> picked up and carried '
          f'({"ClassAUCoger seen" if VT_HAND in seen else "no Hand order seen"})')
    g.until(lambda: any('PICKED UP' in l for l in lines(mk2, 'carry:')), 1.0)   # the DLL logs it in its next pass
    check(any('PICKED UP' in l for l in lines(mk2, 'carry:')), 'stab: the DLL reports the pickup (carry: PICKED UP)')
    check(not lines(mk2, '(OnCommand)') and not lines(mk2, '(Deselect)'), 'stab: no automatic call after the click')
    return g, b


# ------------------------------------------------------------------------------------------------ carrying
def guard_still(g, mk, s0, label, n=None):
    """after wheel input while carrying: nothing selected, nothing pending, still carrying, the steps logged as ignored"""
    time.sleep(0.8)
    s = g.snap(); ign = wheel_ignored(mk); acts = wheel_acts(mk)
    ok = (s.get('state') == s0.get('state') and s.get('sel') == s0.get('sel') and g.carrying() and not acts
          and not g.dll_pending() and not auto_calls(mk) and (n is None or len(ign) == n) and len(ign) > 0)
    check(bool(ok), f'{label}: nothing selected, still carrying ({len(ign)} steps ignored; state {s.get("state")}, '
              f'sel {s.get("sel"):#x}{"; " + acts[0][11:90] if acts else ""})')


def grp_carry(g, b):
    print('== carry: restrictions and the carrying guard (no automatic selection, no wheel selection)', flush=True)
    mk_group = log_mark()
    bt = g.buttons()
    print(f'  knapsack buttons while carrying (game): {{{", ".join(f"{k:#x}: {v}" for k, v in sorted(bt.items()))}}}', flush=True)
    check(bt.get(HAND) == 1 and bt.get(KNIFE) == 1, 'carry: the game keeps the knapsack buttons enabled (unlike dug in)')
    E = g.elems()
    g.centre_on(E[SENTRY]); p = g.on_screen(E[SENTRY])
    if p:
        mk = log_mark(); g.hover(*p, 1.0)
        s = g.snap()
        check(s.get('state') == 4 and not s.get('sel') and g.carrying() and not auto_calls(mk),
              f'carry: living enemy hovered -> no automatic knife, still carrying ({C.cs.fmt(s)[:60]})')
        check(any('carrying-a-body' in l for l in lines(mk, 'context:')), 'carry: ... logged as carrying-a-body')
        mk = log_mark(); s0 = g.snap(); D.wheel(1); D.wheel(-1)
        guard_still(g, mk, s0, 'wheel over a living enemy while carrying (up, down)', 2)
    else:
        note('carry: VIGI_COM1 not on screen (living-enemy checks untested)')
    g.centre_on(E['COMANDO'])
    # stationary: up, down, up
    q = g.client(g.unit_pos()); gx, gy = q[0] + 60, q[1] + 30
    g.hover(gx, gy, 0.4)
    mk = log_mark(); s0 = g.snap()
    D.wheel(1); D.wheel(-1); D.wheel(-1)
    guard_still(g, mk, s0, 'wheel stationary on ground while carrying (up, down, down)', 3)
    check(any('no equipment is selected by the wheel while carrying' in l for l in wheel_ignored(mk_group)),
          'carry: the first ignored step explains why in the log')
    # rapid input (SendInput, several notches per message burst)
    mk = log_mark(); s0 = g.snap()
    T('seq', 0, 'h:120x6'); T('seq', 0, 'h:-120x6')
    guard_still(g, mk, s0, 'rapid wheel (6 up, 6 down) while carrying')
    # over the carried body itself (its rectangle moves with him)
    r = g.rect(b); x, y = g.to_client(r[0] + r[2] // 2, r[1] + r[3] // 2)
    if 40 < x < 470 and 90 < y < 390:
        mk = log_mark(); g.hover(x, y, 0.6); s0 = g.snap(); D.wheel(1)
        guard_still(g, mk, s0, 'over the carried body: no Hand, wheel ignored', 1)
        check(not selects(mk), 'carry: the carried body is never a Hand target')
    else:
        note(f'carry: carried body off screen ({x},{y})')
    # snow and ordinary ground: no Decoy / Shovel offered by the terrain cycle
    for name, w in (('snow', S.SNOW), ('ordinary ground', S.LAND)):
        K.centre_world(g, w[0], w[1]); x, y = K.scr(g, w)   # camera only (arrow keys); he stays where he is
        mk = log_mark(); g.hover(x, y, 0.5); sec = g.sector_here(); s0 = g.snap()
        D.wheel(1); D.wheel(1)
        guard_still(g, mk, s0, f'wheel over {name} (sector {sec[0]}, {sec[1]}) while carrying: no Decoy/Shovel', 2)
    # walking with the body, wheel during the walk; the walk goes on, same carry order
    g.centre_on(g.elems()['COMANDO'])
    u0 = g.unit_pos(); w = (u0[0] + 140, u0[1] + 60)
    mk = log_mark(); g.click_world(w); time.sleep(0.6)
    a0 = g.m.u32(g.unit() + 0x33C); s0 = g.snap()
    T('seq', 0, 'h:120x1'); T('seq', 0, 'h:-120x2')
    u1 = g.unit_pos()
    guard_still(g, mk, s0, 'wheel while walking with the body')
    time.sleep(0.6); u2 = g.unit_pos()
    check(g.m.u32(g.unit() + 0x33C) == a0 and g.order()[0] == VT_CARRY and math.hypot(u2[0] - u1[0], u2[1] - u1[1]) > 5,
          f'carry: the walk goes on after the wheel (same carry order; moved {math.hypot(u2[0] - u0[0], u2[1] - u0[1]):.0f} units)')
    g.until(lambda: math.hypot(g.unit_pos()[0] - w[0], g.unit_pos()[1] - w[1]) < 10, 6)
    # movement after scrolling: a ground click walks with the body
    u0 = g.unit_pos(); w = (u0[0] - 70, u0[1] + 30)
    mk = log_mark(); g.click_world(w); time.sleep(1.5)
    u1 = g.unit_pos(); vt, ph, _ = g.order()
    check(vt == VT_CARRY and g.carrying() and math.hypot(u1[0] - u0[0], u1[1] - u0[1]) > 10,
          f'carry: after scrolling, a ground click walks with the body (moved {math.hypot(u1[0] - u0[0], u1[1] - u0[1]):.0f} units, same carry order)')
    g.until(lambda: math.hypot(g.unit_pos()[0] - w[0], g.unit_pos()[1] - w[1]) < 10, 6)
    # the player's own knapsack knife (original), then the wheel over it; right-click returns (no drop: original)
    q = g.client(g.unit_pos()); gx, gy = q[0] + 60, q[1] + 30
    g.hover(gx, gy, 0.3)
    mk = log_mark(); T('click', *C.KNAP_KNIFE); s, ms = g.wait(lambda s: s.get('sel') == KNIFE, 1.5)
    check(ms is not None and g.carrying() and not auto_calls(mk), 'carry: knapsack knife (original) selected, still carrying')
    g.hover(gx, gy, 0.3)
    mk = log_mark(); s0 = g.snap(); D.wheel(1)
    guard_still(g, mk, s0, 'wheel over the player\'s knife while carrying (no pistol)', 1)
    T('seq', 0, f'W:{gx},{gy}', f'r:{gx},{gy}'); time.sleep(0.8)
    s = g.snap()
    check(g.carrying() and s.get('sel') != KNIFE, f'carry: right-click with the knife selected -> back, still carrying (original; state {s.get("state")})')
    if not g.carrying(): return
    # commando switch (the other commando: original wheel), and back (still guarded)
    mk = log_mark(); T('click', 95, 20); time.sleep(1.2); s = g.snap()
    if s.get('token') == 'COMANDO' or s.get('phase') != 'mission/ally':
        note(f'carry: the other commando could not be selected ({C.cs.fmt(s)[:60]})')
    else:
        q = g.client(g.unit_pos(), recentre=False)
        for d in ((40, 0), (0, 40), (-40, 0)): g.hover(q[0] + d[0], q[1] + d[1], 0.3, confirm=False)
        D.wheel(1); time.sleep(0.4)
        # Stage 5.7 (D121): the Marine/Driver have their own lists; the carrying guard belongs to the carrier only
        own = {'LANCHERO': 0x07, 'CONDUC': 0x01}.get(s.get('token'))
        if own:
            # (his contextual selection may also act during the hovers, e.g. his knife over a sentry: he is not carrying)
            # Stage 6.4 (D148): over open ground the Marine's wheel is his terrain cycle (Move <-> Zodiac; 'Move only'
            # where the Zodiac is unavailable): either way not the carrying guard
            terr = [l for l in lines(mk, 'terrain wheel') if s.get('token') == 'LANCHERO']
            check((g.snap().get('sel') == own or terr) and not [l for l in wheel_ignored(mk)],
                  f'carry: other commando ({s.get("token")}) selected: not carrying, so his own wheel works (-> 0x{own:x})')
            g.to_movement()
        else:
            check(not auto_calls(mk) and not [l for l in wheel_acts(mk) if '(OnCommand' in l or 'key ' in l],
                  f'carry: other commando ({s.get("token")}) selected: no automatic call, the wheel selects nothing (original)')
        T('post', 1); time.sleep(1.2); s = g.snap()
        mk = log_mark(); q = g.client(g.unit_pos()); g.hover(q[0] + 50, q[1] + 40, 0.6)
        check(s.get('token') == 'COMANDO' and g.carrying() and not auto_calls(mk),
              'carry: back to the Green Beret: still carrying, still no automatic selection')
        mk = log_mark(); s0 = g.snap(); D.wheel(-1)
        guard_still(g, mk, s0, 'back on the Green Beret: wheel still ignored', 1)


def rclick_him(g):
    """right-click beside the commando with him on screen; True if the DLL logged it inside the window"""
    g.centre_on(g.elems()['COMANDO'])
    x, y = g.client(g.unit_pos(), recentre=False)
    if not (40 < x < 440 and 90 < y < 390): note(f'rclick: commando at ({x},{y}) after centring')
    mk = log_mark(); g.rclick_near_unit(); time.sleep(0.4)
    got = [l for l in lines(mk, 'click: right at') if re.search(r'right at \((\d+),(\d+)\)', l)]
    ok = any(0 <= int(re.search(r'right at \((\d+),', l).group(1)) < 600 for l in got)
    if not ok: note(f'rclick: not received in the window ({[l[11:60] for l in lines(mk, "click: right at")]})')
    return ok


def grp_refuse(g, b):
    print('== refuse: a right-click drop where the game may refuse it (top of the forest notch)', flush=True)
    if not g.carrying(): check(False, 'refuse: carrying'); return
    K.centre_world(g, NOTCH[0], NOTCH[1]); x, y = K.scr(g, NOTCH)   # camera only; the walk is the original carry walk
    g.hover(x, y, 0.2); T('seq', 0, f'c:{x},{y}')
    g.until(lambda: math.hypot(g.unit_pos()[0] - NOTCH[0], g.unit_pos()[1] - NOTCH[1]) < 12, 45)
    time.sleep(1.5)
    u = g.unit_pos(); a0 = g.m.u32(g.unit() + 0x33C)
    if math.hypot(u[0] - NOTCH[0], u[1] - NOTCH[1]) > 30:
        note(f'refuse: he did not reach the notch (at {u[0]:.0f},{u[1]:.0f}); refused drop untested'); return
    mk = log_mark()
    if not rclick_him(g): check(False, 'refuse: the right-click reached the game'); return
    time.sleep(1.5)
    if g.lying(b):
        note(f'refuse: at {u[0]:.0f},{u[1]:.0f} ({math.hypot(u[0] - NOTCH[0], u[1] - NOTCH[1]):.0f} from the notch top) the game '
             f'dropped the body ({g.dist(b):.1f} units away): no refused drop found in Mission 1\'s safe area - the '
             f'refused case stays covered by the decompilation (G.16.4) and the unit tests only')
        check(any('contextual selection and the wheel resume' in l for l in lines(mk, 'carry:')), 'refuse: (dropped) the DLL saw the carry end')
        pick_up(g, b)
        return
    check(g.carrying() and g.m.u32(g.unit() + 0x33C) == a0, f'refuse: the game refused the drop at {u[0]:.0f},{u[1]:.0f}: '
          'still carrying, same carry order (phase 3)')
    mk = log_mark(); s0 = g.snap(); D.wheel(1); D.wheel(-1)
    guard_still(g, mk, s0, 'refused drop: the wheel is still ignored', 2)
    q = g.client(g.unit_pos()); g.hover(q[0] + 40, q[1] + 40, 0.6)
    check(not auto_calls(mk), 'refused drop: still no automatic selection')
    w = (NOTCH[0], NOTCH[1] + 90); K.centre_world(g, *w); x, y = K.scr(g, w); g.hover(x, y, 0.2); T('seq', 0, f'c:{x},{y}')
    g.until(lambda: g.unit_pos()[1] > NOTCH[1] + 70, 10); time.sleep(0.5)


def grp_drop(g, b):
    print('== drop: the original right-click', flush=True)
    if not g.carrying(): check(False, 'drop: carrying before the drop'); return
    mk = log_mark()
    if not rclick_him(g): check(False, 'drop: the right-click reached the game'); return
    ms = g.until(lambda: g.lying(b), 3)
    s = g.snap(); d = g.dist(b)
    check(ms is not None and s.get('state') == 2 and not g.order()[0],
          f'drop: right-click -> body on the ground beside him ({d:.1f} units), visible, no order, Move ({ms} ms)')
    check(any('carry order ended' in l for l in lines(mk, 'carry:')), 'drop: the DLL reports the end of the carry')
    check(any('contextual selection and the wheel resume' in l for l in lines(mk, 'carry:')), 'drop: ... and that the wheel resumes')
    # the wheel and the contextual selection resume once the game has ended the carry
    q = g.client(g.unit_pos()); gx, gy = q[0] + 70, q[1] + 60
    g.hover(gx, gy, 0.5); mk = log_mark(); D.wheel(1); time.sleep(0.5)
    pend = g.dll_pending()
    D.wheel(-1); time.sleep(0.5)
    check(pend and not g.dll_pending() and not wheel_ignored(mk) and wheel_acts(mk),
          f'drop: afterwards the wheel works again on ground (Move -> {"Decoy" if pend else "?"} -> Move)')
    E = g.elems(); g.centre_on(E[SENTRY]); sp = g.on_screen(E[SENTRY])
    if sp:
        mk = log_mark(); g.hover(*sp); s, ms = g.wait(lambda s: s.get('sel') == KNIFE, 1.5)
        check(ms is not None, f'drop: afterwards a living enemy -> knife again ({ms} ms)')
        D.wheel(1); s, ms = g.wait(lambda s: s.get('sel') == 0x01, 1.5)
        check(ms is not None, 'drop: ... and the wheel cycles Knife -> Pistol there')
        q = g.client(g.unit_pos()); g.hover(q[0] + 70, q[1] + 60, 0.5); g.to_movement()
    g.centre_on(E['COMANDO'])
    # the commando standing over part of the body: those points are his, not the body's
    r, cr = g.rect(b), g.rect(g.elems()['COMANDO'])
    ix = [(mx, my) for mx in range(r[0] + 1, r[0] + r[2] - 1, 2) for my in range(r[1] + 1, r[1] + r[3] - 1, 2)
          if cr[0] + 2 <= mx < cr[0] + cr[2] - 2 and cr[1] + 2 <= my < cr[1] + cr[3] - 2]
    if ix:
        mx, my = ix[len(ix) // 2]; x, y = g.to_client(mx, my)
        mk = log_mark(); g.hover(x, y, 0.8)
        check(g.snap().get('sel') != HAND and not selects(mk),
              'drop: a point of the body covered by the commando -> no Hand (the pick is the commando, original)')
    else:
        note('drop: the commando does not overlap the dropped body (overlap check untested here)')


# ------------------------------------------------------------------------------------------------ hover
def grp_hover(g, b):
    print('== hover: Move -> Hand over the body; hovering never picks up', flush=True)
    if g.dist(b) < 60: g.walk_off(b)
    p = g.body_client(b)
    gq = (p[0], p[1] + 90)
    g.hover(*gq, 0.5); g.to_movement()
    mk = log_mark(); u0 = g.unit_pos()
    g.hover(*p); s, ms = g.wait(lambda s: s.get('sel') == HAND, 1.5)
    check(ms is not None and s.get('state') == 3, f'hover: Move + body -> Hand ({ms} ms)')
    check(g.wait_cursor('CUR_COGER'), f'hover: the game\'s own Hand cursor CUR_COGER ({g.cursor()})')
    hl = lines(mk, 'hand: body')
    check(hl and 'Hand offered' in hl[-1], f'hover: eligibility from the game\'s body finder | {hl[-1][11:150] if hl else ""}')
    time.sleep(2.0); u1 = g.unit_pos()
    check(not g.order()[0] and g.lying(b) and math.hypot(u1[0] - u0[0], u1[1] - u0[1]) < 1,
          'hover: 2 s on the body -> no order, nothing picked up, the commando did not move')
    g.hover(*gq); s, ms = g.wait(lambda s: s.get('state') == 2, 1.5)
    check(ms is not None and not s.get('sel'), f'hover: leaving to ground -> Move ({ms} ms)')
    g.hover(*p); s, ms = g.wait(lambda s: s.get('sel') == HAND, 1.5)
    check(ms is not None, f'hover: back on the body -> Hand again ({ms} ms)')
    # D117: one action over the body: the wheel keeps the Hand (no Knife/Pistol fallback)
    mk = log_mark(); D.wheel(1); time.sleep(0.4); s1 = g.snap(); D.wheel(-1); D.wheel(-1); time.sleep(0.5); s2 = g.snap()
    ign = lines(mk, 'the only action here is HAND')
    check(s1.get('sel') == HAND and s2.get('sel') == HAND and len(ign) == 3 and not g.order()[0] and g.lying(b),
          f'bodywheel: wheel up/down over the body keeps the Hand ({len(ign)} steps logged; nothing picked up)')
    check(g.wait_cursor('CUR_COGER'), f'bodywheel: the cursor is still the Hand ({g.cursor()})')
    g.hover(*gq); g.wait(lambda s: s.get('state') == 2, 1.5)
    # the player's explicit choice over the body is kept
    T('post', 'G'); g.wait(lambda s: s.get('sel') == 0x01, 1.0)
    mk = log_mark(); g.hover(*p, 0.8)
    check(g.snap().get('sel') == 0x01 and not selects(mk), 'hover: the player\'s pistol (G) over the body is kept')
    mk = log_mark(); D.wheel(1); time.sleep(0.5)
    check(g.snap().get('sel') == 0x01 and lines(mk, 'the only action here'), 'bodywheel: the wheel over the body does not cycle the player\'s pistol either (no fallback)')
    g.to_movement()


def grp_edges(g, b):
    print('== edges: DLL Hand vs the game\'s own Hand verdict over a grid around the body', flush=True)
    if g.dist(b) < 60: g.walk_off(b)
    g.body_client(b)
    r = g.rect(b); pts = []
    for mx in range(r[0] - 6, r[0] + r[2] + 7, 4):
        for my in range(r[1] - 6, r[1] + r[3] + 7, 4):
            pts.append(g.to_client(mx, my))
    pts = [p for p in pts if 30 < p[0] < 480 and 85 < p[1] < 395]
    g.hover(pts[0][0], pts[0][1] + 80, 0.3); g.to_movement()
    T('post', 'H'); s, ms = g.wait(lambda s: s.get('sel') == HAND, 1.0)
    if ms is None: check(False, 'edges: H selects the Hand'); return
    game = {}
    for p in pts:
        g.hover(*p); time.sleep(0.15); game[p] = g.cursor()
    g.hover(pts[0][0], pts[0][1] + 80, 0.3); g.to_movement(); time.sleep(0.3)
    dll = {}
    for p in pts:
        g.hover(*p); time.sleep(0.25)
        s = g.snap()
        if s.get('sel') != HAND:
            s, _ = g.wait(lambda s: s.get('sel') == HAND, 0.3)
        dll[p] = s.get('sel') == HAND
    yes = sum(1 for p in pts if game[p] == 'CUR_COGER')
    false_offer = [p for p in pts if dll[p] and game[p] != 'CUR_COGER']
    missed = [p for p in pts if not dll[p] and game[p] == 'CUR_COGER']
    other = sorted({v for v in game.values() if v not in ('CUR_COGER', 'CUR_NCOGER')})
    print(f'  {len(pts)} points: game Hand verdict CUR_COGER at {yes}; DLL offered the Hand at {sum(dll.values())}; '
          f'other cursors {other}', flush=True)
    check(yes > 0 and not false_offer, f'edges: the DLL never offers the Hand where the game\'s Hand would not pick up '
          f'({len(false_offer)} such points {false_offer[:4]})')
    check(len(missed) <= 2, f'edges: the DLL offers it wherever the game would ({len(missed)} misses {missed[:4]})')
    g.hover(pts[0][0], pts[0][1] + 80, 0.3); g.to_movement()


def grp_pending(g, b):
    print('== pending: a pending decoy ends over the body', flush=True)
    if g.dist(b) < 60: g.walk_off(b)
    p = g.body_client(b); gq = (p[0], p[1] + 90)
    g.hover(*gq, 0.4); g.to_movement()
    mk = log_mark(); D.wheel(1); time.sleep(0.5)
    if not g.dll_pending(): check(False, f'pending: wheel on ground -> pending decoy ({g.snap().get("sel"):#x})'); return
    g.hover(*p); ms = g.until(lambda: not g.dll_pending(), 1.5)
    s, ms2 = g.wait(lambda s: s.get('sel') == HAND, 1.5)
    check(ms is not None and s.get('sel') != DECOY, f'pending: over the body the pending decoy ends ({ms} ms)')
    note(f'pending: then over the body: sel {s.get("sel"):#x} ({"Hand" if ms2 is not None else "no Hand"})')
    g.hover(*gq); s, _ = g.wait(lambda s: s.get('state') == 2, 1.5); time.sleep(0.5)
    check(g.snap().get('sel') != DECOY and not g.dll_pending(), 'pending: back on ground -> the decoy is not restored')
    g.to_movement()


def pick_up(g, b):
    if g.dist(b) < 60: g.walk_off(b)
    p = g.body_client(b); g.hover(*p)
    s, ms = g.wait(lambda s: s.get('sel') == HAND, 1.5)
    if ms is None: return False
    T('seq', 0, f'W:{p[0]},{p[1]}', f'c:{p[0]},{p[1]}')
    return g.until(g.carrying, 10) is not None


def grp_xcarry(g, b):
    print('== xcarry: X while carrying, then a ground click (original: the knife order replaces the carry)', flush=True)
    if not pick_up(g, b): check(False, 'xcarry: picked up again (hover + click)'); return
    q = g.client(g.unit_pos()); gx, gy = q[0] + 50, q[1] + 30
    g.hover(gx, gy, 0.3)
    T('post', 'X'); s, ms = g.wait(lambda s: s.get('sel') == KNIFE, 1.0)
    check(ms is not None and g.carrying(), 'xcarry: X selects the knife, still carrying')
    T('seq', 0, f'W:{gx},{gy}', f'c:{gx},{gy}')
    ms = g.until(lambda: g.lying(b), 3)
    check(ms is not None and g.order()[0] == VT_KNIFE, f'xcarry: click -> the body is dropped, knife order (original, {ms} ms)')
    g.until(lambda: g.snap().get('state') == 2, 8); g.to_movement(); g.idle(10)


def grp_life(g, b):
    print('== life: mission restart while carrying', flush=True)
    if not pick_up(g, b): check(False, 'life: picked up again'); return g
    mk = log_mark(); g = restart(g)
    s = g.snap()
    check(s.get('token') == 'COMANDO' and s.get('state') == 2 and not g.order()[0] and not g.bodies(),
          f'life: after the restart: Green Beret in Move, no order, empty body list ({C.cs.fmt(s)[:60]})')
    check(any('carry order ended' in l for l in lines(mk, 'carry:')), 'life: the DLL saw the carry end')
    q = g.client(g.unit_pos()); mk = log_mark(); g.hover(q[0] + 60, q[1] + 30, 0.6)
    check(not lines(mk, 'carrying-a-body'), 'life: the carrying guard is not stuck after the restart')
    mk = log_mark(); D.wheel(1); time.sleep(0.5); pend = g.dll_pending(); D.wheel(-1); time.sleep(0.4)
    check(not wheel_ignored(mk) and wheel_acts(mk), f'life: the wheel works after the restart (pending decoy {bool(pend)})')
    g.to_movement()
    return g


def stats():
    T('seq', 0, 'm:CEC_TEST_CONTEXT_STATS'); time.sleep(0.5)
    for k in ('hand stats:', 'context stats:'):
        st = [l for l in X.log_text().splitlines() if k in l]
        if st: print('  ' + st[-1][11:300], flush=True)


def hand_off(g):
    lt = X.log_text()
    check('CEC_HAND_CONTEXT=0' in lt and 'contextual Hand ON' not in lt, 'hand_off: startup reports the Hand off')
    g = restart(g); res = None
    for attempt in range(2):
        res = ambush(g, pointer_stays=False)
        if res and g.body(): break
        g = restart(g); res = None
    if not res: check(False, 'hand_off: a body (two ambush attempts)'); return
    b = g.body(); g.idle(10); g.to_movement(); g.walk_off(b)
    p = g.body_client(b); mk = log_mark(); g.hover(*p, 1.2)
    check(g.snap().get('state') == 2 and not selects(mk) and not lines(mk, 'hand: body'), 'hand_off: hovering the body selects nothing')
    T('post', 'H'); g.wait(lambda s: s.get('sel') == HAND, 1.0)
    g.hover(p[0] + 1, p[1]); g.hover(*p)   # the game decides the cursor's target variant only on a pointer event (4.6)
    check(g.wait_cursor('CUR_COGER'), f'hand_off: original H over the body (pointer moved) -> CUR_COGER ({g.cursor()})')
    T('seq', 0, f'W:{p[0]},{p[1]}', f'c:{p[0]},{p[1]}')
    check(g.until(g.carrying, 10) is not None, 'hand_off: original H + click picks it up')
    E = g.elems(); g.centre_on(E[SENTRY]); sp = g.on_screen(E[SENTRY])
    if sp:
        mk = log_mark(); g.hover(*sp, 1.0)
        check(not auto_calls(mk) and g.carrying(), 'hand_off: the carrying guard still holds over a living enemy')
        mk = log_mark(); s0 = g.snap(); D.wheel(1); D.wheel(-1)
        guard_still(g, mk, s0, 'hand_off: the wheel is ignored while carrying', 2)
    rclick_him(g); g.until(lambda: g.lying(b), 3)
    check(g.lying(b), 'hand_off: original right-click drop')


def main():
    which = sys.argv[1:] or ['stab', 'carry', 'refuse', 'drop', 'hover', 'edges', 'pending', 'xcarry', 'life']
    lt = X.log_text()
    if 'CEC_TEST_HOOKS=1' not in lt or 'CEC_MOVE_DIAG=1' not in lt or 'CEC_TARGET_DIAG=1' not in lt:
        sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1')
    g = G()
    if which == ['hand_off']:
        hand_off(g)
    else:
        check(re.search(r'0\.(5\.[6-9]-stage5\.|6\.\d-stage6\.|[7-9]\.\d-stage[7-9])', lt) and 'contextual Hand ON' in lt, 'startup: version 5.6 or later, contextual Hand on')
        g = restart(g)
        g, b = grp_stab(g)
        if b:
            if 'carry' in which and g.carrying(): grp_carry(g, b)
            if 'refuse' in which and g.carrying(): grp_refuse(g, b)
            if g.carrying(): grp_drop(g, b)
            g.idle(10); g.to_movement()
            if 'hover' in which: grp_hover(g, b)
            if 'edges' in which: grp_edges(g, b)
            if 'pending' in which: grp_pending(g, b)
            if 'xcarry' in which: grp_xcarry(g, b)
            if 'life' in which: g = grp_life(g, b)
    stats()
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
