#!/usr/bin/env python3
"""Stage 6.2 in-game tests (test game only, private display :73; never the user's desktop). Session as for 6.1:
  CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1 ingame_session.py --stay --mission N
Groups (parameterised over whoever is in the running mission; targets chosen at runtime):
  deploy    the Sapper's ground items (trap, time bomb, remote bomb): pending cursor found on screen with the
            corrected art (composite from cec_artpreview), original Move, put down once after the confirmed arrival;
            arrivals accepted by the game's own completion radius are reported (D132)
  pickup    the placed trap / bombs: another commando gets no Hand; the Sapper gets the Hand automatically (CUR_COGER),
            the wheel keeps it (single action), the click is the original pickup (the knapsack count comes back)
  zodiac    the Marine deploys the Zodiac with the original T, then hovers it: Hand; the click folds it (original)
  friend    over a friendly commando: hovering never selects first aid; the wheel offers first aid only for a wounded
            patient and a usable kit, else it does nothing (no weapon cycling over a friend)
  grenade   the Sapper over open ground: Move stays the default; the wheel reaches the grenade (a real selection, the
            game's own grenade cursor) and returns to Move; nothing is thrown
  weapons   the 6.1 weapons group with the 6.2 lists (the Spy's insignia when its button is enabled)
Names are analyst-assigned."""
import math, os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage51_move as M  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage56_body as B  # noqa: E402
import stage61_batch as S  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since  # noqa: E402

VT_ALLY = 0x6F18EC
HAND, AID, GRENADE, ZODIAC = 0x0F, 0x45, 0x06, 0x03
S.LISTS['ESPIA'] = ((0x23, 0x01, 0x24), 0x23)
S.NAMES.update({0x24: 'INSIGNIA', 0x45: 'BOTIQUIN', 0x0F: 'MANO', 0x03: 'BALSA'})
OBJ = {0x40: 'trap', 0x01: 'bomb', 0x02: 'Zodiac'}
notes = S.notes
note, lines = S.note, S.lines


class G(S.G):
    def buttons(self):
        """knapsack buttons of the current panel: item -> enabled (InterfaceCtl(engine+0x1428)+0x320: +0x7C, +0x11C)"""
        eng = self.m.u32(0x7812B8); ic = self.m.u32(eng + 0x1428); ctl = self.m.u32(ic + 0x320) if ic else 0
        if not ctl: return {}
        n = self.m.u32(ctl + 0x11C) or 0; out = {}
        for i in range(min(n, 48)):
            b = self.m.u32(ctl + 0x7C + 4 * i)  # inline array of button pointers (cec_int_buttons)
            if b and self.m.u32(b + 0x2C) is not None: out[self.m.u32(b + 0x2C) & 0xFFFF] = int(self.m.u32(b + 0x3C) != 0)
        return out

    def all_elems(self):
        em = self.m.u32(X.ELEMS_PTR); n, arr = self.m.u32(em + 0x1DC), self.m.u32(em + 0x1E0)
        return [e for e in (self.m.u32(arr + 4 * i) for i in range(min(n, 1500))) if e and e != 0xFFFFFFFF]

    def objects(self, bits, near=200):
        """free placed objects with Hand bits `bits` (+0x238) near the commando, nearest first"""
        p = self.unit_pos(); out = []
        for e in self.all_elems():
            if self.m.u32(e + 0x238) != bits or self.m.u32(e + 0x134) or self.m.u32(e + 0x138): continue
            q = self.pos(e); d = math.hypot(q[0] - p[0], q[1] - p[1])
            if d < near: out.append((d, e))
        return [e for d, e in sorted(out)]

    def select_tok(self, tok):
        for k in range(1, 7):
            if self.select(k) == tok: return k
        return None


def pick_index(g):
    import struct
    return struct.unpack('<i', g.m.read(X.MOUSE_OBJ + 0x130, 4))[0]


