"""Read-only external observer of Commandos BEL game state (Stage 2.1/2.3 validation tool).

Reads the running game's memory through /proc/<pid>/mem (Linux, Wine). It NEVER writes.
Only valid for comandos.exe SHA-256 349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7.
Offsets come from Stage 1 static analysis (research/reverse_engineering/); names are analyst-assigned.

Usage:
  python -I cec_state.py            # one snapshot
  python -I cec_state.py --watch    # print a line whenever the snapshot changes (Ctrl+C to stop)
  python -I cec_state.py --slots    # also dump the selected commando's knapsack slots
"""
import os, re, struct, sys, time

ENGINE_PTR = 0x7812B8          # DAT_007812b8 = new ClassEngineJuego (FUN_00598b80)
VT_ENGINE = 0x6F3828           # ClassEngineJuego::vftable (RTTI)
VT_SUBIF_ALIADO = 0x6F8AE4     # ClassSubInterfaceAliado::vftable (RTTI)
OFF_CTL = 0x1428               # engine -> interface controller
OFF_CUR_SUBIF = 0x380          # controller -> current sub-interface
P_STATE, P_UNIT, P_ARMED, P_SEL, P_SLOTS, P_UBLK, P_ARMTYPE = 0xDB4, 0xDB8, 0xDBC, 0xDC0, 0xD80, 0xF80, 0xF84
SLOT_SIZE, S_TYPE, S_DISP, S_ACCION = 0x94, 0x20, 0x2C, 0x48
# slot properties parsed by FUN_005dcf70 (names are the game's own keys)
S_ACTIVA, S_BITDESACTIVA, S_BEMPIEZAACTIVA = 0x34, 0x3C, 0x74
A_STATE, A_TARGET = 0x160, 0x174  # ClassAcUsuarioGoto-derived actions: internal state / target element (E.3)
U_FLAGS, U_ACTION, U_CURSOR = 0x338, 0x33C, 0x328
ITEM_NAMES = {0x01: 'PISTOLA', 0x07: 'CUCHILLO', 0x05: 'CEPO', 0x25: 'SEGNUELO'}


def find_pid():
    for d in os.listdir('/proc'):
        if not d.isdigit():
            continue
        try:
            cmd = open(f'/proc/{d}/cmdline', 'rb').read().lower()
        except OSError:
            continue
        if b'comandos.exe' in cmd and b'explorer' not in cmd and b'start.exe' not in cmd:
            try:
                maps = open(f'/proc/{d}/maps').read()
            except OSError:
                continue
            if re.search(r'^00400000-', maps, re.M):
                return int(d)
    return None


class Mem:
    def __init__(self, pid):
        self.f = open(f'/proc/{pid}/mem', 'rb', buffering=0)

    def read(self, addr, n):
        if not addr or addr < 0x10000 or addr > 0xFFFFFFFF:
            return None
        try:
            self.f.seek(addr)
            b = self.f.read(n)
            return b if len(b) == n else None
        except OSError:
            return None

    def u32(self, addr):
        b = self.read(addr, 4)
        return struct.unpack('<I', b)[0] if b else None

    def cstr(self, addr, n=32):
        b = self.read(addr, n)
        return b.split(b'\0')[0].decode('latin1') if b else None

    def rtti(self, obj):
        """MSVC RTTI class name of a polymorphic object (vptr[-1] -> COL -> TypeDescriptor+8)."""
        vt = self.u32(obj)
        col = self.u32(vt - 4) if vt else None
        td = self.u32(col + 12) if col else None
        name = self.cstr(td + 8, 64) if td else None
        if name and name.startswith('.?AV'):
            return name[4:].split('@')[0]
        return f'vt={vt:#x}' if vt else None


def snapshot(m, want_slots=False):
    s = {}
    eng = m.u32(ENGINE_PTR)
    s['engine'] = eng
    if not eng or m.u32(eng) != VT_ENGINE:
        s['phase'] = 'no-engine'
        return s
    s['mode'] = m.u32(eng + 0x108); s['flag110'] = m.u32(eng + 0x110)
    s['gameplay'] = s['flag110'] != 1 and s['mode'] in (0, 0xE, 0x11)  # FUN_00594590
    ctl = m.u32(eng + OFF_CTL)
    s['ctl'] = ctl
    if not ctl:
        s['phase'] = 'no-mission'
        return s
    sub = m.u32(ctl + OFF_CUR_SUBIF)
    s['subif'] = sub
    s['subif_class'] = m.rtti(sub) if sub else None
    if not sub or m.u32(sub) != VT_SUBIF_ALIADO:
        s['phase'] = 'mission/no-ally-panel'
        return s
    s['phase'] = 'mission/ally'
    s['token'] = m.cstr(sub + 8)
    s['state'] = m.u32(sub + P_STATE)
    unit = m.u32(sub + P_UNIT)
    s['unit'] = unit
    s['unit_class'] = m.rtti(unit) if unit else None
    for key, off in (('armed', P_ARMED), ('sel', P_SEL)):
        p = m.u32(sub + off)
        s[key] = m.u32(p + S_TYPE) if p else 0
    s['armtype'] = m.u32(sub + P_ARMTYPE)
    if unit:
        s['uflags'] = m.u32(unit + U_FLAGS)
        act = m.u32(unit + U_ACTION)
        s['action'] = m.rtti(act) if act else None
        s['astate'] = m.u32(act + A_STATE) if act else None
        s['atarget'] = m.u32(act + A_TARGET) if act else None
        s['cursor'] = m.u32(unit + U_CURSOR)
    if want_slots:
        slots = []
        base = m.u32(sub + P_SLOTS)
        for i in range(64):
            p = base + i * SLOT_SIZE if base else None
            t = m.u32(p + S_TYPE) if p else None
            if not t:
                break
            slots.append((t, m.u32(p + S_DISP), m.u32(p + S_ACCION), m.u32(p + S_ACTIVA), m.u32(p + S_BITDESACTIVA),
                          m.u32(p + S_BEMPIEZAACTIVA)))
        s['slots'] = slots
    return s


