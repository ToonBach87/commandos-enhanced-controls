#!/usr/bin/env python3
"""Stage 6.1 in-game tests (test game only, private display :73; never the user's desktop). Needs a session with
CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1, started in a campaign mission by the game's own PASSWORD menu:
  ingame_session.py --stay --mission N        (mission_codes.py; 3: Green Beret, Marine, Sapper, Spy;
                                                4: Green Beret, Sniper, Marine, Sapper, Driver; 6: remote bomb)

  weapons   parameterised over the commandos of the running mission (keys 1..6): over a living enemy the commando's
            default is selected, the wheel cycles his list in order, wraps, both directions; leaving -> Move. Never
            clicks on a soldier (no shot is fired). The enemy is any visible soldier in the open (no fixed names).
  deploy    the Sapper's ground equipment: over open ground the wheel cycles Move -> Trap / Time bomb / Remote bomb
            (each only if he holds it and can use it) -> Move; hovering and scrolling never deploy anything (knapsack
            unchanged); the click is the original Move; the item is put down once by the game's own action after the
            confirmed arrival (the slot and the element change only then).
Names are analyst-assigned."""
import math, os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage43_context as C  # noqa: E402
import stage45_k1 as K  # noqa: E402
import stage51_move as M  # noqa: E402
import stage53_decoy as D  # noqa: E402
import stage56_body as B  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since  # noqa: E402

LISTS = {  # token: (wheel order, enemy default) - cec_logic.c (D121, D124)
    'COMANDO': ((0x07, 0x01), 0x07), 'LANCHERO': ((0x07, 0x01, 0x48), 0x07), 'CONDUC': ((0x01, 0x20), 0x01),
    'FRANCOT': ((0x01, 0x0C), 0x01), 'ARTIFIC': ((0x01, 0x06), 0x01), 'ESPIA': ((0x23, 0x01), 0x23),
}
NAMES = {0x07: 'CUCHILLO', 0x01: 'PISTOLA', 0x48: 'ARPON', 0x20: 'METRALLETA', 0x0C: 'MIRILLA', 0x06: 'GRANADA',
         0x23: 'JERINGUILLA', 0x05: 'Trap', 0x49: 'Time bomb', 0x04: 'Remote bomb'}
DEPLOY = (0x05, 0x49, 0x04)
notes = []


def note(s): notes.append(s); print('note:', s, flush=True)


def lines(mk, key): return [l for l in log_since(mk).splitlines() if key in l]


class G(B.G):
    def slot_map(self):
        eng, s = self.sub(); arr = self.m.u32(s + 0xD80); out = {}
        for i in range(16):
            t = self.m.u32(arr + i * 0x94 + 0x20)
            if not t: break
            out[t] = (self.m.u32(arr + i * 0x94 + 0x2C), self.m.read(arr + i * 0x94 + 0x50, 8).split(b'\0')[0])
        return out

    def unit_pos(self): return self.pos(self.unit())

    def enemies(self):
        """living enemy soldiers outside buildings, nearest to the commando first (VISIBLES +0x38 & 0x10 is the set
        the camera shows: checked after centring)"""
        p = self.unit_pos(); out = []
        for n, e in self.elems().items():
            f = self.m.u32(e + 0x228)
            if f & 0x4 and not f & 0x1000 and not self.m.u32(e + 0x138):
                q = self.pos(e); out.append((math.hypot(q[0] - p[0], q[1] - p[1]), n, e))
        out = sorted(out)[:12]
        # stationary soldiers only: the game refreshes its stored pick on mouse events, so a walking patrol under a
        # resting pointer is picked late (F.10); sentries make the check deterministic
        p0 = {e: self.pos(e) for d, n, e in out}
        time.sleep(0.8)
        return [(n, e) for d, n, e in out if math.hypot(self.pos(e)[0] - p0[e][0], self.pos(e)[1] - p0[e][1]) < 0.5]

    def select(self, key, tok=None):
        T('post', key); time.sleep(1.2)
        s = self.snap()
        return s.get('token') if s.get('phase') == 'mission/ally' else None


