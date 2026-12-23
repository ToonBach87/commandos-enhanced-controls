#!/usr/bin/env python3
"""Stage 6.4 in-game tests (test game only, private display :73). Session:
  CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 [CEC_COMBAT_KEY=CAPSLOCK] ingame_session.py --stay --mission N
Groups (the key is taken from CEC_COMBAT_KEY: LALT default, CAPSLOCK):
  combat    every commando present: press -> his default combat weapon over open ground; the wheel visits every usable
            combat weapon and wraps; the choice survives pointer moves; release -> back to Move (the context)
  moving    (Green Beret) press during an ordinary Move: the weapon is selected, the walk goes on; release: back to it
  switch    held while another commando is selected (key 1..6): his own default; focus loss ends Combat Mode
  deploy    (Sapper, mission 13) a pending trap is replaced by the press; during an accepted trap deployment the press
            prepares nothing until the trap is down, then the pistol
  talk      (Spy, mission 12) during the insignia conversation the press changes nothing
  enemy     cursor over a soldier while held (Alt: the game's own camera cursor; Caps Lock: the weapon's cursor)
Names are analyst-assigned."""
import math, os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage62_batch as P  # noqa: E402
import stage63_batch as Q  # noqa: E402
from stage42_experiments import T, check, log_mark  # noqa: E402

KEY = os.environ.get('CEC_COMBAT_KEY', 'SPACE').upper()
VK = {'LALT': 164, 'CAPSLOCK': 20, 'RALT': 165, 'SPACE': 32, 'V': 86}[KEY]
DEF = {'COMANDO': 0x01, 'FRANCOT': 0x0C, 'LANCHERO': 0x01, 'ARTIFIC': 0x01, 'CONDUC': 0x20, 'ESPIA': 0x01}
LIST = {'COMANDO': [0x01, 0x07], 'FRANCOT': [0x0C, 0x01], 'LANCHERO': [0x01, 0x48, 0x07], 'ARTIFIC': [0x01, 0x06],
        'CONDUC': [0x20, 0x01], 'ESPIA': [0x01, 0x23]}
note, lines, notes = P.note, P.lines, P.notes
N = lambda t: P.S.NAMES.get(t, hex(t or 0))


def down(): T('seq', 0, f'D:{VK}')
def up(): T('seq', 0, f'U:{VK}')


def sel(g): return g.snap().get('sel') or 0


def wait_sel(g, want, secs=1.5):
    t0 = time.time()
    while time.time() - t0 < secs:
        if sel(g) == want: return True
        time.sleep(0.1)
    return sel(g) == want


def ground_near(g, avoid=(), base=None):
    """a point near the commando with no element under it (open ground or rock: the context class GROUND)"""
    p = base or g.unit_pos(); P.S.K.centre_world(g, p[0], p[1])
    for r in (60, 90, 120, 40):
        for k in range(12):
            a = k * math.pi / 6; w = (p[0] + r * math.cos(a), p[1] + r * math.sin(a) * 0.8)
            x, y = g.client(w, recentre=False)
            if not (20 < x < 490 and 75 < y < 395) or any(abs(x - ax) + abs(y - ay) < 40 for ax, ay in avoid): continue
            g.hover(x, y, 0.3)
            if P.pick_index(g) < 0: return x, y
    return None


