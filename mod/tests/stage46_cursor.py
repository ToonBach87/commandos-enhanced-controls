#!/usr/bin/env python3
"""Stage 4.6 cursor checks, in-game (test game only: working copy, cec-test prefix, private display :73).

The knife cursor has two variants the game chooses itself (G.12): CUR_CUCHILLO_ACT (animated: two frames, the second
5 px offset) when the knife's action has seen an element under the pointer at the last pointer evaluation, and
CUR_CUCHILLO (still, one frame) when it has not. That verdict is stored in the knife action (+0x170) and refreshed only
when the game applies a pointer event with the knife active. Read-only memory access; input through cec_sendkey.

Modes (the session decides what is expected):
  refresh    default session: after an automatic knife with a resting pointer the animated variant follows
             within a few frames; a wheel step's item shows the same variant a 0 px pointer move would give;
             the animation frames advance while the pointer rests.
  norefresh  session with CEC_HOVER_REFRESH=0: the Stage 4.5 behaviour (still knife until the pointer moves).
  native     session with CEC_DISABLE=1 (unmodified game): X with a resting pointer on a soldier after the knife's
             last evaluation was on ground -> still, then animated; reported, nothing asserted about the mod.
  h1         default session (H-1 on since Stage 5.1) or CEC_CURSOR_H1=0: installed after code verification; calculated -> presented in the same
             frame; animation still advances. (Without H-1 the same measurement is printed as the baseline.)
  latency    calculated -> presented latency only (any session).

Usage: stage46_cursor.py <mode> [trials]
"""
import os, statistics, struct, sys, threading, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage42_experiments as X  # noqa: E402
from stage42_experiments import T, check  # noqa: E402

CURREC, TIMER, RMGR, TABLE = 0x7B3638, 0x7B363C, 0x7B7304, 0x7B3640
MO = X.MOUSE_OBJ
ACT, STILL = 'CUR_CUCHILLO_ACT', 'CUR_CUCHILLO'
notes = []


def name(m, r):
    return m.cstr(m.u32(r + 8), 24) if r and TABLE <= r < TABLE + 0xD4 * 64 else ('-' if not r else hex(r))


def presented(m):
    mg = m.u32(RMGR); s = m.u32(mg + 0x1C) if mg else 0
    return s - 0x70 if s else 0


def knife_action(g):
    """the Green Beret's knife action object (FindAction 0x55FF90: unit +0x35C array, match +0xC == ACCION)"""
    m = g.m; s = g.snap(); u = s.get('unit'); sub = s.get('subif')
    slots = m.u32(sub + 0xD80); acc = None
    for i in range(12):
        sl = slots + i * 0x94
        if m.u32(sl + 0x20) == C.KNIFE: acc = m.u32(sl + 0x48); break
    arr, n = m.u32(u + 0x35C), m.u32(u + 0x358)
    for i in range(min(n, 64)):
        a = m.u32(arr + 4 * i)
        if a and a != 0xFFFFFFFF and m.u32(a + 0xC) == acc: return a
    return None


def sample(g, ka, secs, t0=None):
    """(ms, calculated record, knife verdict +0x170, filtered pick, selected, presented record) on change"""
    m = g.m; rows = []; last = None; t0 = t0 or time.time()
    while time.time() - t0 < secs:
        r = m.u32(CURREC)
        row = (name(m, r), m.u32(ka + 0x170) if ka else None, m.u32(MO + 0x12C), g.snap().get('sel'), name(m, presented(m)))
        if row != last: rows.append((round((time.time() - t0) * 1000),) + row); last = row
        time.sleep(0.002)
    return rows


def first(rows, rec, col=1):
    return next((r[0] for r in rows if r[col] == rec), None)


def setup(g):
    E = g.elems(); g.to_movement(); g.centre_on(E[C.SENTRY])
    sp = g.on_screen(E[C.SENTRY])
    if not sp: sys.exit('sentry not on screen')
    gp = (sp[0] - 110, sp[1] + 10); g.rest = gp
    return E, sp, gp


def prime_still(g, sp, gp):
    """the knife's last evaluation over ground (verdict 0), then back to movement mode on ground: forget any wheel
    memory for the sentry first (the player's right-click on him)"""
    g.hover(*sp, 0.2); T('seq', 0, f'r:{sp[0]},{sp[1]}'); time.sleep(0.3); g.to_movement(); g.hover(*gp, 0.4)
    T('seq', 0, 'k:X'); g.hover(gp[0] + 5, gp[1], 0.3); T('seq', 0, f'r:{gp[0]},{gp[1]}'); time.sleep(0.4)
    g.to_movement(); g.hover(*gp, 0.3)


