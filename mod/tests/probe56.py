#!/usr/bin/env python3
"""Stage 5.6 investigation probe (test game only: working copy, cec-test or cec-proton prefix, private display :73).
Small read-only commands for the body pickup / carrying / dropping investigation. Game memory is read through
/proc/<pid>/mem (read-only); input is the test helper's posted messages and private-display pointer warps.

  dump                      panel, the commando's order, the body list (engine +0x14C8), carrying fields
  hover <name|x,y>          pointer to an element (rect centre) or client point; prints the game's cursor
  key <K>                   post an original key (e.g. H, X); prints the panel afterwards
  click <name|x,y> [d]      left click (d = double click); then samples for 6 s
  rclick [x,y]              right click (default: the parked point); then samples for 4 s
  sample <secs>             sample the panel / order / body fields every 50 ms, print changes
  centre <name>             camera centred on an element
  save | load               original quick save (Ctrl+S) / quick load (Ctrl+L)
  stab                      the Stage 3.2 ambush on VIGI_COM0 (stage45_k1), then quick save
  buttons                   knapsack button states (+0x3C) and panel slots
Names of fields are analyst-assigned (G.16)."""
import os, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(HERE)
import stage42_experiments as X  # noqa: E402
import stage43_context as C  # noqa: E402
import stage45_k1 as K  # noqa: E402
from stage42_experiments import T, cs, log_mark, log_since  # noqa: E402

ENG = 0x7812B8
VT_HAND, VT_CARRY, VT_GOTO, VT_KNIFE = 0x6DCB9C, 0x6DD0AC, 0x6DD1B4, 0x6DC40C


class P(C.G):
    def eng(self): return self.m.u32(ENG)

    def bodies(self):
        e = self.eng(); n, arr = self.m.u32(e + 0x14D4), self.m.u32(e + 0x14D8); out = []
        for i in range(min(n, 200)):
            b = self.m.u32(arr + 4 * i)
            if b == 0xFFFFFFFF: break
            if b: out.append(b)
        return out

    def body_info(self, b):
        x, y = self.pos(b)
        return (f'{self.m.cstr(b + 0x14, 20)}@{b:#x} pos {x:.0f},{y:.0f} flags {self.m.u32(b + 0x228):#x} '
                f'+0x38 {self.m.u32(b + 0x38):#x} +0x134 {self.m.u32(b + 0x134):#x} +0x138 {self.m.u32(b + 0x138):#x} '
                f'+0x238 {self.m.u32(b + 0x238):#x} rect {self.rect(b)} vt {self.m.u32(b):#x}')

    def unit(self): return self.snap().get('unit') or 0

    def order(self):
        u = self.unit(); a = self.m.u32(u + 0x33C) if u else 0
        if not a: return None
        vt = self.m.u32(a); r = {'addr': a, 'cls': self.m.rtti(a), 'phase': self.m.u32(a + 0x160)}
        if vt == VT_HAND: r.update(valid=self.m.u32(a + 0x16C), elem=self.m.u32(a + 0x178), body=self.m.u32(a + 0x17C))
        if vt == VT_CARRY: r.update(body=self.m.u32(a + 0x170), anim=self.m.u32(a + 0x174))
        if vt == VT_GOTO: r.update(arrived=self.m.u32(a + 0x164))
        return r

    def row(self):
        s = self.snap(); o = self.order(); u = s.get('unit') or 0
        c = self.cursor()
        ux, uy = self.pos(u) if u else (0, 0)
        oo = ' '.join(f'{k}={v:#x}' if isinstance(v, int) and v > 0xFFFF else f'{k}={v}' for k, v in (o or {}).items() if k != 'addr')
        return (f"state={s.get('state')} sel={s.get('sel'):#x} armed={s.get('armed'):#x} cursor={c} order[{oo}] "
                f"unit {ux:.1f},{uy:.1f} +0x130={self.m.u32(u + 0x130):#x} mode={s.get('mode')}")

    def target(self, a):
        if ',' in a: x, y = map(int, a.split(',')); return x, y
        E = self.elems()
        e = E.get(a) or next((b for b in self.bodies() if self.m.cstr(b + 0x14, 20) == a), None)
        if not e: sys.exit(f'no element {a}')
        return self.centre_client(e)


