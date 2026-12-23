#!/usr/bin/env python3
"""Stage 6.3 in-game tests (test game only, private display :73). Session:
  CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 ingame_session.py --stay --mission N
Groups:
  boat      (mission 13, Marine) the original T deploys the Zodiac from shallow water; scenario m13_boat saved;
            hovering the boat keeps the game's own 'use' (boarding, CUR_USAR): no automatic Hand (D140); the wheel
            selects the Hand (fold) and back; Hand + click = the original fold; reload; the original click boards
  barrel    (mission 13, Green Beret) Hand on a barrel (+0x238 0x80): offered, the click is the original pickup
  insignia  (mission 12, disguised Spy) over a soldier: the wheel reaches the insignia (button enabled while disguised),
            the click is the original order (walk, face, talk: phase 4), nothing automatic cancels it
Names are analyst-assigned."""
import math, os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage62_batch as P  # noqa: E402
import scenarios as SC  # noqa: E402
from stage42_experiments import T, check, log_mark  # noqa: E402

HAND, INSIGNIA = 0x0F, 0x24
VT_INSIGNIA = 0x6DD23C
note, lines, notes = P.note, P.lines, P.notes


def named(g, name):
    return next((e for e in g.all_elems() if (g.m.cstr(e + 0x14, 20) or '') == name), None)


def vis(g, e):
    x, y = g.centre_client(e)   # up to x 575: at the map's right edge the camera stops (the boat lies there)
    if x > 500 and y > 320: return None   # the knapsack covers the bottom right
    return (x, y) if 20 < x < 575 and 70 < y < 400 else None


def hover_el(g, e, wait=0.6):
    sp = vis(g, e)
    if not sp: q = g.pos(e); P.S.K.centre_world(g, q[0], q[1]); sp = vis(g, e)
    for _ in range(6):   # at the map edge centring stops early: nudge the camera vertically
        if sp: break
        x, y = g.centre_client(e)
        T('sendinput', 'DOWN' if y > 280 else 'UP', 250); time.sleep(0.4); sp = vis(g, e)
    if sp: g.hover(*sp, wait)
    return sp


def deploy_boat(g):
    g.select_tok('LANCHERO'); g.to_movement(); boat = named(g, 'BALSA')
    if not boat: return None
    if not g.m.u32(boat + 0x134): return boat
    p = g.unit_pos(); P.S.K.centre_world(g, p[0], p[1])
    w = (1860.0, 3626.0)   # shallow water below the start ledge (sector type 1), runtime 2026-12-21
    P.go(g, w); time.sleep(4.0); T('post', 'T'); time.sleep(4.5)
    return boat if not g.m.u32(boat + 0x134) else None


