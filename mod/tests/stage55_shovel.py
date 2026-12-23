#!/usr/bin/env python3
"""Stage 5.5 contextual shovel (move-and-bury) for the Green Beret, in-game (test game only: working copy, cec-test or
cec-proton prefix, private display :73).

Needs a session started with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 ... ingame_session.py --stay (the
contextual decoy and shovel on: the default). Mission 1, Green Beret: he starts on a snow field (terrain sectors of type
2 = SNOW around 1000..1350, 3480..3640; ordinary ground to the south and west; G.15). Evidence: the DLL's 'terrain
wheel', 'shovel', 'sequencer:', 'move #' log lines; the panel, the unit's order and fields and the knapsack buttons read
through /proc/<pid>/mem (read-only); the game's own terrain sector under its pointer (world mouse +0x16C, read-only);
screenshots of the private display compared with the composed cursors (logs/stage53_shots, git-ignored: game art).

Groups (default: all):
  terrain      snow vs ordinary ground vs not walkable, both sides of snow boundaries: the wheel offers the shovel
               exactly where the game's own sector under the pointer is SNOW and walkable
  wheel        Move -> Shovel -> Decoy -> Move and back, nothing changes in the game, both cursors on screen
  transitions  pending shovel ended by ordinary ground (not restored on return), the commando himself, not walkable
               ground, a key, a right-click; a pending decoy kept when the pointer moves onto snow
  success      move-and-bury with camera keys / edge scrolling; one call; dug in; then the dug-in rules (wheel
               ignored, no automatic selection, original keys/clicks do nothing, right-click makes him come out);
               the shovel is offered again afterwards; run (double-click)
  negative     right-click during the walk, replacement click, unobserved arrival, right-click during the dig,
               a fast move onto ordinary ground before the click, mission restart during the walk and while dug in
  original     F on snow (dug in, sequencer not involved), right-click out, F on ordinary ground (refused at once),
               knapsack buttons while dug in
Separate sessions: noart (CEC_TEST_SHOVEL_ART_FAIL=1), shovel_off (CEC_SHOVEL_CONTEXT=0).
Usage: stage55_shovel.py [group ...]
"""
import os, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage42_experiments as X  # noqa: E402
import stage51_move as M  # noqa: E402
import stage53_decoy as D  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since  # noqa: E402

SNOW = (1180.0, 3550.0)        # snow, about 95 units from the start (G.15 sector map)
SNOW2 = (1100.0, 3540.0)       # snow, farther west
FARSNOW = (1030.0, 3560.0)     # snow near the west edge of the field (about 150 units from SNOW)
LAND = (1114.0, 3693.0)        # ordinary ground south of the snow field
NOWALK = (1260.0, 3440.0)      # not walkable (LAND, NOTRANSITABLE) north of the start
# pairs across the snow/ground boundary south of the snow field: (snow side, ground side)
EDGES = [((1190.0, 3625.0), (1190.0, 3660.0)), ((1240.0, 3585.0), (1260.0, 3615.0)), ((1010.0, 3555.0), (985.0, 3555.0))]
MOUSE_OBJ = 0x7B7328
VT_SHOVEL = 0x6DC90C
notes = []


def note(s): notes.append(s); print('note:', s, flush=True)


def lines(mk, key): return [l for l in log_since(mk).splitlines() if key in l]


def tw(mk): return lines(mk, 'terrain wheel')


def ended(mk): return lines(mk, 'sequencer: ended in state')


def digs(mk): return len(lines(mk, 'OnCommand(5, 0x21) called once'))


def drops(mk): return len(lines(mk, 'OnCommand(5, 0x25) called once'))


wheel = D.wheel


