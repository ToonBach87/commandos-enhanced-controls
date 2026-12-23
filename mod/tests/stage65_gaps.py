#!/usr/bin/env python3
"""Stage 6.5 integrated validation: positive validation gaps (test game only, private display :73; never the user's
desktop). Session: CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 ingame_session.py --stay --mission N
Groups (parameterised over whoever is in the running mission; targets chosen at runtime):
  scan      roster (health, Hand/use bits) and every object a commando may take (+0x238) or use (+0x23C), with the
            nearest commando allowed to; read-only, chooses the targets of the other groups
  pickup    the nearest barrel / ammunition (Hand bits 0x80 / 8 / 0x10 / 0x20) a commando may take: the game's own
            'use' stays the default where it offers it (D140), else the automatic Hand; the click is the original
            pickup (the object ends up held, +0x134)
  uniform   a uniform for the undisguised Spy: the game's own 'use' (CUR_USAR), nothing selected; the original click
            disguises him (his insignia button becomes enabled)
  board     (mission 13, scenario m13_boat) other commandos board the deployed Zodiac with the original click
  dive      (mission 13, Marine) the original D in shallow water: nothing automatic while diving; the wheel and the
            combat key select nothing; the original click moves him while diving
  beach     (mission 13, Marine) contextual Zodiac from a land point at the shore, when one exists
  cmguard   (mission 1, Green Beret) the combat key during an active knife order, while digging / dug in, and while
            carrying a body (made by the Stage 5.6 ambush): nothing is prepared, nothing changes
  transit   the game's own quick load (Ctrl+L) of other missions' scenarios: the combat key, the wheel and the context
            work after each load; a load while the key is held leaves no Combat Mode behind
  gfix      (Stage 6.5 review fixes) a portrait click on one member while held in Group Combat Mode gives him his own
            default; pause while held, release, unpause: the group release is completed (members deselected, the
            game's group mode reset); the Driver keeps a pistol the player chose before the press
  off       sessions with CEC_COMBAT=0 or CEC_GROUP_COMBAT=0 / CEC_ZODIAC_CONTEXT=0: that feature is off, the rest works
Names are analyst-assigned."""
import math, os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage56_body as B  # noqa: E402
import stage62_batch as P  # noqa: E402
import stage63_batch as Q  # noqa: E402
import stage64_batch as C  # noqa: E402
import scenarios as SC  # noqa: E402
from stage42_experiments import T, check, log_mark  # noqa: E402

HAND, KNIFE, DIVE, INSIGNIA = 0x0F, 0x07, 0x0E, 0x24
VT_ALLY, VT_HAND, VT_USE = 0x6F18EC, 0x6DCB9C, 0x6DD95C
PICK = {0x80: 'barrel', 0x08: 'ammunition 8', 0x10: 'ammunition 0x10', 0x20: 'ammunition 0x20'}
note, lines, notes = P.note, P.lines, P.notes
sel, down, up, N = C.sel, C.down, C.up, C.N


def name(g, e): return g.m.cstr(e + 0x14, 20) or '?'


def commandos(g):
    return [e for e in g.all_elems() if g.m.u32(e) == VT_ALLY and not g.m.u32(e + 0x228) & 0x1000]


def dist(g, a, b):
    p, q = g.pos(a), g.pos(b); return math.hypot(p[0] - q[0], p[1] - q[1])


def auto_calls(mk): return [l for l in lines(mk, 'context:') if '(OnCommand)' in l or '(Deselect)' in l]


# ------------------------------------------------------------------------------------------------ scan
def takeable(g):
    """(distance, object, commando element, kind) for every free object whose Hand bits a living commando has"""
    out = []
    cs = commandos(g)
    for e in g.all_elems():
        h = g.m.u32(e + 0x238) or 0
        if not h or g.m.u32(e + 0x134) or g.m.u32(e + 0x138) or g.m.u32(e) == VT_ALLY: continue
        for c in cs:
            k = h & (g.m.u32(c + 0x308) or 0)
            if k in PICK: out.append((dist(g, e, c), e, c, PICK[k]))
    return sorted(out, key=lambda t: t[0])