def grp_combat(g):
    print(f'== combat ({KEY}): defaults, wheel lists, persistence, release', flush=True)
    for tok in P.tokens(g):
        if tok not in DEF: continue
        g.select_tok(tok); g.to_movement(); g.idle(); time.sleep(0.3)
        sp = ground_near(g)
        if not sp: note(f'{tok}: no open ground near him'); continue
        sp2 = ground_near(g, avoid=[sp]) or sp   # found before the press: no camera keys while the key is held (the
        g.hover(*sp, 0.3)                        # harness's SendInput arrows make Wine resync its synthetic Alt)
        usable = [t for t in LIST[tok] if P.usable(g, t)]
        exp = usable[0] if usable else 0
        if not usable:   # a native restriction (e.g. mission 12's start: ClassAUBeAtHome, buttons disabled)
            mk = log_mark(); down(); time.sleep(1.0); l = lines(mk, 'combat: '); s0 = g.snap()
            check(not sel(g), f'{tok}: no usable combat weapon (order {s0.get("action")}, buttons disabled): nothing '
                  f'prepared | {l[-1][11:150] if l else "-"}')
            up(); time.sleep(0.5); continue
        mk = log_mark(); down()
        ok = wait_sel(g, exp)
        l = lines(mk, 'combat: ')
        check(ok and exp == DEF[tok] or (ok and exp), f'{tok}: press -> {N(sel(g))} (default {N(DEF[tok])}, usable '
              f'{[N(t) for t in usable]}) | {l[-1][11:170] if l else "no combat line"}')
        seen = [sel(g)]
        for _ in range(len(usable)):
            D.wheel(1); time.sleep(0.45); seen.append(sel(g))
        check(sorted(set(seen)) == sorted(usable) and seen[-1] == seen[0],
              f'{tok}: the wheel visits {[N(t) for t in seen]} (all usable combat weapons, wraps)')
        D.wheel(1); time.sleep(0.45); chosen = sel(g)   # a deliberate non-default choice where there is one
        # while held only posted pointer moves (a warp makes Wine resync the synthetic key from the X pointer state)
        far = (sp[0] + 150 if sp[0] < 300 else sp[0] - 150, sp[1])
        T('seq', 0, f'v:{far[0]},{far[1]}'); time.sleep(0.5); gm1 = g.game_mouse()
        T('seq', 0, f'v:{sp2[0]},{sp2[1]}'); time.sleep(0.6); gm2 = g.game_mouse()
        check(sel(g) == chosen, f'{tok}: the choice {N(chosen)} survives pointer moves (game pointer {gm1} -> {gm2}; '
              f'now {N(sel(g))})')
        mk = log_mark(); up()
        ok = wait_sel(g, 0, 1.5); l = lines(mk, 'combat: ')
        check(ok, f'{tok}: release over open ground -> Move again (sel {N(sel(g))}) | {l[-1][11:170] if l else "-"}')
        g.to_movement()


def grp_repeat(g):
    """a held real key auto-repeats (WM_KEYDOWN with bit 30, ~30 per second; the game queues every Space repeat): the
    press, the wheel and the release must still work while the repeats arrive, and the game must not react to them"""
    import threading
    print(f'== repeat ({KEY}): auto-repeat while held', flush=True)
    g.select_tok('COMANDO'); g.to_movement(); g.idle(); time.sleep(0.3)
    sp = ground_near(g)
    if not sp: note('repeat: no open ground'); return
    g.hover(*sp, 0.3)
    mode0 = g.m.u32(g.m.u32(0x7812B8) + 0x108)
    mk = log_mark(); t0 = time.time(); down()
    th = threading.Thread(target=lambda: T('seq', 0, f'R:{VK},75,33')); th.start()
    ok = wait_sel(g, 0x01, 1.5); dt = time.time() - t0
    check(ok, f'press with auto-repeat arriving: pistol (harness round trip {dt * 1000:.0f} ms)')
    D.wheel(1); ok2 = wait_sel(g, 0x07, 4.5)
    import re as _re
    wl = [x for x in lines(mk, 'combat: wheel')]
    ms_ = _re.search(r'(\d+) ms after the wheel input', wl[-1]) if wl else None
    check(ok2 and ms_ and int(ms_.group(1)) < 250, f'wheel during the repeats: knife, applied {ms_.group(1) if ms_ else "?"} ms '
          f'after the wheel input (DLL log; the harness tools themselves run one after another)')
    th.join(); time.sleep(0.3)
    eng = g.m.u32(0x7812B8); l = lines(mk, 'combat: ')
    check(g.m.u32(eng + 0x108) == mode0 and sel(g) == 0x07 and sum('Combat Mode ON' in x for x in l) == 1,
          f'after ~2.5 s of repeats: still Combat Mode, one ON line, mode {g.m.u32(eng + 0x108)}, knife kept')
    up(); ok3 = wait_sel(g, 0, 1.5)
    check(ok3, f'release -> Move again (sel {N(sel(g))})')


VT_MULTI, VT_ALIADO, VT_DISPARAR = 0x6F9054, 0x6F8AE4, 0x6DCEBC
GDEF = {'COMANDO': 0x01, 'FRANCOT': 0x01, 'LANCHERO': 0x01, 'ARTIFIC': 0x01, 'CONDUC': 0x20, 'ESPIA': 0x01}


def ctl(g): return g.m.u32(g.m.u32(0x7812B8) + 0x1428)
def cur_panel(g): return g.m.u32(ctl(g) + 0x380)