class G(D.G):
    def pending_item(self):
        """the pending item according to the log: the last terrain-wheel arming/switch not followed by an end"""
        lt = X.log_text()
        e = lt.rfind('sequencer: ended in state')
        s, d = lt.rfind('-> Shovel ('), lt.rfind('-> Decoy (')
        if max(s, d) < 0 or max(s, d) < e: return None   # no arming line at all, or ended since
        return 'shovel' if s > d else 'decoy'

    def dll_pending(self, mk=None): return self.pending_item() is not None

    def sector_here(self):
        """type of the game's own terrain sector under its pointer (world mouse +0x16C), flags"""
        sec = self.m.u32(MOUSE_OBJ + 0x16C)
        return (self.m.u32(sec), self.m.u32(sec + 0x50)) if sec else (None, None)

    def shovel(self):
        """(phase, dug-in flag) of the Green Beret's shovel order, or (None, 0)"""
        u = self.snap().get('unit')
        a = self.m.u32(u + 0x33C) if u else 0
        if not a or self.m.u32(a) != VT_SHOVEL: return None, 0
        return self.m.u32(a + 0x28), self.m.u32(u + 0x21C)

    def dug_in(self): ph, b = self.shovel(); return ph == 5 and b == 1

    def unit_field(self, off):
        u = self.snap().get('unit'); return self.m.u32(u + off) if u else None

    def buttons(self):
        """knapsack menu buttons: {item id: enabled (+0x3C)} (C.1: hot keys need an enabled button)"""
        eng = self.m.u32(0x7812B8); menu = self.m.u32(self.m.u32(eng + 0x1428) + 0x320)
        out = {}
        for i in range(min(self.m.u32(menu + 0x11C), 40)):
            b = self.m.u32(menu + 0x7C + 4 * i)
            if b: out[self.m.u32(b + 0x2C) & 0xFFFF] = self.m.u32(b + 0x3C)
        return out

    def come_out(self):
        """the original right-click (state 4, shovel order): CanInterrupt + Cancel by the game itself"""
        self.client(self.unit_pos()); self.rclick_near_unit(); time.sleep(0.8)   # camera back on him first
        return self.shovel()[0] is None


def restart(g): g = M.restart(g); g = G(); g.to_movement(); g.idle(); return g


def at(g, w, settle=0.35):
    x, y = g.client(w); g.hover(x, y, settle); return x, y


def wait_dug(g, secs=8.0):
    t0 = time.time()
    while time.time() - t0 < secs:
        if g.dug_in(): return True
        time.sleep(0.1)
    return False


# ------------------------------------------------------------------------------------------------ groups
def grp_terrain(g):
    print('== terrain: the shovel offered exactly on walkable snow (the game\'s own sector under the pointer)', flush=True)
    pts = [('snow', SNOW), ('snow', SNOW2), ('ground', LAND), ('not walkable', NOWALK)]
    for a, b in EDGES: pts += [('edge snow side', a), ('edge ground side', b)]
    for label, w in pts:
        x, y = at(g, w); typ, fl = g.sector_here()
        mk = log_mark(); wheel(1); time.sleep(0.3); l = tw(mk); item = g.pending_item()
        walk = typ is not None and typ != 3 and not (fl or 0) & 0xC
        want = 'shovel' if typ == 2 and walk else 'decoy' if walk else None
        check(item == want and calls_none(mk), f'{label} {w}: game sector type {typ} flags {fl:#x} -> wheel offers '
              f'{item or "nothing"} (expected {want or "nothing"}) | {l[-1][11:120] if l else "-"}'
              if fl is not None else f'{label} {w}: no sector under the pointer; wheel offers {item}')
        if item == 'shovel': wheel(-1)
        elif item == 'decoy': wheel(-1 if typ != 2 else 1)
        time.sleep(0.3)
        if g.dll_pending(): T('seq', 0, f'r:{x},{y}'); time.sleep(0.4)


def art_only(comp, other):
    """the composite's own art pixels: opaque in comp and not the same pixel in the other item's composite (which has
    the identical arrow), so pixels of the shared arrow are left out"""
    out = bytearray(comp['px'])
    for i in range(comp['w'] * comp['h']):
        p = i * 4
        if out[p + 3] == 255 and other['px'][p + 3] == 255 and out[p:p + 3] == other['px'][p:p + 3]: out[p + 3] = 0
    return dict(comp, px=bytes(out))


