"""Read-only query helper over the git-ignored Ghidra dumps in analysis/dumps/.
  fn <addr>        print decompiled function (Ghidra output, not source)
  callers <addr>   callers of a function (resolved through ILT thunks)
  callees <addr>   resolved callees of a function
  xref <name|addr> references to a symbol from index.txt
  grep <regex>     functions whose decompilation matches regex (addr + matching lines)
"""
import sys, re, os
D = os.path.join(os.path.dirname(__file__), '..', '..', 'analysis', 'dumps')
def norm(a): return a.lower().replace('0x', '').zfill(8)
def funcs():
    cur, buf = None, []
    for line in open(os.path.join(D, 'all.c'), errors='replace'):
        if line.startswith('//@@ FUNC '):
            if cur: yield cur, ''.join(buf)
            cur, buf = line.split()[2], [line]
        else: buf.append(line)
    if cur: yield cur, ''.join(buf)
def calls():
    for l in open(os.path.join(D, 'calls.txt')):
        p = l.split()
        yield p[1], p[2], p[3], p[4]
cmd, arg = sys.argv[1], sys.argv[2]
if cmd == 'fn':
    a = norm(arg)
    for ad, body in funcs():
        if ad == a: print(body); break
elif cmd == 'callers':
    a = norm(arg); seen = {}
    for site, caller, via, tgt in calls():
        if tgt == a: seen.setdefault(caller, []).append(site)
    for c, s in sorted(seen.items()): print(c, 'sites', ','.join(s))
elif cmd == 'callees':
    a = norm(arg); out = []
    for site, caller, via, tgt in calls():
        if caller == a: out.append((site, tgt))
    for s, t in out: print(s, '->', t)
elif cmd == 'xref':
    for l in open(os.path.join(D, 'index.txt')):
        if l.startswith('XREF') and (l.split()[5] == arg or l.split()[1] == norm(arg)): print(l.rstrip())
elif cmd == 'grep':
    rx = re.compile(arg)
    for ad, body in funcs():
        hits = [l.strip() for l in body.splitlines() if rx.search(l)]
        if hits: print(ad, '|', ' || '.join(hits[:4])[:300])