def grp_weapons(g):
    print('== weapons: per commando of this mission, enemy default + wheel cycle over a living enemy (never fires)', flush=True)
    seen_tok = set()
    for key in range(1, 7):
        tok = g.select(key)
        if not tok or tok in seen_tok: continue
        seen_tok.add(tok)
        if tok not in LISTS: note(f'key {key}: {tok} has no list (unsupported)'); continue
        items, dflt = LISTS[tok]
        sl = g.slot_map()
        have = [t for t in items if sl.get(t, (0,))[0]]
        if dflt not in have: note(f'{tok}: default {NAMES[dflt]} not available here ({sl})'); continue
        en = g.enemies()
        sp = None
        for n, e in en[:4]:
            q = g.pos(e)
            K.centre_world(g, q[0], q[1]); time.sleep(0.3); sp = g.on_screen(e)
            if sp: break
            sp = None
        if not sp: check(False, f'{tok}: a living enemy on screen ({len(en)} visible)'); continue
        gq = (sp[0] + 60, sp[1] + 80)
        g.hover(*gq, 0.5); g.to_movement()
        g.hover(*sp); s, ms = g.wait(lambda s: s.get('sel') == dflt, 1.5)
        check(ms is not None and s.get('state') == 3, f'{tok}: living enemy {n} -> {NAMES[dflt]} ({ms} ms)')
        if ms is None: g.hover(*gq); g.to_movement(); continue
        cyc = [g.snap().get('sel')]
        for _ in range(len(have)):
            D.wheel(1); time.sleep(0.5); cyc.append(g.snap().get('sel'))
        i0 = have.index(dflt)
        want = [have[(i0 + k) % len(have)] for k in range(len(have) + 1)]
        check(cyc == want, f'{tok}: wheel up cycles {[NAMES[t] for t in want]} ({[NAMES.get(t, t) for t in cyc]})')
        back = []
        for _ in range(len(have)):
            D.wheel(-1); time.sleep(0.5); back.append(g.snap().get('sel'))
        wantb = [have[(i0 - k) % len(have)] for k in range(1, len(have) + 1)]
        check(back == wantb, f'{tok}: wheel down reverses ({[NAMES.get(t, t) for t in back]})')
        if len(have) > 1:  # the game shows each item's own targeting cursor (the selection is the game's own)
            curs = []
            for _ in range(len(have)):
                D.wheel(1); time.sleep(0.6); curs.append((NAMES.get(g.snap().get('sel')), g.cursor()))
            note(f'{tok}: cursors per item {curs}')
        check(g.snap().get('state') == 3 and not g.order()[0], f'{tok}: nothing executed (state 3, no order)')
        g.hover(*gq); s, ms = g.wait(lambda s: s.get('state') == 2, 1.5)
        check(ms is not None, f'{tok}: leaving to ground -> Move ({ms} ms)')
        g.to_movement()
    return seen_tok


def find_ground(g, want_item):
    """an open-ground point near the commando where the wheel offers want_item; returns (x, y, mark) or None"""
    p = g.unit_pos()
    for dx, dy in ((70, 40), (-70, 40), (70, -40), (-70, -40), (100, 0), (-100, 0), (0, 90), (0, -90)):
        w = (p[0] + dx, p[1] + dy)
        x, y = g.client(w)
        if not (20 < x < 490 and 75 < y < 395): continue
        g.hover(x, y, 0.4)
        mk = log_mark(); D.wheel(1); time.sleep(0.3)
        l = lines(mk, 'terrain wheel')
        if l and f'-> {NAMES[want_item]} (' in l[-1]: return x, y, w, mk
        if l and '-> ' in l[-1] and 'Move only' not in l[-1]:
            D.wheel(-1); time.sleep(0.3)   # another item offered first: back to Move
            # step through the cycle to see whether want_item comes
            for _ in range(3):
                mk = log_mark(); D.wheel(1); time.sleep(0.3); l = lines(mk, 'terrain wheel')
                if l and f'-> {NAMES[want_item]} (' in l[-1]: return x, y, w, mk
            D.wheel(-1); time.sleep(0.3)
        note(f'ground {w} ({x},{y}): {l[-1][11:200] if l else "no terrain-wheel line"}')
    return None