def calls_none(mk): return digs(mk) == 0 and drops(mk) == 0


def grp_wheel(g, comp_s, comp_d):
    print('== wheel over snow: Move -> Shovel -> Decoy -> Move and back', flush=True)
    before = g.slots(); x, y = at(g, SNOW)
    seq = [(1, 'Move -> Shovel', 'shovel'), (1, 'Shovel -> Decoy', 'decoy'), (1, 'Decoy -> Move', None),
           (-1, 'Move -> Decoy', 'decoy'), (-1, 'Decoy -> Shovel', 'shovel'), (-1, 'Shovel -> Move', None)]
    shots = {}
    for d, want, item in seq:
        mk = log_mark(); wheel(d); time.sleep(0.3); s = g.snap(); l = tw(mk)
        check(l and want in l[-1] and g.pending_item() == item and s.get('state') == 2 and not s.get('action')
              and g.slots() == before and calls_none(mk), f'wheel {d:+d} over snow: {want}, DLL state only (panel 2, no '
              f'order, nothing called) | {l[-1][11:80] if l else "no terrain-wheel line"}')
        if item and item not in shots and (comp_s if item == 'shovel' else comp_d):
            comp = comp_s if item == 'shovel' else comp_d
            time.sleep(0.3); raw = D.grab()
            check(raw is not None, 'screen captured for the on-screen cursor check')
            if raw:
                r, ox, oy = D.locate(raw, comp, x, y)
                full = D.match(raw, comp, ox, oy); icon = D.match(raw, comp, ox, oy, comp['icon'])
                check(full > 0.9 and icon > 0.9, f'{item} cursor on screen over snow ({full:.0%} of its opaque pixels, '
                      f'{icon:.0%} of the {item} art; screen offset {ox},{oy})')
                D.crop_save(raw, ox, oy, f'{item}_cursor_snow' if item == 'decoy' else 'shovel_cursor')
                shots[item] = (ox, oy)
        if item is None and 'shovel' in shots and comp_s and d == 1:
            time.sleep(0.3); raw = D.grab()
            if raw:
                ox, oy = shots['shovel']; icon = D.match(raw, art_only(comp_s, comp_d), ox, oy, comp_s['icon'])
                arrow = D.match(raw, comp_s, ox, oy, (0, 0, 24, 16))
                check(icon < 0.3 and arrow > 0.6, f'back to Move: no shovel art, the arrow stays (shovel art {icon:.0%}, '
                      f'arrow head {arrow:.0%})')
                D.crop_save(raw, ox, oy, 'move_cursor_snow')
    mk = log_mark(); wheel(1)
    for dx, dy in ((12, 0), (-10, 10), (0, 0)): g.hover(x + dx, y + dy, 0.2)
    check(g.pending_item() == 'shovel', 'pointer moves over snow keep the pending shovel')
    wheel(1); wheel(1); time.sleep(0.3)
    check(not g.dll_pending() and calls_none(mk), 'Shovel -> Decoy -> Move')
    mk = log_mark(); wheel(1, 2); time.sleep(0.4)
    check(g.pending_item() == 'decoy' and len(tw(mk)) == 2, 'two notches from Move over snow: Decoy')
    wheel(1); time.sleep(0.3)
    check(not g.dll_pending() and g.slots() == before, 'wheel group: nothing used, decoy still held')


