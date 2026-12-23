#!/usr/bin/env python3
"""Stage 4.4 armed-knife investigation (read-only sampling; test game only: working copy, cec-test prefix, :73).
Samples the Green Beret's knife action (ClassAUAcuchillar, vtable 0x6DC40C) every 20 ms through /proc/<pid>/mem:
  +0x160 phase (analyst-assigned: 0 cancelled, 1 idle after a stab / target lost, 2 act on a point, 3 act on an
         element, 5 stab animation), +0x164 double-click (run), +0x168 arrived (set by the movement's arrival
         callback, slot +0x50 = FUN_0041edf0), +0x16C hit delivered, +0x174 target element,
  base movement: +0x28 interruptible, +0x2C flags word, +0x40 path handle, +0x18 animation frame,
  unit position (+0x8/+0xC) and panel state.
Scenarios (Mission 1, far from the soldiers; nothing is attacked): ground point reachable, ground point
unreachable, cancel mid-walk (player's right-click), knife on the sentry cancelled during the approach, and a plain
Move (Goto) over the same distance for comparison. Usage: stage44_knife.py [scenario ...]
"""
import os, re, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage43_context as C  # noqa: E402
import stage44_timing as M  # noqa: E402
from stage42_experiments import T, log_mark  # noqa: E402
import cec_state as cs  # noqa: E402

KNIFE = C.KNIFE
VT_KNIFE = 0x6DC40C
OUT = os.path.join(C.ROOT, 'logs')


def fields(g, act):
    m = g.m
    return {'vt': m.u32(act), 'phase': m.u32(act + 0x160), 'dbl': m.u32(act + 0x164), 'arrived': m.u32(act + 0x168),
            'hit': m.u32(act + 0x16C), 'target': m.u32(act + 0x174), 'intr': m.u32(act + 0x28),
            'flags': m.u32(act + 0x2C), 'path': m.u32(act + 0x40), 'anim': m.u32(act + 0x18)}


def sample(g, secs, label, rows):
    c = g.elems()['COMANDO']
    t0 = time.time(); last = None; lastpos = g.pos(c); lt = t0
    while time.time() - t0 < secs:
        s = g.snap()
        unit = s.get('unit') or 0
        act = g.m.u32(unit + cs.U_ACTION) if unit else 0
        f = fields(g, act) if act else {}
        p = g.pos(c); now = time.time()
        speed = ((p[0] - lastpos[0]) ** 2 + (p[1] - lastpos[1]) ** 2) ** 0.5 / max(1e-3, now - lt)
        lastpos, lt = p, now
        cls = s.get('action') or '-'
        key = (cls, f.get('phase'), f.get('arrived'), f.get('hit'), f.get('target'), f.get('flags'), bool(f.get('path')),
               s.get('state'), speed > 5)
        if key != last:
            row = (round((now - t0) * 1000), label, cls, f, round(speed, 1), s.get('state'), s.get('sel'), s.get('armed'))
            rows.append(row)
            print(f"  {row[0]:>5} ms {cls:<18} phase={f.get('phase')} arrived={f.get('arrived')} hit={f.get('hit')} "
                  f"target={f.get('target', 0):#x} flags={f.get('flags', 0):#x} path={f.get('path', 0):#x} intr={f.get('intr')} "
                  f"speed={speed:6.1f}/s panel={s.get('state')} sel={s.get('sel')} armed={s.get('armed')}", flush=True)
            last = key
        time.sleep(0.02)


def setup(g):
    E = g.elems()
    c = E['COMANDO']
    g.to_movement(); g.centre_on(c); time.sleep(0.4)
    cx, cy = g.to_client(int(g.pos(c)[0]), int(g.pos(c)[1] / C.KY))
    return E, c, (cx, cy)


def walk_back(g, c, home):
    g.to_movement(); g.centre_on(c); time.sleep(0.3)
    hx, hy = g.to_client(int(home[0]), int(home[1] / C.KY))
    T('seq', 0, f'W:{hx},{hy}', f'c:{hx},{hy}'); time.sleep(0.3)
    t0 = time.time()
    while time.time() - t0 < 15:
        a = g.pos(c); time.sleep(0.3); b = g.pos(c)
        if abs(a[0] - b[0]) + abs(a[1] - b[1]) < 0.5: break
    g.to_movement()