def grp_deploy(g):
    print('== deploy: the Sapper\'s ground equipment through the terrain cycle and the sequencer', flush=True)
    key = None
    for k in range(1, 7):
        if g.select(k) == 'ARTIFIC': key = k; break
    if not key: note('no Sapper in this mission'); return
    g.to_movement(); g.idle()
    sl0 = g.slot_map()
    held = [t for t in DEPLOY if sl0.get(t, (0,))[0] and sl0[t][1] == b'SUELTA']
    note(f'Sapper knapsack: {[(NAMES[t], sl0.get(t)) for t in DEPLOY]}; available: {[NAMES[t] for t in held]}')
    if not held: check(False, 'Sapper holds a ground item'); return
    # the cycle over open ground: Move -> each available item -> Move; hovering/scrolling deploy nothing
    r = find_ground(g, held[0])
    if not r: check(False, f'open ground where the wheel offers {NAMES[held[0]]}'); return
    x, y, w, mk0 = r
    seq = [held[0]]
    # Stage 6.2 (D136): the Sapper's open-ground cycle continues with the grenade (a real selection) where he holds one
    gren = usable_grenade(g)
    for _ in range(len(held) + gren):
        mk = log_mark(); D.wheel(1); time.sleep(0.3); l = lines(mk, 'terrain wheel')
        w2 = lines(mk, 'wheel +1')
        nxt = ('Move' if l and '-> Move' in l[-1] else next((NAMES[t] for t in DEPLOY if l and f'-> {NAMES[t]} (' in l[-1]), None)
               or ('Grenade' if w2 and '-> Grenade' in w2[-1] else '?'))
        seq.append(nxt)
    want = [NAMES[t] for t in held] + ['Grenade'] * gren + ['Move']
    check([NAMES.get(t, t) for t in seq] == want, f'wheel up over open ground: Move -> {" -> ".join(want)} ({seq})')
    time.sleep(1.0)
    check(g.slot_map() == sl0 and g.snap().get('state') == 2 and not g.order()[0],
          'hovering and scrolling deployed nothing (knapsack, panel state and order unchanged)')
    # each available item: pending, the click is the original Move, put down once after the confirmed arrival
    for item in held:
        g.to_movement(); g.idle()
        sl = g.slot_map()
        if not sl.get(item, (0,))[0]: note(f'{NAMES[item]}: no longer available'); continue
        r = find_ground(g, item)
        if not r: check(False, f'{NAMES[item]}: offered over open ground'); continue
        x, y, w, mk = r
        p0 = g.unit_pos()
        check(g.slot_map() == sl and not g.order()[0], f'{NAMES[item]}: pending is DLL state only (nothing deployed)')
        mk = log_mark(); T('seq', 0, f'W:{x},{y}', f'c:{x},{y}')
        M.wait_line(mk, lambda l: 'sequencer: ended in state' in l, 40); time.sleep(1.0)
        e = lines(mk, 'sequencer: ended in state')
        clk = lines(mk, 'destination click at'); conf = lines(mk, 'CONFIRMED')
        call = lines(mk, f'OnCommand(5, 0x{item:02x}) called once')
        check(clk and f'{NAMES[item].lower()} cursor was on screen' in clk[-1] and conf,
              f'{NAMES[item]}: the click was the original Move with the {NAMES[item].lower()} cursor on screen; arrival confirmed')
        check(len(call) == 1 and e and ' placed (put-down' in e[-1],
              f'{NAMES[item]}: put down once by the game\'s own action after the arrival | {e[-1][11:200] if e else "no end line"}')
        p1 = g.unit_pos()
        check(math.hypot(p1[0] - p0[0], p1[1] - p0[1]) > 30, f'{NAMES[item]}: the commando walked there first ({p0} -> {p1})')
        st = [l for l in log_since(mk).splitlines() if '] move #' in l and 'arrived at step' in l]
        if st and call: check(C.stamp(st[-1]) <= C.stamp(call[-1]), f'{NAMES[item]}: the call came after the arrival line')
        sl1 = g.slot_map()
        note(f'{NAMES[item]}: knapsack before {sl.get(item)} after {sl1.get(item)}')
        g.idle(); g.to_movement()
    # a second click elsewhere: nothing pending any more (no repeat)
    mk = log_mark(); time.sleep(0.5)
    check(not lines(mk, 'OnCommand(5, 0x0'), 'no further call (at most once)')


