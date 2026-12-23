#!/usr/bin/env python3
"""Stage 5.1 movement-order observation and Stage 5.2 sequencer (decoy experiment), in-game (test game only: working
copy, cec-test or cec-proton prefix, private display :73).

Needs a session started with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_SEQ_DECOY=1 ... ingame_session.py --stay.
Mission 1, Green Beret, starting area (the mission is restarted between groups; a placed decoy cannot be taken back with
Q, F.17). Input: cec_sendkey (posted / SendInput); the destination clicks are made with the pointer at rest (the
sequencer needs the game's own point under its cursor at the click). Evidence: the DLL's 'move #' and 'sequencer:'
log lines (one observation per logic step) and the knapsack slots read through /proc/<pid>/mem (read-only).

Groups (default: all):
  observe   ordinary Move orders without the sequencer: short walk, double-click run, long walk, adjusted
            destination, right-click cancel, replacement click, replacement by a knife order, pause during the walk,
            unobserved steps around the arrival (test hook), unreachable destination
  negative  sequencer armed, never deployed: arming only, right-click, replacement click, adjusted destination,
            unobserved arrival, pause, other commando selected, interface click, unreachable, mission restart
  positive  sequencer success (decoy stays held during the walk, one call, decoy placed), duplicate prevention,
            arming refused with the decoy out; double-click run success; original Q decoy drop with no sequencer
Usage: stage51_move.py [group ...]
"""
import math, os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage42_experiments as X  # noqa: E402
import stage45_k1 as K  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since, ROOT  # noqa: E402

KY = 1.555724
A, B, CC = (1192.0, 3508.2), (1139.0, 3509.7), (1216.0, 3453.7)   # walkable points near the start (F.17)
ADJ = (1271.0, 3467.7)                                             # clicked point the game moves elsewhere (F.17)
MID = (1000.0, 3545.0)                                             # about 190 units from A on the approach path
FAR = (900.0, 3562.0)                                              # about 295 units from A (long walk, about 6.5 s)
notes = []
SHOTS = os.path.join(ROOT, 'logs', 'stage51_shots')


def note(s): notes.append(s); print('note:', s, flush=True)


def lines(mk, key): return [l for l in log_since(mk).splitlines() if key in l]


def ends(mk): return [l for l in lines(mk, '] move #') if 'started at step' not in l]


def seq_lines(mk): return lines(mk, 'sequencer')


def oncommand_calls(mk): return len(lines(mk, 'OnCommand(5, 0x25) called once'))


class G5(C.G):
    def sub(self):
        eng = self.m.u32(0x7812B8); return eng, self.m.u32(self.m.u32(eng + 0x1428) + 0x380)

    def slots(self):
        eng, s = self.sub(); arr = self.m.u32(s + 0xD80); out = {}
        for i in range(12):
            t = self.m.u32(arr + i * 0x94 + 0x20)
            if not t: break
            out[t] = self.m.u32(arr + i * 0x94 + 0x2C)
        return out.get(0x25), out.get(0x26), out.get(0x27)

    def unit_pos(self): return self.pos(self.elems()['COMANDO'])

    def client(self, w, recentre=True):
        """client point of world point w; if it is not comfortably on screen (the knapsack covers the right side),
        the camera is centred between the commando and w"""
        x, y = K.scr(self, w)
        if recentre and not (60 < x < 460 and 110 < y < 380):
            p = self.unit_pos()
            for _ in range(3):                # the camera may start far away (after a restart)
                K.centre_world(self, (p[0] + w[0]) / 2 + 40, (p[1] + w[1]) / 2); x, y = K.scr(self, w)
                if 20 < x < 490 and 75 < y < 395: break
        return x, y

    def click_world(self, w, kind='c'):
        x, y = self.client(w)
        if not (20 < x < 490 and 75 < y < 395): note(f'click target {w} off screen at ({x},{y})')
        self.hover(x, y, 0.15)               # pointer at rest: the game has applied it before the click
        T('seq', 0, f'{kind}:{x},{y}')
        return x, y

    def farther(self, a=None, b=None):
        """whichever of A and MID is farther from the commando (a walk of at least about 100 units)"""
        a, b = a or A, b or FAR
        p = self.unit_pos()
        return a if math.hypot(p[0] - a[0], p[1] - a[1]) > math.hypot(p[0] - b[0], p[1] - b[1]) else b

    def arm_click(self, w, kind='c'):
        """centre the camera first (arrow keys would end a pending action), then arm, then click w"""
        x, y = self.client(w); self.hover(x, y, 0.15)
        ok = self.arm(); T('seq', 0, f'W:{x},{y}', f'{kind}:{x},{y}')
        return ok

    def two_clicks(self, t2, gap, between=None, arm=False):
        """walk to the farther of A/FAR, then after `gap` seconds click t2 (None = halfway); both client points are
        computed before the first click (the helpers are slow), so the second click lands during the walk"""
        t1 = self.farther(); x1, y1 = self.client(t1)
        if t2 is None: p = self.unit_pos(); t2 = ((p[0] + t1[0]) / 2, (p[1] + t1[1]) / 2 + 6)
        x2, y2 = self.client(t2, recentre=False)
        self.hover(x1, y1, 0.15)
        if arm: self.arm(); T('seq', 0, f'W:{x1},{y1}')
        T('seq', 0, f'c:{x1},{y1}'); time.sleep(gap)
        if between: between()
        T('seq', 0, f'W:{x2},{y2}', f'c:{x2},{y2}')
        return t1

    def rclick_near_unit(self):
        x, y = self.client(self.unit_pos(), recentre=False)
        T('seq', 0, f'W:{x + 40},{y}', f'r:{x + 40},{y}')

    def idle(self, secs=30):
        """the commando has no order and the panel is in state 2"""
        t0 = time.time()
        while time.time() - t0 < secs:
            s = self.snap()
            if s.get('state') == 2 and not s.get('action'): return True
            time.sleep(0.1)
        return False

    def arm(self):
        mk = log_mark(); T('seq', 0, 'm:CEC_SEQ_ARM_DECOY,1'); time.sleep(0.3)
        return any('pending decoy ARMED' in l for l in seq_lines(mk))