def grp_transitions(g):
    print('== pending shovel / decoy and pointer/input transitions', flush=True)
    before = g.slots()
    # ordinary ground ends a pending shovel; back on snow it is not restored (camera centred between both points)
    M.K.centre_world(g, (SNOW[0] + LAND[0]) / 2 + 40, (SNOW[1] + LAND[1]) / 2)
    x, y = g.client(SNOW, recentre=False); lx, ly = g.client(LAND, recentre=False)
    check(20 < lx < 490 and 75 < ly < 460 and 20 < x < 490 and 75 < y < 460, f'snow {x},{y} and ordinary ground {lx},{ly} on screen')
    g.hover(x, y, 0.35); mk = log_mark(); wheel(1)
    p0 = g.pending_item(); g.hover(lx, ly, 0.5)
    el = lines(mk, 'pending shovel ended')
    check(p0 == 'shovel' and not g.dll_pending() and el and calls_none(mk),
          f'pending shovel, pointer onto ordinary ground: ended | {el[-1][11:150] if el else "-"}')
    g.hover(x, y, 0.5)
    check(not g.dll_pending() and g.snap().get('state') == 2, 'back on snow: Move (the shovel is not restored)')
    # a pending decoy on ordinary ground stays pending on snow (still offered there)
    g.hover(lx, ly, 0.4); mk = log_mark(); wheel(1); p0 = g.pending_item()
    g.hover(x, y, 0.6)
    check(p0 == 'decoy' and g.pending_item() == 'decoy' and calls_none(mk),
          'pending decoy from ordinary ground onto snow: kept (the decoy is offered on snow too)')
    raw = D.grab(); comp = D.composite('0x25')
    if raw and comp:
        r, ox, oy = D.locate(raw, comp, x, y)
        check(D.match(raw, comp, ox, oy, comp['icon']) > 0.9, 'the decoy cursor is shown over snow')
    mk = log_mark(); wheel(-1); time.sleep(0.3); l = tw(mk)
    check(l and 'Decoy -> Shovel' in l[-1], f'from the pending decoy on snow the wheel goes on in the snow cycle | {l[-1][11:80] if l else ""}')
    wheel(-1); time.sleep(0.3)
    # the commando himself (a destination at his own position is not ground)
    up = g.on_screen(g.elems()['COMANDO'])
    if up:
        x, y = at(g, SNOW); mk = log_mark(); wheel(1); p0 = g.pending_item(); g.hover(up[0], up[1], 0.5)
        el = lines(mk, 'pending shovel ended')
        check(p0 == 'shovel' and not g.dll_pending() and calls_none(mk),
              f'pending shovel, pointer onto the commando himself: ended | {el[-1][11:150] if el else "-"}')
    else:
        note('commando not on screen: own-position transition skipped')
    # not walkable ground
    x, y = at(g, SNOW); mk = log_mark(); wheel(1); nx, ny = g.client(NOWALK, recentre=False)
    if 20 < nx < 490 and 75 < ny < 395:
        g.hover(nx, ny, 0.5)
        check(not g.dll_pending() and calls_none(mk), 'pending shovel, pointer onto ground that is not walkable: ended')
    else:
        note(f'not-walkable point off screen ({nx},{ny})'); T('seq', 0, f'r:{x},{y}'); time.sleep(0.4)
    # key X: the player's knife
    x, y = at(g, SNOW); mk = log_mark(); wheel(1); T('post', 'X'); time.sleep(0.6); s = g.snap()
    check(not g.dll_pending() and s.get('sel') == C.KNIFE and calls_none(mk), f'key X while the shovel is pending: ended, '
          f'the knife selected by the player (state {s.get("state")})')
    g.to_movement(); g.idle()
    # right-click
    x, y = at(g, SNOW); mk = log_mark(); wheel(1); T('seq', 0, f'r:{x},{y}'); time.sleep(0.6)
    check(not g.dll_pending() and calls_none(mk) and g.slots() == before and g.shovel()[0] is None,
          'right-click while the shovel is pending: ended, nothing used')
    # F while pending: the key ends it; the original F digs in where he stands (he starts on snow)
    x, y = at(g, SNOW); mk = log_mark(); wheel(1); T('post', 'F')
    ok = wait_dug(g)
    check(not g.dll_pending() and digs(mk) == 0 and ok, 'F while the shovel is pending: the pending shovel ends; the '
          'original F digs in in place (no sequencer call)')
    check(g.come_out(), 'right-click: out again')
    return g