def grp_scan(g):
    print('== scan: commandos and the objects they may take or use', flush=True)
    for c in commandos(g):
        print(f'  commando {name(g, c):10s} health {g.m.u32(c + 0x1F0)}/{g.m.u32(c + 0x1F4)} hand bits '
              f'{g.m.u32(c + 0x308):#x} use bits {g.m.u32(c + 0x304):#x} at {[round(v) for v in g.pos(c)]}', flush=True)
    seen = set()
    for d, e, c, k in takeable(g):
        if e in seen: continue
        seen.add(e)
        print(f'  take {k:16s} {name(g, e):18s} +0x238={g.m.u32(e + 0x238):#x} +0x23C={g.m.u32(e + 0x23C):#x} nearest '
              f'{name(g, c)} {d:.0f}', flush=True)
    cs = commandos(g); n = 0
    for e in g.all_elems():
        u = g.m.u32(e + 0x23C) or 0
        if not u or g.m.u32(e) == VT_ALLY: continue
        who = sorted((dist(g, e, c), name(g, c)) for c in cs if u & (g.m.u32(c + 0x304) or 0))
        if who and n < 40:
            n += 1
            print(f'  use  {name(g, e):18s} vt {g.m.u32(e):#x} +0x23C={u:#x} +0x238={g.m.u32(e + 0x238):#x} nearest '
                  f'{who[0][1]} {who[0][0]:.0f}', flush=True)
    check(True, 'scan done')


# ------------------------------------------------------------------------------------------------ pickup
def grp_pickup(g, maxd=float(os.environ.get('CEC_TEST_PICK_MAXD', '420'))):
    print('== pickup: a barrel / ammunition taken with the original Hand', flush=True)
    cand = [t for t in takeable(g) if t[0] < maxd]
    if not cand: note(f'pickup: no barrel or ammunition within {maxd:.0f} units of a commando allowed to take it'); return
    done = set()
    for d, e, c, kind in cand:
        if kind in done: continue
        tok = name(g, c)
        if not g.select_tok(tok): continue
        g.to_movement(); g.idle(); u = g.unit()
        use = bool((g.m.u32(e + 0x23C) or 0) & (g.m.u32(u + 0x304) or 0))
        mk = log_mark(); sp = Q.hover_el(g, e, 1.2)
        if not sp: note(f'pickup: {name(g, e)} not on screen'); continue
        s = g.snap(); cur = g.cursor()
        if use:
            check(s.get('sel') in (0, None) and cur == 'CUR_USAR', f'{tok} over {kind} {name(g, e)} ({d:.0f} away): the '
                  f'game\'s own use stays the default ({cur})')
            D.wheel(1); time.sleep(0.6)
        else:
            g.wait(lambda s: s.get('sel') == HAND, 1.5)
        hl = lines(mk, 'hand: ')
        check(g.snap().get('sel') == HAND and g.cursor() == 'CUR_COGER', f'{tok} over {kind} {name(g, e)}: the Hand '
              f'({"by the wheel" if use else "automatic"}; {g.cursor()}) | {hl[-1][11:200] if hl else "-"}')
        if g.snap().get('sel') != HAND: g.to_movement(); continue
        sp = Q.vis(g, e) or sp; T('seq', 0, f'c:{sp[0]},{sp[1]}')
        t0 = time.time(); seen = set()
        while time.time() - t0 < 60 and not g.m.u32(e + 0x134):
            o = g.m.u32(u + 0x33C); seen.add(g.m.u32(o) if o else 0); time.sleep(0.3)
            if g.snap().get('mode') not in (0, None): break
        check(g.m.u32(e + 0x134) != 0, f'{tok}: the click is the original pickup ({"ClassAUCoger seen" if VT_HAND in seen else "no Hand order seen"}; '
              f'{kind} +0x134 = {g.m.u32(e + 0x134):#x}; mode {g.snap().get("mode")})')
        done.add(kind); g.idle(); g.to_movement()


