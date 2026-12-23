"""Stage 8.1 (D163-D165), Stage 8.3 (D172): configuration file, setting precedence, key bindings, the GROUND_EQUIPMENT alias and the
fail-closed code verification, judged from the DLL's startup log of a real game start (game/working, the private
display). Each case writes game/working/cec.ini (or removes it), starts the game, waits for the game thread's first
startup lines, reads cec_mod.log and stops the game. The example cec.ini is restored at the end.
Runner: inherits CEC_PREFIX/CEC_WINE/CEC_DLLOVERRIDES (GE-Proton) like the other suites.
Usage: python -I stage81_config.py [case ...]"""
import os, shutil, signal, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(os.path.join(ROOT, 'tools', 'scripts'))
import cec_state as cs  # noqa: E402

W = os.path.join(ROOT, 'game', 'working')
INI, LOG, EXAMPLE = os.path.join(W, 'cec.ini'), os.path.join(W, 'cec_mod.log'), os.path.join(ROOT, 'mod', 'config', 'cec.ini')
results = []


def check(ok, what):
    results.append(bool(ok))
    print(('PASS  ' if ok else 'FAIL  ') + what, flush=True)


def stop():
    for _ in range(3):
        pid = cs.find_pid()
        if not pid: return
        try: os.kill(pid, signal.SIGKILL)
        except OSError: pass
        time.sleep(1.5)