def walk_bury(g, label, w=SNOW, during_pending=None, during_walk=None, run=False):
    x, y = at(g, w); mk = log_mark(); wheel(1)
    if g.pending_item() != 'shovel':
        note(f'{label}: shovel not offered at {w}: {tw(mk)[-1][11:140] if tw(mk) else "-"}'); return mk, None, (x, y)
    if during_pending: during_pending(x, y)
    T('seq', 0, f'W:{x},{y}', f'{"d" if run else "c"}:{x},{y}')
    if during_walk:
        M.wait_line(mk, lambda l: 'bound to move' in l, 3); during_walk(x, y)
    M.wait_line(mk, lambda l: 'sequencer: ended in state' in l, 40); time.sleep(0.5)
    e = ended(mk)
    return mk, e[-1] if e else '', (x, y)


def grp_success(g):
    print('== success: move-and-bury after the confirmed arrival; the dug-in rules', flush=True)
    D.CAM.clear()
    w = SNOW if M.math.hypot(*(a - b for a, b in zip(g.unit_pos(), SNOW))) > 60 else SNOW2
    mk, e, (x, y) = walk_bury(g, 'camera keys', w, during_pending=D.camera_keys, during_walk=D.camera_keys)
    check(e and 'dug in' in e and digs(mk) == 1 and drops(mk) == 0 and g.dug_in() and not lines(mk, 'ending input'),
          f'dug in once after the confirmed arrival; camera arrow keys while pending and while walking did not cancel | '
          f'{e[11:150] if e else "no end line"}')
    moved = [c for c in D.CAM if c[1] != c[2]]
    check(len(D.CAM) == 2 and len(moved) == 2, f'the camera really scrolled with the arrow keys {D.CAM}')
    clk = lines(mk, 'destination click at'); conf = lines(mk, 'CONFIRMED')
    check(clk and 'shovel cursor was on screen' in clk[-1] and lines(mk, 'bound to move') and conf,
          'the click was the original Move (bound, confirmed); the shovel cursor was on screen')
    st = [l for l in log_since(mk).splitlines() if '] move #' in l and 'arrived at step' in l]
    p = lines(mk, 'OnCommand(5, 0x21) called once')
    if st and p: check(C.stamp(st[-1]) <= C.stamp(p[-1]), 'the call came after the arrival line')
    typ = g.m.u32(g.unit_field(0xE4)) if g.unit_field(0xE4) else None
    check(typ == 2, f'the commando stands on a SNOW sector (unit+0xE4 type {typ})')
    # ---- dug in: original controls and the mod's rules
    s = g.snap(); b = g.buttons()
    check(s.get('state') == 4 and s.get('armed') == 0x21 and b.get(0x21) == 1 and not any(b.get(k) for k in (0x07, 0x01, 0x25, 0x0F)),
          f'dug in: panel 4 with the shovel armed; the original disables knife, pistol, decoy and hand (buttons {b})')
    check((g.unit_field(0x38) & 0x12) == 0, f'dug in: the unit left two element lists (+0x38 = {g.unit_field(0x38):#x})')
    mk2 = log_mark(); g.hover(x + 30, y + 10, 0.3); wheel(1); time.sleep(0.4); s2 = g.snap()
    wl = lines(mk2, 'ignored - the commando is dug in')
    check(wl and s2.get('state') == 4 and s2.get('sel') in (0, 0x21) and g.dug_in() and not g.dll_pending(),
          f'wheel while dug in: ignored, nothing selected, still dug in | {wl[-1][11:110] if wl else "-"}')
    T('post', 'X'); time.sleep(0.6); s3 = g.snap()
    check(s3.get('sel') in (0, 0x21) and g.dug_in(), 'X while dug in: nothing (original: the knife button is disabled)')
    g.hover(x + 40, y + 20, 0.3); T('seq', 0, f'c:{x + 40},{y + 20}'); time.sleep(1.0)
    check(g.dug_in() and calls_none(mk2), 'left click on ground while dug in: nothing (original), no call by the DLL')
    E = g.elems()
    if C.SENTRY in E: g.centre_on(E[C.SENTRY]); time.sleep(0.3)   # camera only; the commando stays dug in
    sp = g.on_screen(E[C.SENTRY]) if C.SENTRY in E else None
    if sp:
        mk3 = log_mark(); g.hover(*sp, 0.8); s4 = g.snap()
        check(s4.get('sel') in (0, 0x21) and g.dug_in() and not lines(mk3, '-> select'), 'enemy under the pointer while dug in: no '
              'automatic knife, still dug in')
    else:
        note('sentry not on screen while dug in: automatic-selection check by the log only')
        check(not lines(mk2, '-> select'), 'no automatic selection while dug in (log)')
    mk4 = log_mark()
    check(g.come_out() and g.snap().get('state') == 2 and g.unit_field(0x21C) == 0 and (g.unit_field(0x38) & 0x12) == 0x12,
          'original right-click: out (panel 2, no order, unit+0x21C 0, back in both lists)')
    time.sleep(0.5)
    check(lines(mk4, 'shovel order ended'), 'the DLL saw the shovel order end (contextual selection resumes)')
    x, y = at(g, SNOW2 if w == SNOW else SNOW); mk5 = log_mark(); wheel(1); time.sleep(0.3)
    check(g.pending_item() == 'shovel', 'afterwards the shovel is offered again (the shovel is not used up)')
    wheel(-1); time.sleep(1.5)
    check(digs(mk) == 1, 'no automatic retry or second call')
    # edge scrolling during the walk
    g = restart(g); D.CAM.clear()
    mk, e, _ = walk_bury(g, 'edge scrolling', SNOW, during_walk=D.edge_scroll)
    check(e and 'dug in' in e and digs(mk) == 1 and D.CAM and D.CAM[-1][1] != D.CAM[-1][2],
          f'edge scrolling during the walk did not cancel; dug in once | {e[11:120] if e else ""}')
    g.come_out()
    # double-click run
    g = restart(g)
    mk, e, _ = walk_bury(g, 'run', SNOW, run=True)
    check(e and 'dug in' in e and digs(mk) == 1 and any('run' in l for l in lines(mk, 'started at step')),
          f'double-click (run) with the shovel: dug in once after the arrival | {e[11:120] if e else ""}')
    g.come_out()
    return restart(g)


