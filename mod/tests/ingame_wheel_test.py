"""Automated in-game test of the wheel action cycle (Stage 3.1; Linux host, game running under Wine).

Green Beret action list: [knife (X), pistol (G)]; one wheel detent = one step; up = forward, down = backward,
both wrap.

Preconditions: game/working has the proxy winmm.dll, started with CEC_TEST_HOOKS=1 (the rejection test
needs it; mod/tests/ingame_session.py sets it); Mission 1 is running with the Green Beret selected.
Walk checks need a stable camera: run on the private Xephyr display (CEC_DISPLAY, docs/stage3_testing.md)
or keep the real mouse inside the game window; otherwise they are reported as SKIP, never as PASS.
Inputs: posted to the game window, or injected through Wine's hardware input path (SendInput, like a
physical wheel) by mod/wine_tool.sh cec_sendkey.exe. Game state is read read-only via /proc/<pid>/mem
(tools/scripts/cec_state.py); the DLL log is checked too.

Expectation changes:
  Stage 2 -> 3 (fixed directions replaced by a cycle):
    - "repeated wheel up keeps knife"    -> wheel up from knife advances to pistol (wrap)
    - "repeated wheel down keeps pistol" -> wheel down from pistol goes back to knife (wrap)
    - "rapid alternation ends on the last direction" -> ends on the net number of steps
  Stage 3 -> 3.1 (one physical detent = one step, docs/stage3_wheel_cycling.md):
    - "one message of 3 notches = 3 steps" -> one message = at most one step (Wine merges queued wheel
      input, and desktop scroll scaling turns one detent into 1 or 2 notches)
    - "one message of 2 notches = full turn, nothing" -> one step
    - "8 notches posted at the same instant = unchanged" -> sent 15 ms apart (distinct detents); notches
      with the same input time count as one detent
    - state 5 + wheel towards the armed item is logged as skip:armed-item-not-selectable
  Stage 3 -> 4.3.1 (the wheel calls the game's own OnCommand / Deselect, D48; detected from the DLL log, the old
  expectations still apply with CEC_INTERNAL=0):
    - state 5 + wheel towards the armed item -> back to the armed item through Deselect (state 4); the order
      (action object, internal state, target) is unchanged and the walk continues
    - F1 no longer right-clicks in state 4 after that step (a right-click in state 4 cancels, by the original rules)

Usage: python3 -I mod/tests/ingame_wheel_test.py
"""
import os, re, struct, subprocess, sys, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, 'tools', 'scripts'))  # append: tools/scripts/re.py must not shadow the stdlib re
import cec_state as cs  # noqa: E402

KNIFE, PISTOL = 0x07, 0x01
LOG = os.path.join(ROOT, 'game', 'working', 'cec_mod.log')
KNAP_KNIFE, KNAP_PISTOL = (545, 348), (600, 412)   # knapsack panel (640x480, Mission 1 layout)
# Mission 1 world positions in the Green Beret's starting area (runtime-measured, reachable)
HOME, WEST = (1261.0, 3503.0), (1024.0, 3430.0)  # WEST: nearer point; at (830,3480) a patrol once shot him
ENEMY = 'pat_cond0_0001'                            # patrolling soldier on the road north of the start area
VIEW = (780.0, 2900.0)                              # camera (world at screen 0,0) showing HOME, WEST and the road
results, skipped = [], []


def T(*args):
    try:
        for attempt in range(2):
            r = subprocess.run([os.path.join(ROOT, 'mod', 'wine_tool.sh'), 'cec_sendkey.exe', *map(str, args)],
                               capture_output=True, text=True, check=False, timeout=60)
            # the helper prints 'game pid=...' before it sends anything: no output and a start failure on stderr
            # mean nothing was sent, so one retry is safe (Wine launcher lost the launch; harness, not the mod)
            if r.stdout.strip() or 'did not start' not in r.stderr:
                return r.stdout
            print(f'  note: helper {args[:2]} did not start (Wine launcher); retrying once', flush=True)
        return r.stdout
    except subprocess.TimeoutExpired:
        print(f'  note: helper {args} timed out (Wine launcher); continuing', flush=True)
        return ''


def log_tail(pos):
    with open(LOG, 'rb') as f:
        f.seek(pos)
        return f.read().decode('latin1').replace('\r', '')


def sends(text):
    """items the DLL handed to the game, in order"""
    return re.findall(r'wheel [+-]\d+[^:\n]*: \w+ -> (\w+) \((?:key|OnCommand|Deselect)', text)


def check(name, cond, detail=''):
    results.append((name, bool(cond)))
    print(f"{'PASS' if cond else 'FAIL'}  {name}  {detail}", flush=True)


def skip(name, why):
    skipped.append(name)
    print(f"SKIP  {name}  ({why})", flush=True)


def names(items):
    return [cs.ITEM_NAMES.get(x, x) for x in items]