def sample(g, secs, every=0.05):
    t0 = time.time(); last = None; mk = log_mark()
    while time.time() - t0 < secs:
        r = g.row()
        bs = ' | '.join(f'{g.m.cstr(b + 0x14, 12)} +0x134={g.m.u32(b + 0x134):#x} {g.pos(b)[0]:.0f},{g.pos(b)[1]:.0f}' for b in g.bodies())
        line = r + ' || ' + bs
        if line != last: print(f'{(time.time() - t0) * 1000:6.0f} ms {line}', flush=True)
        last = line; time.sleep(every)
    for l in log_since(mk).splitlines():
        if any(k in l for k in ('target:', 'context:', 'K1', 'wheel', 'click:', 'move #', 'sequencer', 'body', 'Hand', 'hand')):
            print('   log', l.strip()[:200])


def main():
    g = P(); cmd = sys.argv[1] if len(sys.argv) > 1 else 'dump'; a = sys.argv[2:]
    if cmd == 'dump':
        print(g.row()); u = g.unit()
        print(f'commando +0x130={g.m.u32(u + 0x130):#x} +0x304={g.m.u32(u + 0x304):#x} +0x308={g.m.u32(u + 0x308):#x} '
              f'+0x138={g.m.u32(u + 0x138):#x} cam {g.cam()}')
        for b in g.bodies(): print('body', g.body_info(b), 'client', g.centre_client(b))
        E = g.elems()
        for n in ('VIGI_COM0', 'VIGI_COM1'):
            if n in E: print(n, g.body_info(E[n]), 'client', g.centre_client(E[n]))
    elif cmd == 'hover':
        x, y = g.target(a[0]); g.hover(x, y, 0.4, confirm=False); print(f'hover {x},{y}:', g.row())
    elif cmd == 'key':
        T('post', a[0]); time.sleep(0.4); print(g.row())
    elif cmd == 'click':
        x, y = g.target(a[0]); T('seq', 0, f'W:{x},{y}', f'v:{x},{y}', 'p:150', f'{"d" if a[1:] == ["d"] else "c"}:{x},{y}')
        sample(g, 6.0)
    elif cmd == 'rclick':
        x, y = map(int, a[0].split(',')) if a else g.rest
        T('seq', 0, f'W:{x},{y}', f'r:{x},{y}'); sample(g, 4.0)
    elif cmd == 'sample':
        sample(g, float(a[0]) if a else 3.0)
    elif cmd == 'centre':
        E = g.elems(); g.centre_on(E[a[0]]); print('client', g.centre_client(E[a[0]]), g.row())
    elif cmd == 'save':
        T('seq', 0, 'C:S'); time.sleep(1.5); print(g.row())
    elif cmd == 'load':
        T('seq', 0, 'C:L'); time.sleep(3); print(g.row())
    elif cmd == 'Ssave':
        T('seq', 0, 'S:S'); time.sleep(1.5); print(g.row())
    elif cmd == 'stab':
        E, c = K.setup(g)
        r = K.sc_stab(g, E, c, True)
        print('stab result', r, '| dead' if g.m.u32(E['VIGI_COM0'] + 0x228) & 0x1000 else '| alive')
        print(g.row())
    elif cmd == 'buttons':
        eng = g.eng(); menu = g.m.u32(g.m.u32(eng + 0x1428) + 0x320); out = {}
        for i in range(min(g.m.u32(menu + 0x11C), 40)):
            b = g.m.u32(menu + 0x7C + 4 * i)
            if b: out[hex(g.m.u32(b + 0x2C) & 0xFFFF)] = g.m.u32(b + 0x3C)
        print('buttons', out)
        print('slots (type, DISPONIBLE, accion, activa, BITDESACTIVA, BEMPIEZAACTIVA):',
              [tuple(hex(v) for v in t) for t in cs.snapshot(g.m, want_slots=True).get('slots', [])])
    else:
        print(__doc__)


if __name__ == '__main__':
    main()