def no_dig(g, mk, label, wait=3.0, need='bound to move'):
    time.sleep(wait)
    e = ended(mk)
    reached = not need or any(need in l for l in M.seq_lines(mk))
    check(not g.dug_in() and digs(mk) == 0 and e and 'shovel NOT used' in e[-1] and reached,
          f'{label}: not dug in, no call{"" if reached else " - SCENARIO NOT REACHED: no " + repr(need)} | '
          f'{e[-1][11:150] if e else "no end line"}')


def back_to(g, w):
    g.click_world(w); M.end_of(log_mark(), 30); g.idle()


def grp_negative(g):
    print('== negative: never dug in by the sequencer', flush=True)
    w = SNOW2
    # right-click during the walk
    x, y = at(g, w); mk = log_mark(); wheel(1); T('seq', 0, f'c:{x},{y}'); time.sleep(1.0); g.rclick_near_unit()
    no_dig(g, mk, 'right-click during the walk')
    back_to(g, SNOW)
    # replacement click during the walk
    x, y = g.client(w); p = g.unit_pos(); t2 = ((p[0] + w[0]) / 2, (p[1] + w[1]) / 2 + 6); x2, y2 = g.client(t2, recentre=False)
    g.hover(x, y, 0.3); mk = log_mark(); wheel(1); T('seq', 0, f'c:{x},{y}'); time.sleep(1.0)
    T('seq', 0, f'W:{x2},{y2}', f'c:{x2},{y2}'); M.wait_line(mk, lambda l: 'arrived at step' in l, 30)
    no_dig(g, mk, 'replacement click during the walk', 1.0)
    back_to(g, SNOW)
    # unobserved arrival (test hook)
    x, y = at(g, w); mk = log_mark(); wheel(1); T('seq', 0, f'c:{x},{y}')
    M.wait_line(mk, lambda l: 'bound to move' in l, 3); T('seq', 0, 'm:CEC_TEST_MOVE_BLIND,200')
    M.end_of(mk, 20); no_dig(g, mk, 'arrival inside unobserved logic steps', 2.0)
    back_to(g, SNOW)
    # right-click during the dig animation: the original interrupts it; the sequencer reports the failure, no retry
    x, y = at(g, w); mk = log_mark(); wheel(1); T('seq', 0, f'c:{x},{y}')
    M.wait_line(mk, lambda l: 'called once' in l, 20); time.sleep(0.8)
    ph, _ = g.shovel(); g.rclick_near_unit()
    M.wait_line(mk, lambda l: 'sequencer: ended in state' in l, 10); time.sleep(3.5)
    e = ended(mk)
    check(ph == 7 and e and 'ended without digging in' in e[-1] and not g.dug_in() and digs(mk) == 1,
          f'right-click during the dig animation (phase {ph}): interrupted by the game, failure reported, no retry | '
          f'{e[-1][11:150] if e else "no end line"}')
    g.idle(); back_to(g, SNOW)
    # pending shovel over snow, then a fast move onto ordinary ground and a click in the same input burst
    sw, lw = EDGES[0]
    M.K.centre_world(g, (sw[0] + lw[0]) / 2 + 40, (sw[1] + lw[1]) / 2)
    x, y = g.client(sw, recentre=False); lx, ly = g.client(lw, recentre=False); g.hover(x, y, 0.35); mk = log_mark(); wheel(1)
    if 20 < lx < 490 and 75 < ly < 460 and g.pending_item() == 'shovel':
        T('seq', 0, f'W:{lx},{ly}', f'c:{lx},{ly}'); M.wait_line(mk, lambda l: 'sequencer: ended in state' in l, 25)
        time.sleep(1.0); e = ended(mk)
        check(e and 'shovel NOT used' in e[-1] and digs(mk) == 0 and not g.dug_in(),
              f'fast move onto ordinary ground and click: no shovel | {e[-1][11:170] if e else "no end line"}')
        g.idle()
    else:
        note('ordinary ground not on screen beside SNOW2: fast-move case skipped')
        if g.dll_pending(): T('seq', 0, f'r:{x},{y}'); time.sleep(0.4)
    # mission restart during the walk (a long walk: the restart takes about a second to leave gameplay)
    g.idle(); back_to(g, SNOW); x, y = at(g, FARSNOW); mk = log_mark(); wheel(1); T('seq', 0, f'c:{x},{y}')
    M.wait_line(mk, lambda l: 'bound to move' in l, 3)
    g = restart(g); time.sleep(1.0); e = ended(mk)
    check(digs(mk) == 0 and e and not g.dug_in() and g.shovel()[0] is None,
          f'mission restart during the walk: ended, no call | {e[-1][11:140] if e else ""}')
    # mission restart while dug in
    T('post', 'F'); ok = wait_dug(g); mk = log_mark()
    g = restart(g); time.sleep(0.5)
    x, y = at(g, SNOW); wheel(1); time.sleep(0.3)
    check(ok and not g.dug_in() and g.pending_item() == 'shovel', 'mission restart while dug in: the new mission starts '
          'out of the snow hole; the shovel is offered')
    wheel(-1)
    return g