def wait_line(mk, pred, secs):
    t0 = time.time()
    while time.time() - t0 < secs:
        ln = [l for l in log_since(mk).splitlines() if pred(l)]
        if ln: return ln
        time.sleep(0.05)
    return []


def end_of(mk, secs=25):
    ln = wait_line(mk, lambda l: re.search(r'\] move #\d+: ', l) and 'started at step' not in l, secs)   # not 'bound to move #'
    return ln[0] if ln else ''


def restart(g):
    py = os.path.join(ROOT, 'tools', 'vendor', 'venv', 'bin', 'python')
    out = subprocess.run([py, '-I', os.path.join(HERE, 'stage43_life.py'), 'restart'], capture_output=True, text=True).stdout
    print('  restart: ' + (out.strip().splitlines()[-1][:100] if out.strip() else 'no output'), flush=True)
    g2 = G5(); g2.idle(10); return g2


def shot(name):
    os.makedirs(SHOTS, exist_ok=True)
    p = os.path.join(SHOTS, name + '.png')
    subprocess.run(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'x11grab', '-video_size', '648x506', '-i',
                    os.environ.get('DISPLAY', ':73'), '-frames:v', '1', p], capture_output=True)
    return p


# ------------------------------------------------------------------------------------------------ 5.1 observation
def observe(g):
    print('== 5.1: ordinary Move orders (no sequencer)', flush=True)
    g.to_movement(); g.idle()
    # short walk
    mk = log_mark(); g.click_world(A); e = end_of(mk)
    st = lines(mk, 'started at step')
    check('arrived at step' in e and '0 step(s) not observed' in e and st and '(0.0 from the destination)' in st[0],
          f'5.1 short walk: arrival flag seen, finished at the next step, clicked point = destination | {e[11:200]}')
    g.idle()
    # double-click run
    mk = log_mark(); g.click_world(B, 'd'); e = end_of(mk)
    check('arrived at step' in e and '(run)' in e, f'5.1 double-click: run order arrival confirmed | {e[11:160]}')
    g.idle()
    # adjusted destination
    mk = log_mark(); g.click_world(ADJ); e = end_of(mk)
    st = lines(mk, 'started at step')
    check(st and 'ADJUSTED' in st[0], f'5.1 adjusted destination: requested and accepted points differ | {st[0][11:200] if st else "no start"}')
    g.idle(); g.click_world(A); end_of(log_mark(), 15); g.idle()
    # right-click cancel
    mk = log_mark(); g.click_world(g.farther()); time.sleep(1.2); g.rclick_near_unit(); e = end_of(mk)
    check('cancelled by the player' in e and 'arrival flag never seen' in e, f'5.1 right-click: cancelled, no arrival flag | {e[11:160]}')
    g.idle()
    # replacement click
    mk = log_mark(); g.two_clicks(MID, 1.5)
    ln = wait_line(mk, lambda l: 'arrived at step' in l, 25); en = ends(mk)
    check(en and 'replaced' in en[0] and ln and len(lines(mk, 'started at step')) >= 2,
          f'5.1 replacement click: first order replaced, the new order is a new instance and arrives | {en[0][11:120] if en else ""}')
    g.idle()
    # replacement by a knife order (X, then a ground click: the knife walk replaces the Goto)
    mk = log_mark(); g.two_clicks(None, 0.8, lambda: (T('post', 'X'), time.sleep(0.2)))
    e = end_of(mk)
    check('replaced' in e, f'5.1 knife order replaces the Move order | {e[11:120]}')
    time.sleep(1.0); g.to_movement(); g.idle()
    # pause during the walk
    mk = log_mark(); g.click_world(g.farther()); time.sleep(1.0); T('post', 'P'); time.sleep(1.0)
    paused = g.snap().get('mode'); T('post', 'P')
    e = end_of(mk, 5); ln = wait_line(mk, lambda l: 'arrived at step' in l, 30)
    check(paused == 4 and 'lost' in e, f'5.1 pause (engine mode {paused}): the observed order ends as lost (gameplay left) | {e[11:120]}')
    check(bool(ln), '5.1 pause: after resuming, the remaining walk is observed as a new instance that arrives (not the original)')
    g.idle()
    # unobserved steps around the arrival (test hook): the end must not be classed as arrival
    mk = log_mark(); g.click_world(g.farther())
    wait_line(mk, lambda l: 'started at step' in l, 3); T('seq', 0, 'm:CEC_TEST_MOVE_BLIND,200')
    e = end_of(mk)
    check(('missed' in e or 'finish not seen' in e) and 'arrived at step' not in e,
          f'5.1 arrival inside unobserved steps: missed / not confirmed | {e[11:150]}')
    g.idle()
    # long walk
    mk = log_mark(); g.click_world(g.farther()); e = end_of(mk, 60)
    check('arrived at step' in e and '0 step(s) not observed' in e, f'5.1 long walk (about 295 units): arrival confirmed, every step observed | {e[11:170]}')
    g.idle(); g.click_world(A); end_of(log_mark(), 60); g.idle()