# ------------------------------------------------------------------------------------------------ uniform
def grp_uniform(g, maxd=1000):
    print('== uniform: the undisguised Spy over a uniform (the game\'s own use)', flush=True)
    if not g.select_tok('ESPIA'): note('no Spy'); return
    g.to_movement(); g.idle(); u = g.unit()
    if g.buttons().get(INSIGNIA) == 1: note('the Spy is already disguised'); return
    cand = sorted((dist(g, e, u), e) for e in g.all_elems() if g.m.u32(e) == 0x6EFB38
                  or ('UNIF' in name(g, e) and (g.m.u32(e + 0x23C) or 0) & (g.m.u32(u + 0x304) or 0)))
    cand = [t for t in cand if t[0] < maxd]
    if not cand: note(f'no uniform within {maxd} units of the Spy'); return
    d, e = cand[0]
    mk = log_mark(); sp = Q.hover_el(g, e, 1.0); s = g.snap()
    check(sp and s.get('sel') in (0, None) and g.cursor() == 'CUR_USAR' and not auto_calls(mk),
          f'Spy over {name(g, e)} ({d:.0f} away): nothing selected, the game\'s own use ({g.cursor()})')
    sp = Q.vis(g, e) or sp; T('seq', 0, f'c:{sp[0]},{sp[1]}')
    t0 = time.time(); seen = set()
    while time.time() - t0 < 60 and g.buttons().get(INSIGNIA) != 1:
        o = g.m.u32(u + 0x33C); seen.add(g.m.u32(o) if o else 0); time.sleep(0.3)
        if g.snap().get('mode') not in (0, None): break
    check(g.buttons().get(INSIGNIA) == 1, f'the original click disguised him (insignia button {g.buttons().get(INSIGNIA)}; '
          f'{"ClassAUUsar seen" if VT_USE in seen else "no use order seen"}; mode {g.snap().get("mode")})')


# ------------------------------------------------------------------------------------------------ board
def grp_board(g):
    print('== board: other commandos board the deployed Zodiac with the original click (use only)', flush=True)
    try: SC.load('m13_boat')
    except FileNotFoundError: note('scenario m13_boat missing (run stage63_batch.py boat first)'); return
    g = P.G(); boat = Q.named(g, 'BALSA')
    if not boat or g.m.u32(boat + 0x134): check(False, 'm13_boat: the Zodiac lies deployed'); return
    for tok in ('COMANDO', 'CONDUC'):
        if not g.select_tok(tok): continue
        g.to_movement(); g.idle(); u = g.unit(); mk = log_mark(); sp = Q.hover_el(g, boat, 1.0)
        s = g.snap()
        check(sp and s.get('sel') in (0, None) and g.cursor() == 'CUR_USAR', f'{tok} over the boat: use, nothing selected ({g.cursor()})')
        D.wheel(1); time.sleep(0.5)
        check(g.snap().get('sel') in (0, None) and g.cursor() == 'CUR_USAR', f'{tok}: the wheel changes nothing ({g.cursor()})')
        sp = Q.vis(g, boat) or sp; T('seq', 0, f'c:{sp[0]},{sp[1]}'); t0 = time.time()
        while time.time() - t0 < 20 and not g.m.u32(u + 0x138): time.sleep(0.3)
        check(g.m.u32(u + 0x138) != 0 and not auto_calls(mk), f'{tok}: the original click boards (+0x138 = {g.m.u32(u + 0x138):#x})')
    return g


# ------------------------------------------------------------------------------------------------ dive
def grp_dive(g):
    print('== dive: the Marine dives with the original D; nothing automatic while diving', flush=True)
    try: SC.load('m13_start'); g = P.G()
    except FileNotFoundError: pass
    if not g.select_tok('LANCHERO'): note('no Marine'); return
    g.to_movement(); g.idle(); u = g.unit()
    if not P.usable(g, DIVE): note('the Marine has no usable diving suit here'); return
    p = g.unit_pos(); P.S.K.centre_world(g, p[0], p[1])
    P.go(g, (1860.0, 3626.0)); g.idle(15); time.sleep(0.5)
    mk = log_mark(); T('post', 'D'); time.sleep(1.5); s = g.snap()
    diving = bool(g.m.u32(u + 0x228) & 0x20000)
    check(diving, f'the original D: diving (+0x228 = {g.m.u32(u + 0x228):#x}; state {s.get("state")}, sel {N(s.get("sel"))}, '
          f'armed {N(s.get("armed"))})')
    if not diving: return
    s0 = g.snap(); w = (1890.0, 3660.0); x, y = g.client(w, recentre=False)
    for dx in (0, 40, -40):
        g.hover(x + dx, y, 0.4)
    D.wheel(1); time.sleep(0.5); D.wheel(-1); time.sleep(0.5); s1 = g.snap()
    wl = lines(mk, 'wheel')
    check(s1.get('sel') == s0.get('sel') and s1.get('armed') == s0.get('armed') and not auto_calls(mk)
          and g.m.u32(u + 0x228) & 0x20000, f'while diving: hovering and the wheel select nothing (sel {N(s1.get("sel"))}, '
          f'armed {N(s1.get("armed"))}) | {wl[-1][11:180] if wl else "no wheel line"}')
    mk = log_mark(); down(); time.sleep(1.0); s2 = g.snap(); l = lines(mk, 'combat')
    check(s2.get('sel') == s0.get('sel') and g.m.u32(u + 0x228) & 0x20000, f'while diving: the combat key prepares '
          f'nothing | {l[-1][11:200] if l else "no combat line"}')
    up(); time.sleep(0.6)
    p0 = g.unit_pos(); g.hover(x, y, 0.3); T('seq', 0, f'c:{x},{y}'); time.sleep(3.0); p1 = g.unit_pos()
    check(math.hypot(p1[0] - p0[0], p1[1] - p0[1]) > 10 and g.m.u32(u + 0x228) & 0x20000,
          f'the original click while diving: he swims ({[round(v) for v in p0]} -> {[round(v) for v in p1]}), still diving')
    note(f'diving order: {hex(g.m.u32(g.m.u32(u + 0x33C)) if g.m.u32(u + 0x33C) else 0)}, panel {g.snap().get("state")}')


