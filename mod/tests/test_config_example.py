"""Stage 8.1 (D163): the delivered cec.ini example is consistent with the DLL's setting names (cec_cfg.c).
Every player setting and diagnostic is documented in its section; Stage 8.3 (D167 §3): the player settings are active
lines with their built-in defaults, the advanced switches and diagnostics stay commented; every documented key name is
one the parser understands. Usage: python3 -I test_config_example.py"""
import os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ini = open(os.path.join(ROOT, 'mod', 'config', 'cec.ini'), newline='').read()
src = open(os.path.join(ROOT, 'mod', 'src', 'cec_cfg.c')).read()
results = []
def check(ok, what): results.append(bool(ok)); print(('PASS  ' if ok else 'FAIL  ') + what)
def names(arr):
    m = re.search(r'static const char \*const ' + arr + r'\[\] = \{(.*?)\};', src, re.S)
    return [x for x in re.findall(r'"(\w+)"', m.group(1))]
player, diag = names('k_player'), names('k_diag')
sec, act = {}, {}
cur = None
for line in ini.splitlines():
    m = re.match(r'\[(\w+)\]', line)
    if m: cur = m.group(1); continue
    m = re.match(r'(;?)\s*([A-Z_0-9]+)\s*=\s*([^;\s]*)', line)
    if m:
        sec.setdefault(cur, set()).add(m.group(2))
        if not m.group(1): act.setdefault(cur, {})[m.group(2)] = m.group(3)
# the built-in defaults (cec_main.c: g_*_req initial values, g_cm_vk, g_pan_vk, cec_pan_cfg; the in-game check
# stage81_config.py example confirms the DLL logs the same configuration with and without this file)
DEFAULTS = {'COMBAT_KEY': 'SPACE', 'PAN_KEY': 'Z', 'PAN': 'on', 'PAN_SENS': '1.0', 'PAN_INVERT': 'off', 'PAN_INPUT': 'raw',
            'PAN_CLICKS': '0', 'PAN_CURSOR': 'on', 'COMBAT': 'on', 'GROUP_COMBAT': 'on', 'CONTEXT': 'on', 'WHEEL': 'on',
            'GROUND_EQUIPMENT': 'on', 'SHOVEL_CONTEXT': 'on', 'DEPLOY_CONTEXT': 'on', 'ZODIAC_CONTEXT': 'on',
            'HAND_CONTEXT': 'on', 'PICKUP_CONTEXT': 'on', 'AID_CONTEXT': 'on', 'AID_SELF': 'on', 'GRENADE_GROUND': 'on',
            'IDLE_DISARM': 'on', 'DISABLE': 'off'}
ADVANCED = {'CURSOR_H1', 'CURSOR_H2', 'INTERNAL', 'CTX_MOTION', 'CTX_MEMORY', 'HOVER_REFRESH'}
check(set(player) - {'DECOY_CONTEXT'} <= sec.get('Settings', set()), f'every player setting documented in [Settings] (missing: {sorted(set(player) - {"DECOY_CONTEXT"} - sec.get("Settings", set()))})')
check('DECOY_CONTEXT' in ini, 'the old name DECOY_CONTEXT is mentioned as an alias')
check(set(diag) == sec.get('Diagnostics', set()), 'every diagnostic documented in [Diagnostics]')
check(sec.get('Settings', set()) <= set(player) and sec.get('Diagnostics', set()) <= set(diag), 'nothing unknown documented')
a = act.get('Settings', {})
check(a == DEFAULTS, f'the active [Settings] lines are exactly the player settings at their defaults '
      f'(differences: {sorted(set(a.items()) ^ set(DEFAULTS.items()))})')
check(set(player) - {'DECOY_CONTEXT'} == set(DEFAULTS) | ADVANCED, f'every player setting is either active or an advanced switch '
      f'({sorted((set(player) - {"DECOY_CONTEXT"}) ^ (set(DEFAULTS) | ADVANCED))})')
check(not act.get('Diagnostics') and not (ADVANCED & set(a)), 'diagnostics and advanced switches stay commented')
lines = [l.split(';')[0].strip() for l in ini.splitlines()]
dup = [n for n in DEFAULTS if sum(1 for l in lines if re.match(n + r'\s*=', l)) != 1]
check(not dup, f'each active setting appears once ({dup})')
check('\r\n' in ini and '\n' not in ini.replace('\r\n', ''), 'Windows line endings')
documented = set(re.findall(r'\b(LCTRL|RCTRL|CTRL|LSHIFT|RSHIFT|SHIFT|LALT|RALT|ALT|SPACE|TAB|CAPSLOCK|MOUSE4|MOUSE5|XBUTTON1|XBUTTON2)\b', ini))
parsed = set(re.findall(r'\{"(\w+)", CEC_VK_', src))
check(documented <= parsed and parsed <= documented, f'documented key names = parser key names ({sorted(parsed ^ documented)})')
print(f'\n{sum(results)}/{len(results)} checks passed'); sys.exit(0 if all(results) else 1)