def grp_original(g):
    print('== original shovel controls (F, right-click)', flush=True)
    mk = log_mark(); T('post', 'F'); t0 = time.time(); seen7 = False
    while time.time() - t0 < 6 and not g.dug_in():
        seen7 |= g.shovel()[0] == 7; time.sleep(0.05)
    check(g.dug_in() and seen7 and not M.seq_lines(mk), 'original F on snow: dig animation (phase 7), then dug in; '
          'the sequencer is not involved')
    s = g.snap(); b = g.buttons()
    check(b.get(0x21) == 1 and not b.get(0x07) and not b.get(0x01), f'dug in: only the shovel button stays enabled ({b})')
    T('post', 'F'); time.sleep(0.8)
    check(g.dug_in(), 'F again while dug in: nothing (original)')
    check(g.come_out(), 'original right-click: out')
    # F on ordinary ground: refused at once
    g.click_world(LAND); M.end_of(log_mark(), 30); g.idle()
    typ = g.m.u32(g.unit_field(0xE4)) if g.unit_field(0xE4) else None
    mk = log_mark(); T('post', 'F'); t0 = time.time(); ph = []
    while time.time() - t0 < 2.0:
        ph.append(g.shovel()[0]); time.sleep(0.03)
    s = g.snap()
    check(typ != 2 and not g.dug_in() and 7 not in ph and s.get('state') == 2 and not s.get('action'),
          f'original F on ordinary ground (sector type {typ}): refused at once, no dig (phases seen {sorted(set(map(str, ph)))})')
    return restart(g)