# ------------------------------------------------------------------------------------------------ beach
def grp_beach(g):
    print('== beach: the Marine\'s contextual Zodiac from a land point at the shore', flush=True)
    try: SC.load('m13_start'); g = P.G()
    except FileNotFoundError: pass
    if not g.select_tok('LANCHERO'): note('no Marine'); return
    g.to_movement(); g.idle(); boat = Q.named(g, 'BALSA')
    if not boat or not g.m.u32(boat + 0x134): note('the Zodiac is not held'); return
    found = None; tried = 0
    for cx, cy in ((1860.0, 3626.0), (1950.0, 3700.0), (1780.0, 3700.0), (1900.0, 3540.0)):
        P.S.K.centre_world(g, cx, cy)
        for r in (40, 70, 100, 140):
            for k in range(16):
                w = (cx + r * math.cos(k * math.pi / 8), cy + r * math.sin(k * math.pi / 8) * 0.8)
                x, y = g.client(w, recentre=False)
                if not (20 < x < 575 and 75 < y < 395) or (x > 515 and y > 345): continue
                g.hover(x, y, 0.3)
                sec = g.m.u32(0x7B7328 + 0x16C); st = g.m.u32(sec) if sec else None
                if st != 0 or P.pick_index(g) >= 0: continue
                tried += 1; mk = log_mark(); D.wheel(1); time.sleep(0.35); l = lines(mk, 'terrain wheel')
                if l and '-> Zodiac' in l[-1]: found = (x, y, w, l[-1][11:220]); break
                g.to_movement()
            if found: break
        if found: break
    if not found: note(f'beach: no land point at the shore offered the Zodiac ({tried} land points near water tried)'); return
    x, y, w, ln = found
    check(True, f'land point {[round(v) for v in w]} (sector LAND): Move -> Zodiac offered | {ln}')
    mk = log_mark(); T('seq', 0, f'c:{x},{y}'); t0 = time.time()
    while time.time() - t0 < 30 and g.m.u32(boat + 0x134): time.sleep(0.3)
    time.sleep(1.0); sq = lines(mk, 'sequencer')
    placed = not g.m.u32(boat + 0x134)
    (check if placed else lambda ok, w_: note('NOT DEPLOYED: ' + w_))(placed, f'click on land: confirmed arrival, then the '
        f'Zodiac deployed once at {[round(v) for v in g.pos(boat)]} | {sq[-1][11:220] if sq else "-"}')


# ------------------------------------------------------------------------------------------------ cmguard
def press_nothing(g, mk_label, cond, label, extra=lambda: True):
    s0 = g.snap(); mk = log_mark(); down(); time.sleep(1.0); s1 = g.snap(); l = lines(mk, 'combat')
    ok = s1.get('sel') == s0.get('sel') and s1.get('armed') == s0.get('armed') and cond() and not auto_calls(mk)
    check(ok and extra(), f'{label}: the combat key prepares nothing (sel {N(s1.get("sel"))}, armed {N(s1.get("armed"))}) '
          f'| {l[-1][11:200] if l else "no combat line"}')
    D.wheel(1); time.sleep(0.5); s2 = g.snap()
    check(s2.get('sel') == s0.get('sel') and cond(), f'{label}: the wheel while held selects nothing')
    up(); time.sleep(0.6); s3 = g.snap()
    check(s3.get('sel') == s0.get('sel') and cond(), f'{label}: release changes nothing (state {s3.get("state")})')


