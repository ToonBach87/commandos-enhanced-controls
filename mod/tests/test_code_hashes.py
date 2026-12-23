"""Stage 8.1 (D164) offline check of the code verification hashes. Local only: reads the user's own original exe.

For every cec_code_ok(VA, N, "sha256") call in mod/src:
  1. the SHA-256 of the N bytes at VA in game/original/comandos.exe equals the hash in the source;
  2. the built DLL does not contain those bytes (whole range, and every 8-byte window of it).
Also checks that no byte-array copies of game code ('static const unsigned char' + bytes_equal/bytes_at) remain.
Usage: python3 -I test_code_hashes.py [dll]"""
import glob, hashlib, os, re, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, 'mod', 'src')
EXE = os.path.join(ROOT, 'game', 'original', 'comandos.exe')
DLL = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'builds', 'winmm.dll')
results = []


def check(ok, what):
    results.append(bool(ok))
    print(('PASS  ' if ok else 'FAIL  ') + what)


if not os.path.exists(EXE):
    print('SKIP: game/original/comandos.exe not present'); sys.exit(0)
d = open(EXE, 'rb').read()
pe = struct.unpack_from('<I', d, 0x3C)[0]
ns, so = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
secs = []
for i in range(ns):
    o = pe + 24 + so + i * 40
    vs, va, rs, ro = struct.unpack_from('<IIII', d, o + 8)
    secs.append((0x400000 + va, rs, ro))


def exe_bytes(va, n):
    for base, rs, ro in secs:
        if base <= va and va + n <= base + rs: return d[ro + va - base: ro + va - base + n]
    raise ValueError(hex(va))


macros = {}
files = glob.glob(os.path.join(SRC, '*.h')) + glob.glob(os.path.join(SRC, '*.c'))
for f in files:
    for m in re.finditer(r'#define\s+(CEC_\w+)\s+\(?(0x[0-9A-Fa-f]+)u?\)?', open(f).read()):
        macros[m.group(1)] = int(m.group(2), 16)


def ev(expr):
    e = re.sub(r'\b(CEC_\w+)\b', lambda m: str(macros[m.group(1)]), expr.strip())
    return eval(re.sub(r'(0x[0-9A-Fa-f]+)[uU]', r'\1', e), {}, {})


dll = open(DLL, 'rb').read()
calls = 0
for f in sorted(files):
    s = open(f).read()
    for m in re.finditer(r'cec_code_ok\(\s*([^,]+?),\s*(\d+),\s*"([0-9a-f]{64})"\s*\)', s):
        va, n, hx = ev(m.group(1)), int(m.group(2)), m.group(3)
        real = exe_bytes(va, n)
        calls += 1
        # ranges under 8 bytes (5-byte thunks, 'mov eax,1; ret') are too generic to search for: the compiler emits
        # such sequences in our own code; they are hash-checked like the rest
        found = n >= 8 and any(real[i:i + 8] in dll for i in range(0, n - 7))
        check(hashlib.sha256(real).hexdigest() == hx and not found,
              f'{os.path.basename(f)}: {hex(va)}..+{n}: hash = the original exe\'s bytes; '
              + ('no 8-byte window of it in the DLL' if n >= 8 else 'short range (hash only)'))
    if re.search(r'\b(bytes_equal|bytes_at)\s*\(', s):
        check(False, f'{os.path.basename(f)}: an old byte-compare helper remains')
check(calls >= 48, f'{calls} code ranges verified by hash')
print(f'\n{sum(results)}/{len(results)} checks passed')
sys.exit(0 if all(results) else 1)
