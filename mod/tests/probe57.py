#!/usr/bin/env python3
"""Stage 5.7 read-only probe (test game only, private display :73): for each commando of Mission 1 the knapsack slots
(type, disponible +0x2C), the knapsack buttons (enabled +0x3C), the unit's Hand/carry bits (+0x304, +0x308), and for
each targeted weapon the selection by its original hot key and the game's cursor over a living soldier (never clicks on
a soldier: no shot is fired). Then the Green Beret's decoy: Q drops it, its target class, +0x238 and the game's own Hand
cursor over it (H). Names are analyst-assigned."""
import os, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage56_body as B  # noqa: E402
from stage42_experiments import T, log_mark, log_since  # noqa: E402

NAMES = {0x01: 'PISTOLA', 0x07: 'CUCHILLO', 0x48: 'ARPON', 0x1F: 'FUSIL', 0x20: 'METRALLETA', 0x23: 'JERINGUILLA',
         0x0F: 'MANO', 0x25: 'SEGNUELO', 0x26: 'ACTSENUELOOFF', 0x27: 'ACTSENUELOON', 0x21: 'CAMUFLARSE', 0x06: 'GRANADA',
         0x1C: 'BALLESTA', 0x11: 'LANZALLAMAS', 0x05: 'CEPO', 0x0E: 'TRAJEBUZO', 0x03: 'BALSA', 0x1A: 'CARA', 0x45: 'BOTIQUIN',
         0x22: 'ALICATE', 0x0B: 'LLAVE', 0x0C: 'MIRILLA', 0x1E: 'UNIFORME', 0x08: 'PIOLET', 0x04: 'CARTUCHO', 0x0D: 'ACTIVADOR',
         0x49: 'BOMBATIEMPO', 0x24: 'INSIGNIA'}
KEYS = {0x01: 'G', 0x07: 'X', 0x48: 'J', 0x20: 'M', 0x23: 'L', 0x06: 'E', 0x11: 'F', 0x1C: 'O'}
WEAPONS = (0x07, 0x23, 0x01, 0x20, 0x48, 0x1F, 0x1C, 0x11, 0x06)


def slots(g):
    eng, s = g.sub(); arr = g.m.u32(s + 0xD80); out = []
    for i in range(16):
        t = g.m.u32(arr + i * 0x94 + 0x20)
        if not t: break
        out.append((t, g.m.u32(arr + i * 0x94 + 0x2C), g.m.u32(arr + i * 0x94 + 0x48)))
    return out


def report(g, tag):
    s = g.snap(); u = s.get('unit') or 0
    print(f'== {tag}: token {s.get("token")} state {s.get("state")} unit +0x304 {g.m.u32(u + 0x304):#x} +0x308 {g.m.u32(u + 0x308):#x}', flush=True)
    bt = g.buttons()
    for t, disp, acc in slots(g):
        print(f'   slot {t:#04x} {NAMES.get(t, "?"):14s} disponible {disp} accion {acc:#x} button {bt.get(t)}', flush=True)
    return [t for t, d, a in slots(g)]


def weapons(g, have, sp):
    for t in WEAPONS:
        if t not in have: continue
        g.to_movement(); g.hover(sp[0] + 60, sp[1] + 60, 0.3)
        k = KEYS.get(t)
        if not k:
            print(f'   {NAMES[t]}: no hot key (selection only through the knapsack / OnCommand)', flush=True); continue
        T('post', k); s, ms = g.wait(lambda s: s.get('sel') == t, 1.0)
        g.hover(*sp, 0.6); g.hover(sp[0] + 1, sp[1], 0.4)
        print(f'   {NAMES[t]} ({k}): selected {ms is not None} state {g.snap().get("state")} cursor over the soldier {g.cursor()}', flush=True)
        g.hover(sp[0] + 60, sp[1] + 60, 0.4)
        print(f'      ... over ground {g.cursor()}', flush=True)
        T('seq', 0, f'W:{sp[0] + 60},{sp[1] + 60}', f'r:{sp[0] + 60},{sp[1] + 60}'); time.sleep(0.6)
    g.to_movement()


def main():
    g = B.restart(B.G())
    E = g.elems()
    for key, tag in ((1, 'commando 1'), (2, 'commando 2'), (3, 'commando 3')):
        T('post', key); time.sleep(1.2)
        have = report(g, tag)
        E = g.elems(); g.centre_on(E[B.SENTRY]); sp = g.on_screen(E[B.SENTRY])
        if sp: weapons(g, have, sp)
        else: print('   sentry not on screen', flush=True)
    T('post', 1); time.sleep(1.2)
    # the decoy: Q drops it beside him
    g.centre_on(g.elems()['COMANDO']); g.to_movement()
    mk = log_mark(); T('post', 'Q'); time.sleep(2.5)
    E = g.elems()
    dec = [(n, e) for n, e in E.items() if g.m.u32(e + 0x228) & 0x100]
    print(f'== decoy elements: {[(n, hex(e), hex(g.m.u32(e + 0x228)), hex(g.m.u32(e + 0x238))) for n, e in dec]}', flush=True)
    report(g, 'Green Beret after Q')
    if dec:
        n, e = dec[0]; p = g.on_screen(e)
        print(f'   decoy {n} on screen at {p}', flush=True)
        if p:
            mk = log_mark(); g.hover(*p, 1.0)
            tl = [l for l in log_since(mk).splitlines() if 'target:' in l or 'context:' in l]
            print(f'   hover (Move): cursor {g.cursor()} sel {g.snap().get("sel"):#x}', flush=True)
            for l in tl[-3:]: print('     ' + l[11:240])
            T('post', 'H'); g.wait(lambda s: s.get('sel') == 0x0F, 1.0)
            g.hover(p[0] + 1, p[1], 0.3); g.hover(*p, 0.6)
            print(f'   original H over the decoy: cursor {g.cursor()}', flush=True)
            T('seq', 0, f'W:{p[0] + 80},{p[1] + 60}', f'r:{p[0] + 80},{p[1] + 60}'); time.sleep(0.5); g.to_movement()
            T('post', 'I'); time.sleep(1.0)
            print(f'   after I: decoy +0x38 {g.m.u32(e + 0x38):#x} flags {g.m.u32(e + 0x228):#x}; slots {[(hex(t), d) for t, d, a in slots(g) if t in (0x25, 0x26, 0x27)]} buttons {[(hex(k), v) for k, v in g.buttons().items() if k in (0x25, 0x26, 0x27)]} state {g.snap().get("state")}', flush=True)
            T('post', 'I'); time.sleep(1.0)
            print(f'   after I again: decoy +0x38 {g.m.u32(e + 0x38):#x}; buttons {[(hex(k), v) for k, v in g.buttons().items() if k in (0x25, 0x26, 0x27)]}', flush=True)


if __name__ == '__main__':
    main()
