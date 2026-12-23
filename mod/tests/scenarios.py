#!/usr/bin/env python3
"""Reusable test scenarios through the game's own quick save (Ctrl+S) and quick load (Ctrl+L) (Stage 6.3).
The game writes the quick save to My Documents\\Pyro Studios\\Commandos\\OUTPUT\\QLOAD.SAV; in the test prefix that
folder is local to the prefix (prefixes/cec-test/drive_c/users/<user>/Documents, a real directory since 2026-12-21).
save(name) quick-saves and keeps a byte-identical copy in game/saves/<name>.SAV (git-ignored: proprietary game data);
load(name) copies it back to QLOAD.SAV and quick-loads. File contents are never edited.
Ctrl is read with GetKeyState, so the chords go through SendInput (cec_sendkey S:X; private display :73 only).
CLI: scenarios.py save NAME | load NAME | list"""
import glob, os, shutil, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.append(HERE)
from stage42_experiments import T  # noqa: E402

SAVES = os.path.join(ROOT, 'game', 'saves')


def qload_path():
    pre = os.environ.get('WINEPREFIX', os.path.join(ROOT, 'prefixes', 'cec-test'))
    hits = glob.glob(os.path.join(pre, 'drive_c', 'users', '*', 'Documents', 'Pyro Studios', 'Commandos', 'OUTPUT'))
    hits = [h for h in hits if not os.path.islink(os.path.dirname(os.path.dirname(os.path.dirname(h))))]
    if not hits: raise RuntimeError(f'no prefix-local OUTPUT folder under {pre} (Documents must not link to $HOME)')
    return os.path.join(hits[0], 'QLOAD.SAV')


def save(name, timeout=10):
    q = qload_path(); t0 = os.path.getmtime(q) if os.path.exists(q) else 0
    T('seq', 0, 'S:S')
    end = time.time() + timeout
    while time.time() < end:
        time.sleep(0.5)
        if os.path.exists(q) and os.path.getmtime(q) > t0:
            time.sleep(1.0)  # let the game finish writing
            os.makedirs(SAVES, exist_ok=True); dst = os.path.join(SAVES, name + '.SAV'); shutil.copy2(q, dst)
            return dst
    return None


def load(name, wait=8):
    src = os.path.join(SAVES, name + '.SAV')
    if not os.path.exists(src): raise FileNotFoundError(src)
    shutil.copy2(src, qload_path())
    T('seq', 0, 'S:L'); time.sleep(wait)
    return True


if __name__ == '__main__':
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'list'
    if cmd == 'save': print(save(sys.argv[2]))
    elif cmd == 'load': print(load(sys.argv[2]))
    else: print(sorted(os.path.basename(p) for p in glob.glob(os.path.join(SAVES, '*.SAV'))))