def fmt(s):
    def it(t):
        return f"{t:#x}({ITEM_NAMES[t]})" if t in ITEM_NAMES else (f'{t:#x}' if isinstance(t, int) else str(t))
    g = f"mode={s.get('mode', 0):#x}{'' if s.get('gameplay') else '(no-gameplay)'}"
    if s.get('phase') != 'mission/ally':
        return f"phase={s.get('phase')} {g} subif={s.get('subif_class')}"
    out = (f"phase=ally {g} token={s['token']} state={s['state']} sel={it(s['sel'])} armed={it(s['armed'])} "
           f"armtype={it(s['armtype'])} action={s.get('action')}/{s.get('astate')} uflags={s.get('uflags', 0):#x} cursor={s.get('cursor')}")
    if 'slots' in s:
        out += '\n  slots(type,DISPONIBLE,ACCION,ACTIVA,BITDESACTIVA,BEMPIEZAACTIVA)=' + ' '.join(
            f'({it(t)},{d},{a:#x},{ac},{bd},{be})' for t, d, a, ac, bd, be in s['slots'])
    return out



# ---- Stage 3.1 test support (read-only) -------------------------------------------------------------
OFF_CURSOR_ELEM = 0xBC        # engine -> ClassElementoCursor (token "CURSOR"); +8/+0xC = world position under the
                              # game's cursor, i.e. the game's own screen->world result (runtime, F.8)
VT_BICHO, VT_BICHO_ALIADO = 0x6F0EC4, 0x6F18EC  # RTTI ClassBicho / ClassBichoAliado vtables
OFF_UNIT_NAME, OFF_UNIT_ANIM = 0x14, 0x1B0      # inline names seen at runtime, e.g. "pat_cond0_0001", "ANDAR"
CAM_KY = 1.5557               # world y units per screen pixel (x is 1:1); measured with the cursor element


def unit_pos(m, unit):
    b = m.read(unit + 8, 8)
    return struct.unpack('<ff', b) if b else (0.0, 0.0)


def cursor_world(m):
    eng = m.u32(ENGINE_PTR)
    c = m.u32(eng + OFF_CURSOR_ELEM) if eng else None
    return unit_pos(m, c) if c else None


def find_units(pid, m, names):
    """name -> object address for ClassBicho/ClassBichoAliado objects (heap scan for the vtable)."""
    want, out = set(names), {}
    keys = (struct.pack('<I', VT_BICHO), struct.pack('<I', VT_BICHO_ALIADO))
    for line in open(f'/proc/{pid}/maps'):
        f = line.split()
        a, b = [int(x, 16) for x in f[0].split('-')]
        if 'rw' not in f[1] or b > 0x80000000 or len(f) > 5 or b - a > 64 << 20:
            continue
        data = m.read(a, b - a)
        if not data:
            continue
        for k in keys:
            i = data.find(k)
            while i >= 0:
                if i % 4 == 0:
                    n = m.cstr(a + i + OFF_UNIT_NAME, 24)
                    if n in want:
                        out[n] = a + i
                i = data.find(k, i + 4)
    return out

def main():
    pid = find_pid()
    if not pid:
        print('comandos.exe not running'); return 1
    m = Mem(pid)
    if m.u32(ENGINE_PTR) is None:
        print(f'pid {pid}: cannot read memory'); return 1
    if '--watch' in sys.argv:
        last = None
        t0 = time.time()
        while True:
            try:
                line = fmt(snapshot(m, '--slots' in sys.argv))
            except Exception as e:  # process exited
                print('stopped:', e); return 0
            if line != last:
                print(f'{time.time() - t0:8.2f}s {line}', flush=True)
                last = line
            time.sleep(0.02)
            if not os.path.exists(f'/proc/{pid}'):
                print('process exited'); return 0
    print(f'pid {pid}:', fmt(snapshot(m, True)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
