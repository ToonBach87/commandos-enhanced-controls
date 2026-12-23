#!/usr/bin/env python3
"""Stage 4.4 in-game checks: player-intent model with target-specific wheel memory (test game only: working copy,
cec-test prefix, private display :73). Needs a running Mission 1 with the Green Beret selected, started with
    CEC_TEST_HOOKS=1 CEC_TARGET_DIAG=1 python3 -I mod/tests/ingame_session.py --stay
    python3 -I mod/tests/stage44_intent.py [memory|loss|rclick|keys|commando|sweep|life|all|nomemory]
'nomemory' is for a session started with CEC_CTX_MEMORY=0 (Stage 4.3 behaviour: the wheel choice is not restored).
A = the stationary sentry VIGI_COM1; B = another soldier on screen (they walk: aimed at his current position). Never shoots and never clicks a soldier: the pistol
is only selected (wheel) and the pointer only hovers. Game memory is read through /proc/<pid>/mem (read-only).
"""
import os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage42_experiments as X  # noqa: E402
from stage42_experiments import T, check, log_mark, log_since  # noqa: E402

KNIFE, PISTOL = C.KNIFE, C.PISTOL
A = 'VIGI_COM1'
B_CANDIDATES = ('VIGI_COM0', 'pat_cond0_0001', 'pat_cond0_0002')  # these soldiers walk
notes = []


def mem_lines(mark):
    return [l for l in log_since(mark).splitlines() if 'target memory' in l or 'remembered for this soldier' in l]


def look_at(g, E, name):
    """centre the camera on a soldier; returns (soldier point, ground point next to him)"""
    g.to_movement()
    g.centre_on(E[name]); time.sleep(0.3)
    sp = g.on_screen(E[name]); gp = g.ground_near(E[name])
    return sp, gp


def hover_wait(g, p, cond, timeout=1.5):
    g.hover(*p)
    return g.wait(cond, timeout)


def wheel(g, delta, cond):
    T('wheel', delta, 1, 0, 0)
    return g.wait(cond)


def to_pistol(g):
    """wheel to the pistol unless it is already selected (the Green Beret's wheel list wraps: Knife <-> Pistol)"""
    if g.snap().get('sel') == PISTOL: return g.snap(), 0
    return wheel(g, -120, lambda s: s.get('sel') == PISTOL)


