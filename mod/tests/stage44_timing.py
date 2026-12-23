#!/usr/bin/env python3
"""Stage 4.4 cursor-transition timing (test game only: working copy, cec-test prefix, private display :73).

Measures, for quick pointer sweeps between a living soldier and ordinary terrain, on one wall clock:
  physical pointer movement   the DLL's 'tm: move' lines (each WM_MOUSEMOVE as it reaches the game window)
  target detection            'tm: target' (the context step's live target at the DLL's newest pointer position)
  contextual decision / call  'tm: decision' (OnCommand / Deselect)
  cursor state update         'tm: cursor' (the game's cursor record, seen at the start of the next message)
  frame boundaries            'tm: input applied' (the game ran a frame and applied its input queue)
  actual presentation         an ffmpeg x11grab recording of the private display (the game draws its own cursor
                              into its frame; recorded without X's pointer), classified against reference patches
  click processing / result   'tm: button', the DLL's click line and the order the click produced
Needs a session started with CEC_TEST_HOOKS=1 CEC_TARGET_DIAG=1 CEC_TIMING_DIAG=1 (and CEC_CTX_MOTION=0 for the
Stage 4.3 rule). Never shoots; knife orders are cancelled with the player's right-click straight away.
    python3 -I mod/tests/stage44_timing.py [sweeps|clicks|all] [label]
"""
import os, re, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage42_experiments as X  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since  # noqa: E402

KNIFE = C.KNIFE
OUT = os.path.join(C.ROOT, 'logs')
PATCH = 40   # patch side (px) around a point, top-left at point - 8 (cursor sprites hang down-right of the hotspot)


def tm(mark):
    """parsed 'tm:' lines since mark: (kind, wall_s, text)"""
    out = []
    for l in log_since(mark).splitlines():
        m = re.search(r'\] tm: (\w+).* w=(\d+\.\d+)', l)
        if m: out.append((m.group(1), float(m.group(2)), l.split('] tm: ', 1)[1]))
    return out


# ------------------------------------------------------------------------------------------------ display capture