def unreachable_point(g):
    E = g.elems(); g.centre_on(E[C.SENTRY]); time.sleep(0.3)
    sp = g.on_screen(E[C.SENTRY])
    return (sp[0] + 150, sp[1] + 90) if sp else None


def observe_unreachable(g):
    print('== 5.1: unreachable destination (from the start)', flush=True)
    dest = unreachable_point(g)
    if not dest: note('unreachable: sentry off screen (skipped)'); return
    mk = log_mark(); g.hover(*dest, 0.15); T('seq', 0, f'c:{dest[0]},{dest[1]}'); e = end_of(mk, 15)
    check('failed' in e and 'arrival flag never seen' in e, f'5.1 unreachable: failed without the arrival flag | {e[11:170]}')
    if not e: g.to_movement()


# ------------------------------------------------------------------------------------------------ 5.2 negative
def no_deploy(g, mk, label, before, wait=4.0, need='bound to move'):
    """no decoy, no call, an end line; `need` = a sequencer line that must have appeared (the scenario really
    reached that point, e.g. the sequence was bound to the Move order before the disturbing event)"""
    time.sleep(wait)
    s = g.slots(); sq = seq_lines(mk)
    endl = [l for l in sq if 'ended in state' in l]
    reached = not need or any(need in l for l in sq)
    check(s == before and oncommand_calls(mk) == 0 and endl and 'NOT deployed' in endl[-1] and reached,
          f'5.2 {label}: no decoy (slots {s}), no call{"" if reached else " - SCENARIO NOT REACHED: no " + repr(need)} | '
          f'{endl[-1][11:170] if endl else "no end line"}')