def memory(g, E):
    print('== target-specific wheel memory', flush=True)
    sp, gp = look_at(g, E, A)
    if not sp or not gp: check(False, f'A on screen with ground next to him ({sp}, {gp})'); return
    g.rest = gp
    g.hover(*gp, 0.3); g.to_movement()
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    check(ms is not None, f'A: knife by default ({ms} ms)')
    mk = log_mark()
    s, ms = wheel(g, -120, lambda s: s.get('sel') == PISTOL)
    check(ms is not None and any('wheel choice remembered' in l for l in mem_lines(mk)), 'A: wheel down -> pistol, remembered for A')
    s, ms = hover_wait(g, gp, lambda s: s.get('state') == 2)
    check(ms is not None, f'A -> terrain: Move (the pistol is not kept over terrain) ({ms} ms)')
    mk = log_mark()
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == PISTOL)
    check(ms is not None and any('remembered for this soldier was restored' in l for l in log_since(mk).splitlines()),
          f'back on A: pistol restored automatically ({ms} ms)')
    ok, s = g.hold(lambda s: s.get('sel') == PISTOL, 0.8)
    check(ok, 'A: the restored pistol stays while the pointer stays on A')
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)
    # another enemy: default knife (B = a second soldier on screen; these walk, so aim at his current position)
    # the aim can miss a walking soldier (no selection at all): try the next candidate; judge only reached soldiers
    bname, gpb, sel_b, tried = None, None, [], []
    for n in B_CANDIDATES:
        if n not in E: continue
        g.to_movement(); g.centre_on(E[n]); time.sleep(0.3)
        if not g.on_screen(E[n]): continue
        tried.append(n)
        mkb = log_mark()
        gpb = g.ground_near(E[n])
        if gpb: g.hover(*gpb, 0.3)
        e = E[n]
        for _ in range(5):
            x0, y0 = g.pos(e); time.sleep(0.3); x1, y1 = g.pos(e)
            vx, vy = (x1 - x0) / 0.3, (y1 - y0) / 0.3   # world units/s; the hover lands ~0.4 s later
            r = g.rect(e)
            spb = g.to_client(r[0] + r[2] // 2 + int(vx * 0.4), r[1] + r[3] // 2 + int(vy / C.KY * 0.4))
            if not (20 < spb[0] < 500 and 70 < spb[1] < 420): break
            s, ms = hover_wait(g, spb, lambda s: s.get('sel') in (KNIFE, PISTOL), 1.0)
            if ms is not None: break
        # B may already have walked under the parked pointer while the camera centred on him: judge every selection
        # the DLL made for B since then
        sel_b = [l for l in C.calls(mkb) if f'enemy-alive {n} -> select' in l]
        if sel_b: bname = n; break
        if gpb: g.hover(*gpb); g.wait(lambda s: s.get('state') == 2)
        note(f'B: the aim at the walking soldier {n} missed (no selection for him); trying the next candidate')
    if not tried: check(False, f'a second soldier on screen ({B_CANDIDATES})'); return
    check(bname and all('select CUCHILLO' in l for l in sel_b),
          f'different enemy B ({bname or "none reached of " + ",".join(tried)}): knife (default, the pistol is A\'s only) '
          f'({len(sel_b)} selection(s) for B)')
    if gpb: g.hover(*gpb); g.wait(lambda s: s.get('state') == 2)
    # camera moved away and back: memory kept
    sp, gp = look_at(g, E, A)
    g.hover(*gp, 0.3)
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == PISTOL)
    check(ms is not None, f'camera scrolled away (B) and back: A still restores the pistol ({ms} ms)')
    # wheel back to the default forgets
    mk = log_mark()
    s, ms = wheel(g, 120, lambda s: s.get('sel') == KNIFE)
    check(ms is not None and any('nothing remembered' in l for l in mem_lines(mk)), 'A: wheel up -> knife, nothing remembered')
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    ok, s = g.hold(lambda s: s.get('sel') == KNIFE, 0.6)
    check(ms is not None and ok, 'A after the wheel returned to the default: knife')
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)


def loss(g, E):
    print('== brief silhouette loss and rapid changes', flush=True)
    sp, gp = look_at(g, E, A)
    if not sp or not gp: check(False, 'A on screen'); return
    g.rest = gp
    r = g.rect(E[A])
    x0, y0 = g.to_client(r[0], r[1]); x1, y1 = g.to_client(r[0] + r[2], r[1] + r[3])
    off = (x1 + 6, sp[1])  # just right of A's rectangle
    g.hover(*gp, 0.3)
    hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    to_pistol(g)
    time.sleep(0.3)
    # quick excursion off the silhouette and back (about 60 ms off), several times
    mk = log_mark()
    for i in range(3):
        T('seq', 0, f'W:{off[0]},{off[1]}', f'v:{off[0]},{off[1]}', 'p:60', f'W:{sp[0]},{sp[1]}', f'v:{sp[0]},{sp[1]}')
        time.sleep(0.6)
    s = g.snap()
    cl = C.calls(mk)
    check(s.get('sel') == PISTOL, f'three ~60 ms excursions off A and back: pistol at the end ({len(cl)} automatic calls)')
    note(f'loss: calls during three 60 ms excursions: {len(cl)} ' + '; '.join(re.sub(r'^.*context: ', '', l)[:70] for l in cl))
    # longer excursion onto terrain: Move shown, pistol restored on return
    g.hover(*gp); s, ms1 = g.wait(lambda s: s.get('state') == 2)
    s, ms2 = hover_wait(g, sp, lambda s: s.get('sel') == PISTOL)
    check(ms1 is not None and ms2 is not None, f'terrain (Move, {ms1} ms) and back on A (pistol, {ms2} ms)')
    # rapid alternation, ending on terrain: Move
    toks = []
    for i in range(6):
        p = sp if i % 2 == 0 else gp
        toks += [f'W:{p[0]},{p[1]}', f'v:{p[0]},{p[1]}', 'p:40']
    T('seq', 0, *toks[:-1]); time.sleep(0.8)
    s = g.snap()
    check(s.get('state') == 2 and not s.get('sel'), f'rapid A/terrain alternation ending on terrain: Move ({X.cs.fmt(s)[:60]})')
    wheel_clear(g, sp, gp)