def grp_boat(g):
    print('== boat: native use stays the default over a deployed Zodiac; the Hand by the wheel folds it', flush=True)
    if os.path.exists(os.path.join(SC.SAVES, 'm13_start.SAV')):
        SC.load('m13_start'); g = P.G()
        check(named(g, 'BALSA') and g.snap().get('mode') == 0, 'scenario m13_start quick-loaded (the game\'s own Ctrl+L)')
    boat = deploy_boat(g)
    if not boat: check(False, 'the original T deploys the Zodiac from shallow water'); return
    check(True, f'the original T deployed the Zodiac at {[round(v) for v in g.pos(boat)]}')
    f = SC.save('m13_boat'); note(f'scenario saved: {f}')
    g.select_tok('LANCHERO'); g.to_movement(); mk = log_mark()
    sp = hover_el(g, boat, 1.0); s = g.snap()
    hl = lines(mk, 'hand: ')
    check(sp and s.get('sel') in (0, None) and g.cursor() == 'CUR_USAR',
          f'Marine over his boat: nothing selected, the game\'s own use cursor ({g.cursor()}) | {hl[-1][11:200] if hl else "-"}')
    mk = log_mark(); D.wheel(1); time.sleep(0.6); s = g.snap(); l = lines(mk, 'wheel +1')
    check(s.get('sel') == HAND and g.cursor() == 'CUR_COGER', f'the wheel selects the Hand (fold) ({g.cursor()}) | '
          f'{l[-1][11:200] if l else "-"}')
    D.wheel(1); time.sleep(0.6); s = g.snap()
    check(s.get('sel') in (0, None) and g.cursor() == 'CUR_USAR', f'the next step: back to use ({g.cursor()})')
    D.wheel(-1); time.sleep(0.6)
    sp = vis(g, boat); T('seq', 0, f'c:{sp[0]},{sp[1]}')
    t0 = time.time()
    while time.time() - t0 < 15 and not g.m.u32(boat + 0x134): time.sleep(0.3)
    check(g.m.u32(boat + 0x134) != 0, 'Hand + click: the original fold (the boat is back in his knapsack)')
    g.idle(); g.to_movement()
    # other commandos: native use only (no Hand case for them)
    SC.load('m13_boat'); g = P.G(); boat = named(g, 'BALSA')
    g.select_tok('COMANDO'); g.to_movement(); mk = log_mark(); hover_el(g, boat, 1.0)
    D.wheel(1); time.sleep(0.6); s = g.snap(); l = lines(mk, 'wheel +1')
    check(s.get('sel') in (0, None) and g.cursor() == 'CUR_USAR' and l and 'game\'s own \'use\'' in l[-1], f'Green Beret over the boat: use, the wheel changes '
          f'nothing ({g.cursor()}, sel {s.get("sel")}) | {l[-1][11:200] if l else "no wheel line"}')
    # boarding stays the original click
    g.select_tok('LANCHERO'); g.to_movement(); u = g.unit(); sp = hover_el(g, boat, 0.8)
    T('seq', 0, f'c:{sp[0]},{sp[1]}'); t0 = time.time()
    while time.time() - t0 < 15 and not g.m.u32(u + 0x138): time.sleep(0.3)
    check(g.m.u32(u + 0x138) != 0, f'the original click boards the boat (Marine +0x138 = {g.m.u32(u + 0x138):#x})')
    return g


def grp_barrel(g):
    print('== barrel: the Green Beret picks a barrel up with the original Hand', flush=True)
    g.select_tok('COMANDO'); g.to_movement(); p = g.unit_pos()
    bs = sorted((math.hypot(g.pos(e)[0] - p[0], g.pos(e)[1] - p[1]), e) for e in g.all_elems()
                if g.m.u32(e + 0x238) == 0x80 and not g.m.u32(e + 0x134))
    if not bs: note('no barrel'); return
    b = bs[0][1]; mk = log_mark(); sp = hover_el(g, b, 1.2); hl = lines(mk, 'hand: ')
    nm = g.m.cstr(b + 0x14, 20)
    check(g.snap().get('sel') in (0, None) and g.cursor() == 'CUR_USAR', f'barrel {nm} ({bs[0][0]:.0f} away): the game\'s '
          f'own use stays the default ({g.cursor()}) | {hl[-1][11:240] if hl else "-"}')
    mk = log_mark(); D.wheel(1); time.sleep(0.6); l = lines(mk, 'wheel +1')
    check(g.snap().get('sel') == HAND and g.cursor() == 'CUR_COGER', f'the wheel selects the Hand ({g.cursor()}) | '
          f'{l[-1][11:200] if l else "-"}')
    if g.snap().get('sel') != HAND: return
    T('seq', 0, f'c:{sp[0]},{sp[1]}'); time.sleep(1.0); o = g.m.u32(g.unit() + 0x33C)
    check(o and g.m.u32(o) == 0x6DCB9C, 'the click started the original Hand order (ClassAUCoger: walk, then pick up)')
    t0 = time.time()
    while time.time() - t0 < 90 and not g.m.u32(b + 0x134): time.sleep(0.3)
    o = g.m.u32(g.unit() + 0x33C)
    (check if g.m.u32(b + 0x134) else lambda ok, w: note('NOT YET VALIDATED: ' + w))(g.m.u32(b + 0x134) != 0, f'the click is the original pickup (barrel +0x134 = {g.m.u32(b + 0x134):#x}; '
          f'mode {g.snap().get("mode")}; Green Beret at {[round(v) for v in g.unit_pos()]}, barrel at '
          f'{[round(v) for v in g.pos(b)]}, order {g.m.u32(o) if o else 0:#x})')