class Rec:
    """ffmpeg x11grab of a small region of :73 (screen == game client here), raw RGB frames + wall-clock stamps"""
    def __init__(self, x, y, w=PATCH, h=PATCH, secs=2.0, fps=100):
        self.w, self.h = w, h
        self.raw = os.path.join('/tmp', f'cec_rec_{os.getpid()}.raw')
        self.p = subprocess.Popen(['ffmpeg', '-hide_banner', '-loglevel', 'info', '-y', '-f', 'x11grab', '-draw_mouse', '0',
                                   '-framerate', str(fps), '-video_size', f'{w}x{h}', '-i', f':73+{x},{y}',
                                   '-frames:v', str(int(secs * fps)), '-fps_mode', 'passthrough', '-copyts',
                                   '-vf', 'showinfo', '-f', 'rawvideo', '-pix_fmt', 'rgb24',
                                   self.raw], stderr=subprocess.PIPE, text=True)

    def frames(self):
        _, err = self.p.communicate(timeout=30)
        ts = [float(m.group(1)) for m in re.finditer(r'pts_time:([0-9.]+)', err)]
        data = open(self.raw, 'rb').read(); os.remove(self.raw)
        n = self.w * self.h * 3
        fr = [data[i * n:(i + 1) * n] for i in range(len(data) // n)]
        return list(zip(ts, fr))


def grab(x, y, w=PATCH, h=PATCH):
    r = subprocess.run(['ffmpeg', '-loglevel', 'error', '-f', 'x11grab', '-draw_mouse', '0', '-video_size', f'{w}x{h}',
                        '-i', f':73+{x},{y}', '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'],
                       capture_output=True)
    return r.stdout


def sad(a, b):
    return sum(abs(p - q) for p, q in zip(a, b)) if len(a) == len(b) else 1 << 60


def classify(frame, refs):
    return min(refs, key=lambda k: sad(frame, refs[k]))


# ------------------------------------------------------------------------------------------------ helpers

def path(a, b, n):
    return [(round(a[0] + (b[0] - a[0]) * i / n), round(a[1] + (b[1] - a[1]) * i / n)) for i in range(1, n + 1)]


def sweep_tokens(a, b, n, dt):
    toks = []
    for x, y in path(a, b, n):
        toks += [f'W:{x},{y}', f'v:{x},{y}', f'p:{dt}']
    return toks[:-1]


def inside(rect, x, y):
    return rect[0] <= x < rect[0] + rect[2] and rect[1] <= y < rect[1] + rect[3]


def client_rect(g, e):
    r = g.rect(e)
    x0, y0 = g.to_client(r[0], r[1]); x1, y1 = g.to_client(r[0] + r[2], r[1] + r[3])
    return (x0, y0, x1 - x0, y1 - y0)


def refs_at(g, P, sp, E):
    """reference patches at P: no cursor there, arrow, knife (X over ground)"""
    x, y = P[0] - 8, P[1] - 8
    g.to_movement()
    g.hover(P[0] + 150, P[1] + 60, 0.4); none = grab(x, y)
    g.hover(*P, 0.4); arrow = grab(x, y)
    T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE); time.sleep(0.25); knife = grab(x, y)
    g.cancel(); g.hover(*P, 0.3)
    return {'none': none, 'arrow': arrow, 'knife': knife}


def presented(frames, refs):
    """[(wall, class)] with consecutive duplicates removed"""
    seq = []
    for t, f in frames:
        c = classify(f, refs)
        if not seq or seq[-1][1] != c: seq.append((t, c))
    return seq


# ------------------------------------------------------------------------------------------------ sweeps

def sweep(g, E, sp, gp, label, frm, to, n, dt, refs, rect, towards_ground):
    """one sweep; returns a dict of times (ms) relative to the geometric crossing of the soldier's rectangle"""
    C.G.hover(g, *frm, 0.6)
    if towards_ground and g.snap().get('sel') != KNIFE:
        return {'label': label, 'error': f'not knife over the soldier before the sweep ({g.snap().get("sel")})'}
    rec = Rec(to[0] - 8, to[1] - 8, secs=3.5); time.sleep(0.5)
    mk = log_mark()
    T('seq', 0, *sweep_tokens(frm, to, n, dt))
    frames = rec.frames()
    L = tm(mk)
    moves = [(w, tuple(map(int, re.match(r'move (-?\d+),(-?\d+)', s).groups()))) for k, w, s in L if k == 'move']
    if not moves: return {'label': label, 'error': 'no moves logged'}
    t0 = moves[0][0]
    cross = next((w for w, (x, y) in moves if inside(rect, x, y) == (not towards_ground)), None)
    arrive = moves[-1][0]
    newcls = 'ground' if towards_ground else 'enemy-alive'
    detect = next((w for k, w, s in L if k == 'target' and s.startswith(f'target {newcls}')), None)
    decision = next((w for k, w, s in L if k == 'decision'), None)
    want = 'CUR_ARROW' if towards_ground else 'CUR_CUCHILLO'
    cur = next((w for k, w, s in L if k == 'cursor' and s.startswith(f'cursor {want}')), None)
    applied = [w for k, w, s in L if k == 'input' and cross and w >= cross]
    seq = presented([(t, f) for t, f in frames], refs)
    # at the end point: first frame with any cursor there, first frame with the expected cursor there
    end_cls = 'arrow' if towards_ground else 'knife'
    first_here = next((t for t, c in seq if c != 'none'), None)
    first_ok = next((t for t, c in seq if c == end_cls), None)
    wrong_here = [c for t, c in seq if c not in ('none', end_cls)]
    ms = lambda t: None if t is None or cross is None else round((t - cross) * 1000)
    r = {'label': label, 'moves': len(moves), 'sweep_ms': round((arrive - t0) * 1000), 'arrive': ms(arrive),
         'detect': ms(detect), 'decision': ms(decision), 'cursor_record': ms(cur),
         'frames_to_cursor': len([w for w in applied if cur and w <= cur]),
         'presented_at_end': ms(first_ok), 'cursor_first_at_end': ms(first_here),
         'other_cursor_at_end_first': wrong_here[0] if wrong_here else None, 'presentation': [(ms(t), c) for t, c in seq]}
    g.to_movement()
    return r


def sweeps(g, E, sp, gp, label):
    print(f'== sweeps ({label})', flush=True)
    v = E[C.SENTRY]; rect = client_rect(g, v)
    print(f'  sentry rect (client) {rect}, sentry point {sp}, ground point {gp}', flush=True)
    refs_g = refs_at(g, gp, sp, E)
    res = []
    for n, dt in ((6, 10), (12, 10), (30, 10)):
        r = sweep(g, E, sp, gp, f'{label} enemy->terrain {n}x{dt}ms', sp, gp, n, dt, refs_g, rect, True)
        res.append(r); show(r)
    # terrain -> enemy: references at the sentry point (arrow there: the right-click lock keeps it; knife: automatic)
    g.to_movement(); g.hover(*sp, 0.6)
    knife_sp = grab(sp[0] - 8, sp[1] - 8)
    T('seq', 0, f'W:{sp[0]},{sp[1]}', f'r:{sp[0]},{sp[1]}'); time.sleep(0.5)
    arrow_sp = grab(sp[0] - 8, sp[1] - 8)
    g.hover(sp[0] + 150, sp[1] + 60, 0.4); none_sp = grab(sp[0] - 8, sp[1] - 8)
    refs_s = {'none': none_sp, 'arrow': arrow_sp, 'knife': knife_sp}
    for n, dt in ((6, 10), (12, 10)):
        r = sweep(g, E, sp, gp, f'{label} terrain->enemy {n}x{dt}ms', gp, sp, n, dt, refs_s, rect, False)
        res.append(r); show(r)
    return res


def show(r):
    if 'error' in r: print(f"  {r['label']}: {r['error']}", flush=True); return
    print(f"  {r['label']}: sweep {r['sweep_ms']} ms ({r['moves']} moves); from crossing: arrive {r['arrive']}, "
          f"detect {r['detect']}, decision {r['decision']}, cursor record {r['cursor_record']} "
          f"({r['frames_to_cursor']} frame(s)), presented at the end point {r['presented_at_end']} "
          f"(first cursor there {r['cursor_first_at_end']}, wrong cursor there first: {r['other_cursor_at_end_first']})",
          flush=True)
    print(f"     presentation: {r['presentation']}", flush=True)


# ------------------------------------------------------------------------------------------------ clicks

REACH = {}


def reachable_ground(g, E, sp):
    """a client point near the sentry that the DLL classifies as ground AND where a Move click starts a Goto (the
    ground right next to the sentry can be unreachable: the game then creates no Goto). The walk is cancelled with
    the player's right-click straight away."""
    c = E['COMANDO']
    if REACH.get('off'):
        x, y = sp[0] + REACH['off'][0], sp[1] + REACH['off'][1]
        if 40 < x < 480 and 80 < y < 380: return (x, y)
    cp = g.pos(c); cx, cy = g.to_client(int(cp[0]), int(cp[1] / C.KY))
    dx, dy = cx - sp[0], cy - sp[1]; n = max(1.0, (dx * dx + dy * dy) ** 0.5)
    for dist in (110, 140, 90, 170):
        for rot in (0, 25, -25, 50, -50):
            import math
            a = math.atan2(dy, dx) + math.radians(rot)
            x, y = int(sp[0] + dist * math.cos(a)), int(sp[1] + dist * math.sin(a))
            if not (40 < x < 480 and 80 < y < 380): continue
            mk = log_mark(); g.hover(x, y, 0.45)
            ln = [l for l in log_since(mk).splitlines() if '] target:' in l]
            if not (ln and 'target: ground (live ground)' in ln[-1]): continue
            g.to_movement(); p0 = g.pos(c)
            T('seq', 0, f'W:{x},{y}', f'c:{x},{y}')
            s, _ = g.wait(lambda s: s.get('action') == 'ClassAUGoto', 1.0)
            ok = s.get('action') == 'ClassAUGoto'
            g.cancel()
            if ok:
                REACH['off'] = (x - sp[0], y - sp[1])
                return (x, y)
    return None


def clicks(g, E, sp, gp, label):
    """quick sweep from the soldier to terrain, then a click on terrain at different points of the transition"""
    print(f'== clicks during the transition ({label})', flush=True)
    rows = []
    c = E['COMANDO']
    home = g.pos(c)

    def walk_home():
        """a trial's order may walk the Green Beret: walk him back (Move click on his start point), re-centre"""
        if abs(g.pos(c)[0] - home[0]) + abs(g.pos(c)[1] - home[1]) <= 8: return
        g.to_movement(); g.centre_on(c)
        hx, hy = g.to_client(int(home[0]), int(home[1] / C.KY))
        T('seq', 0, f'W:{hx},{hy}', f'c:{hx},{hy}'); time.sleep(0.4)
        t0 = time.time()
        while time.time() - t0 < 12:
            a_ = g.pos(c); time.sleep(0.3); b_ = g.pos(c)
            if abs(a_[0] - b_[0]) + abs(a_[1] - b_[1]) < 0.5: break
        g.to_movement(); g.centre_on(E[C.SENTRY])

    for d in (None, 0, 20, 50, 100, 200):
        walk_home()
        sp = g.on_screen(E[C.SENTRY]) or sp
        gp = reachable_ground(g, E, sp)
        if not gp: print('  no reachable ground point near the sentry; trial skipped'); continue
        g.rest = gp
        g.to_movement(); g.hover(*sp, 0.6)
        if g.snap().get('sel') != KNIFE: print('  not knife over the soldier; skipped'); continue
        toks = sweep_tokens(sp, gp, 8, 10)
        if d is None:   # click at the first terrain point on the way, mid-sweep, while still moving
            mid = path(sp, gp, 8)[3]
            toks = sweep_tokens(sp, mid, 4, 10) + ['p:10', f'c:{mid[0]},{mid[1]}']
        else:
            toks += ([f'p:{d}'] if d else []) + [f'c:{gp[0]},{gp[1]}']
        refs = REACH.get('refs')
        if not refs or REACH.get('refs_at') != gp:
            refs = REACH['refs'] = refs_at(g, gp, sp, E); REACH['refs_at'] = gp
            g.to_movement(); g.hover(*sp, 0.6)
        cpt = gp if d is not None else path(sp, gp, 8)[3]
        rec = Rec(cpt[0] - 8, cpt[1] - 8, secs=3.5); time.sleep(0.5)
        p0 = g.pos(c)
        mk = log_mark(); T('seq', 0, *toks)
        s = g.sample_order(0.8)
        frames = rec.frames()
        p1 = g.pos(c)
        walked = round(abs(p1[0] - p0[0]) + abs(p1[1] - p0[1]), 1)
        L = tm(mk)
        cl = [l for l in C.click_lines(mk) if 'cursor drawn=' in l]
        btn = next((w for k, w, x in L if k == 'button'), None)
        bl = next((x for k, w, x in L if k == 'button'), '')
        mt = re.search(r' t=(\d+) .*message time (\d+)', bl)
        posted = btn - (int(mt.group(1)) - int(mt.group(2))) / 1000 if mt else None
        if d is None: seen = '?'   # mid-sweep point: references were taken at the end point
        else:
            before = [f for f in frames if posted and f[0] <= posted]
            seen = classify(before[-1][1], refs) if before else '?'
            seen = {'arrow': 'arrow (Move)', 'knife': 'knife'}.get(seen, seen)
        dec = next((w for k, w, x in L if k == 'decision'), None)
        drawn = re.search(r'cursor drawn=(\S+)', cl[0]).group(1) if cl else '?'
        verdict = re.search(r'\| (consistent|EARLY|MISMATCH)', cl[0]).group(1) if cl else '-'
        order = s.get('action'); astate = s.get('astate')
        what = 'Move (Goto)' if order == 'ClassAUGoto' else 'nothing running' if not order else ('knife act-on-point walk' if order == 'ClassAUAcuchillar' and astate == 2 else f'{order}/{astate}')
        what += f' (unit moved {walked})'
        dseen = dll_seen(cl)
        rows.append((d, what, drawn, verdict, None if dec is None or btn is None else round((btn - dec) * 1000), seen, dseen))
        print(f"  click {'mid-sweep' if d is None else f'{d:>3} ms after arrival'}: executed {what}; on screen {seen}; DLL seen {dseen[0]}{' (boundary)' if dseen[1] else ''}; record {drawn}; "
              f"{verdict}; decision {'before' if dec and btn and dec < btn else 'after' if dec else 'none'} the click"
              f"{'' if rows[-1][4] is None else f' ({rows[-1][4]} ms)'}", flush=True)
        g.cancel()
    return rows


def dll_seen(cl):
    """Stage 4.5: the DLL's presented-cursor rating of the click: ('knife' | 'arrow' | 'pistol' | name | '?', boundary)"""
    if not cl: return ('?', False)
    m = re.search(r'seen=(\S+?)( \(boundary)?[:\s]', cl[0])
    if not m: return ('?', False)
    n = m.group(1)
    k = 'knife' if 'CUCHILLO' in n else 'arrow' if 'ARROW' in n else 'pistol' if 'PISTOLA' in n else n
    return (k, bool(m.group(2)))


def seen_validation(g, E, sp, gp, label, rounds=2):
    """Stage 4.5 (F.15): the DLL's presented cursor at each click against the screen capture"""
    agree = disagree = boundary = unknown = 0
    detail = []
    for r in range(rounds):
        for row in clicks_to_enemy(g, E, sp, gp, label):
            screen, (dll, b) = row[2], row[6]
            if screen not in ('knife', 'arrow') or dll == '?': unknown += 1; continue
            if b: boundary += 1
            if screen == dll: agree += 1
            else: disagree += 1; detail.append(f'terrain->enemy {row[0]} ms: screen {screen}, DLL {dll}{" (boundary)" if b else ""}')
        for row in clicks(g, E, sp, gp, label):
            screen = {'arrow (Move)': 'arrow'}.get(row[5], row[5]); dll, b = row[6]
            if screen not in ('knife', 'arrow') or dll == '?': unknown += 1; continue
            if b: boundary += 1
            if screen == dll: agree += 1
            else: disagree += 1; detail.append(f'enemy->terrain {row[0]} ms: screen {screen}, DLL {dll}{" (boundary)" if b else ""}')
    print(f'  presented cursor vs screen: {agree} agree, {disagree} disagree ({boundary} rated boundary), {unknown} not comparable', flush=True)
    for d in detail: print('   ', d)
    check(disagree == 0 or all('(boundary)' in d for d in detail),
          f'the DLL\'s presented cursor matches the captured screen at every click ({agree} agree, {disagree} disagree, all disagreements rated boundary: {all("(boundary)" in d for d in detail)})')


def clicks_to_enemy(g, E, sp, gp, label):
    """quick sweep from terrain onto the soldier, then a click on him at different points of the transition. A knife
    order on the soldier is cancelled with the player's right-click straight away (the Green Beret is far away)."""
    print(f'== clicks during the terrain->enemy transition ({label})', flush=True)
    v = E[C.SENTRY]
    g.to_movement(); g.hover(*sp, 0.6)
    if g.snap().get('sel') != KNIFE: print('  no automatic knife over the soldier; skipped'); return []
    knife = grab(sp[0] - 8, sp[1] - 8)
    T('seq', 0, f'W:{sp[0]},{sp[1]}', f'r:{sp[0]},{sp[1]}'); time.sleep(0.5)   # player's right-click: arrow kept here
    arrow = grab(sp[0] - 8, sp[1] - 8)
    g.hover(sp[0] + 150, sp[1] + 60, 0.4); none = grab(sp[0] - 8, sp[1] - 8)
    refs = {'none': none, 'arrow': arrow, 'knife': knife}
    rows = []
    for d in (0, 20, 50, 80, 100, 150, 200):
        g.to_movement(); g.hover(*gp, 0.6)
        toks = sweep_tokens(gp, sp, 6, 10) + ([f'p:{d}'] if d else []) + [f'c:{sp[0]},{sp[1]}']
        rec = Rec(sp[0] - 8, sp[1] - 8, secs=3.5); time.sleep(0.5)
        mk = log_mark(); T('seq', 0, *toks)
        s = g.sample_order(0.6)
        frames = rec.frames()
        g.cancel()
        L = tm(mk)
        btn = next((w for k, w, x in L if k == 'button'), None)
        bl = next((x for k, w, x in L if k == 'button'), '')
        dec = next((w for k, w, x in L if k == 'decision'), None)
        mt = re.search(r' t=(\d+) .*message time (\d+)', bl)
        posted = btn - (int(mt.group(1)) - int(mt.group(2))) / 1000 if mt else None
        before = [f for f in frames if posted and f[0] <= posted]
        seen = classify(before[-1][1], refs) if before else '?'
        cl = [l for l in C.click_lines(mk) if 'cursor drawn=' in l]
        drawn = re.search(r'cursor drawn=(\S+)', cl[0]).group(1) if cl else '?'
        verdict = re.search(r'\| (consistent|EARLY|MISMATCH)', cl[0]).group(1) if cl else '-'
        order, astate, tgt = s.get('action'), s.get('astate'), s.get('atarget')
        what = ('knife on the soldier' if order == 'ClassAUAcuchillar' and tgt == v else
                'Move (Goto)' if order == 'ClassAUGoto' else f'{order}/{astate}')
        agree = (seen == 'knife') == (what == 'knife on the soldier') if seen in ('knife', 'arrow') else None
        dseen = dll_seen(cl)
        rows.append((d, what, seen, drawn, verdict, agree, dseen))
        print(f"  click {d:>3} ms after arrival: executed {what}; on screen {seen}; DLL seen {dseen[0]}{' (boundary)' if dseen[1] else ''}; record {drawn}; {verdict}; "
              f"decision {'%d ms before the click' % round((btn - dec) * 1000) if dec and btn and dec < btn else 'after/none'}"
              f"{'' if agree is None else ('; screen agrees' if agree else '; SCREEN DISAGREES')}", flush=True)
    return rows


def grace(g, E, sp, gp, label):
    """Stage 4.4 hysteresis experiment (run once per CEC_GRACE_MS session): leaving the soldier, brief excursions off
    his silhouette, and clicks on terrain shortly after leaving"""
    print(f'== hysteresis ({label})', flush=True)
    v = E[C.SENTRY]; rect = client_rect(g, v)
    gp = reachable_ground(g, E, sp) or gp
    g.rest = gp
    refs = refs_at(g, gp, sp, E)
    out = {}
    # a) leaving the soldier: decision and on-screen Move after the crossing
    dec, pres = [], []
    for i in range(3):
        r = sweep(g, E, sp, gp, f'{label} leave', sp, gp, 12, 10, refs, rect, True)
        if 'error' in r: continue
        dec.append(r['decision']); pres.append(r['presented_at_end'])
    out['leave_decision_ms'] = dec; out['leave_presented_ms'] = pres
    print(f'  leaving the soldier (12 x 10 ms sweep): decision after the crossing {dec} ms; Move on screen at the end point {pres} ms', flush=True)
    # b) brief excursions off the silhouette (terrain just right of his rectangle), pistol chosen with the wheel
    off = (rect[0] + rect[2] + 6, sp[1])
    for dur in (30, 60, 100, 150, 250):
        g.to_movement(); g.hover(*gp, 0.3); g.hover(*sp); g.wait(lambda s: s.get('sel') in (KNIFE, C.PISTOL))
        if g.snap().get('sel') != C.PISTOL:
            T('wheel', -120, 1, 0, 0); g.wait(lambda s: s.get('sel') == C.PISTOL)
        time.sleep(0.3)
        mk = log_mark()
        for k in range(3):
            T('seq', 0, f'W:{off[0]},{off[1]}', f'v:{off[0]},{off[1]}', f'p:{dur}', f'W:{sp[0]},{sp[1]}', f'v:{sp[0]},{sp[1]}')
            time.sleep(0.7)
        L = tm(mk); cl = C.calls(mk)
        flips = len([1 for k_, w, x in L if k_ == 'cursor'])
        final = g.snap().get('sel')
        out[f'excursion_{dur}'] = (len(cl), flips, final)
        print(f'  3 excursions of {dur:>3} ms off the soldier (pistol remembered): {len(cl)} automatic calls, {flips} cursor '
              f'record changes, final selection {"PISTOLA" if final == C.PISTOL else final}', flush=True)
        # forget the pistol for the next part: wheel back to the knife on the soldier
    g.hover(*sp); g.wait(lambda s: s.get('sel') in (KNIFE, C.PISTOL))
    if g.snap().get('sel') == C.PISTOL: T('wheel', 120, 1, 0, 0); g.wait(lambda s: s.get('sel') == KNIFE)
    # c) click on terrain 50/100/150 ms after leaving the soldier (knife there by default)
    rows = []
    for d in (50, 100, 150):
        g.to_movement(); g.hover(*sp, 0.6)
        if g.snap().get('sel') != KNIFE: continue
        toks = sweep_tokens(sp, gp, 8, 10) + [f'p:{d}', f'c:{gp[0]},{gp[1]}']
        mk = log_mark(); T('seq', 0, *toks)
        s = g.sample_order(0.8)
        order, astate = s.get('action'), s.get('astate')
        what = 'Move (Goto)' if order == 'ClassAUGoto' else 'knife walk to the terrain point' if order == 'ClassAUAcuchillar' else f'{order}'
        cl = [l for l in C.click_lines(mk) if 'cursor drawn=' in l]
        verdict = re.search(r'\| (consistent|EARLY|MISMATCH)', cl[0]).group(1) if cl else '-'
        rows.append((d, what, verdict))
        print(f'  click on terrain {d:>3} ms after arriving there: executed {what} ({verdict})', flush=True)
        g.cancel()
    out['clicks'] = rows
    mk = log_mark(); T('seq', 0, 'm:CEC_TEST_CONTEXT_STATS'); time.sleep(0.4)
    st = [l for l in log_since(mk).splitlines() if 'context stats' in l]
    if st: print('  ' + st[-1].strip()[11:])
    return out


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else 'all'
    lt0 = X.log_text()
    gm = re.search(r'CEC_GRACE_MS=(\d+)', lt0)
    label = sys.argv[2] if len(sys.argv) > 2 else (('4.3-rule' if 'CEC_CTX_MOTION=0' in lt0 else '4.4-motion') +
                                                   (f' grace {gm.group(1)} ms' if gm else ''))
    if 'CEC_TIMING_DIAG=1' not in X.log_text(): sys.exit('needs CEC_TIMING_DIAG=1')
    g = C.G()
    E, sp, gp = C.setup(g)
    if what in ('sweeps', 'all'): sweeps(g, E, sp, gp, label)
    if what in ('clicks', 'all'): clicks(g, E, sp, gp, label)
    if what in ('enemyclicks', 'all'): clicks_to_enemy(g, E, sp, gp, label)
    if what == 'grace': grace(g, E, sp, gp, label)
    if what == 'seen': seen_validation(g, E, sp, gp, label)
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'DLL logged no WARNING/FATAL')
    return 0


if __name__ == '__main__':
    sys.exit(main())