def auto_trials(g, sp, gp, ka, n):
    """automatic knife on a resting pointer: ms from the knife selection to the animated variant"""
    out = []
    for i in range(n):
        prime_still(g, sp, gp)
        t0 = time.time(); th = threading.Thread(target=lambda: g.hover(*sp, confirm=False)); th.start()
        rows = sample(g, ka, 3.2, t0); th.join()
        sel_t = next((r[0] for r in rows if r[4] == C.KNIFE), None)
        act_t = first(rows, ACT)
        lost = rows[-1][4] != C.KNIFE
        out.append((sel_t, act_t, lost))
        print(f'  trial {i}: knife selected at {sel_t} ms, animated variant at {act_t} ms'
              f'{" (pointer left the soldier: harness)" if lost else ""}', flush=True)
    return out


def mode_refresh(g, n):
    E, sp, gp = setup(g); ka = knife_action(g)
    print('== automatic knife, pointer resting on the soldier (4.6 pointer re-evaluation)', flush=True)
    res = [r for r in auto_trials(g, sp, gp, ka, n) if not r[2] and r[0] is not None]
    lat = [r[1] - r[0] for r in res if r[1] is not None]
    check(res and len(lat) == len(res) and max(lat) <= 400,
          f'the animated knife follows the automatic selection within 400 ms in every trial ({lat} ms; '
          f'unmodified game after X: 150-250 ms, F.16)')
    lt = X.log_text()
    check('pointer re-evaluation' in lt or 'CEC_TIMING_DIAG=1' not in lt, 'the DLL logged its pointer re-evaluations')
    # wheel: the item chosen on a resting pointer shows the variant a 0 px pointer move gives
    print('== wheel step on a resting pointer: the variant equals the one after a real pointer move', flush=True)
    agree = 0; total = 0
    for i in range(max(2, n // 2)):
        prime_still(g, sp, gp)
        g.hover(*sp, 0.6)
        T('seq', 0, 'h:120x1'); time.sleep(0.6)
        after_wheel = name(g.m, g.m.u32(CURREC))
        g.hover(sp[0] + 1, sp[1], 0.5)
        after_move = name(g.m, g.m.u32(CURREC))
        total += 1; agree += after_wheel == after_move
        print(f'  trial {i}: after the wheel {after_wheel}, after a 1 px move {after_move}', flush=True)
    check(total and agree == total, f'wheel on a resting pointer: the item cursor variant matches the 1 px move result ({agree}/{total})')
    animation(g, sp, gp, ka)


def animation(g, sp, gp, ka):
    """while the pointer rests on the soldier with the animated knife, its frame index (+0xD0) keeps changing.
    A wheel choice made on this soldier before is remembered for him (D57): prime_still forgets it first."""
    prime_still(g, sp, gp)
    g.hover(*sp, 0.3); g.hover(sp[0] + 2, sp[1], 0.6)
    m = g.m; r = m.u32(CURREC)
    frames = set(); pushes = 0; lastp = None; t0 = time.time()
    while time.time() - t0 < 1.5:
        frames.add(m.u32(r + 0xD0))
        p = presented(m); f = m.u32(p + 0xD0) if p else None
        if f != lastp: pushes += 1; lastp = f
        time.sleep(0.003)
    check(name(m, r) == ACT and len(frames) >= 2 and pushes >= 6,
          f'the animated knife animates while the pointer rests ({name(m, r)}, frame indices {sorted(frames)}, '
          f'{pushes} frame changes of the presented record in 1.5 s)')


def mode_norefresh(g, n):
    E, sp, gp = setup(g); ka = knife_action(g)
    print('== CEC_HOVER_REFRESH=0: Stage 4.5 behaviour', flush=True)
    res = [r for r in auto_trials(g, sp, gp, ka, n) if not r[2] and r[0] is not None]
    still = [r for r in res if r[1] is None or r[1] - r[0] > 1000]
    lt = X.log_text()
    check('CEC_HOVER_REFRESH=0: no pointer re-evaluation' in lt and 'pointer re-evaluation at' not in lt,
          'CEC_HOVER_REFRESH=0 logged; the DLL sent no pointer re-evaluation')
    # the game's own pointer events still refresh the verdict when the pointer is still moving at the selection
    # (the native "sometimes animated"), so only "at least one trial shows the 4.5 still knife" is asserted
    check(res and len(still) >= 1, f'Stage 4.5 behaviour back: the still knife stayed for more than 1 s in '
                                   f'{len(still)}/{len(res)} trial(s) (the others got a pointer event of the game\'s own)')


def mode_native(g, n):
    E, sp, gp = setup(g); ka = knife_action(g)
    print('== unmodified game (CEC_DISABLE=1): X with the pointer resting on the soldier, knife last evaluated on ground', flush=True)
    lat = []
    for i in range(n):
        prime_still(g, sp, gp)
        g.hover(*sp, 0.8)
        t0 = time.time(); th = threading.Thread(target=lambda: T('seq', 0, 'k:X')); th.start()
        rows = sample(g, ka, 2.5, t0); th.join()
        sel_t = next((r[0] for r in rows if r[4] == C.KNIFE), None); st = first(rows, STILL); a = first(rows, ACT)
        print(f'  trial {i}: knife selected {sel_t} ms, still variant {st} ms, animated variant {a} ms', flush=True)
        if sel_t is not None and a is not None: lat.append(a - sel_t)
    print(f'  native: selection -> animated variant {lat} ms', flush=True)
    check(bool(lat), f'native reference measured ({len(lat)} trials)')


def latency(g, n):
    E, sp, gp = setup(g)
    lat = {'automatic': [], 'manual': []}
    stop = threading.Event(); kind = ['automatic']

    def sampler():
        m = g.m; last = None; tc = None; k = None
        while not stop.is_set():
            c = m.u32(CURREC); p = presented(m); t = time.perf_counter()
            if c != last: last = c; tc = t; k = kind[0]
            if tc is not None and p == c:
                lat[k].append(round((t - tc) * 1000, 1)); tc = None
            time.sleep(0.0005)
    th = threading.Thread(target=sampler, daemon=True); th.start()
    for i in range(n):
        kind[0] = 'automatic'; g.hover(*sp, 0.5); g.hover(*gp, 0.5)
        kind[0] = 'manual'; T('seq', 0, 'k:X'); time.sleep(0.5); T('seq', 0, f'r:{gp[0]},{gp[1]}'); time.sleep(0.5)
    stop.set(); time.sleep(0.05); g.to_movement()
    out = {}
    for k, v in lat.items():
        v = [x for x in v if x < 1000]
        if v:
            out[k] = v
            print(f'  {k}: n={len(v)} median {statistics.median(v)} ms, max {max(v)} ms, >= 40 ms: {sum(1 for x in v if x >= 40)}', flush=True)
    return out


def mode_h1(g, n):
    lt = X.log_text()
    on = 'H-1 installed' in lt
    print(f'== H-1 {"installed" if on else "not installed"}: calculated -> presented cursor latency', flush=True)
    if 'CEC_CURSOR_H1=0: H-1 off' in lt:
        check(not on and 'H-1 cursor presentation on (default)' not in lt, 'CEC_CURSOR_H1=0: H-1 not installed')
    elif 'H-1 cursor presentation on (default)' in lt or 'CEC_CURSOR_H1=1' in lt:
        check(on, 'H-1 installed after code verification (default since Stage 5.1)')
    out = latency(g, n)
    allv = [x for v in out.values() for x in v]
    if on:
        check(allv and max(allv) < 25, f'H-1: every new cursor record is on the display layer within the frame it is '
                                       f'resolved (max {max(allv) if allv else None} ms; without H-1 median 50-95 ms)')
    E, sp, gp = setup(g); ka = knife_action(g)
    animation(g, sp, gp, ka)


def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else 'refresh'
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 6
    g = C.G()
    {'refresh': mode_refresh, 'norefresh': mode_norefresh, 'native': mode_native, 'h1': mode_h1,
     'latency': lambda g, n: latency(g, n)}[mode](g, n)
    g.to_movement()
    lt = X.log_text()
    if mode != 'native': check('WARNING' not in lt and 'FATAL' not in lt, 'DLL logged no WARNING/FATAL')
    n_ok = sum(X.results)
    print(f'{n_ok}/{len(X.results)} stage 4.6 cursor checks passed ({mode})', flush=True)
    if C.G.resends: notes.append(f'{C.G.resends} hover move(s) resent: the Wine helper launch stalled (harness)')
    for s in notes + C.notes: print('note:', s)
    return 0 if n_ok == len(X.results) else 1


if __name__ == '__main__':
    sys.exit(main())