def main():
    pid = cs.find_pid()
    if not pid:
        print('game not running'); return 2
    m = cs.Mem(pid)
    eng = m.u32(cs.ENGINE_PTR)
    f = cs.fmt

    def st():
        return cs.snapshot(m)

    def unit():
        return st().get('unit')

    def moving(dt=0.4):
        u = unit(); a = cs.unit_pos(m, u); time.sleep(dt); b = cs.unit_pos(m, u)
        return abs(a[0] - b[0]) + abs(a[1] - b[1]) > 1.0

    def wheel(delta, mk=0, wait=0.8):
        T('wheel', delta, 1, 0, mk); time.sleep(wait)
        return st()

    def seq(gap, *tok, wait=1.0):
        T('seq', gap, *tok); time.sleep(wait)
        return st()

    def idle():
        for _ in range(4):
            s = st()
            if s.get('state') == 2:
                return s
            T('rclick', 400, 200); time.sleep(0.8)
        return st()

    def select(item):
        T('post', 'X' if item == KNIFE else 'G'); time.sleep(0.8)
        return st()

    def changes(*tok):
        """posts one seq, samples the panel every 0.3 ms; returns the selection changes as
        (ms, game frames, state, selected type) relative to the first change"""
        ev, stop = [], []

        def run():
            last = None
            while not stop:
                sub = m.u32(m.u32(eng + 0x1428) + 0x380)
                p = m.u32(sub + 0xDC0)
                s_ = (m.u32(eng + 0x34), m.u32(sub + 0xDB4), m.u32(p + 0x20) if p else 0)
                if last is None or s_[1:] != last[1:]:
                    ev.append((time.perf_counter(), s_)); last = s_
                time.sleep(0.0003)
        th = threading.Thread(target=run); th.start(); time.sleep(0.15)
        T('seq', 0, *tok); time.sleep(0.8); stop.append(1); th.join()
        ch = ev[1:]
        return [(round((t - ch[0][0]) * 1000, 1), s_[0] - ch[0][1][0], s_[1], s_[2]) for t, s_ in ch]

    def killed():
        """the Green Beret can be killed by the mission's enemies during walk checks (a game event): panel
        state 1 and, shortly after, the mission-failed sequence (engine mode 5)"""
        s_ = st()
        return s_.get('state') == 1 or s_.get('mode') == 5

    s = st()
    if killed():
        print('precondition failed: the Green Beret is dead (mission failed); start a fresh session:', cs.fmt(s)); return 2
    if s.get('mode') == 4:
        print('precondition failed: the game is paused (P); unpause it first:', cs.fmt(s)); return 2
    if s.get('phase') != 'mission/ally' or s.get('token') != 'COMANDO':
        print('precondition failed: Green Beret not selected:', cs.fmt(s)); return 2
    T('restore'); time.sleep(0.5)
    s = idle()
    check('precondition: Green Beret idle (state 2)', s['state'] == 2, cs.fmt(s))
    start = os.path.getsize(LOG)
    with open(LOG, 'rb') as fh:
        internal = b'(original selection functions)' in fh.read()
    print(f"  wheel delivery: {'original selection functions (OnCommand/Deselect, Stage 4.3)' if internal else 'original hot keys (Stage 3)'}", flush=True)

    # --- A. cycling and wrap-around (posted messages) --------------------------------------------
    s = wheel(120); check('movement mode + up -> knife (first)', s['sel'] == KNIFE and s['state'] == 3, f(s))
    s = wheel(120); check('knife + up -> pistol (forward)', s['sel'] == PISTOL and s['state'] == 3, f(s))
    s = wheel(120); check('pistol + up -> knife (wrap forward)', s['sel'] == KNIFE, f(s))
    s = wheel(-120); check('knife + down -> pistol (wrap backward)', s['sel'] == PISTOL, f(s))
    s = wheel(-120); check('pistol + down -> knife (backward)', s['sel'] == KNIFE, f(s))
    s = idle()
    s = wheel(-120); check('movement mode + down -> pistol (last)', s['sel'] == PISTOL and s['state'] == 3, f(s))

    # --- H. wheel through Wine's hardware input path (as from a physical mouse) ---------------------
    # Under KDE ScrollFactor=1.5 one physical detent arrives as 1 or 2 notches with one input time, and
    # Wine merges what queues up before the game reads its messages. 'h:<delta>x<n>' reproduces that.
    for n in (1, 2, 3):
        idle(); s = seq(0, f'h:120x{n}')
        check(f'hardware wheel, movement mode, one detent up as {n} notch(es) -> first action KNIFE',
              s['state'] == 3 and s['sel'] == KNIFE, f(s))
        idle(); s = seq(0, f'h:-120x{n}')
        check(f'hardware wheel, movement mode, one detent down as {n} notch(es) -> last action PISTOL',
              s['state'] == 3 and s['sel'] == PISTOL, f(s))
    idle()
    got = [seq(0, f'h:120x{n}', wait=0.4)['sel'] for n in (1, 2, 1, 2, 1)]
    check('hardware wheel, 5 detents up (1,2,1,2,1 notches) -> knife, pistol, knife, pistol, knife',
          got == [KNIFE, PISTOL, KNIFE, PISTOL, KNIFE], str(names(got)))
    got = [seq(0, f'h:-120x{n}', wait=0.4)['sel'] for n in (2, 1, 2)]
    check('hardware wheel, 3 detents down (2,1,2 notches) from knife -> pistol, knife, pistol',
          got == [PISTOL, KNIFE, PISTOL], str(names(got)))

    # --- B. message sizes and partial deltas -------------------------------------------------------
    select(KNIFE)
    s = wheel(-240); check('one message of 2 notches = one detent -> pistol (one step)', s['sel'] == PISTOL, f(s))
    s = wheel(360); check('one message of 3 notches = one step -> knife', s['sel'] == KNIFE, f(s))
    p = os.path.getsize(LOG)
    s = seq(0, 'w:120', 'w:120', wait=0.8)
    check('two notches posted at the same instant = one detent -> pistol, one key', s['sel'] == PISTOL and
          len(sends(log_tail(p))) == 1, f(s) + ' ' + str(sends(log_tail(p))))
    s = wheel(60, wait=0.5); check('half notch does nothing yet', s['sel'] == PISTOL, f(s))
    s = wheel(60); check('second half notch completes one step -> knife', s['sel'] == KNIFE, f(s))
    s = wheel(90, wait=0.4); s = wheel(-30, wait=0.4); s = wheel(-90)
    check('direction reversal drops partial remainder (90 up, 120 down -> one step)', s['sel'] == PISTOL, f(s))

    # --- C. rapid input: separate detents 15 ms apart (faster than the 50 ms game frame) ----------
    select(KNIFE)
    p = os.path.getsize(LOG)
    s = seq(15, *['w:120'] * 5, wait=1.2)
    sl = sends(log_tail(p))
    check('5 detents 15 ms apart from knife -> pistol (odd number of steps)', s['sel'] == PISTOL, f(s))
    check('rapid: one key per detent, none lost or duplicated, alternating', len(sl) == 5 and
          all(a != b for a, b in zip(sl, sl[1:])), str(sl))
    s = seq(15, 'w:120', 'w:-120', 'w:120', 'w:120', 'w:-120', 'w:-120', 'w:-120', wait=1.2)
    check('detents with direction changes, net -1 from pistol -> knife', s['sel'] == KNIFE, f(s))
    s = seq(15, *['w:120'] * 8, wait=1.4)
    check('8 detents (even) -> unchanged knife', s['sel'] == KNIFE, f(s))
    check('scrolling never armed/executed an action', s['state'] in (2, 3) and s['armed'] == 0 and s.get('action') is None, f(s))

    # --- D. modifiers ------------------------------------------------------------------------------
    s = wheel(-120, 0x4); check('wheel with Shift held is ignored', s['sel'] == KNIFE, f(s))
    s = wheel(-120, 0x8); check('wheel with Ctrl held is ignored', s['sel'] == KNIFE, f(s))

    # --- E. synchronisation with original controls ----------------------------------------------
    s = select(PISTOL); s = wheel(120)
    check('after original G, wheel up -> knife', s['sel'] == KNIFE, f(s))
    s = select(KNIFE); s = wheel(120)
    check('after original X, wheel up -> pistol', s['sel'] == PISTOL, f(s))
    T('click', *KNAP_KNIFE); time.sleep(0.8); s = st()
    check('original knapsack click selects knife', s['sel'] == KNIFE, f(s))
    s = wheel(-120); check('after knapsack knife click, wheel down -> pistol', s['sel'] == PISTOL, f(s))
    T('click', *KNAP_PISTOL); time.sleep(0.8)
    T('click', *KNAP_KNIFE); time.sleep(0.8)
    s = wheel(120); check('after knapsack pistol->knife clicks, wheel up -> pistol', s['sel'] == PISTOL, f(s))
    s = idle(); check('original right-click returns to movement mode', s['state'] == 2 and s['sel'] == 0, f(s))
    s = wheel(120); check('after right-click, wheel up -> knife (first)', s['sel'] == KNIFE, f(s))
    # ordering: player input and wheel in the same game frame
    p = os.path.getsize(LOG)
    s = seq(20, 'k:G', 'w:120', wait=1.2)
    check('G then wheel up 20 ms later -> knife (wheel applied after the key)', s['sel'] == KNIFE,
          f(s) + ' ' + str(sends(log_tail(p))))
    s = seq(20, 'r:400,200', 'w:120', wait=1.2)
    check('right-click then wheel up 20 ms later -> knife (from movement mode; stale state would give pistol)',
          s['sel'] == KNIFE, f(s))
    s = seq(20, 'w:120', 'k:G', wait=1.2)
    check('wheel up then G 20 ms later -> pistol (player key wins, applied last)', s['sel'] == PISTOL, f(s))
    s = seq(20, 'w:120', 'w:120', 'k:X', 'w:120', wait=1.4)
    check('mixed burst wheel,wheel,X,wheel from pistol -> pistol', s['sel'] == PISTOL, f(s))
    # rapid scrolling right after original input
    select(KNIFE)
    s = seq(15, 'k:G', 'w:120', 'w:120', 'w:120', wait=1.4)
    check('G then 3 fast detents up (pistol -> knife -> pistol -> knife) -> knife', s['sel'] == KNIFE, f(s))
    s = seq(15, 'r:400,200', 'w:-120', 'w:-120', 'w:-120', wait=1.4)
    check('right-click then 3 fast detents down (-> pistol -> knife -> pistol) -> pistol',
          s['state'] == 3 and s['sel'] == PISTOL, f(s))

    # --- L. responsiveness: game frames between the player's input taking effect and the wheel step --
    lat = {}
    for label, toks in [('key G then wheel up', ('k:G', 'w:120')), ('right-click then wheel up', ('r:400,200', 'w:120'))]:
        vals = []
        for _ in range(3):
            select(KNIFE)
            p = os.path.getsize(LOG)
            ch = changes(*toks)
            if len(ch) >= 2:
                vals.append(ch[1][:2])
            elif internal and re.search(r'wheel \+1[^\n]*: (none|PISTOLA) -> CUCHILLO \(OnCommand', log_tail(p)):
                # Stage 4.3: the wheel step followed the applied input so closely (same pass after the frame) that
                # the 0.3 ms sampler never saw the intermediate state; the DLL's line proves the order (the step
                # started from the state the player's input produced: none after the right-click, pistol after G)
                vals.append((0.0, 0))
            else:
                vals.append(None)
        lat[label] = vals
        check(f'responsiveness: {label}: wheel step applied at most 1 game frame after the input',
              all(v is not None and v[1] <= 1 for v in vals),
              ' '.join(f'{v[0]} ms/{v[1]} frame(s)' if v else 'n/a' for v in vals))
    idle()
    p = os.path.getsize(LOG)
    seq(0, 'w:120', wait=0.6)
    ln = [x for x in log_tail(p).splitlines() if re.search(r'wheel \+1.*\((?:key|OnCommand)', x)]
    check('wheel without preceding input: key handed to the game in the same message pass (not deferred)',
          len(ln) == 1 and 'after player input' not in ln[0], ln[0][-90:] if ln else 'no send')

    # --- F. armed actions, walking, enemies (needs a stable camera) ------------------------------
    T('warp', 320, 240)  # on the private Xephyr display this moves only that display's pointer; on a real
    #                      desktop the host pointer wins and the check below decides
    mm = re.search(r'client=(-?\d+),(-?\d+)', T('cursor') or '')
    ptr = (int(mm.group(1)), int(mm.group(2))) if mm else None
    inside = ptr is not None and 8 <= ptr[0] <= 631 and 8 <= ptr[1] <= 471

    def calib():
        T('move', 320, 240); time.sleep(0.25)
        w = cs.cursor_world(m)
        return (w[0] - 320, w[1] - cs.CAM_KY * 240) if w else None

    def to_screen(cam, wx, wy):
        return int(round(wx - cam[0])), int(round((wy - cam[1]) / cs.CAM_KY))

    def steer(bx, by):
        cam = calib()
        for _ in range(8):
            if cam is None:
                break
            dx, dy = bx - cam[0], by - cam[1]
            if abs(dx) < 30 and abs(dy) < 45:
                break
            if abs(dx) >= 30:
                T('sendinput', 'RIGHT' if dx > 0 else 'LEFT', max(50, int(abs(dx) / 0.428 * 0.9)))
            if abs(dy) >= 45:
                T('sendinput', 'DOWN' if dy > 0 else 'UP', max(50, int(abs(dy) / 0.666 * 0.9)))
            time.sleep(0.3); cam = calib()
        return cam

    cam = steer(*VIEW) if inside else None
    stable = False
    if cam:
        time.sleep(1.0); cam2 = calib()
        stable = cam2 is not None and abs(cam2[0] - cam[0]) + abs(cam2[1] - cam[1]) < 2
    why = (f'game pointer at {ptr} (outside the window): camera edge-scrolls' if not inside else
           'camera is moving (a real pointer at a screen edge?)' if not stable else '')

    def warp(x, y):
        # the game re-reads the real cursor position (e.g. after clicks, Stage 4.3 F.12): on the private display the
        # real pointer is moved to the click point too, so the parked pointer cannot redirect the click's pick
        return [f'W:{x},{y}'] if os.environ.get('DISPLAY') == ':73' else []

    def walk_to(wx, wy, timeout=20):
        u = unit(); sx, sy = to_screen(cam, wx, wy); T('seq', 0, *warp(sx, sy), f'v:{sx},{sy}'); T('seq', 0, *warp(sx, sy), f'c:{sx},{sy}')
        t0 = time.time(); time.sleep(1.0)
        while time.time() - t0 < timeout and moving(0.4):
            pass
        p_ = cs.unit_pos(m, u)
        return abs(p_[0] - wx) + abs(p_[1] - wy) < 12

    def sampler(secs):
        out_, stop = [], []

        def run():
            u = unit(); t0 = time.time()
            while not stop and time.time() - t0 < secs:
                s_ = st()
                tg = s_.get('atarget') or 0
                out_.append((time.time(), cs.unit_pos(m, u), s_.get('state'), s_.get('sel'), s_.get('armed'),
                             s_.get('action'), s_.get('astate'), m.cstr(tg + cs.OFF_UNIT_NAME, 24) if tg else None))
                time.sleep(0.02)
        th = threading.Thread(target=run); th.start()
        return out_, lambda: (stop.append(1), th.join())

    def moved(samples, t_lo, t_hi):
        w = [x[1] for x in samples if t_lo <= x[0] <= t_hi]
        return len(w) >= 2 and abs(w[0][0] - w[-1][0]) + abs(w[0][1] - w[-1][1]) > 1.0

    def first(samples, cond):
        return next((x for x in samples if cond(x)), None)

    def ctx(x):
        return (f'state={x[2]} sel={x[3]:#x} armed={x[4]:#x} action={x[5]}/{x[6]} target={x[7]} '
                f'pos=({x[1][0]:.0f},{x[1][1]:.0f})') if x else 'n/a'

    def wait_still(timeout=20):
        t0 = time.time()
        while time.time() - t0 < timeout and moving(0.4):
            pass

    walk_names = [
        'F1 knife walk (ground): wheel down -> pistol over the armed knife (state 5)',
        'F1 ... knife action and its internal state unchanged, walk continues',
        ('F1 ... wheel up in state 5: back to the armed knife (Deselect, state 4); same order, walk continues' if internal else
         'F1 ... wheel up in state 5: nothing sent, logged as armed-item-not-selectable'),
        ('F1 ... wheel up again -> pistol over the knife (state 5); walk still continues' if internal else
         'F1 ... right-click -> armed knife (state 4); wheel up -> pistol again; walk still continues'),
        'F1 ... after the walk ends, right-click + wheel up follow the game state (no stale pending)',
        'F2 knife approach to a living enemy: knife armed against the soldier, walking',
        'F2 ... wheel down -> pistol over it (state 5); action, internal state and target unchanged',
        'F2 ... walk continues after the wheel (no cancellation, no redirection)',
        ('F2 ... wheel up in state 5: back to the armed knife (Deselect); action, internal state and target unchanged'
         if internal else 'F2 ... wheel up in state 5: nothing; same outcome as the original X'),
        'F2 ... rejected selection (test hook: knife key in state 5) detected within one frame, not a timeout',
        'F2 ... after the rejection the next wheel step works (right-click, then wheel up -> pistol)',
        'F2 ... explicit cancellation by the player (2 right-clicks) -> movement mode; wheel down -> pistol',
        'F3 plain move: wheel up -> knife (state 5), Goto unchanged, walk continues',
        'F3 ... after arrival the knife stays selected (state 3); wheel up -> pistol (cycling resumes)',
    ]
    if not (inside and stable):
        for n in walk_names:
            skip(n, why)
    else:
        print(f'  camera calibrated: world at screen origin = ({cam[0]:.0f},{cam[1]:.0f})', flush=True)
        dead_why = 'Green Beret killed by the enemies during the walk checks (game event); fresh session needed'
        idle()
        home_ok = walk_to(*HOME)
        # F1: knife armed on a far ground point
        select(KNIFE)
        sx, sy = to_screen(cam, *WEST)
        p = os.path.getsize(LOG)
        sm, end = sampler(6.0)
        if internal:
            T('seq', 0, *warp(sx, sy), f'c:{sx},{sy}', 'p:1200', 'w:-120', 'p:600', 'w:120', 'p:600', 'w:120')
        else:
            T('seq', 0, *warp(sx, sy), f'c:{sx},{sy}', 'p:1200', 'w:-120', 'p:600', 'w:120', 'p:600', 'r:400,200', 'p:600', 'w:120')
        time.sleep(4.0); end()
        lt = log_tail(p)
        a5 = first(sm, lambda x: x[2] == 5 and x[3] == PISTOL)
        pre = next((x for x in reversed(sm) if a5 and x[0] < a5[0]), None)
        check(walk_names[0], home_ok and a5 is not None and a5[4] == KNIFE and pre is not None and pre[2] == 4,
              ctx(pre) + ' -> ' + ctx(a5))
        check(walk_names[1], a5 is not None and pre is not None and (a5[5], a5[6]) == (pre[5], pre[6]) and
              a5[5] == 'ClassAUAcuchillar' and moved(sm, a5[0], a5[0] + 0.4), ctx(a5))
        a4 = first(sm, lambda x: a5 and x[0] > a5[0] and x[2] == 4)
        if internal:
            check(walk_names[2], a4 is not None and a4[4] == KNIFE and a4[3] == 0 and (a4[5], a4[6]) == (a5[5], a5[6]) and
                  moved(sm, a4[0], a4[0] + 0.4) and '(Deselect' in lt and sends(lt) == ['PISTOLA', 'CUCHILLO', 'PISTOLA'],
                  ctx(a4) + ' ' + str(sends(lt)))
        else:
            check(walk_names[2], 'skip:armed-item-not-selectable' in lt and sends(lt) == ['PISTOLA', 'PISTOLA'], str(sends(lt)))
        a5b = first(sm, lambda x: a4 and x[0] > a4[0] and x[2] == 5 and x[3] == PISTOL)
        check(walk_names[3], a4 is not None and a5b is not None and a5b[5] == 'ClassAUAcuchillar' and
              moved(sm, a5b[0], a5b[0] + 0.4), ctx(a4) + ' / ' + ctx(a5b))
        wait_still()
        s0 = st(); T('rclick', 400, 200); time.sleep(0.8); s1 = st(); p6 = os.path.getsize(LOG); s2 = wheel(120)
        selfh = 'the selected commando himself' in log_tail(p6) and (s2['state'], s2['sel']) == (s1['state'], s1['sel'])
        exp = ((3, KNIFE) if s1['state'] == 2 else (5, PISTOL) if s1['state'] == 4 and s1['armed'] == KNIFE else
               (3, PISTOL if s1['sel'] == KNIFE else KNIFE) if s1['state'] == 3 else None)
        check(walk_names[4], exp is not None and ((s2['state'], s2['sel']) == exp or selfh),
              'arrived: ' + f(s0) + ' | right-click: ' + f(s1) + ' | wheel up: ' + f(s2) +
              (' (pointer over himself: wheel ignored, D138)' if selfh else ''))
        # F2: knife approach to a living enemy (the soldier patrols the road; the walk ends at the forest edge)
        if not killed():
            idle(); walk_to(*HOME); select(KNIFE)
        en = cs.find_units(pid, m, [ENEMY]).get(ENEMY)
        ex, ey = to_screen(cam, *cs.unit_pos(m, en)) if en else (-1, -1)
        t0 = time.time()  # the patrol walks in and out of the view: wait up to 40 s for it to be well inside
        while en and time.time() - t0 < 40 and not killed() and not (40 < ex < 580 and 70 < ey < 450):
            time.sleep(0.5); ex, ey = to_screen(cam, *cs.unit_pos(m, en))
        if killed():
            for n in walk_names[5:]:
                skip(n, dead_why)
        elif not (0 < ex < 600 and 50 < ey < 470):
            for n in walk_names[5:12]:
                skip(n, f'{ENEMY} not on screen ({ex},{ey})')
        else:
            p = os.path.getsize(LOG)
            # aim at the walking soldier: hover where he should be and click only once the game's own unfiltered
            # pick (world mouse +0x130, Stage 4.1) is a patrol soldier; a click that still hit open ground (the
            # knife's act-on-point walk) is a miss by the test, not a mod fault: cancel and aim again (max 4 aims)
            def pick_name():
                try:
                    idx = struct.unpack('<i', m.read(0x7B7328 + 0x130, 4))[0]
                    em = m.u32(0x7B72F0); n_, arr = m.u32(em + 0x1DC), m.u32(em + 0x1E0)
                    if not (0 <= idx < min(n_, 1000)): return None
                    e_ = m.u32(arr + 4 * idx)
                    return m.cstr(e_ + 0x14, 20) if e_ else None
                except Exception:
                    return None

            def aim(deadline):
                while time.time() < deadline:
                    ax, ay = to_screen(cam, *cs.unit_pos(m, en))
                    # the top band of the view (y < 140) gave act-on-point knife orders even with the pick on the
                    # soldier (runtime, every miss); wait for the patrol to come lower
                    if not (40 < ax < 560 and 140 < ay < 420): time.sleep(0.3); continue
                    for dy in (-14, -8, -20, -4):
                        x_, y_ = int(ax), int(ay + dy)
                        if y_ < 140: continue  # the click point itself must be below the top band (4.6 regression)
                        T('seq', 0, *warp(x_, y_), f'v:{x_},{y_}'); time.sleep(0.15)
                        if (pick_name() or '').startswith('pat_'):
                            T('seq', 0, *warp(x_, y_), f'c:{x_},{y_}')
                            return (x_, y_)
                return None

            sm, end = [], (lambda: None)
            for attempt in range(4):
                sm, end = sampler(24.0)
                pt = aim(time.time() + 20.0)
                t_aim, hit = time.time(), None
                while pt and time.time() - t_aim < 1.2 and not hit:
                    time.sleep(0.05)
                    hit = first(list(sm), lambda x: x[2] == 4 and x[4] == KNIFE and x[6] == 3 and (x[7] or '').startswith('pat_'))
                if hit or attempt == 3:
                    break
                end()
                print(f'  F2: aim {attempt + 1} at {pt} did not reach the walking soldier; cancelling and aiming again', flush=True)
                T('rclick', 400, 200); time.sleep(0.8); T('rclick', 400, 200); time.sleep(0.8)
                idle(); select(KNIFE)
            T('seq', 0, 'p:200', 'w:-120', 'p:500', 'w:120')
            time.sleep(3.5); end()
            lt = log_tail(p)
            # judged just before the wheel takes effect: right after the click the game briefly shows the
            # knife action in internal state 1 without a target, then state 3 with the target (runtime)
            a5 = first(sm, lambda x: x[2] == 5 and x[3] == PISTOL)
            a4 = next((x for x in reversed(sm) if x[2] == 4 and x[4] == KNIFE and (a5 is None or x[0] < a5[0])), None)
            a4s = first(sm, lambda x: x[2] == 4 and x[4] == KNIFE)
            check(walk_names[5], a4 is not None and a4[5] == 'ClassAUAcuchillar' and a4[6] == 3 and
                  (a4[7] or '').startswith('pat_') and a4s is not None and moved(sm, a4s[0], a4[0]), ctx(a4))
            pre = next((x for x in reversed(sm) if a5 and x[0] < a5[0]), None)
            check(walk_names[6], a5 is not None and pre is not None and (a5[5], a5[6], a5[7]) == (pre[5], pre[6], pre[7]),
                  ctx(pre) + ' -> ' + ctx(a5))
            # 1.0 s window: after a re-aim the Green Beret can already be close to the soldier and step only briefly
            w_ = [x[1] for x in sm if a5 and a5[0] <= x[0] <= a5[0] + 1.0]
            d_ = abs(w_[0][0] - w_[-1][0]) + abs(w_[0][1] - w_[-1][1]) if len(w_) >= 2 else 0.0
            walking_before = a5 is not None and moved(sm, a5[0] - 1.0, a5[0])
            if a5 is not None and not walking_before and not moved(sm, a5[0], a5[0] + 1.0):
                # the game had already paused the approach before the wheel (seen with the patrol at some route
                # points, also with the Stage 3 hot keys): nothing to continue; judge only that the order survived
                skip(walk_names[7], 'the Green Beret was not walking in the second before the wheel (approach paused by '
                     'the game, also seen in Stage 3 hot-key mode); order unchanged: ' + ctx(a5))
            else:
                check(walk_names[7], a5 is not None and moved(sm, a5[0], a5[0] + 1.0), ctx(a5) + f' moved {d_:.1f} in 1.0 s')
            last = sm[-1] if sm else None
            if internal:
                check(walk_names[8], '(Deselect' in lt and last is not None and pre is not None and last[2] == 4 and
                      last[3] == 0 and last[4] == KNIFE and (last[5], last[6], last[7]) == (pre[5], pre[6], pre[7]),
                      ctx(pre) + ' -> ' + ctx(last))
                wheel(-120, wait=0.4)  # pistol over the knife again (state 5) for the rejection check
            else:
                check(walk_names[8], 'skip:armed-item-not-selectable' in lt and last is not None and last[2] == 5 and
                      last[3] == PISTOL and last[5] == 'ClassAUAcuchillar', ctx(last))
            p = os.path.getsize(LOG)
            T('force', 'X', KNIFE); time.sleep(0.6)
            lt = log_tail(p)
            mm = re.search(r'test hook: forced key X[^\n]*\n(?:[^\n]*\n)*?[^\n]*CUCHILLO was not selected by the game', lt)
            s = st()
            check(walk_names[9], mm is not None and 'not applied within' not in lt and s['state'] == 5 and s['sel'] == PISTOL,
                  re.sub(r'\s+', ' ', lt.strip())[-260:])
            T('rclick', 400, 200); time.sleep(0.8)
            p = os.path.getsize(LOG)
            s = wheel(120)
            check(walk_names[10], s['state'] == 5 and s['sel'] == PISTOL and sends(log_tail(p)) == ['PISTOLA'], f(s))
            T('rclick', 400, 200); time.sleep(0.8); T('rclick', 400, 200); time.sleep(0.8)
            s1 = st(); s = wheel(-120)
            check(walk_names[11], s1['state'] == 2 and s1.get('action') is None and s['state'] == 3 and s['sel'] == PISTOL,
                  f(s1) + ' -> ' + f(s))
        # F3: plain move with the wheel during the walk, then completion
        if not killed():
            idle(); walk_to(*HOME)
    if inside and stable and not killed():
        sx, sy = to_screen(cam, *WEST)
        sm, end = sampler(4.0)
        T('seq', 0, *warp(sx, sy), f'c:{sx},{sy}', 'p:1200', 'w:120')
        time.sleep(3.0); end()
        a5 = first(sm, lambda x: x[2] == 5 and x[3] == KNIFE)
        check(walk_names[12], a5 is not None and a5[5] == 'ClassAUGoto' and moved(sm, a5[0], a5[0] + 0.4), ctx(a5))
        wait_still()
        s = st(); p6 = os.path.getsize(LOG); s2 = wheel(120)
        # Stage 6.2 (D138): he arrives under the pointer; over the selected commando himself the wheel is ignored by design
        selfh = 'the selected commando himself' in log_tail(p6) and s2['sel'] == s['sel']
        check(walk_names[13], s['state'] == 3 and s['sel'] == KNIFE and (s2['sel'] == PISTOL or selfh),
              f(s) + ' -> ' + f(s2) + (' (pointer over himself: wheel ignored, D138)' if selfh else ''))
        idle(); walk_to(*HOME)
    if killed():
        print('ABORT: the Green Beret was killed by the enemies (game event, not a mod fault); remaining checks not run')
        for n in ('other commando / reselect / menu checks',):
            skip(n, 'Green Beret killed (game event)')
        ok = all(c for _, c in results)
        print(f"\n{sum(c for _, c in results)}/{len(results)} in-game checks passed, {len(skipped)} skipped")
        return 0 if ok else 1
    idle()

    # --- G. other commando, menus -----------------------------------------------------------------
    T('click', 95, 20); time.sleep(1.0); s2 = st()
    if s2.get('phase') == 'mission/ally' and s2.get('token') != 'COMANDO':
        before = (s2['state'], s2['sel'])
        # Stage 5.7 (D121): the Marine and the Driver have their own weapon lists; other commandos are not supported
        lists = {'LANCHERO': (0x07, 0x01, 0x48), 'CONDUC': (0x01, 0x20)}
        own = lists.get(s2.get('token'))
        s3a = wheel(120); s3 = wheel(-120)
        if own and before[0] == 2:
            check(f"other commando ({s2.get('token')}): wheel cycles his own list (up -> 0x{own[0]:x}, down -> 0x{own[-1]:x})",
                  s3a['sel'] == own[0] and s3['sel'] == own[-1], f(s3a) + ' -> ' + f(s3))
        else:
            check(f"other commando ({s2.get('token')}): wheel does nothing", (s3['state'], s3['sel']) == before, f(s3))
    else:
        check('select second commando via portrait', False, f(s2))
    T('post', 1); time.sleep(1.0); s = st()
    check('back to Green Beret', s.get('token') == 'COMANDO', f(s))
    s = wheel(-120); check('wheel works again after reselecting (down -> pistol)', s.get('sel') == PISTOL, f(s))
    idle()
    T('post', 'ESC'); time.sleep(1.5); s = st()
    if s.get('mode') == 1:
        mp = os.path.getsize(LOG)
        before = s.get('sel')
        wheel(120); s = wheel(-120)
        check('menu open: wheel sends nothing and selection is unchanged', not sends(log_tail(mp)) and s.get('sel') == before, f(s))
        T('post', 'ESC'); time.sleep(1.5); s = st()
        check('menu closed again: gameplay mode', s.get('gameplay') is True, f(s))
    else:
        check('ESC opens in-game menu (mode 1)', False, f(s))

    log = log_tail(start)
    print('\n--- DLL log during test (debug lines omitted) ---\n' +
          '\n'.join(x for x in log.strip().splitlines() if 'wheel msg:' not in x and 'applied by the game' not in x))
    check('DLL logged no WARNING (no pending timeout, nothing stuck)', 'WARNING' not in log and 'FATAL' not in log)
    unexpected = [ln for ln in log.splitlines() if 'was not selected by the game' in ln and 'CUCHILLO' not in ln]
    check('no rejected selection other than the deliberate test-hook one', not unexpected, str(unexpected[:2]))
    if lat:
        print('responsiveness samples (ms, game frames after the input took effect):', lat)
    ok = all(c for _, c in results)
    print(f"\n{sum(c for _, c in results)}/{len(results)} in-game checks passed"
          + (f", {len(skipped)} skipped (run on the private display, docs/stage3_testing.md)" if skipped else ''))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