def members(g):
    """selected members of the current group panel: [(panel, token, state, sel, unit)]"""
    p = cur_panel(g)
    if g.m.u32(p) != VT_MULTI: return []
    out = []
    for i in range(16):
        sub, fl = g.m.u32(p + 0xD7C + 8 * i), g.m.u32(p + 0xD80 + 8 * i)
        if fl & 1: break
        if fl & 8 and not fl & 4:
            sp = g.m.u32(sub + 0xDC0); out.append((sub, g.m.cstr(sub + 8, 12), g.m.u32(sub + 0xDB4),
                                                   g.m.u32(sp + 0x20) if sp else 0, g.m.u32(sub + 0xDB8)))
    return out


def gmode(g): return g.m.u32(cur_panel(g) + 0xDCC)


def box_select(g, toks=None):
    """the original right-drag box selection around the commandos (all present ones unless toks)"""
    eng = g.m.u32(0x7812B8); ic = ctl(g); n = g.m.u32(ic + 0x36C); arr = g.m.u32(ic + 0x370)
    subs = [g.m.u32(arr + 4 * i) for i in range(n)]
    pos = {g.m.cstr(s_ + 8, 12): g.pos(g.m.u32(s_ + 0xDB8)) for s_ in subs}
    want = [t for t in pos if toks is None or t in toks]
    cx = sum(pos[t][0] for t in want) / len(want); cy = sum(pos[t][1] for t in want) / len(want)
    P.S.K.centre_world(g, cx, cy); time.sleep(0.4)
    scr = [g.client(pos[t], recentre=False) for t in want]
    x1, y1 = max(5, min(x for x, y in scr) - 25), max(5, min(y for x, y in scr) - 35)
    x2, y2 = min(630, max(x for x, y in scr) + 25), min(470, max(y for x, y in scr) + 15)
    T('seq', 0, f'W:{x1},{y1}'); time.sleep(0.3)
    T('seq', 80, f'y:{x1},{y1}', f'W:{(x1 + x2) // 2},{(y1 + y2) // 2}', f'W:{x2},{y2}', 'p:200', f'Y:{x2},{y2}')
    time.sleep(1.0)
    return members(g)


def nearest_enemy(g, unit):
    p = g.pos(unit)
    sol = sorted((math.hypot(g.pos(e)[0] - p[0], g.pos(e)[1] - p[1]), e) for e in g.all_elems()
                 if g.m.u32(e) == 0x6F0EC4 and not g.m.u32(e + 0x228) & 0x1000 and g.m.u32(e + 0x228) & 0x4)
    return sol[0] if sol else (None, None)


def grp_group(g):
    print(f'== group ({KEY}): Group Combat Mode (several commandos selected)', flush=True)
    g.select_tok('COMANDO'); g.to_movement(); g.idle()
    ms = box_select(g)
    if len(ms) < 2: check(False, f'box selection: a group ({[m[1] for m in ms]}, panel {hex(g.m.u32(cur_panel(g)))})'); return
    toks = [m[1] for m in ms]
    note(f'group: {toks}')
    gp = ground_near(g, base=g.pos(ms[0][4]))
    if gp: g.hover(*gp, 0.4)
    mk = log_mark(); down()
    t0 = time.time()
    while time.time() - t0 < 2 and gmode(g) != 2: time.sleep(0.1)
    time.sleep(0.4); ms = members(g); l = lines(mk, 'combat')
    exp = {m[1]: GDEF.get(m[1]) for m in ms}
    got = {m[1]: m[3] for m in ms}
    ok = gmode(g) == 2 and all(got[t] in (exp[t], 0x01) for t in got) and all(st in (3, 5) for _, _, st, _, _ in ms)
    check(ok, f'press: the game\'s group pistol mode {gmode(g)}, firearms {[(t, N(got[t])) for t in got]} '
          f'(states {[m[2] for m in ms]}) | {l[-1][11:260] if l else "no combat line"}')
    if 'CONDUC' in got:
        note(f'Driver: {N(got["CONDUC"])} (SMG where he holds a loaded one)')
    before = got
    D.wheel(1); time.sleep(0.6); after = {m[1]: m[3] for m in members(g)}
    check(after == before, f'wheel while grouped: no weapon cycling ({[(t, N(after[t])) for t in after]})')
    cur = g.cursor()
    check(cur in ('CUR_PISTOLA', 'CUR_NPISTOLA'), f'group cursor over ground while held: {cur} (the game\'s group pistol cursor)')
    mk = log_mark(); up(); time.sleep(0.8); ms = members(g); l = lines(mk, 'combat')
    check(gmode(g) == 0 and all(m[3] == 0 and m[2] == 2 for m in ms), f'release: group mode {gmode(g)}, members '
          f'{[(m[1], m[2], N(m[3])) for m in ms]} | {l[-1][11:300] if l else "-"}')
    check(g.cursor() == 'CUR_ARROW', f'release: cursor {g.cursor()} (group Move)')
    # preparation during an ordinary group move
    if gp:
        far = (gp[0] + 120 if gp[0] < 300 else gp[0] - 120, gp[1] + 20)
        g.hover(*far, 0.3); T('seq', 0, f'c:{far[0]},{far[1]}'); time.sleep(0.5)
        ms0 = members(g); p0 = {m[1]: g.pos(m[4]) for m in ms0}
        acts0 = {m[1]: g.m.u32(m[4] + 0x33C) for m in ms0}
        moving = [m[1] for m in ms0 if acts0[m[1]] and g.m.u32(acts0[m[1]]) == 0x6DD1B4 and g.m.u32(acts0[m[1]] + 0x160) == 2]
        mk = log_mark(); down(); time.sleep(0.8); ms1 = members(g)
        acts1 = {m[1]: g.m.u32(m[4] + 0x33C) for m in ms1}
        time.sleep(0.4); p1 = {m[1]: g.pos(m[4]) for m in ms1}
        cont = [t for t in moving if acts1.get(t) == acts0[t] and math.hypot(p1[t][0] - p0[t][0], p1[t][1] - p0[t][1]) > 5]
        st1 = {m[1]: (m[2], m[3]) for m in ms1}
        arrived = [t for t in moving if t not in cont and st1.get(t) == (3, 0x01)]   # his move ended meanwhile (5->3)
        check(cont and set(cont) | set(arrived) == set(moving) and gmode(g) == 2 and all(st1[t][0] == 5 for t in cont),
              f'press during the group move: walking {moving}, still walking (same Move) {cont}, arrived meanwhile {arrived}, states '
              f'{[(m[1], m[2], N(m[3])) for m in ms1]}, group mode {gmode(g)}')
        up(); time.sleep(0.6); ms2 = members(g)
        acts2 = {m[1]: g.m.u32(m[4] + 0x33C) for m in ms2}
        check(all(m[2] in (4, 2) and m[3] == 0 for m in ms2) and gmode(g) == 0,
              f'release during/after the move: {[(m[1], m[2], N(m[3])) for m in ms2]} (4 = the same Move goes on), '
              f'group mode {gmode(g)}')
        time.sleep(3)


