"""Test helper (Stage 4.3): restart the mission or load the first saved game through the game's own menus.
Usage: stage43_life.py restart|load   (test game only; posted input; read-only memory access)"""
import os, sys, time, subprocess
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.append(ROOT + '/tools/scripts'); import cec_state as cs
m = cs.Mem(cs.find_pid())
def T(*a): subprocess.run([ROOT + '/mod/wine_tool.sh', 'cec_sendkey.exe', *map(str, a)], capture_output=True)
def mode():
    e = m.u32(cs.ENGINE_PTR); return m.u32(e + 0x108)
def click(x, y): T('move', x, y - 1); time.sleep(0.3); T('click', x, y)
s0 = cs.snapshot(m); print('before:', s0.get('subif'), cs.fmt(s0)[:80])
T('post', 'ESC'); time.sleep(1.5); print('mode', mode())
what = sys.argv[1]
for i in range(6):
    if what == 'restart':
        click(315, 162); time.sleep(1.2); click(283, 296); time.sleep(2)
    else:
        click(318, 238); time.sleep(1.2); click(233, 105); time.sleep(2)
    print('try', i, 'mode', mode(), flush=True)
    if mode() != 1: break
for i in range(25):
    s = cs.snapshot(m)
    if s.get('token') == 'COMANDO' and s.get('gameplay'): break
    md = mode()
    if md == 0:
        T('post', 1); time.sleep(1.5)
        if cs.snapshot(m).get('token') == 'COMANDO': break
    T('post', 'ESC'); time.sleep(2.5)
s = cs.snapshot(m); print('after:', s.get('subif'), cs.fmt(s)[:120])
