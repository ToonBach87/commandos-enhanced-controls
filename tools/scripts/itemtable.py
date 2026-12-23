"""Read-only: dump the knapsack item table of comandos.exe (analyst-identified layout,
10 dwords per record: hotkey, name*, token*, a, b, c, icon*, mouse_icon*, palette*, d).
Usage: python -I itemtable.py <exe> <0xStartVA> <count>"""
import sys, struct, pefile
exe = sys.argv[1]; va = int(sys.argv[2], 16); n = int(sys.argv[3])
pe = pefile.PE(exe, fast_load=True); base = pe.OPTIONAL_HEADER.ImageBase
data = open(exe, 'rb').read()
def off(v): return pe.get_offset_from_rva(v - base)
def s(v):
    if not v: return '-'
    try: return data[off(v):off(v) + 40].split(b'\0')[0].decode('latin1')
    except Exception: return hex(v)
for i in range(n):
    r = struct.unpack_from('<10I', data, off(va + 40 * i))
    hk = r[0]; hks = repr(chr(hk)) if 32 < hk < 127 else hex(hk)
    print(f'{va+40*i:#x} key={hks:6} {s(r[1]):14} {s(r[2]):16} a={r[3]:#x} b={struct.unpack("<i",struct.pack("<I",r[4]))[0]} c={r[5]:#x} {s(r[6])} {s(r[7])} {s(r[8])} d={r[9]:#x}')