def face_group(g, n):
    """the original Ctrl+click on the portraits (top left, 65 px apart): the first commando, then n-1 more"""
    T('seq', 0, 'k:1'); time.sleep(0.6)
    for i in range(1, n):
        x = 30 + 65 * i
        T('seq', 0, f'W:{x},22'); time.sleep(0.3)
        T('seq', 120, 'D:17', f'c:{x},22', 'p:150', 'U:17'); time.sleep(0.8)
    return members(g)


def grp_gface(g):
    """a group made with Ctrl+click on the portraits (commandos far apart): defaults incl. the Driver's SMG"""
    print(f'== gface ({KEY}): group by portraits; the Driver\'s SMG', flush=True)
    ic = ctl(g); n = g.m.u32(ic + 0x36C)
    ms = face_group(g, n)
    if len(ms) < 2: check(False, f'portrait group: {[m[1] for m in ms]}'); return
    note(f'gface: {[m[1] for m in ms]}')
    x0, y0 = 300, 300
    T('seq', 0, f'W:{x0},{y0}'); time.sleep(0.4)
    mk = log_mark(); down()
    t0 = time.time()
    while time.time() - t0 < 2 and gmode(g) != 2: time.sleep(0.1)
    time.sleep(0.4); ms1 = members(g); l = lines(mk, 'combat')
    got = {m[1]: m[3] for m in ms1}
    check(gmode(g) == 2 and all(got[t] == GDEF[t] for t in got), f'press: group defaults {[(t, N(got[t])) for t in got]} '
          f'(Driver: SMG) | {l[-1][11:300] if l else "-"}')
    up(); time.sleep(0.8); ms2 = members(g)
    check(gmode(g) == 0 and all(m[3] == 0 and m[2] == 2 for m in ms2), f'release: {[(m[1], m[2], N(m[3])) for m in ms2]}, '
          f'group mode {gmode(g)}, cursor {g.cursor()}')
    T('seq', 0, 'k:1'); time.sleep(0.5)