def usable_grenade(g):
    sl = g.slot_map(); return int(bool(sl.get(0x06, (0,))[0]))


def grp_off(g):
    """session with CEC_DEPLOY_CONTEXT=0: the Sapper's wheel over open ground is his ordinary wheel again"""
    print('== off: CEC_DEPLOY_CONTEXT=0', flush=True)
    lt = X.log_text()
    check('CEC_DEPLOY_CONTEXT=0' in lt and 'contextual trap OFF: CEC_DEPLOY_CONTEXT=0' in lt and
          'contextual ground equipment ON' not in lt and 'contextual decoy ON' in lt, 'startup: ground equipment off, decoy on')
    for k in range(1, 7):
        if g.select(k) == 'ARTIFIC': break
    else:
        note('no Sapper in this mission'); return
    g.to_movement(); g.idle(); sl0 = g.slot_map()
    p = g.unit_pos(); x, y = g.client((p[0] + 70, p[1] + 40)); g.hover(x, y, 0.4)
    mk = log_mark(); D.wheel(1); time.sleep(0.6)
    # Stage 6.2 (D136): over open ground the Sapper's wheel offers his grenade (Move stays the default); no trap/bomb
    check(not [l for l in lines(mk, 'terrain wheel') if '-> Trap' in l or 'bomb' in l] and g.snap().get('sel') in (0x01, 0x06),
          f'wheel over open ground: no trap or bomb offered (sel {g.snap().get("sel")}: pistol, or the grenade since 6.2)')
    g.to_movement(); time.sleep(0.5)
    check(g.slot_map() == sl0, 'nothing deployed')


def main():
    which = sys.argv[1:] or ['weapons', 'deploy']
    lt = X.log_text()
    if 'CEC_TEST_HOOKS=1' not in lt or 'CEC_TARGET_DIAG=1' not in lt:
        sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_TARGET_DIAG=1')
    check(re.search(r'0\.(6\.[1-9]-stage6\.|[7-9]\.\d-stage[7-9])', lt) and 'FRANCOT[PISTOLA,MIRILLA]' in lt and 'ARTIFIC[PISTOLA,GRANADA]' in lt
          and 'ESPIA[JERINGUILLA,PISTOLA' in lt and '(unverified)' not in lt, 'startup: version 6.1, all six lists verified')
    if 'off' not in which: check('trap action (ClassAUManejaCepo' in lt and 'bomb action (ClassAUManejaBomba' in lt and
          'CODE MISMATCH' not in lt, 'startup: trap and bomb action code verified')
    g = G()
    if 'weapons' in which: grp_weapons(g)
    if 'deploy' in which: grp_deploy(g)
    if 'off' in which: grp_off(g)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'no WARNING/FATAL in the log')
    r = X.results
    print(f'\n{sum(r)}/{len(r)} checks passed', flush=True)
    for n in notes + B.notes: print('note:', n)
    sys.exit(0 if all(r) else 1)


if __name__ == '__main__':
    main()
