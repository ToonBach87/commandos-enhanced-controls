#!/usr/bin/env python3
"""Mission codes for the game's own NEW GAME -> PASSWORD menu (Stage 6.1 test infrastructure; read-only).

The game decodes a 5-character code with FUN_005bde20 (G.18): four characters in base 35 over the alphabet at
0x76D680 give a value v; the fifth is a checksum character alphabet[((v>>15)+(v>>10)+(v>>5)) & 31]; x = (K1 ^ v) &
0xFFFFF (complemented when (K1 ^ v) & 1), y = (x >> 1) ^ K2, u = y & 0x7FFFF must have the parity of (K1 ^ v) & 1;
then u >> 13 gives a 0..2 value (/20) and the list index (%20 + 1). FUN_00576f00 maps the index past the six tutorials
of MISIONES.DAT, so index m loads the campaign mission NUMMISION m + 1 (runtime: index 3 loaded MAPA0002, NUMMISION 4).
The constants are read from the original executable; nothing is written anywhere.

Usage: python -I mission_codes.py [NUMMISION ...]   (no argument: all campaign missions 2..20)"""
import functools, os, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXE = os.path.join(ROOT, 'game', 'original', 'comandos.exe')

# NUMMISION -> mission file and commandos (MISIONES.DAT + the .MIS files, F.22)
MISSIONS = {
    2: ('MAPA0001', 'Green Beret, Sniper, Marine, Sapper, Driver'),
    3: ('MAPA0003', 'Green Beret, Marine, Sapper, Spy'),
    4: ('MAPA0002', 'Green Beret, Sniper, Marine, Sapper, Driver'),
    5: ('MAPA0006', 'Green Beret, Driver, Spy'),
    # Stage 6.3: the rest of MISIONES.DAT (commando sets from the .MIS tokens; disguised = EMPIEZADISFRAZADO 1)
    6: ('MAPA0007', 'Green Beret, Sniper, Sapper'), 7: ('MAPA0018', ''), 8: ('MAPA0008', ''),
    9: ('MAPA0009', 'Spy disguised'), 10: ('MAPA0004', ''), 11: ('MAPA0015', 'Spy disguised'),
    12: ('MAPA0013', 'Green Beret, Sniper, Spy; Spy disguised'), 13: ('MAPA0005', 'Green Beret, Sniper, Marine, Sapper, Driver; water'),
    14: ('MAPA0019', ''), 15: ('MAPA0016', ''), 16: ('MAPA0010', ''), 17: ('MAPA0012', 'Spy disguised'),
    18: ('MAPA0011', ''), 19: ('MAPA0017', ''), 20: ('MAPA0020', ''),
}


@functools.lru_cache(None)
def _consts():
    d = open(EXE, 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    ns = struct.unpack_from('<H', d, pe + 6)[0]
    so = struct.unpack_from('<H', d, pe + 20)[0]
    secs = []
    for i in range(ns):
        o = pe + 24 + so + i * 40
        secs.append((0x400000 + struct.unpack_from('<I', d, o + 12)[0], struct.unpack_from('<I', d, o + 16)[0],
                     struct.unpack_from('<I', d, o + 20)[0]))

    def rd(va, n):
        for v, size, raw in secs:
            if v <= va < v + size: return d[raw + va - v: raw + va - v + n]
        raise ValueError(hex(va))
    alpha = rd(0x76D680, 36)
    k1, k2 = struct.unpack('<II', rd(0x76D6A8, 8))
    return alpha, k1, k2


def _decode(v):
    """the game's FUN_005bde20 on the value v: (index 1..20, value 0..2, field3, field1) or None"""
    alpha, k1, k2 = _consts()
    t = k1 ^ v
    x, p = t & 0xFFFFF, t & 1
    if p: x = ~x & 0xFFFFFFFF
    y = (x >> 1) ^ k2
    u = y & 0x7FFFF
    if bin(u).count('1') & 1 != p: return None
    if (u >> 13) // 20 > 2: return None
    return (u >> 13) % 20 + 1, (u >> 13) // 20, u >> 9 & 0xF, y & 0x1FF


def _encode(v):
    alpha = _consts()[0]
    s, w = '', v
    for _ in range(4):
        s += chr(alpha[w % 35]); w //= 35
    return s + chr(alpha[((v >> 15) + (v >> 10) + (v >> 5)) & 0x1F])


@functools.lru_cache(None)
def code(nummision):
    """a code the game accepts for campaign mission NUMMISION (2..20): value 0, fields 0"""
    if not 2 <= nummision <= 20: raise ValueError('codes reach NUMMISION 2..20 (mission 1 is NEW GAME)')
    want = (nummision - 1, 0, 0)
    for v in range(35 ** 4):
        r = _decode(v)
        if r and r[:3] == want and r[3] == 0: return _encode(v)
    for v in range(35 ** 4):
        r = _decode(v)
        if r and r[:3] == want: return _encode(v)
    raise LookupError(nummision)


if __name__ == '__main__':
    for n in map(int, sys.argv[1:]) if sys.argv[1:] else range(2, 21):
        print(n, code(n), MISSIONS.get(n, ('', ''))[0])
