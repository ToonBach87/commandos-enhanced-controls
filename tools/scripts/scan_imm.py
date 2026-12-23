"""Linear-sweep .text and report instructions whose immediate operand matches given values (read-only)."""
import sys, pefile, capstone
path = sys.argv[1]; vals = {int(v, 0) for v in sys.argv[2:]}
pe = pefile.PE(path, fast_load=True)
text = next(s for s in pe.sections if s.Name.startswith(b'.text'))
base = pe.OPTIONAL_HEADER.ImageBase + text.VirtualAddress
code = text.get_data()
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32); md.detail = True; md.skipdata = True
for ins in md.disasm(code, base):
    if ins.mnemonic in ('cmp', 'sub', 'push', 'mov', 'add') :
        for op in ins.operands:
            if op.type == capstone.x86.X86_OP_IMM and (op.imm & 0xffffffff) in vals:
                print(hex(ins.address), ins.mnemonic, ins.op_str)
