"""Read-only: dump dwords at a VA range of comandos.exe; annotate pointers to strings
and ILT stubs (resolved jmp target). Usage: python -I dwords.py <exe> <0xVA> <count>"""
import sys, struct, pefile
exe = sys.argv[1]; va0 = int(sys.argv[2], 16); n = int(sys.argv[3])
pe = pefile.PE(exe, fast_load=True); base = pe.OPTIONAL_HEADER.ImageBase
data = open(exe, 'rb').read()
def rd(va, k):
    try: o = pe.get_offset_from_rva(va - base)
    except Exception: return None
    return data[o:o + k] if o is not None and o + k <= len(data) else None
def ann(v):
    b = rd(v, 64)
    if not b: return ''
    if b[0] == 0xE9 and v < 0x420000: return f'-> jmp {v + 5 + struct.unpack_from("<i", b, 1)[0]:#x}'
    s = b.split(b'\0')[0]
    if len(s) >= 3 and all(32 <= c < 127 for c in s): return f'"{s.decode()}"'
    return ''
for i in range(n):
    va = va0 + 4 * i; v = struct.unpack('<I', rd(va, 4))[0]
    print(f'{va:#x}: {v:#010x} {ann(v)}')