def negative(g):
    print('== 5.2: sequencer armed, never deployed', flush=True)
    g.to_movement(); g.idle(); before = g.slots()
    if before != (1, 0, 0): note(f'decoy not held at the start ({before}); restarting'); g = restart(g); before = g.slots()
    # arming only
    mk = log_mark(); s0 = g.snap(); ok = g.arm(); time.sleep(1.0); s1 = g.snap()
    check(ok and g.slots() == before and s0.get('state') == s1.get('state') == 2 and not s1.get('action'),
          '5.2 arming: DLL state only - panel state 2, no order, decoy slot unchanged')
    T('seq', 0, 'm:CEC_SEQ_ARM_DECOY,0'); time.sleep(0.3)
    check(any('cancelled by the arming message' in l for l in seq_lines(mk)), '5.2 arming message w=0 cancels the pending action')
    # right-click during the walk
    mk = log_mark(); g.arm_click(g.farther()); time.sleep(1.2); g.rclick_near_unit(); no_deploy(g, mk, 'right-click during the walk', before)
    g.idle(); g.click_world(A); end_of(log_mark(), 30); g.idle()
    # replacement click
    mk = log_mark(); g.two_clicks(MID, 1.5, arm=True)
    wait_line(mk, lambda l: 'arrived at step' in l, 30); no_deploy(g, mk, 'replacement click (the new order arrives)', before, 1.0)
    g.idle()
    # adjusted destination
    mk = log_mark(); g.click_world(A); end_of(mk, 20); g.idle()
    mk = log_mark(); g.arm_click(ADJ); end_of(mk, 20); no_deploy(g, mk, 'adjusted destination', before, 1.0, need='destination click at')
    g.idle(); g.click_world(A); end_of(log_mark(), 20); g.idle()
    # unobserved arrival
    mk = log_mark(); g.arm_click(g.farther())
    wait_line(mk, lambda l: 'bound to move' in l, 3); T('seq', 0, 'm:CEC_TEST_MOVE_BLIND,200')
    end_of(mk, 20); no_deploy(g, mk, 'arrival inside unobserved steps', before, 2.0)
    g.idle()
    # pause during the walk
    mk = log_mark(); g.arm_click(g.farther()); time.sleep(1.0); T('post', 'P'); time.sleep(0.8); T('post', 'P')
    wait_line(mk, lambda l: 'arrived at step' in l, 30); no_deploy(g, mk, 'pause during the walk (resumed, then arrived)', before, 1.0)
    g.idle(); g.click_world(A); end_of(log_mark(), 60); g.idle()
    # other commando selected while pending (second portrait), then back to the Green Beret
    mk = log_mark(); g.arm(); T('seq', 0, 'W:95,22', 'c:95,22'); time.sleep(1.0)
    tok = g.snap().get('token')
    T('seq', 0, 'W:30,22', 'c:30,22'); time.sleep(1.0)
    if g.snap().get('token') != 'COMANDO': note('could not reselect the Green Beret by the first portrait'); g = restart(g)
    no_deploy(g, mk, f'other commando selected while pending ({tok}), then the Green Beret again', before, 0.5, need=None)
    g.to_movement(); g.idle()
    # interface click (top band) while pending: no Move order
    mk = log_mark(); g.arm(); T('seq', 0, 'W:300,30', 'v:300,30', 'p:100', 'c:300,30'); time.sleep(1.5)
    no_deploy(g, mk, 'interface click while pending', before, 1.0, need=None)
    g.to_movement(); g.idle()
    # mission restart during the walk
    mk = log_mark(); g.arm_click(g.farther()); time.sleep(1.0)
    g = restart(g); time.sleep(1.0)
    endl = [l for l in seq_lines(mk) if 'ended in state' in l]
    check(oncommand_calls(mk) == 0 and endl and g.slots() == (1, 0, 0),
          f'5.2 mission restart during the walk: ended, no call, decoy held after the restart | {endl[-1][11:150] if endl else ""}')
    # unreachable destination (from the start)
    dest = unreachable_point(g)                # camera first: its arrow keys would end a pending action
    mk = log_mark()
    if dest:
        g.hover(*dest, 0.15); g.arm(); T('seq', 0, f'W:{dest[0]},{dest[1]}', f'c:{dest[0]},{dest[1]}'); end_of(mk, 15)
        no_deploy(g, mk, 'unreachable destination', before, 1.0, need='destination click at')
    else:
        note('unreachable: sentry off screen (skipped)'); T('seq', 0, 'm:CEC_SEQ_ARM_DECOY,0')
    g.to_movement()
    return g