def grp_gblock(g):
    """an unavailable member (mission 12's start: the Green Beret and the Sniper in their native start order, buttons
    disabled): nothing is prepared for the group (all or nothing)"""
    print(f'== gblock ({KEY}): Group Combat Mode with an unavailable member', flush=True)
    ms = face_group(g, g.m.u32(ctl(g) + 0x36C))
    T('seq', 0, 'W:300,300'); time.sleep(0.4)
    if len(ms) < 2: note(f'gblock: no group ({[m[1] for m in ms]})'); return
    blocked = [m[1] for m in ms if g.m.u32(m[4] + 0x338) & 0x10 or g.m.u32(m[0] + 0xDB4) not in (2, 3, 4, 5)]
    note(f'gblock: {[(m[1], m[2], N(m[3]), hex(g.m.u32(m[4] + 0x338))) for m in ms]}; restricted {blocked}')
    mk = log_mark(); down(); time.sleep(1.2); ms1 = members(g); l = lines(mk, 'combat')
    check(bool(blocked) and gmode(g) != 2 and [m[3] for m in ms1] == [m[3] for m in ms],
          f'unavailable member(s) {blocked}: nothing prepared for the group (group mode {gmode(g)}, members '
          f'{[(m[1], N(m[3])) for m in ms1]}) | {l[-1][11:240] if l else "-"}')
    up(); time.sleep(0.6)
    l = lines(mk, 'combat')
    check(gmode(g) != 2 and all(m[3] == 0 for m in members(g)), f'release: nothing changed | {l[-1][11:200] if l else "-"}')


def grp_gattack(g):
    """the player's click on an enemy while held: the game's own group attack (every member's shoot order)"""
    print(f'== gattack ({KEY}): the group attack on click', flush=True)
    g.select_tok('COMANDO'); g.to_movement(); g.idle()
    ms = box_select(g)
    if len(ms) < 2: note('gattack: no group'); return
    d, e = nearest_enemy(g, ms[0][4])
    if not e: note('gattack: no soldier'); return
    if d > 240:   # into pistol range (300) first: an ordinary group move (formation), then wait for it to end
        p0, q = g.pos(ms[0][4]), g.pos(e); k = (d - 200) / d
        w = (p0[0] + (q[0] - p0[0]) * k, p0[1] + (q[1] - p0[1]) * k)
        P.S.K.centre_world(g, *w); x, y = g.client(w, recentre=False)
        T('seq', 0, f'W:{x},{y}'); time.sleep(0.3); T('seq', 0, f'c:{x},{y}')
        t0 = time.time()
        while time.time() - t0 < 12:
            time.sleep(0.5)
            if all(g.m.u32(m[0] + 0xDB4) == 2 for m in members(g)): break
        d = math.hypot(g.pos(e)[0] - g.pos(ms[0][4])[0], g.pos(e)[1] - g.pos(ms[0][4])[1])
    sp = Q.hover_el(g, e, 0.6)
    if not sp: note('gattack: soldier not on screen'); return
    if g.m.u32(cur_panel(g)) != VT_MULTI: check(False, 'gattack: the group was lost while moving the camera'); return
    T('seq', 0, f'W:{sp[0]},{sp[1]}'); time.sleep(0.3)
    dist = {m[1]: math.hypot(g.pos(e)[0] - g.pos(m[4])[0], g.pos(e)[1] - g.pos(m[4])[1]) for m in members(g)}
    mk = log_mark(); down(); time.sleep(1.0)
    T('seq', 0, f'v:{sp[0] + 1},{sp[1]}'); time.sleep(0.5); cur = g.cursor()
    note(f'gattack: soldier {g.m.cstr(e + 0x14, 20)}, distances {({t: round(v) for t, v in dist.items()})}; cursor {cur}')
    T('seq', 0, f'c:{sp[0] + 1},{sp[1]}'); time.sleep(0.4)
    ms1 = members(g)
    orders = {m[1]: g.m.u32(m[4] + 0x33C) for m in ms1}
    shoot = {t: a for t, a in orders.items() if a and g.m.u32(a) == VT_DISPARAR}
    check(len(shoot) == len(ms1), f'click on {g.m.cstr(e + 0x14, 20)}: every member has the game\'s shoot order '
          f'(ClassAUDisparar): {sorted(shoot)} of {[m[1] for m in ms1]}')
    seen = {t: set() for t in shoot}
    t0 = time.time()
    while time.time() - t0 < 3.0:
        for t, a in shoot.items(): seen[t].add(g.m.u32(a + 0x28))
        time.sleep(0.05)
    dead = bool(g.m.u32(e + 0x228) & 0x1000)
    fired = [t for t in seen if 4 in seen[t] or 5 in seen[t]]
    check(fired or dead, f'the shots: members that reached the fire phase {fired} (phases seen '
          f'{ {t: sorted(v) for t, v in seen.items()} }); soldier dead {dead}; game mode {g.m.u32(g.m.u32(0x7812B8) + 0x108)}')
    mk2 = log_mark(); up(); time.sleep(0.8); l = lines(mk2, 'combat')
    check('group pistol mode kept' in (l[-1] if l else ''), f'release after the attack: the members stay armed, the '
          f'game\'s group pistol mode stays (group mode {gmode(g)}) | {l[-1][11:300] if l else "-"}')