def wheel_clear(g, sp, gp):
    """leave no memory behind for the next section: back on A, wheel to the knife"""
    g.hover(*sp); g.wait(lambda s: s.get('sel') in (KNIFE, PISTOL))
    if g.snap().get('sel') == PISTOL: wheel(g, 120, lambda s: s.get('sel') == KNIFE)
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)


def rclick(g, E):
    print('== right-click clears the remembered choice', flush=True)
    sp, gp = look_at(g, E, A)
    if not sp or not gp: check(False, 'A on screen'); return
    g.rest = gp
    g.hover(*gp, 0.3)
    hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    to_pistol(g)
    time.sleep(0.3)
    mk = log_mark()
    T('seq', 0, f'W:{sp[0]},{sp[1]}', f'r:{sp[0]},{sp[1]}')
    s, ms = g.wait(lambda s: s.get('state') == 2)
    ok, s = g.hold(lambda s: s.get('state') == 2, 0.8)
    check(ms is not None and ok and any('right-click cleared' in l for l in mem_lines(mk)),
          'right-click on A (pistol): Move, kept on A, and A\'s remembered pistol cleared')
    g.hover(*gp, 0.4)
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    ok, s = g.hold(lambda s: s.get('sel') == KNIFE, 0.6)
    check(ms is not None and ok, 'moved away and back on A: knife (default)')
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)


def keys(g, E):
    print('== player input priority (keys) with the memory', flush=True)
    sp, gp = look_at(g, E, A)
    g.rest = gp
    g.hover(*gp, 0.3)
    hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    to_pistol(g)  # remembered pistol for A
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)
    T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE)  # the player's knife over terrain
    mk = log_mark()
    g.hover(*sp, 0.2)
    ok, s = g.hold(lambda s: s.get('sel') == KNIFE, 1.0)
    check(ok and not C.calls(mk), "player's X over terrain, then A (remembered pistol): the player's knife is kept")
    g.cancel()
    wheel_clear(g, sp, gp)


def commando(g, E):
    print('== other commando clears the memory', flush=True)
    sp, gp = look_at(g, E, A)
    g.rest = gp
    g.hover(*gp, 0.3)
    hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    to_pistol(g)
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)
    mk = log_mark()
    T('click', 95, 20); time.sleep(1.0)
    s = g.snap()
    if s.get('token') == 'COMANDO': check(False, 'select another commando via the portrait'); return
    T('post', 1); time.sleep(1.0)
    s = g.snap(); check(s.get('token') == 'COMANDO', 'back to the Green Beret')
    check(any('cleared' in l for l in mem_lines(mk)), 'commando switch: target memory cleared  ' +
          (mem_lines(mk) or ['(no line)'])[-1].strip()[11:110])
    sp, gp = look_at(g, E, A)
    g.hover(*gp, 0.3)
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    ok, s = g.hold(lambda s: s.get('sel') == KNIFE, 0.6)
    check(ms is not None and ok, 'A after the commando switch: knife (default)')
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)


def life(g, E, what):
    print(f'== {what} clears the memory', flush=True)
    sp, gp = look_at(g, E, A)
    g.rest = gp
    g.hover(*gp, 0.3)
    hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    to_pistol(g)
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)
    mk = log_mark()
    import subprocess
    py = os.path.join(C.ROOT, 'tools', 'vendor', 'venv', 'bin', 'python')
    out = subprocess.run([py, '-I', os.path.join(HERE, 'stage43_life.py'), what], capture_output=True, text=True).stdout
    print('  ' + out.strip().replace('\n', '\n  '))
    g2 = C.G(); E2 = g2.elems()
    check(any('cleared' in l for l in mem_lines(mk)), f'{what}: target memory cleared  ' +
          (mem_lines(mk) or ['(no line)'])[-1].strip()[11:110])
    sp, gp = look_at(g2, E2, A)
    if gp: g2.hover(*gp, 0.3)
    s, ms = hover_wait(g2, sp, lambda s: s.get('sel') == KNIFE)
    ok, s = g2.hold(lambda s: s.get('sel') == KNIFE, 0.6)
    check(ms is not None and ok, f'A after {what}: knife (default)')
    if gp: g2.hover(*gp); g2.wait(lambda s: s.get('state') == 2)
    return g2, E2