def find_ground(g, want_item):
    """open ground near the commando (the game's unfiltered pick +0x130 empty) where the wheel reaches want_item;
    returns (x, y, w, mark) with want_item pending, or None. Resets to Move after every miss."""
    p = g.unit_pos(); tried = 0
    S.K.centre_world(g, p[0], p[1])   # once; near the map edge the camera cannot centre every point
    for r in (70, 100, 130, 160):
        for k in range(12):
            a = k * math.pi / 6; w = (p[0] + r * math.cos(a), p[1] + r * math.sin(a) * 0.8)
            x, y = g.client(w, recentre=False)
            if not (20 < x < 490 and 75 < y < 395): continue
            g.hover(x, y, 0.35)
            if pick_index(g) >= 0: continue
            tried += 1
            for _ in range(5):
                mk = log_mark(); D.wheel(1); time.sleep(0.3); l = lines(mk, 'terrain wheel')
                if l and f'-> {S.NAMES[want_item]} (' in l[-1]: return x, y, w, mk
                if not l or 'Move only' in l[-1] or '-> Move' in l[-1]: break
            g.to_movement(); time.sleep(0.2)
            if tried >= 8: break
    note(f'no open ground found for {S.NAMES[want_item]} ({tried} candidate points with an empty pick)')
    return None


def usable(g, t):
    sl, bt = g.slot_map(), g.buttons()
    return bool(sl.get(t, (0,))[0]) and bt.get(t, 1) == 1


def grp_weapons(g):
    # the 6.1 group expects every list item available by slot +0x2C; the 6.2 Spy list adds the insignia, whose button
    # is enabled only while he wears the uniform: drop it from the expectation when its button is disabled
    orig = S.G.slot_map
    def slot_map(self):
        sl = orig(self)
        if 0x24 in sl and self.buttons().get(0x24, 1) != 1: sl[0x24] = (0, sl[0x24][1])
        return sl
    G.slot_map = slot_map
    try:
        S.grp_weapons(g)
    finally:
        G.slot_map = orig


def grp_deploy(g):
    print('== deploy: the Sapper\'s ground items (corrected art on screen, move-and-deploy)', flush=True)
    if not g.select_tok('ARTIFIC'): note('no Sapper in this mission'); return []
    g.to_movement(); g.idle()
    sl0 = g.slot_map()
    held = [t for t in S.DEPLOY if usable(g, t) and sl0[t][1] == b'SUELTA']
    note(f'Sapper: {[(S.NAMES[t], sl0.get(t), g.buttons().get(t)) for t in S.DEPLOY]}; usable: {[S.NAMES[t] for t in held]}')
    placed = []
    for item in held:
        g.to_movement(); g.idle()
        r = find_ground(g, item)
        if not r: check(False, f'{S.NAMES[item]}: offered over open ground'); continue
        x, y, w, mk = r
        comp = D.composite(f'0x{item:02x}')
        time.sleep(0.4); raw = D.grab()
        if comp and raw:
            rr, ox, oy = D.locate(raw, comp, x, y)
            full = D.match(raw, comp, ox, oy); icon = D.match(raw, comp, ox, oy, comp['icon'])
            check(full > 0.9 and icon > 0.9, f'{S.NAMES[item]}: the corrected cursor is on screen at the pointer ({full:.0%} of '
                  f'its opaque pixels, {icon:.0%} of the item art)')
            D.crop_save(raw, ox, oy, f'cursor62_{item:02x}')
        else:
            check(False, f'{S.NAMES[item]}: composite and screen capture available')
        sl = g.slot_map(); p0 = g.unit_pos()
        mk = log_mark(); T('seq', 0, f'W:{x},{y}', f'c:{x},{y}')
        M.wait_line(mk, lambda l: 'sequencer: ended in state' in l, 40); time.sleep(1.0)
        e = lines(mk, 'sequencer: ended in state'); conf = lines(mk, 'CONFIRMED')
        call = lines(mk, f'OnCommand(5, 0x{item:02x}) called once')
        if conf and 'D132' in conf[-1]: note(f'{S.NAMES[item]}: arrival accepted by the game\'s own radius: {conf[-1][11:260]}')
        arr = [l for l in lines(mk, '] move #') if 'arrived at step' in l]
        if arr: note(f'{S.NAMES[item]}: {arr[-1][11:330]}')
        ok = len(call) == 1 and e and ' placed (put-down' in e[-1]
        check(ok, f'{S.NAMES[item]}: original Move, confirmed arrival, put down once | {e[-1][11:220] if e else "no end line"}')
        p1 = g.unit_pos()
        check(math.hypot(p1[0] - p0[0], p1[1] - p0[1]) > 30, f'{S.NAMES[item]}: the commando walked there first')
        if ok: placed.append(item)
        note(f'{S.NAMES[item]}: knapsack before {sl.get(item)} after {g.slot_map().get(item)}')
        g.idle(); g.to_movement()
    return placed


