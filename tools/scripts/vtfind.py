"""Read-only: find which RTTI-labelled vtables (from analysis/dumps/index.txt) contain a
function (directly or via its ILT stub), and at which slot.
Usage: python -I vtfind.py <exe> <0xFunc> [...]"""
import sys, struct, os, pefile
exe = sys.argv[1]; data = open(exe, 'rb').read()
pe = pefile.PE(exe, fast_load=True); base = pe.OPTIONAL_HEADER.ImageBase
D = os.path.join(os.path.dirname(__file__), '..', '..', 'analysis', 'dumps', 'index.txt')
vts = sorted((int(l.split()[1], 16), l.split()[2]) for l in open(D) if l.startswith('SYM') and l.rstrip().endswith('::vftable'))
text = [s for s in pe.sections if s.Name.startswith(b'.text')][0]
def stubs(t):
    out = []
    for o in range(text.PointerToRawData, text.PointerToRawData + 0x10000):
        if data[o] == 0xE9:
            va = base + text.VirtualAddress + o - text.PointerToRawData
            if va + 5 + struct.unpack_from('<i', data, o + 1)[0] == t: out.append(va)
    return out
for a in sys.argv[2:]:
    t = int(a, 16); cands = [t] + stubs(t)
    for c in cands:
        pat = struct.pack('<I', c); i = data.find(pat)
        while i != -1:
            va = base + pe.get_rva_from_offset(i)
            owner = [v for v in vts if v[0] <= va]
            if owner and va - owner[-1][0] < 0x400:
                print(f'{t:#x} (via {c:#x}) at {va:#x} = {owner[-1][1]} slot {(va-owner[-1][0])//4} (+{va-owner[-1][0]:#x})')
            i = data.find(pat, i + 1)