def disarm(g):
    """the player's two right-clicks: 5->4 (if needed), then cancel the armed knife (original behaviour)"""
    for _ in range(3):
        s = g.snap()
        if s.get('state') == 2 and not s.get('armed'): return
        T('seq', 0, f'W:{g.rest[0]},{g.rest[1]}', f'r:{g.rest[0]},{g.rest[1]}'); time.sleep(0.4)


def knife_to(g, p, dbl=False):
    T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE)
    T('seq', 0, f'W:{p[0]},{p[1]}', ('d:' if dbl else 'c:') + f'{p[0]},{p[1]}')


def main():
    which = sys.argv[1:] or ['ground', 'run', 'goto', 'cancel', 'unreachable', 'sentry']
    g = C.G()
    E, c, cp = setup(g)
    home = g.pos(c)
    rows = []
    g.rest = (cp[0] - 60, cp[1] + 40)
    gpt = (cp[0] + 110, cp[1] + 20)   # reachable ground near the Green Beret (checked by the goto scenario)
    if 'goto' in which:
        print('== Move (Goto) to a ground point, for comparison', flush=True)
        T('seq', 0, f'W:{gpt[0]},{gpt[1]}', f'c:{gpt[0]},{gpt[1]}')
        sample(g, 4.0, 'goto', rows); walk_back(g, c, home); E, c, cp = setup(g)
    if 'ground' in which:
        print('== knife order on a reachable ground point (walk, arrival, after arrival)', flush=True)
        knife_to(g, gpt); sample(g, 5.0, 'knife-ground', rows); disarm(g); walk_back(g, c, home); E, c, cp = setup(g)
    if 'run' in which:
        print('== knife order on a ground point with a double-click (run)', flush=True)
        knife_to(g, gpt, dbl=True); sample(g, 4.0, 'knife-ground-run', rows); disarm(g); walk_back(g, c, home); E, c, cp = setup(g)
    if 'cancel' in which:
        print("== knife order on a far ground point, cancelled by the player's right-click during the walk", flush=True)
        far = (cp[0] + 220, cp[1] - 120)
        knife_to(g, far); sample(g, 1.0, 'knife-walk', rows)
        T('seq', 0, f'W:{g.rest[0]},{g.rest[1]}', f'r:{g.rest[0]},{g.rest[1]}')
        sample(g, 1.5, 'after-rclick', rows); disarm(g); walk_back(g, c, home); E, c, cp = setup(g)
    if 'unreachable' in which:
        print('== knife order on a point the Goto cannot reach (beside the sentry)', flush=True)
        g.to_movement(); g.centre_on(E[C.SENTRY]); time.sleep(0.4)
        sp = g.on_screen(E[C.SENTRY]); r = g.rect(E[C.SENTRY])
        u = g.to_client(r[0] + r[2] // 2 - 110, r[1] + r[3] // 2 + 10)
        print(f'  point {u} (sentry at {sp})', flush=True)
        g.rest = (u[0] + 30, u[1] + 40)
        knife_to(g, u); sample(g, 4.0, 'knife-unreachable', rows); disarm(g); E, c, cp = setup(g)
    if 'sentry' in which:
        print('== knife on the sentry (far away), cancelled during the approach', flush=True)
        g.to_movement(); g.centre_on(E[C.SENTRY]); time.sleep(0.4)
        sp = g.on_screen(E[C.SENTRY])
        g.rest = (sp[0] - 100, sp[1] + 60)
        T('post', 'X'); g.wait(lambda s: s.get('sel') == KNIFE)
        T('seq', 0, f'W:{sp[0]},{sp[1]}', f'c:{sp[0]},{sp[1]}')
        sample(g, 2.0, 'knife-sentry', rows)
        disarm(g); sample(g, 0.6, 'after-cancel', rows)
        walk_back(g, c, home)
    with open(os.path.join(OUT, 's44_knife_samples.txt'), 'w') as f:
        for r in rows: f.write(repr(r) + '\n')
    print(f'{len(rows)} state changes written to logs/s44_knife_samples.txt')
    return 0


if __name__ == '__main__':
    sys.exit(main())