def hover_obj(g, e, wait=1.0):
    q = g.pos(e); x, y = g.client(q, recentre=False)
    if not (20 < x < 490 and 75 < y < 395): S.K.centre_world(g, q[0], q[1]); x, y = g.client(q, recentre=False)
    g.hover(x, y, 0.3)
    s, ms = g.wait(lambda s: s.get('sel') == HAND, wait)
    return x, y, ms


def grp_pickup(g, placed):
    print('== pickup: the original Hand on placed traps and bombs', flush=True)
    if not placed: note('nothing placed: pickup group skipped'); return
    kinds = sorted({0x40 if t == 0x05 else 0x01 for t in placed}, reverse=True)
    for bits in kinds:
        if not g.select_tok('ARTIFIC'): return
        g.to_movement(); g.idle()
        objs = g.objects(bits)
        if not objs: check(False, f'a placed {OBJ[bits]} near the Sapper'); continue
        e = objs[0]
        note(f'{OBJ[bits]} element {e:08x}: +0x238={g.m.u32(e + 0x238):#x} +0x38={g.m.u32(e + 0x38):#x} '
             f'+0x228={g.m.u32(e + 0x228):#x} +0x134={g.m.u32(e + 0x134):#x}')
        # another commando: no Hand (the game's own bits: his +0x308 does not match)
        other = next((t for t in ('COMANDO', 'LANCHERO', 'CONDUC', 'FRANCOT', 'ESPIA') if g.select_tok(t)), None)
        if other:
            g.to_movement(); mk = log_mark(); x, y, ms = hover_obj(g, e, 1.0)
            check(ms is None, f'{OBJ[bits]}: {other} gets no Hand (sel {g.snap().get("sel")})')
            l = lines(mk, 'hand: ')
            if l: note(f'{other}: {l[-1][11:220]}')
            g.hover(x + 60, y + 60, 0.3); g.to_movement()
        g.select_tok('ARTIFIC'); g.to_movement(); g.idle()
        mk = log_mark(); x, y, ms = hover_obj(g, e, 1.5)
        l = lines(mk, 'hand: ')
        check(ms is not None and g.cursor() == 'CUR_COGER', f'{OBJ[bits]}: Sapper -> Hand ({ms} ms, cursor {g.cursor()}) | '
              f'{l[-1][11:220] if l else "no hand line"}')
        if ms is None: continue
        mk = log_mark(); D.wheel(1); time.sleep(0.5)
        check(g.snap().get('sel') == HAND and lines(mk, 'the only action here is HAND'),
              f'{OBJ[bits]}: the wheel keeps the Hand (single action, no weapon cycling)')
        sl = g.slot_map(); item = 0x05 if bits == 0x40 else next((t for t in (0x49, 0x04) if t in placed), 0x49)
        T('seq', 0, f'W:{x},{y}', f'c:{x},{y}')
        t0 = time.time(); got = False
        while time.time() - t0 < 20:
            time.sleep(0.5)
            if g.slot_map().get(item, (0,))[0] > sl.get(item, (0,))[0] or g.m.u32(e + 0x134): got = True; break
        check(got, f'{OBJ[bits]}: the click is the original pickup (knapsack {sl.get(item)} -> {g.slot_map().get(item)})')
        g.idle(); g.to_movement()