def grp_moving(g):
    print(f'== moving ({KEY}): weapon preparation during an ordinary Move', flush=True)
    g.select_tok('COMANDO'); g.to_movement(); g.idle()
    sp = ground_near(g)
    p0 = g.unit_pos(); far = None
    for r in (220, 180, 140):
        for k in range(12):
            a = k * math.pi / 6; w = (p0[0] + r * math.cos(a), p0[1] + r * math.sin(a) * 0.8)
            x, y = g.client(w, recentre=False)
            if 20 < x < 490 and 75 < y < 395:
                g.hover(x, y, 0.25)
                if P.pick_index(g) < 0: far = (x, y); break
        if far: break
    if not far: note('moving: no far ground'); return
    T('seq', 0, f'c:{far[0]},{far[1]}'); time.sleep(0.5)
    s = g.snap(); u = g.unit(); o = g.m.u32(u + 0x33C)
    if not (o and g.m.u32(o) == 0x6DD1B4): note(f'moving: no Move order (state {s.get("state")})'); return
    pa = g.unit_pos(); mk = log_mark(); down(); ok = wait_sel(g, 0x01, 1.0); time.sleep(0.3)
    s = g.snap(); o2 = g.m.u32(u + 0x33C); pb = g.unit_pos()
    check(ok and s.get('state') == 5 and o2 == o and g.m.u32(o2 + 0x28) == 1 and pb != pa,
          f'press while walking: pistol selected (state {s.get("state")}), the same Move order goes on '
          f'(moved {math.hypot(pb[0]-pa[0], pb[1]-pa[1]):.0f} units)')
    up(); time.sleep(0.6); s = g.snap(); o3 = g.m.u32(u + 0x33C)
    check(not s.get('sel') and (o3 == o or not o3), f'release: back to the Move (state {s.get("state")}, order '
          f'{"the same Move" if o3 == o else "finished (arrived)"})')
    g.idle()


def grp_switch(g):
    print(f'== switch ({KEY}): commando switching and focus loss while held', flush=True)
    toks = [t for t in P.tokens(g) if t in DEF]
    if len(toks) < 2: note('switch: one commando only'); return
    a, b = toks[0], toks[1]
    g.select_tok(a); g.to_movement(); g.idle(); sp = ground_near(g)
    down(); wait_sel(g, DEF[a])
    kb = next(k for k in range(1, 7) if g.select(k) == b) if False else None
    mk = log_mark()
    # the original commando key (posted: the game takes digits from its key events, Alt is not part of them)
    for k in range(1, 7):
        T('seq', 0, f'k:{k}'); time.sleep(0.6)
        if g.snap().get('token') == b: break
    ok = wait_sel(g, DEF[b] if P.usable(g, DEF[b]) else LIST[b][1], 1.5)
    l = lines(mk, 'combat: ')
    check(ok and g.snap().get('token') == b, f'held while switching {a} -> {b}: his own default {N(sel(g))} | '
          f'{" / ".join(x[11:90] for x in l[-2:])}')
    mk = log_mark(); T('seq', 0, 'F:700'); time.sleep(0.8)
    l = lines(mk, 'combat: ')
    # Wine resyncs its synthetic key state on the focus change (the key reads as released): either reason ends it
    check(any('Combat Mode OFF' in x for x in l) and not any('Combat Mode ON' in x for x in l),
          f'focus loss ends Combat Mode, no re-entry | {l[0][11:140] if l else "-"}')
    up(); time.sleep(0.5); g.to_movement()