# ------------------------------------------------------------------------------------------------ 5.2 positive
def positive(g):
    print('== 5.2: sequencer success, duplicate prevention, double-click run, original Q', flush=True)
    g = restart(g); g.to_movement()
    if g.slots() != (1, 0, 0): note(f'decoy not held after the restart ({g.slots()})'); return g
    p0 = g.unit_pos()
    mk = log_mark(); ok = g.arm_click(A)
    held = []; t0 = time.time(); confirmed = None
    while time.time() - t0 < 20:                       # the decoy stays held while the commando walks
        s = g.slots(); sq = seq_lines(mk)
        if any('CONFIRMED' in l for l in sq): confirmed = s; break
        held.append(s == (1, 0, 0)); time.sleep(0.02)
    wait_line(mk, lambda l: 'ended in state' in l, 8); time.sleep(0.5)
    sq = seq_lines(mk); s = g.slots(); p1 = g.unit_pos()
    check(ok and held and all(held), f'5.2 success: decoy held during the whole walk ({len(held)} samples)')
    check(any('CONFIRMED' in l for l in sq) and oncommand_calls(mk) == 1, '5.2 success: arrival confirmed, OnCommand(5, 0x25) called exactly once')
    endl = [l for l in sq if 'ended in state' in l]
    check(s == (0, 1, 0) and endl and 'decoy placed' in endl[-1],
          f'5.2 success: the decoy was placed (slots {s}) | {endl[-1][11:200] if endl else ""}')
    check(math.hypot(p1[0] - A[0], p1[1] - A[1]) < 10, f'5.2 success: the commando is at the clicked point ({p1[0]:.0f},{p1[1]:.0f}; start {p0[0]:.0f},{p0[1]:.0f})')
    g.centre_on(g.elems()['COMANDO']); time.sleep(0.3); print('  screenshot', shot('decoy_success'))
    # duplicate prevention: further moves never call again; arming refused while the decoy is out
    mk = log_mark(); g.click_world(B); end_of(mk, 20); g.idle(); time.sleep(0.5)
    check(oncommand_calls(mk) == 0 and g.slots() == (0, 1, 0), '5.2 duplicate prevention: a later Move does nothing')
    mk = log_mark(); T('seq', 0, 'm:CEC_SEQ_ARM_DECOY,1'); time.sleep(0.3)
    check(any('NOT armed' in l and ('already out' in l or 'DISPONIBLE 0' in l) for l in seq_lines(mk)),
          '5.2 equipment: arming refused while the decoy is out (decoy slot not available)')
    # double-click run
    g = restart(g); g.to_movement()
    mk = log_mark(); g.arm_click(B, 'd')
    wait_line(mk, lambda l: 'ended in state' in l, 20); time.sleep(0.5)
    sq = seq_lines(mk); endl = [l for l in sq if 'ended in state' in l]
    check(g.slots() == (0, 1, 0) and oncommand_calls(mk) == 1 and endl and 'decoy placed' in endl[-1] and
          any('run' in l for l in lines(mk, 'started at step')),
          f'5.2 double-click run: confirmed and placed once | {endl[-1][11:120] if endl else ""}')
    # original Q with no sequencer
    g = restart(g); g.to_movement()
    mk = log_mark(); T('post', 'Q'); time.sleep(2.0)
    check(g.slots() == (0, 1, 0) and not seq_lines(mk), '5.2 original decoy: Q drops it as before (sequencer not involved)')
    return g


def main():
    which = sys.argv[1:] or ['observe', 'negative', 'positive']
    lt = X.log_text()
    if 'CEC_SEQ_DECOY=1' not in lt or 'CEC_MOVE_DIAG=1' not in lt or 'CEC_TEST_HOOKS=1' not in lt:
        sys.exit('needs a session with CEC_TEST_HOOKS=1 CEC_MOVE_DIAG=1 CEC_SEQ_DECOY=1')
    check('movement observer' in lt and 'code verified (read-only)' in lt, 'startup: movement observer code verified')
    check('decoy action (ClassAUManejaSegnuelo' in lt and 'code verified' in lt.split('decoy action (ClassAUManejaSegnuelo')[-1][:120],
          'startup: decoy action code verified')
    g = G5()
    if 'observe' in which or 'negative' in which: g = restart(g)
    if 'observe' in which:
        observe(g); g = restart(g); observe_unreachable(g); g = restart(g)
    if 'negative' in which: g = negative(g)
    if 'positive' in which: g = positive(g)
    T('seq', 0, 'm:CEC_TEST_CONTEXT_STATS'); time.sleep(0.5)
    st = [l for l in X.log_text().splitlines() if 'movement stats:' in l]
    if st:
        print('  ' + st[-1][11:], flush=True)
        m = re.search(r'logic steps observed (\d+), not observed (\d+)', st[-1])
        if m: print(f'  observation: {m.group(1)} logic steps observed, {m.group(2)} not observed (includes the test hook\'s blind steps)')
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'DLL logged no WARNING/FATAL')
    n_ok = sum(X.results)
    print(f'{n_ok}/{len(X.results)} stage 5.1/5.2 checks passed', flush=True)
    for s in notes + C.notes: print('note:', s)
    return 0 if n_ok == len(X.results) else 1


if __name__ == '__main__':
    sys.exit(main())