def grp_zodiac(g):
    print('== zodiac: the original T deploys it; the Hand folds it', flush=True)
    if not g.select_tok('LANCHERO'): note('no Marine in this mission'); return
    g.to_movement(); g.idle()
    if not usable(g, ZODIAC): note(f'Marine: Zodiac not usable here ({g.slot_map().get(ZODIAC)})'); return
    sl = g.slot_map()
    T('post', 'T'); time.sleep(6.0); g.idle()
    objs = g.objects(0x02, near=150)
    if not objs:
        note(f'the original T did not deploy the Zodiac at the start position (knapsack {sl.get(ZODIAC)} -> '
             f'{g.slot_map().get(ZODIAC)}); fold check skipped'); g.to_movement(); return
    e = objs[0]
    note(f'Zodiac element {e:08x}: +0x238={g.m.u32(e + 0x238):#x} +0x23C={g.m.u32(e + 0x23C):#x} +0x24={g.m.u32(e + 0x24):#x}')
    g.to_movement(); mk = log_mark(); x, y, ms = hover_obj(g, e, 1.5)
    l = lines(mk, 'hand: ')
    check(ms is not None and g.cursor() == 'CUR_COGER', f'Zodiac: Marine -> Hand ({ms} ms, cursor {g.cursor()}) | '
          f'{l[-1][11:200] if l else "no hand line"}')
    if ms is None: return
    T('seq', 0, f'W:{x},{y}', f'c:{x},{y}')
    t0 = time.time(); got = False
    while time.time() - t0 < 20:
        time.sleep(0.5)
        if g.m.u32(e + 0x134) or usable(g, ZODIAC): got = True; break
    check(got, f'Zodiac: the click is the original fold (knapsack {g.slot_map().get(ZODIAC)})')
    g.idle(); g.to_movement()


def grp_friend(g):
    print('== friend: first aid only by the wheel, only for a wounded patient', flush=True)
    toks = []
    for k in range(1, 7):
        t = g.select(k)
        if t and t not in toks: toks.append(t)
    for tok in toks:
        g.select_tok(tok); g.to_movement(); g.idle()
        me = g.unit(); p = g.unit_pos()
        pats = sorted((math.hypot(g.pos(e)[0] - p[0], g.pos(e)[1] - p[1]), e) for e in g.all_elems()
                      if g.m.u32(e) == VT_ALLY and e != me and not g.m.u32(e + 0x138) and not g.m.u32(e + 0x228) & 0x1000)
        if not pats: note(f'{tok}: no other commando'); continue
        e = pats[0][1]; hp, mx = g.m.u32(e + 0x1F0), g.m.u32(e + 0x1F4)
        sp = g.on_screen(e)
        if not sp: q = g.pos(e); S.K.centre_world(g, q[0], q[1]); sp = g.on_screen(e)
        if not sp: note(f'{tok}: the nearest commando is not on screen'); continue
        g.hover(*sp, 0.8)
        s0 = g.snap()
        check(s0.get('sel') != AID, f'{tok}: hovering a friendly commando never selects first aid (sel {s0.get("sel")})')
        kit = usable(g, AID)
        mk = log_mark(); D.wheel(1); time.sleep(0.5); s1 = g.snap()
        l = lines(mk, 'wheel +1')
        if kit and 0 < hp < mx:
            check(s1.get('sel') == AID, f'{tok}: wounded patient ({hp}/{mx}) + kit: the wheel selects first aid')
            D.wheel(1); time.sleep(0.5)
            check(g.snap().get('sel') != AID, f'{tok}: the next step takes it away again')
        else:
            why = 'not wounded' if kit else 'no usable first aid kit'
            check(s1.get('sel') == s0.get('sel') and l and 'over a friendly commando' in l[-1] and why in l[-1],
                  f'{tok}: patient {hp}/{mx}, kit {kit}: the wheel does nothing ({why}) | {l[-1][11:200] if l else "no line"}')
        g.hover(sp[0] + 80, sp[1] + 60, 0.3); g.to_movement()