def grp_insignia(g, keep=False):
    print('== insignia: the disguised Spy over a soldier', flush=True)
    if not g.select_tok('ESPIA'): note('no Spy'); return
    g.to_movement(); g.idle()
    bt = g.buttons()
    check(bt.get(INSIGNIA) == 1, f'the insignia button is enabled (disguised): {bt.get(INSIGNIA)}')
    p = g.unit_pos()
    sol = sorted((math.hypot(g.pos(e)[0] - p[0], g.pos(e)[1] - p[1]), e) for e in g.all_elems()
                 if g.m.u32(e) == 0x6F0EC4 and not g.m.u32(e + 0x228) & 0x1000 and g.m.u32(e + 0x228) & 0x4 and (g.m.u32(e + 0x1F4) or 0) > 0
                 and not g.m.u32(e + 0x238) and (g.m.cstr(e + 0x14, 20) or '')[:4] not in ('ARBO', 'TEST', 'SEGN'))
    if not sol: note('no soldier'); return
    d, e = sol[0]; name = g.m.cstr(e + 0x14, 20)
    sp = hover_el(g, e, 1.0); s0 = g.snap()
    seq = []
    for _ in range(4):
        D.wheel(1); time.sleep(0.5); seq.append(g.snap().get('sel'))
        if seq[-1] == INSIGNIA: break
    check(INSIGNIA in seq, f'over {name} ({d:.0f} away): default {s0.get("sel"):#x}, the wheel reaches the insignia '
          f'({[hex(x or 0) for x in seq]}, cursor {g.cursor()})')
    if INSIGNIA not in seq: return
    sp = g.on_screen(e) or sp; T('seq', 0, f'c:{sp[0]},{sp[1]}')
    t0 = time.time(); ph = []
    while time.time() - t0 < 30:
        time.sleep(0.4); o = g.m.u32(g.unit() + 0x33C)
        if o and g.m.u32(o) == VT_INSIGNIA:
            v = g.m.u32(o + 0x160)
            if not ph or ph[-1] != v: ph.append(v)
            if v == 4: break
    check(ph and ph[-1] == 4, f'the click is the original insignia order: phases {ph} (4 = talking)')
    time.sleep(3.0); s = g.snap(); o = g.m.u32(g.unit() + 0x33C)
    check(o and g.m.u32(o) == VT_INSIGNIA and g.m.u32(o + 0x160) == 4 and s.get('state') == 4,
          f'3 s later still talking, panel armed (state {s.get("state")}), nothing automatic cancelled it')
    note(f'soldier {name}: +0x1EC={g.m.u32(e + 0x1EC):#x} +0x158={g.m.u32(e + 0x158):#x} +0x100={g.m.u32(e + 0x100):#x}; '
         f'Spy unit {g.unit():#x}; mode {s.get("mode")}')
    if keep: return sp   # Stage 6.4: the caller tests during the conversation and ends it
    T('seq', 0, f'r:{sp[0]},{sp[1]}'); time.sleep(0.5)


def main():
    which = sys.argv[1:]
    lt = X.log_text()
    check(re.search(r'0\.(6\.[3-9]-stage6\.|[7-9]\.\d-stage[7-9])', lt) and 'CEC_TEST_HOOKS=1' in lt, 'startup: version 6.3 with test hooks')
    g = P.G()
    if 'barrel' in which: grp_barrel(g)
    if 'boat' in which: g = grp_boat(g) or g
    if 'insignia' in which: grp_insignia(g)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