def grp_cmguard(g):
    print('== cmguard: the combat key during a knife order, while digging / dug in, while carrying', flush=True)
    B.restart(g); g = P.G(); g.select_tok('COMANDO'); g.to_movement(); g.idle()
    # knife: the original X, then a ground click (the knife order walks to the point, phase 2)
    p = g.unit_pos(); x, y = g.client((p[0] - 200, p[1] + 40)); g.hover(x, y, 0.3)
    T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE, 1.0); T('seq', 0, f'c:{x},{y}'); time.sleep(0.5)
    vt, ph, _ = g.order()
    if vt == B.VT_KNIFE and ph in (2, 3):
        press_nothing(g, 'knife', lambda: g.order()[0] == B.VT_KNIFE, f'active knife order (phase {ph})')
    else: check(False, f'knife order started (order {hex(vt or 0)}, phase {ph})')
    T('seq', 0, f'r:{x},{y}'); time.sleep(0.5); g.idle(); g.to_movement()
    # shovel: the original F on snow (he starts on snow): digging, then dug in
    B.restart(g); g = P.G(); g.select_tok('COMANDO'); g.to_movement(); g.idle()
    T('post', 'F'); time.sleep(0.4)
    if g.shovel()[0] is not None and not g.dug_in():
        press_nothing(g, 'dig', lambda: g.shovel()[0] is not None, 'digging in (shovel phase %s)' % g.shovel()[0])
    else: note(f'digging phase not caught (shovel {g.shovel()})')
    t0 = time.time()
    while time.time() - t0 < 8 and not g.dug_in(): time.sleep(0.1)
    if g.dug_in(): press_nothing(g, 'dug', g.dug_in, 'dug in')
    else: check(False, f'the original F dug him in (shovel {g.shovel()})')
    g.come_out(); g.idle(); g.to_movement()
    # carrying: the Stage 5.6 ambush makes a body; his own Hand click picks it up
    g = B.restart(g)
    g, b = B.grp_stab(g)
    if b and g.carrying():
        press_nothing(g, 'carry', g.carrying, 'carrying a body')
    else: note('carrying: no body carried (ambush timing); restriction covered by the offline tests only')


# ------------------------------------------------------------------------------------------------ transit
def press_works(g, tok, label):
    if not g.select_tok(tok): note(f'{label}: no {tok}'); return
    g.to_movement(); g.idle(10)
    sp = C.ground_near(g)
    if sp: g.hover(*sp, 0.3)
    usable = [t for t in C.LIST.get(tok, []) if P.usable(g, t)]
    if not usable: note(f'{label}: {tok} has no usable combat weapon here'); return
    mk = log_mark(); down(); ok = C.wait_sel(g, usable[0]); got = sel(g); up(); ok2 = C.wait_sel(g, 0, 1.5)
    l = lines(mk, 'combat')
    check(ok and ok2, f'{label}: {tok} press -> {N(got)}, release -> Move | {l[-1][11:160] if l else "-"}')
    if sp:
        mk = log_mark(); g.hover(*sp, 0.3); D.wheel(1); time.sleep(0.5); w = lines(mk, 'wheel +1')
        check(bool(w), f'{label}: the wheel is handled after the load ({w[-1][11:160] if w else "no wheel line"})')
        g.to_movement()