def grp_grenade(g):
    print('== grenade: Move stays the default; the wheel reaches the grenade over open ground', flush=True)
    if not g.select_tok('ARTIFIC'): note('no Sapper'); return
    g.to_movement(); g.idle()
    if not usable(g, GRENADE): note(f'grenade not usable here ({g.slot_map().get(GRENADE)})'); return
    sl = g.slot_map()
    p = g.unit_pos(); x, y = g.client((p[0] + 70, p[1] + 40)); g.hover(x, y, 0.8)
    check(g.snap().get('sel') in (0, None) and g.snap().get('state') == 2, 'hovering open ground: Move (nothing selected)')
    seq = []
    for _ in range(5):
        mk = log_mark(); D.wheel(1); time.sleep(0.5); s = g.snap()
        seq.append(S.NAMES.get(s.get('sel'), 'Move') if s.get('sel') else ('pending ' + (lines(mk, 'terrain wheel')[-1].split('-> ')[1].split(' ')[0] if lines(mk, 'terrain wheel') else '?')))
        if s.get('sel') == GRENADE:
            check(s.get('state') == 3 and not g.order()[0] and g.cursor() in ('CUR_GRANADA', 'CUR_NGRANADA'),
                  f'grenade selected over open ground: state 3, no order, the game\'s own cursor ({g.cursor()}) | cycle {seq}')
            break
    else:
        check(False, f'the wheel reaches the grenade over open ground ({seq})'); return
    mk = log_mark(); D.wheel(1); time.sleep(0.5); s = g.snap()
    check(not s.get('sel') and s.get('state') == 2, f'the next step: Grenade -> Move (sel {s.get("sel")}, state {s.get("state")})')
    mk = log_mark(); D.wheel(-1); time.sleep(0.5); s = g.snap()
    check(s.get('sel') == GRENADE, f'wheel down from Move: the grenade first (last in the cycle) (sel {s.get("sel")})')
    D.wheel(1); time.sleep(0.5)
    check(not g.snap().get('sel') and g.slot_map() == sl, 'back to Move; nothing thrown (knapsack unchanged)')
    g.to_movement()


def tokens(g):
    out = []
    for k in range(1, 7):
        t = g.select(k)
        if t and t not in out: out.append(t)
    return out


def grp_self(g):
    print('== self: over the selected commando himself the wheel does nothing (healthy) - never weapon cycling', flush=True)
    for tok in tokens(g):
        g.select_tok(tok); g.to_movement(); g.idle()
        me = g.unit(); sp = g.on_screen(me)
        if not sp: q = g.pos(me); S.K.centre_world(g, q[0], q[1]); sp = g.on_screen(me)
        if not sp: note(f'{tok}: not on screen'); continue
        g.hover(*sp, 0.6); s0 = g.snap()
        hp, mx = g.m.u32(me + 0x1F0), g.m.u32(me + 0x1F4)
        res = []
        for d in (1, 1, -1, -1, -1):
            mk = log_mark(); D.wheel(d); time.sleep(0.45); s = g.snap(); l = lines(mk, f'wheel {d:+d}')
            res.append((s.get('sel'), bool(l and 'the selected commando himself' in l[-1])))
        ok = all(sel == s0.get('sel') and logged for sel, logged in res)
        check(ok and not g.order()[0], f'{tok}: over himself ({hp}/{mx}) the wheel never selects anything '
              f'(sel stays {s0.get("sel")}; steps {res})')
        g.hover(sp[0] + 90, sp[1] + 50, 0.3); g.to_movement()


def go(g, w, kind='c'):
    x, y = g.client(w, recentre=False); g.hover(x, y, 0.15); T('seq', 0, f'{kind}:{x},{y}'); return x, y