def grp_deploy(g):
    print(f'== deploy ({KEY}): pending and accepted trap deployments (Sapper)', flush=True)
    if not g.select_tok('ARTIFIC'): note('no Sapper'); return
    g.to_movement(); g.idle()
    r = P.find_ground(g, 0x05)
    if not r: return
    x, y, w, mk0 = r
    mk = log_mark(); down(); ok = wait_sel(g, 0x01); l = lines(mk, 'sequencer')
    check(ok and any('Combat Modifier' in s for s in l), f'pending trap: the press replaces it with the pistol | '
          f'{l[-1][11:150] if l else "-"}')
    up(); time.sleep(0.6); g.to_movement()
    r = P.find_ground(g, 0x05)
    if not r: return
    x, y, w, mk0 = r
    T('seq', 0, f'c:{x},{y}'); time.sleep(0.4)
    mk = log_mark(); down(); time.sleep(1.0)
    l = lines(mk, 'combat: ')
    # Stage 6.5: a short walk can finish within the second: judge by the DLL's ordered lines (refused while accepted,
    # prepared only after the sequencer ended), not only by the selection 1 s later
    ref = next((i for i, s in enumerate(l) if 'accepted trap deployment' in s), None)
    prep = next((i for i, s in enumerate(l) if 'the press prepares' in s), None)
    ended = lines(mk, 'sequencer: ended')
    check(ref is not None and (not sel(g) or (prep is not None and prep > ref and ended)), f'accepted trap deployment: nothing prepared '
          f'(sel {N(sel(g))}) | {l[-1][11:170] if l else "-"}')
    t0 = time.time()
    while time.time() - t0 < 20 and not any('ended in state' in s for s in lines(mk, 'sequencer')): time.sleep(0.3)
    sq = lines(mk, 'sequencer: ended')
    ok = wait_sel(g, 0x01, 3.0)
    check(sq and 'placed' in sq[-1] and ok, f'the trap went down as accepted, then the pistol (still held) | '
          f'{sq[-1][11:150] if sq else "no end"}')
    up(); time.sleep(0.5); g.to_movement()


def grp_talk(g):
    print(f'== talk ({KEY}): the insignia conversation is kept', flush=True)
    if not g.select_tok('ESPIA'): note('no Spy'); return
    g.to_movement(); g.idle()
    sp = Q.grp_insignia(g, keep=True)   # the 6.3 insignia check, left talking
    o = g.m.u32(g.unit() + 0x33C)
    if not (sp and o and g.m.u32(o) == Q.VT_INSIGNIA and g.m.u32(o + 0x160) == 4): note('talk: no conversation'); return
    mk = log_mark(); down(); time.sleep(1.2); s = g.snap(); l = lines(mk, 'combat: ')
    check(g.m.u32(g.unit() + 0x33C) == o and g.m.u32(o + 0x160) == 4 and s.get('state') == 4 and not s.get('sel'),
          f'press during the conversation: nothing changed (state {s.get("state")}, sel {N(s.get("sel"))}) | '
          f'{l[-1][11:170] if l else "-"}')
    up(); time.sleep(0.8)
    check(g.m.u32(g.unit() + 0x33C) == o and g.m.u32(o + 0x160) == 4, 'release: still talking')
    T('seq', 0, f'r:{sp[0]},{sp[1]}'); time.sleep(0.5)


def grp_enemy(g):
    print(f'== enemy ({KEY}): the cursor over a soldier while held', flush=True)
    g.select_tok('COMANDO'); g.to_movement(); g.idle(); p = g.unit_pos()
    sol = sorted((math.hypot(g.pos(e)[0] - p[0], g.pos(e)[1] - p[1]), e) for e in g.all_elems()
                 if g.m.u32(e) == 0x6F0EC4 and not g.m.u32(e + 0x228) & 0x1000 and g.m.u32(e + 0x228) & 0x4)
    if not sol: note('enemy: no soldier'); return
    e = sol[0][1]; sp = Q.hover_el(g, e, 0.8)
    if not sp: note('enemy: soldier not on screen'); return
    down(); wait_sel(g, 0x01); T('seq', 0, f'v:{sp[0] + 1},{sp[1]}'); time.sleep(0.6); cur = g.cursor()
    want = 'CUR_CAMARA' if KEY in ('LALT', 'RALT') else 'CUR_PISTOLA'
    ok_cur = cur == want or (want == 'CUR_PISTOLA' and cur == 'CUR_NPISTOLA')   # N = the pistol's own out-of-range cursor
    check(sel(g) == 0x01 and ok_cur, f'held over {g.m.cstr(e + 0x14, 20)}: pistol selected, cursor {cur} '
          f'({"the game\'s own camera-tracking mode: a click would track, not shoot" if want == "CUR_CAMARA" else "the weapon: a click would shoot"})')
    up(); time.sleep(0.8)
    check(sel(g) == 0x07, f'release over the soldier: the contextual default (knife) again ({N(sel(g))}, cursor {g.cursor()})')
    g.hover(sp[0] - 200 if sp[0] > 250 else sp[0] + 200, sp[1], 0.6); g.to_movement()


