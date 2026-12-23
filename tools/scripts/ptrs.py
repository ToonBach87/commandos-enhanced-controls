"""Read-only: for each target VA, find ILT 'jmp rel32' stubs pointing at it and every
4-byte-aligned or unaligned occurrence of the target/stub address as a little-endian
dword in the file (function-pointer tables, vtables, push imm32).
Usage: python -I ptrs.py <exe> <0xVA> [...]"""
import sys, struct, pefile
exe = sys.argv[1]; data = open(exe, 'rb').read()
pe = pefile.PE(exe, fast_load=True); base = pe.OPTIONAL_HEADER.ImageBase
secs = [(s.Name.rstrip(b'\0').decode(), s.VirtualAddress, s.PointerToRawData, s.SizeOfRawData) for s in pe.sections]
def off2va(o):
    for n, va, raw, sz in secs:
        if raw <= o < raw + sz: return base + va + (o - raw), n
    return None, None
text = [s for s in secs if s[0] == '.text'][0]
for a in sys.argv[2:]:
    t = int(a, 16); stubs = []
    # ILT region scan (whole .text, E9 at instruction start not guaranteed -> report all)
    for o in range(text[2], text[2] + text[3] - 5):
        if data[o] == 0xE9:
            va, _ = off2va(o)
            if va + 5 + struct.unpack_from('<i', data, o + 1)[0] == t and va < 0x420000:
                stubs.append(va)
    print(f"target {t:#x} ILT stubs: {[hex(s) for s in stubs]}")
    for v in [t] + stubs:
        pat = struct.pack('<I', v); i = data.find(pat)
        while i != -1:
            va, sec = off2va(i); print(f"   dword {v:#x} at {va:#x} ({sec})")
            i = data.find(pat, i + 1)
