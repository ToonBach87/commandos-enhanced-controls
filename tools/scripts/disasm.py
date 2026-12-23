"""Read-only: disassemble N instructions of comandos.exe at a VA (capstone, x86-32).
Usage: python -I disasm.py <exe> <0xVA> [count]
Only valid for .text/.rdata/.data where raw offset == RVA (true for this exe's
.text/.rdata/.data; NOT for .idata/.rsrc)."""
import sys, pefile, capstone
exe, va = sys.argv[1], int(sys.argv[2], 16)
n = int(sys.argv[3]) if len(sys.argv) > 3 else 20
pe = pefile.PE(exe, fast_load=True)
off = pe.get_offset_from_rva(va - pe.OPTIONAL_HEADER.ImageBase)
data = open(exe, 'rb').read()[off:off + n * 16]
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
for i, ins in enumerate(md.disasm(data, va)):
    if i >= n: break
    print(f"{ins.address:08x}  {ins.bytes.hex():<20} {ins.mnemonic} {ins.op_str}")