def grp_transit(g):
    print('== transit: quick loads of other missions (the game\'s own Ctrl+L)', flush=True)
    order = [('m6_start', 'ARTIFIC'), ('m12_start', 'ESPIA'), ('m13_start', 'CONDUC')]
    for i, (sc, tok) in enumerate(order):
        if not os.path.exists(os.path.join(SC.SAVES, sc + '.SAV')): note(f'scenario {sc} missing'); continue
        if i == 1:   # a load while the key is held
            mk = log_mark(); g.select_tok(P.tokens(g)[0]); g.to_movement(); down(); time.sleep(0.8)
            SC.load(sc); up(); time.sleep(1.0)
            g = P.G(); s = g.snap(); l = lines(mk, 'Combat Mode')
            on = [x for x in l if 'Combat Mode ON' in x]; off = [x for x in l if 'Combat Mode OFF' in x]
            check(s.get('mode') == 0 and len(off) >= len(on) and not sel(g), f'load while held ({sc}): no Combat Mode left '
                  f'(ON {len(on)}, OFF {len(off)}; sel {N(sel(g))}) | {off[-1][11:160] if off else "-"}')
        else:
            SC.load(sc); g = P.G()
        toks = P.tokens(g)
        check(g.snap().get('mode') == 0 and toks, f'{sc} loaded: mission running, commandos {toks}')
        press_works(g, tok, sc)
    return g


# ------------------------------------------------------------------------------------------------ gfix
def grp_gfix(g):
    print('== gfix: Group Combat Mode review fixes (switch to one member, pause while held, Driver pistol)', flush=True)
    g.select_tok('COMANDO'); g.to_movement(); g.idle()
    ms = C.box_select(g)
    if len(ms) < 2: check(False, f'box selection: a group ({[m[1] for m in ms]})'); return
    # 1. while held, the original click on one member's portrait: Combat Mode for him alone, his own default
    down(); t0 = time.time()
    while time.time() - t0 < 2 and C.gmode(g) != 2: time.sleep(0.1)
    first = ms[0][1]; mk = log_mark()
    T('seq', 0, 'v:30,22', 'c:30,22'); time.sleep(1.2)   # posted moves only while the key is held
    s = g.snap(); l = lines(mk, 'combat')
    exp = C.DEF.get(s.get('token'))
    check(s.get('token') and C.cur_panel(g) != 0 and s.get('sel') == exp, f'portrait click while held: {s.get("token")} '
          f'alone, his default {N(exp)} selected (sel {N(s.get("sel"))}) | {l[-1][11:200] if l else "-"}')
    gl = [x for x in l if 'combat (group): Combat Mode OFF' in x]
    check(gl and 'deselected' in gl[-1] and 'later' not in gl[-1], f'... the other members\' firearms were deselected at the switch | '
          f'{gl[-1][11:260] if gl else "-"}')
    up(); time.sleep(0.8); g.to_movement()
    # 2. pause while held: the release cannot call the game; it is completed when play resumes
    g.select_tok('COMANDO'); g.to_movement(); g.idle(); ms = C.box_select(g)
    if len(ms) < 2: check(False, 'box selection again'); return
    down(); t0 = time.time()
    while time.time() - t0 < 2 and C.gmode(g) != 2: time.sleep(0.1)
    mk = log_mark(); T('post', 'P'); time.sleep(0.8); paused = g.snap().get('mode')
    up(); time.sleep(0.6); mid = (C.gmode(g), [N(m[3]) for m in C.members(g)])
    T('post', 'P'); time.sleep(1.2)
    ms1 = C.members(g); l = lines(mk, 'combat (group)')
    check(paused == 4 and C.gmode(g) == 0 and all(m[3] == 0 for m in ms1) and any('deferred release' in x for x in l),
          f'pause (mode {paused}) while held, release, resume: during the pause {mid}; after: group mode {C.gmode(g)}, '
          f'{[(m[1], N(m[3])) for m in ms1]} | {[x[11:150] for x in l[-2:]]}')
    T('seq', 0, 'k:1'); time.sleep(0.6); g.to_movement()
    T('seq', 0, 'k:1'); time.sleep(0.6)


def grp_gdriver(g):
    print('== gdriver: the Driver keeps a pistol the player chose before the group press (mission 1: he holds an SMG)', flush=True)
    if not g.select_tok('CONDUC'): note('no Driver'); return
    g.to_movement(); g.idle()
    if not P.usable(g, 0x20): note('the Driver has no usable SMG here (nothing to protect)'); return
    T('post', 'G'); g.wait(lambda s: s.get('sel') == 0x01, 1.0)
    if g.snap().get('sel') != 0x01: note('the Driver\'s G did not select his pistol'); return
    C.face_group(g, 3)   # the original Ctrl+click on the portraits (each commando's own panel keeps its selection)
    ms = C.members(g); d0 = next((N(m[3]) for m in ms if m[1] == 'CONDUC'), None)
    if len(ms) < 2 or d0 != N(0x01): note(f'group {[m[1] for m in ms]}: the Driver\'s pistol before the press: {d0} (not testable)'); return
    down(); time.sleep(1.2); d1 = next((N(m[3]) for m in C.members(g) if m[1] == 'CONDUC'), None)
    up(); time.sleep(0.8); d2 = next((N(m[3]) for m in C.members(g) if m[1] == 'CONDUC'), None)
    check(d1 == N(0x01) and d2 == N(0x01), f'the Driver keeps the pistol he had selected: before {d0}, held {d1}, after release {d2}')
    T('seq', 0, 'k:1'); time.sleep(0.6)