def grp_zodiac(g):
    print('== zodiac: the Marine\'s contextual Zodiac (Move -> Zodiac over terrain where the game would deploy it)', flush=True)
    if not g.select_tok('LANCHERO'): note('no Marine'); return
    g.to_movement(); g.idle(); boat = Q.named(g, 'BALSA')
    if not boat or not g.m.u32(boat + 0x134): note('the Zodiac is not held'); return
    p = g.unit_pos(); P.S.K.centre_world(g, p[0], p[1]); res = []
    def sector_type():
        sp = g.m.u32(0x7B7328 + 0x16C); return g.m.u32(sp) if sp else None
    def try_point(w):
        x, y = g.client(w, recentre=False)   # the shore lies at the map's right edge: up to x 575 (not the knapsack)
        if not (20 < x < 575 and 75 < y < 395) or (x > 515 and y > 345): return None
        g.hover(x, y, 0.35)
        if P.pick_index(g) >= 0: return None
        mk = log_mark(); D.wheel(1); time.sleep(0.4); l = lines(mk, 'terrain wheel')
        off = bool(l and '-> Zodiac' in l[-1])
        return (x, y, w, off, sector_type(), l[-1][11:230] if l else '-')
    pts = [(1860.0, 3626.0), (1880.0, 3600.0)] + [(p[0] + r * math.cos(k * math.pi / 6), p[1] + r * math.sin(k * math.pi / 6) * 0.8)
                                for r in (50, 90, 140) for k in range(12)]
    land_ok = water_ok = no = None
    for w in pts:
        r = try_point(w)
        if not r: continue
        if r[3]: D.wheel(1); time.sleep(0.4)   # Move <-> Zodiac: back to Move (the pending item is DLL state only)
        if r[3] and r[4] == 0 and not land_ok: land_ok = r
        if r[3] and r[4] == 1 and not water_ok: water_ok = r
        if not r[3] and 'not offered' in r[5] and 'Zodiac' in r[5] and not no: no = r
        if land_ok and water_ok and no: break
    check(water_ok, f'shallow water: Move -> Zodiac offered | {water_ok[5] if water_ok else "-"}')
    check(no is not None, f'away from water: not offered | {no[5] if no else "no such point found"}')
    note(f'shore (land) point offered: {land_ok[5] if land_ok else "none found near the start"}')
    tgt = land_ok or water_ok
    if land_ok and water_ok and os.environ.get('CEC_TEST_ZODIAC_WATER'): tgt = water_ok
    if not tgt: return
    x, y, w, _, st, _ = tgt
    g.hover(x, y, 0.4); mk = log_mark(); D.wheel(1); time.sleep(0.5)
    h2 = X.log_text()[mk:]
    check('-> Zodiac' in h2, f'Zodiac pending at {[round(v) for v in w]} ({"LAND" if st == 0 else "WATER"})')
    T('seq', 0, f'c:{x},{y}'); t0 = time.time()
    while time.time() - t0 < 25:
        if not g.m.u32(boat + 0x134): break
        time.sleep(0.3)
    time.sleep(1.0); sq = lines(mk, 'sequencer')
    check(not g.m.u32(boat + 0x134) and any('Zodiac placed' in s for s in sq),
          f'click: the original Move, confirmed arrival, then the Zodiac was deployed once at '
          f'{[round(v) for v in g.pos(boat)]} | {next((s[11:200] for s in sq if "revalidated" in s), "-")}')
    note(f'sequencer end: {sq[-1][11:220] if sq else "-"}')
    g.idle(); g.to_movement(); sp = Q.hover_el(g, boat, 1.0)
    check(g.cursor() == 'CUR_USAR' and not sel(g), f'over the deployed boat: the game\'s own use (boarding) stays the default ({g.cursor()})')


def main():
    which = sys.argv[1:]
    lt = X.log_text()
    check(re.search(r'0\.(6\.[4-9]-stage6|[7-9]\.\d-stage[7-9])', lt) and 'Combat Modifier (D144): on' in lt, f'startup: version 6.4, Combat Modifier on ({KEY})')
    check('H-2 installed' in lt and 'H-2 NOT installed' not in lt and 'contextual Zodiac OFF' not in lt,
          'startup: H-2 installed with every item cursor (incl. the Zodiac)')
    g = P.G()
    for name in ('combat', 'repeat', 'group', 'gface', 'gblock', 'moving', 'switch', 'deploy', 'talk', 'enemy', 'zodiac', 'gattack'):
        if name in which:
            try: globals()['grp_' + name](g)
            except Exception as ex:
                import traceback; traceback.print_exc(); check(False, f'{name}: exception {ex!r}'); up()
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