def grp_noshovel(g, why):
    print(f'== session without the contextual shovel ({why})', flush=True)
    lt = X.log_text()
    check('contextual shovel ON' not in lt and 'contextual shovel OFF' in lt, f'startup: contextual shovel off ({why})')
    check('contextual decoy ON' in lt, 'startup: contextual decoy still on')
    x, y = at(g, SNOW); mk = log_mark(); wheel(1); time.sleep(0.3); l = tw(mk)
    check(l and 'Move -> Decoy' in l[-1] and g.pending_item() == 'decoy', f'snow: the wheel offers Move <-> Decoy only | {l[-1][11:100] if l else ""}')
    wheel(1); time.sleep(0.3)
    check(not g.dll_pending(), 'and back to Move')
    T('post', 'F'); ok = wait_dug(g)
    check(ok, 'original F still digs in'); g.come_out()


def main():
    which = sys.argv[1:] or ['terrain', 'wheel', 'transitions', 'success', 'negative', 'original']
    if which in (['noart'], ['shovel_off']):
        g = G(); g = restart(g); grp_noshovel(g, 'missing shovel art (test hook)' if which == ['noart'] else 'CEC_SHOVEL_CONTEXT=0')
        if which == ['noart']:
            al = [l for l in X.log_text().splitlines() if '] shovel cursor artwork' in l]
            check(al and 'NOT available' in al[-1], f'missing artwork reported | {al[-1][11:140] if al else ""}')
        r = X.results; print(f'\n{sum(r)}/{len(r)} checks passed', flush=True); sys.exit(0 if all(r) else 1)
    lt = X.log_text()
    if 'CEC_TEST_HOOKS=1' not in lt or 'CEC_MOVE_DIAG=1' not in lt or 'CEC_TARGET_DIAG=1' not in lt:
        sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1')
    check('shovel cursor artwork composed' in lt and 'decoy cursor artwork composed' in lt,
          'startup: the shovel and decoy cursors composed from the install (read-only)')
    check('shovel action (ClassAUCamuflarse' in lt and 'code verified' in lt, 'startup: shovel action code verified')
    hl = [l for l in lt.splitlines() if 'H-2 installed' in l]
    check(hl and 'cursors for items 0x25, 0x21' in hl[-1], 'startup: H-2 installed with both cursors')
    check('contextual shovel ON' in lt and 'contextual decoy ON' in lt, 'startup: contextual shovel and decoy on (default)')
    comp_s, comp_d = D.composite('0x21'), D.composite('0x25')
    check(comp_s is not None and comp_d is not None, 'composites rebuilt by the native preview tool (for the screen match)')
    g = G(); g = restart(g)
    if 'terrain' in which: grp_terrain(g)
    if 'negative' in which and which[0] == 'negative': g = grp_negative(g); which = []
    if 'wheel' in which: grp_wheel(g, comp_s, comp_d)
    if 'transitions' in which: g = grp_transitions(g)
    if 'success' in which: g = grp_success(g)
    if 'negative' in which: g = grp_negative(g)
    if 'original' in which: g = grp_original(g)
    T('seq', 0, 'm:CEC_TEST_CONTEXT_STATS'); time.sleep(0.5)
    for k in ('movement stats:', 'decoy stats:', 'shovel stats:'):
        st = [l for l in X.log_text().splitlines() if k in l]
        if st: print('  ' + st[-1][11:], flush=True)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