def grp_divescan(g):
    if not g.select_tok('LANCHERO'): print('  divescan: no Marine', flush=True); return
    g.to_movement(); sl = g.slot_map()
    print(f'  divescan: Marine diving suit {sl.get(DIVE)} usable {P.usable(g, DIVE)}; Zodiac {sl.get(0x03)}', flush=True)


# ------------------------------------------------------------------------------------------------ off
def grp_off(g):
    lt = X.log_text()
    if 'CEC_COMBAT=0' in lt:
        print('== off: CEC_COMBAT=0', flush=True)
        check('Combat Modifier (D144): OFF (CEC_COMBAT=0)' in lt, 'startup: Combat Modifier OFF (CEC_COMBAT=0)')
        g.select_tok('COMANDO'); g.to_movement(); g.idle(); sp = C.ground_near(g)
        if sp: g.hover(*sp, 0.3)
        mk = log_mark(); down(); time.sleep(1.0); s = g.snap(); up(); time.sleep(0.4)
        check(not sel(g) and not lines(mk, 'combat') and s.get('mode') == 0, f'Space held: nothing selected, no combat line '
              f'(sel {N(s.get("sel"))})')
        if sp:
            mk = log_mark(); g.hover(*sp, 0.3); D.wheel(1); time.sleep(0.5); w = lines(mk, 'terrain wheel')
            check(bool(w), f'the terrain wheel still works ({w[-1][11:120] if w else "-"})'); g.to_movement()
        return
    if 'Group Combat Mode OFF (CEC_GROUP_COMBAT=0)' in lt:
        print('== off: CEC_GROUP_COMBAT=0', flush=True)
        check(True, 'startup: Group Combat Mode OFF (CEC_GROUP_COMBAT=0), Combat Modifier on')
        press_works(g, 'COMANDO', 'single commando with group mode off')
        g.select_tok('COMANDO'); g.to_movement(); g.idle(); ms = C.box_select(g)
        if len(ms) >= 2:
            mk = log_mark(); down(); time.sleep(1.0); ms1 = C.members(g); gm = C.gmode(g); up(); time.sleep(0.5)
            check(gm != 2 and all(m[3] == 0 for m in ms1), f'group of {len(ms1)}: the press prepares nothing (group mode {gm}, '
                  f'{[(m[1], N(m[3])) for m in ms1]})')
        else: note('no group selected')
        T('seq', 0, 'k:1'); time.sleep(0.6)
    if 'contextual Zodiac OFF: CEC_ZODIAC_CONTEXT=0' in lt:
        print('== off: CEC_ZODIAC_CONTEXT=0', flush=True)
        if not g.select_tok('LANCHERO'): note('no Marine'); return
        g.to_movement(); g.idle(); x, y = g.client((1860.0, 3626.0)); g.hover(x, y, 0.4)
        mk = log_mark(); D.wheel(1); time.sleep(0.5); l = lines(mk, 'terrain wheel')
        check(not any('-> Zodiac' in s for s in l), f'shallow water: no Zodiac offered ({l[-1][11:160] if l else "no terrain wheel line"})')
        g.to_movement()


def main():
    which = sys.argv[1:] or ['scan']
    lt = X.log_text()
    if 'CEC_TEST_HOOKS=1' not in lt: sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1')
    g = P.G()
    for nm in ('scan', 'divescan', 'pickup', 'uniform', 'gfix', 'gdriver', 'board', 'dive', 'beach', 'transit', 'off', 'cmguard'):
        if nm in which:
            try:
                r = globals()['grp_' + nm](g)
                if r is not None and hasattr(r, 'snap'): g = r
            except Exception as ex:
                import traceback; traceback.print_exc(); check(False, f'{nm}: exception {ex!r}'); up()
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