def start(ini, env_extra, until='game thread: first message', wait=40):
    stop()
    if ini is None:
        if os.path.exists(INI): os.remove(INI)
    else:
        with open(INI, 'w', newline='') as f: f.write(ini.replace('\n', '\r\n'))
    env = dict(os.environ)
    for k in list(env):
        if k.startswith('CEC_') and k not in ('CEC_PREFIX', 'CEC_WINE', 'CEC_DLLOVERRIDES', 'CEC_RUNNER'): del env[k]
    env.update(env_extra)
    if os.path.exists(LOG): os.remove(LOG)
    subprocess.Popen([os.path.join(ROOT, 'tools', 'scripts', 'run_test.sh')], env=env,
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0, lt = time.time(), ''
    while time.time() - t0 < wait:
        time.sleep(1)
        lt = open(LOG, errors='replace').read() if os.path.exists(LOG) else ''
        if until in lt: break
    time.sleep(3)
    lt = open(LOG, errors='replace').read() if os.path.exists(LOG) else ''
    stop()
    return lt


def has(lt, *parts): return all(p in lt for p in parts)


def line(lt, part):
    l = [x for x in lt.splitlines() if part in x]
    return l[-1][11:200] if l else '-'


def case_noini():
    print('== no cec.ini: defaults', flush=True)
    lt = start(None, {})
    check(has(lt, 'configuration: no cec.ini beside the DLL', 'Combat Modifier (D144): on, key Space',
              'camera panning (Stage 7): on, key Z, sensitivity 1.00, inversion none') and 'setting ' not in lt,
          'no file: Space, Z (D170), sensitivity 1.00, nothing set | ' + line(lt, 'configuration:'))


def norm(lt):
    """the startup log as a set of lines without timestamps, numbers, addresses and the per-setting source lines"""
    import re
    out = set()
    for l in lt.splitlines():
        l = l.split('] ', 1)[1].strip() if l.startswith('[') and '] ' in l else l.strip()
        if l.startswith(('setting ', 'configuration:')) or not l.strip(): continue
        out.add(re.sub(r'(0x)?[0-9a-fA-F]{6,}|\d+(\.\d+)?', '#', l).strip())
    return out


def case_example():
    print('== the delivered example: active defaults = the configuration without a file', flush=True)
    ex = open(EXAMPLE, newline='').read().replace('\r\n', '\n')
    lt0 = start(None, {})
    lt = start(ex, {})
    check(has(lt, 'configuration: cec.ini read from', 'Combat Modifier (D144): on, key Space',
              'camera panning (Stage 7): on, key Z, sensitivity 1.00') and 'is not a known' not in lt and 'is not used' not in lt
          and 'NOT understood' not in lt and 'refused' not in lt, 'example file: read, every value understood, defaults')
    import re
    active = [m.group(1) for m in re.finditer(r'^([A-Z_]+)\s*=', ex, re.M)]
    logged = [n for n in active if f'setting {n} = ' in lt]
    check(len(active) >= 20 and logged == active, f'every active line is read ({len(logged)}/{len(active)})')
    a, b = norm(lt0), norm(lt)
    check(a == b, f'the same startup configuration with and without the file (only without: {sorted(a - b)[:4]}, only with: {sorted(b - a)[:4]})')


def case_ini():
    print('== cec.ini values, case and whitespace, typos, diagnostics section', flush=True)
    lt = start('[Settings]\n  combat_key =   v    ; a letter\nPAN_KEY=Mouse5\npan_sens = 2\nPAN_INVERT = x\n'
               'GROUND_EQUIPMENT = off\nTYPO_KEY = 1\nTEST_HOOKS = 1\n[Diagnostics]\nMOVE_DIAG = yes\n[Other]\nX = 1\n', {})
    check(has(lt, 'setting COMBAT_KEY = v (from cec.ini)', 'Combat Modifier (D144): on, key V'), 'COMBAT_KEY = v (lower case, spaces, comment) -> V')
    check(has(lt, 'camera panning (Stage 7): on, key mouse button 5, sensitivity 2.00, inversion x'), 'PAN_KEY = Mouse5, PAN_SENS = 2, PAN_INVERT = x')
    check(has(lt, 'GROUND_EQUIPMENT=0: contextual ground equipment off') and 'contextual decoy ON' not in lt, 'GROUND_EQUIPMENT = off: ground equipment off')
    check(has(lt, '[Settings] TYPO_KEY is not a known setting', '[Settings] TEST_HOOKS is not a known setting', 'section [Other] is not used')
          and 'CEC_TEST_HOOKS=1' not in lt, 'typos and environment-only names reported and ignored (test hooks stay off)')
    check(has(lt, 'CEC_MOVE_DIAG=1: one log line per Move order'), '[Diagnostics] MOVE_DIAG = yes')


def case_env():
    print('== environment variables override cec.ini', flush=True)
    lt = start('[Settings]\nPAN_SENS = 2\nCOMBAT_KEY = V\n', {'CEC_PAN_SENS': '3', 'CEC_COMBAT_KEY': 'mouse4'})
    check(has(lt, 'setting PAN_SENS = 3 (from environment)', 'sensitivity 3.00', 'Combat Modifier (D144): on, key mouse button 4'),
          'CEC_PAN_SENS=3 and CEC_COMBAT_KEY=mouse4 win over the file')


def case_invalid():
    print('== invalid and refused values fall back with a message', flush=True)
    lt = start('[Settings]\nCOMBAT_KEY = G\nPAN_KEY = LALT\nPAN_SENS = fast\nCONTEXT = maybe\nPAN_INVERT = diagonal\n'
               'PAN_INPUT = mouse\nWHEEL = 2\n', {})
    check(has(lt, 'setting COMBAT_KEY = G (from cec.ini) refused: the letter is one of the game\'s item hot keys; Space is used',
              'Combat Modifier (D144): on, key Space'), 'COMBAT_KEY = G refused -> Space | ' + line(lt, 'COMBAT_KEY = G'))
    check(has(lt, 'setting PAN_KEY = Left Alt (from cec.ini) refused: panning never starts while Alt or Shift is held; the default is used',
              'camera panning (Stage 7): on, key Z'), 'PAN_KEY = LALT refused -> Z')
    check(has(lt, 'PAN_SENS = fast (from cec.ini) NOT understood', 'sensitivity 1.00', 'PAN_INVERT = diagonal (from cec.ini) NOT understood',
              'inversion none', 'PAN_INPUT = mouse (from cec.ini) NOT understood'), 'PAN_SENS/INVERT/INPUT nonsense -> defaults, reported')
    check(has(lt, 'CONTEXT = maybe (from cec.ini) NOT understood', 'WHEEL = 2 (from cec.ini) NOT understood') and
          'CEC_CONTEXT=0' not in lt and 'CEC_WHEEL=0' not in lt, 'on/off nonsense -> feature stays on, reported')
    lt = start('[Settings]\nCOMBAT_KEY = Ctrl\nPAN_KEY = shift\n', {})
    check(has(lt, 'COMBAT_KEY = Ctrl (from cec.ini) refused: Ctrl is the game\'s own Ctrl+click', 'PAN_KEY = Shift (from cec.ini) refused'),
          'COMBAT_KEY = Ctrl and PAN_KEY = shift refused')
    lt = start('[Settings]\nCOMBAT_KEY = capslock\nPAN_KEY = CAPSLOCK\n', {})
    check(has(lt, 'Combat Modifier (D144): on, key Caps Lock', 'PAN_KEY = Caps Lock is also the Combat Modifier key: Z is used for panning',
              'camera panning (Stage 7): on, key Z'), 'the same key twice: panning falls back to Z')
    lt = start('[Settings]\nCOMBAT_KEY = Z\n', {})
    check(has(lt, 'Combat Modifier (D144): on, key Z', 'the default key Z is the Combat Modifier key: V is used for panning',
              'camera panning (Stage 7): on, key V'), 'COMBAT_KEY = Z: panning falls back to V (never the Combat key, never Ctrl)')
    lt = start('[Settings]\nCOMBAT_KEY = Z\nPAN_KEY = Z\n', {})
    check(has(lt, 'PAN_KEY = Z is also the Combat Modifier key: V is used for panning', 'camera panning (Stage 7): on, key V'),
          'COMBAT_KEY = Z and PAN_KEY = Z: V')
    lt = start('[Settings]\nPAN_KEY = LCTRL\n', {})
    check(has(lt, 'setting PAN_KEY = Left Ctrl: note: while Ctrl pans, the game\'s own Ctrl+click', 'camera panning (Stage 7): on, key Left Ctrl'),
          'PAN_KEY = LCTRL: allowed, with the Ctrl+click caution in the log')
    lt = start('[Settings]\nCOMBAT_KEY = F5\nPAN_KEY = 7\n', {})
    check(has(lt, 'setting COMBAT_KEY = F5: note:', 'key F5', 'setting PAN_KEY = 7: note:', 'key 7'),
          'F5 and 7 allowed with a caution')


def case_alias():
    print('== GROUND_EQUIPMENT and its old name DECOY_CONTEXT (D172: the environment beats cec.ini whichever name)', flush=True)
    off = 'contextual ground equipment off'
    lt = start(None, {'CEC_DECOY_CONTEXT': '0'})
    check(has(lt, 'DECOY_CONTEXT (alias of GROUND_EQUIPMENT)=0: ' + off) and 'contextual decoy ON' not in lt, 'old name alone: off')
    ex = open(EXAMPLE, newline='').read().replace('\r\n', '\n')
    lt = start(ex, {'CEC_DECOY_CONTEXT': '0'})
    check(has(lt, 'DECOY_CONTEXT (alias of GROUND_EQUIPMENT)=0: ' + off, 'setting GROUND_EQUIPMENT = on (from cec.ini) not used: '
              'DECOY_CONTEXT = 0 (from environment) takes precedence') and 'contextual decoy ON' not in lt,
          'the delivered example (GROUND_EQUIPMENT = on) and CEC_DECOY_CONTEXT=0: the environment wins, off')
    lt = start('[Settings]\nDECOY_CONTEXT = on\n', {'CEC_GROUND_EQUIPMENT': 'off'})
    check(has(lt, 'GROUND_EQUIPMENT=0: ' + off) and 'contextual decoy ON' not in lt, 'CEC_GROUND_EQUIPMENT=off wins over DECOY_CONTEXT = on')
    lt = start('[Settings]\nGROUND_EQUIPMENT = on\nDECOY_CONTEXT = off\n', {})
    check(off not in lt and 'contextual decoy ON' in lt and 'DECOY_CONTEXT = off (from cec.ini) not used' in lt,
          'both names in cec.ini: GROUND_EQUIPMENT wins (on)')
    lt = start('[Settings]\nDECOY_CONTEXT = off\n', {})
    check(has(lt, 'DECOY_CONTEXT (alias of GROUND_EQUIPMENT)=0: ' + off), 'old name alone in cec.ini: off')


def case_disable():
    print('== DISABLE in cec.ini', flush=True)
    lt = start('[Settings]\nDISABLE = yes\n', {}, until='mod disabled', wait=25)
    check(has(lt, 'CEC_DISABLE=1: mod disabled, forwarding only') and 'exe sha256' not in lt, 'DISABLE = yes: forwarding only')


def case_verify():
    print('== code verification by SHA-256 (D164): normal start and fail-closed', flush=True)
    lt = start(None, {})
    ok = has(lt, 'exe sha256=349fab97', 'SUPPORTED', 'H-1 installed', 'H-2 installed', 'contextual decoy ON',
             'camera setter (FUN_0061d4d0, the world view\'s own SetCameraPos): code verified', 'automatic contextual selection timer on')
    bad = [x for x in ('differs', 'MISMATCH', 'NOT installed', 'not verified', 'could not be verified') if x in lt]
    check(ok and not bad, f'supported exe: every hook and call verified by hash, all features on (problems: {bad})')
    lt = start(None, {'CEC_TEST_HOOKS': '1', 'CEC_TEST_CODE_MISMATCH': '1'})
    off = has(lt, 'every code verification fails', 'internal selection functions (OnCommand 0x5EB370, Deselect 0x5DFDE0): CODE MISMATCH',
              'H-1 NOT installed', 'CODE MISMATCH: camera panning off', 'movement observer', 'CODE MISMATCH: movement observation off')
    on = [x for x in ('H-1 installed', 'H-2 installed', 'contextual decoy ON', 'contextual Hand ON', 'automatic contextual selection timer on',
                      'camera panning (contextual selection off) timer on') if x in lt]
    check(off and not on, f'every check failing: no hook installed (H-2 not even needed), no internal call, no panning, no '
          f'contextual equipment; the game still starts (on: {on})')


CASES = ['noini', 'example', 'ini', 'env', 'invalid', 'alias', 'disable', 'verify']


def main():
    which = sys.argv[1:] or CASES
    try:
        for c in CASES:
            if c in which: globals()['case_' + c]()
    finally:
        stop()
        shutil.copyfile(EXAMPLE, INI)
    print(f'\n{sum(results)}/{len(results)} checks passed', flush=True)
    return 0 if all(results) else 1


if __name__ == '__main__':
    sys.exit(main())