def wound(g, unit, spot=(187, 228), back=(70, 252), secs=20):
    """normal gameplay (mission 6): the commando walks toward the soldier BAP2_INICIO (40 units per step) until he is
    shot once, then runs back to the group. Returns his health after the retreat, or None"""
    hp0 = g.m.u32(unit + 0x1F0)
    sold = next((e for e in g.all_elems() if (g.m.cstr(e + 0x14, 20) or '') == 'BAP2_INICIO'), None)
    def hit(t):
        t0 = time.time()
        while time.time() - t0 < t:
            if g.m.u32(unit + 0x1F0) < hp0: return True
            time.sleep(0.1)
        return False
    S.K.centre_world(g, spot[0], spot[1]); go(g, spot)
    got = hit(secs)
    while not got and sold:
        p, q = g.pos(unit), g.pos(sold); d = math.hypot(q[0] - p[0], q[1] - p[1])
        if d < 120: break
        w = (p[0] + 40 * (q[0] - p[0]) / d, p[1] + 40 * (q[1] - p[1]) / d)
        S.K.centre_world(g, w[0], w[1]); go(g, w); got = hit(5)
    if not got: return None
    p = g.pos(unit); note(f'shot once at {[round(v) for v in p]} (health {g.m.u32(unit + 0x1F0)})')
    # no camera centring here (slow at the map edge): the camera is on the last step, the way back is on screen
    x, y = g.client(back, recentre=False)
    if not (20 < x < 490 and 75 < y < 395):
        b2 = (p[0] + 0.6 * (back[0] - p[0]), p[1] + 0.6 * (back[1] - p[1])); x, y = g.client(b2, recentre=False)
    T('seq', 0, f'W:{x},{y}', f'd:{x},{y}')
    t0 = time.time()
    while time.time() - t0 < 25 and math.hypot(g.pos(unit)[0] - back[0], g.pos(unit)[1] - back[1]) > 25: time.sleep(0.3)
    return g.m.u32(unit + 0x1F0)  # no centring (slow at the map edge; the pursuer arrives within ~15 s)


def grp_aid(g, who):
    print(f'== aid ({who}): a commando wounded in normal play; the wheel selects first aid, the click heals', flush=True)
    if not g.select_tok('FRANCOT') or not usable(g, AID): note('mission 6 Sniper with a kit needed'); return
    medic = g.unit()
    pat_tok = 'COMANDO' if who == 'friend' else 'FRANCOT'
    g.select_tok(pat_tok); pat = g.unit(); g.to_movement()
    hp, mx = g.m.u32(pat + 0x1F0), g.m.u32(pat + 0x1F4)
    hp1 = hp if 0 < hp < mx else wound(g, pat)   # Stage 6.3: a loaded scenario (scenarios.py) may bring him wounded
    if hp1 is None or g.m.u32(pat + 0x228) & 0x1000: check(False, f'{pat_tok} wounded once through normal play'); return
    check(0 < hp1 < g.m.u32(pat + 0x1F4), f'{pat_tok} wounded through normal play (health {hp1}/{g.m.u32(pat + 0x1F4)})')
    g.select_tok('FRANCOT'); g.to_movement()
    sp = g.on_screen(pat)
    if not sp: check(False, f'{pat_tok} on screen after the retreat'); return
    g.hover(*sp, 0.5)
    s0 = g.snap()
    check(s0.get('sel') != AID, f'hovering the wounded {"friend" if who == "friend" else "commando himself"} never selects first aid')
    mk = log_mark(); D.wheel(1); time.sleep(0.6); s = g.snap(); l = lines(mk, 'wheel +1')
    check(s.get('sel') == AID and s.get('state') == 3 and not g.order()[0],
          f'the wheel selects first aid (state 3, no treatment started) | {l[-1][11:200] if l else "no line"}')
    check(g.cursor() == 'CUR_BOTIQUIN', f'the game\'s own valid first-aid cursor without moving the mouse ({g.cursor()})')
    if who == 'friend':
        D.wheel(1); time.sleep(0.5)
        check(g.snap().get('sel') != AID, 'the next step takes first aid away again (original selection behaviour)')
        D.wheel(-1); time.sleep(0.5)
        check(g.snap().get('sel') == AID, 'and back to first aid')
    sp = g.on_screen(pat); g.hover(*sp, 0.2); T('seq', 0, f'c:{sp[0]},{sp[1]}')
    t0 = time.time(); best = hp1
    while time.time() - t0 < 12:
        time.sleep(0.2); best = max(best, g.m.u32(pat + 0x1F0) or 0)
        if best > hp1: break
    check(best > hp1, f'the click is the original treatment: health {hp1} -> {best}')
    note(f'medic kit after: {g.slot_map().get(AID)}; mission mode {g.snap().get("mode")}')


