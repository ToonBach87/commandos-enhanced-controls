"""Stage 8.3 (D167 §2 accuracy): the player documents in release/ agree with the implementation.
Version = CEC_VERSION; default keys = the cec.ini defaults; every setting named in them is a real player setting;
every key used in a setting example is one the parser understands; no private-beta wording is left.
Usage: python3 -I test_release_docs.py"""
import os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
rd = lambda *p: open(os.path.join(ROOT, *p), encoding='utf-8').read()
main, cfg, ini = rd('mod', 'src', 'cec_main.c'), rd('mod', 'src', 'cec_cfg.c'), rd('mod', 'config', 'cec.ini')
docs = {n: rd('release', n) for n in ('player_guide.html', 'player_guide.md', 'README.txt', 'RELEASE_NOTES.md')}
text = {n: re.sub(r'[*`]', '', re.sub(r'<[^>]+>', '', d)) for n, d in docs.items()}   # HTML tags, Markdown emphasis removed
results = []
def check(ok, what): results.append(bool(ok)); print(('PASS  ' if ok else 'FAIL  ') + what)

ver = re.search(r'#define CEC_VERSION "([^"]+)"', main).group(1)
for n, t in text.items():
    check(ver in t, f'{n}: names version {ver}')
player = re.findall(r'"(\w+)"', re.search(r'k_player\[\] = \{(.*?)\};', cfg, re.S).group(1))
defaults = dict(re.findall(r'^([A-Z_]+)\s*=\s*([^;\s]+)', ini.split('[Diagnostics]')[0], re.M))
check(defaults.get('PAN_KEY') == 'Z' and defaults.get('COMBAT_KEY') == 'SPACE', f'cec.ini defaults: PAN_KEY {defaults.get("PAN_KEY")}, COMBAT_KEY {defaults.get("COMBAT_KEY")}')
for n, t in text.items():
    if n == 'RELEASE_NOTES.md': continue
    check(re.search(r'[Hh]old\s+Z\b', t) and re.search(r'hold\s+Space', t, re.I), f'{n}: hold Z pans, hold Space = Combat Mode')
    bad = [m for m in re.findall(r'[Hh]old\s+(?:Left\s+)?Ctrl', t)]
    check(not bad, f'{n}: no "hold Ctrl" panning instruction ({bad})')
keys = set(re.findall(r'\{"(\w+)", CEC_VK_', cfg))
for n, t in text.items():
    used = re.findall(r'\b([A-Z][A-Z_0-9]{2,})\s*=\s*([A-Za-z0-9.]+)', t)
    names = {a for a, _ in used if a not in ('WINEDLLOVERRIDES',)}
    check(names <= set(player), f'{n}: settings named are real ({sorted(names - set(player))})')
    kv = [v for a, v in used if a.endswith('_KEY')]
    check(all(v.upper() in keys or re.fullmatch(r'[A-Z0-9]', v.upper()) for v in kv), f'{n}: key values parse ({kv})')
    pat = r'(?i)not for distribution|do not share|person who gave you' + ('' if n == 'RELEASE_NOTES.md' else r'|private test|\bbeta 1\b')
    priv = re.findall(pat, t)   # the release notes may name the earlier private builds
    check(not priv, f'{n}: no private-beta wording ({priv})')
REPO = 'https://github.com/ToonBach87/commandos-enhanced-controls'   # project home (D175, D178)
for n, t in text.items():
    check(REPO + '/issues' in t and 'GitHub' in t, f'{n}: bug reports go to GitHub Issues ({REPO}/issues)')
    left = sorted(set(re.findall(r'\{\{(\w+)\}\}', docs[n])))
    check(not left, f'{n}: no placeholders left ({left})')
check(REPO in rd('README.md') and REPO + '/issues' in rd('README.md'), 'README.md (repository): project address and Issues')
rel_sha = re.search(r'^SHA=([0-9a-f]{64})$', rd('tools', 'scripts', 'build_release.sh'), re.M).group(1)
check(f'SHA-256 `{rel_sha}`' in docs['RELEASE_NOTES.md'], f'RELEASE_NOTES.md names the release DLL hash of build_release.sh ({rel_sha[:8]})')
check(re.search(r'built with i686-w64-mingw32-gcc \(GCC\) \d', docs['RELEASE_NOTES.md']), 'RELEASE_NOTES.md names the compiler')
check(re.search(r'hobby project', text['README.txt'], re.I) and re.search(r'no guarantee', text['README.txt'], re.I)
      and re.search(r'fork', text['README.txt'], re.I), 'README.txt: hobby project, as is, no guarantee, forks welcome')
lic = rd('LICENSE')
check(lic.startswith('MIT License') and re.search(r'^Copyright \(c\) 2026 Shaun ToonBach87$', lic, re.M), 'LICENSE: MIT, Copyright (c) 2026 Shaun ToonBach87')
print(f'\n{sum(results)}/{len(results)} checks passed'); sys.exit(0 if all(results) else 1)