def sweep(g, E):
    print('== lifetime sweep: entries whose element is gone or replaced are forgotten', flush=True)
    # an address that is not an element, and A's real address with another element id (= a replaced object)
    for addr, what in ((0x00F0F0F0, 'address not in the element list'), (E[A], "A's address with another element id")):
        mk = log_mark()
        T('seq', 0, f'm:CEC_TEST_MEMORY_BOGUS,{addr:#x}')
        t0 = time.time(); got = None
        while time.time() - t0 < 3 and not got:
            got = next((l for l in mem_lines(mk) if f'{addr:08x} (id 0x7e57) forgotten' in l), None)
            time.sleep(0.1)
        ins = any('inserted' in l for l in log_since(mk).splitlines())
        check(ins and got is not None and 'no longer in the game' in (got or ''),
              f'{what}: remembered entry forgotten by the sweep within {round(time.time() - t0, 1)} s  {(got or "")[11:120]}')
    sp, gp = look_at(g, E, A)
    if gp: g.hover(*gp, 0.3)
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    ok, s = g.hold(lambda s: s.get('sel') == KNIFE, 0.6)
    check(ms is not None and ok, 'A afterwards: knife (a forged entry with another id never applied to A)')
    if gp: g.hover(*gp); g.wait(lambda s: s.get('state') == 2)


def nomemory(g, E):
    print('== CEC_CTX_MEMORY=0: Stage 4.3 behaviour', flush=True)
    sp, gp = look_at(g, E, A)
    g.rest = gp
    g.hover(*gp, 0.3)
    hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    s, ms = wheel(g, -120, lambda s: s.get('sel') == PISTOL)
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)
    s, ms = hover_wait(g, sp, lambda s: s.get('sel') == KNIFE)
    check(ms is not None and not mem_lines(0), 'memory off: back on A -> knife (the wheel choice is not remembered)')
    g.hover(*gp); g.wait(lambda s: s.get('state') == 2)


def main():
    what = sys.argv[1] if len(sys.argv) > 1 else 'all'
    g = C.G()
    E = g.elems()
    if A not in E: sys.exit('sentry not found')
    if g.snap().get('token') != 'COMANDO': sys.exit('select the Green Beret first')
    if what == 'nomemory':
        nomemory(g, E)
    else:
        if what in ('memory', 'all'): memory(g, E)
        if what in ('loss', 'all'): loss(g, E)
        if what in ('rclick', 'all'): rclick(g, E)
        if what in ('keys', 'all'): keys(g, E)
        if what in ('commando', 'all'): commando(g, E)
        if what in ('sweep', 'all'): sweep(g, E)
        if what in ('life', 'all'):
            g, E = life(g, E, 'restart')
            g, E = life(g, E, 'load')
    mk = log_mark(); T('seq', 0, 'm:CEC_TEST_CONTEXT_STATS'); time.sleep(0.4)
    st = [l for l in log_since(mk).splitlines() if 'context stats' in l]
    if st: print('  ' + st[-1].strip())
    lt = X.log_text()
    check('WARNING' not in lt and 'FATAL' not in lt, 'DLL logged no WARNING/FATAL')
    n_ok = sum(X.results); print(f'{n_ok}/{len(X.results)} stage 4.4 intent checks passed', flush=True)
    if C.G.resends: notes.append(f'{C.G.resends} hover move(s) resent: the Wine helper launch stalled (harness)')
    for n in notes + C.notes: print('note:', n)
    return 0 if n_ok == len(X.results) else 1


def note(s):
    notes.append(s)


if __name__ == '__main__':
    sys.exit(main())