def grp_throw(g):
    print('== throw: the grenade selected by the wheel, thrown by the original click (far from every commando)', flush=True)
    if not g.select_tok('ARTIFIC') or not usable(g, GRENADE): note('no Sapper with a grenade'); return
    g.to_movement(); g.idle()
    mates = [g.pos(e) for e in g.all_elems() if g.m.u32(e) == VT_ALLY]
    p = g.unit_pos(); cx = sum(q[0] for q in mates) / len(mates); cy = sum(q[1] for q in mates) / len(mates)
    a = math.atan2(p[1] - cy, p[0] - cx)
    for da in (0, 0.5, -0.5, 1.0, -1.0, 1.6, -1.6):
        w = (p[0] + 240 * math.cos(a + da), p[1] + 240 * math.sin(a + da))
        if min(math.hypot(w[0] - q[0], w[1] - q[1]) for q in mates) < 200: continue
        S.K.centre_world(g, (p[0] + w[0]) / 2, (p[1] + w[1]) / 2); x, y = g.client(w, recentre=False)
        if not (20 < x < 490 and 75 < y < 395): continue
        g.hover(x, y, 0.4)
        if pick_index(g) >= 0: continue
        for _ in range(6):
            D.wheel(-1); time.sleep(0.35)
            if g.snap().get('sel') == GRENADE: break
        if g.snap().get('sel') != GRENADE: g.to_movement(); continue
        alive0 = sum(1 for e in g.all_elems() if g.m.u32(e) == VT_ALLY and not g.m.u32(e + 0x228) & 0x1000)
        mk = log_mark(); T('seq', 0, f'c:{x},{y}')
        t0 = time.time(); thrown = False
        while time.time() - t0 < 2 and not thrown:
            time.sleep(0.1); o = g.m.u32(g.unit() + 0x33C); thrown = bool(o) and g.m.u32(o) == 0x6DCEBC
        check(thrown, 'the click started the game\'s own throw (ClassAUDisparar order)')
        time.sleep(3.5)
        alive1 = sum(1 for e in g.all_elems() if g.m.u32(e) == VT_ALLY and not g.m.u32(e + 0x228) & 0x1000)
        lg = lines(mk, 'click: left')
        check(alive1 == alive0 and g.snap().get('mode') == 0, f'grenade thrown {math.hypot(w[0]-p[0], w[1]-p[1]):.0f} units away '
              f'(no commando hurt, mission running; knapsack {g.slot_map().get(GRENADE)})')
        note(f'throw click: {lg[-1][11:220] if lg else "-"}')
        T('seq', 0, f'r:{x},{y}'); time.sleep(0.3); g.to_movement()
        return
    note('no safe open ground for a throw found')


def main():
    which = sys.argv[1:] or ['deploy', 'pickup']
    lt = X.log_text()
    if 'CEC_TEST_HOOKS=1' not in lt or 'CEC_TARGET_DIAG=1' not in lt:
        sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1')
    check(re.search(r'0\.(6\.[2-9]-stage6\.|[7-9]\.\d-stage[7-9])', lt) and 'ESPIA[JERINGUILLA,PISTOLA,INSIGNIA]' in lt and '(unverified)' not in lt,
          'startup: version 6.2, Spy list with the insignia')
    g = G()
    placed = []
    if 'weapons' in which: grp_weapons(g)
    if 'deploy' in which: placed = grp_deploy(g)
    if 'pickup' in which: grp_pickup(g, placed)
    if 'zodiac' in which: grp_zodiac(g)
    if 'friend' in which: grp_friend(g)
    if 'grenade' in which: grp_grenade(g)
    if 'self' in which: grp_self(g)
    if 'aid-friend' in which: grp_aid(g, 'friend')
    if 'aid-self' in which: grp_aid(g, 'self')
    if 'throw' in which: grp_throw(g)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes + B.notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
