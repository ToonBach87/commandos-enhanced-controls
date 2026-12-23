"""Real X input on the private test display (:73) through the system's libXtst (ctypes; nothing installed): held keys,
relative pointer motion and buttons as a physical device produces them (XTest), so Wine sees real key state (no
modifier resync of a synthetic Wine-only key) and real XInput2 raw motion (raw input, ClipCursor). Stage 7 tests.
Private display only: never the user's desktop."""
import ctypes, os, time

_x = None
KEYSYMS = {'ctrl': 0xFFE3, 'lctrl': 0xFFE3, 'rctrl': 0xFFE4, 'shift': 0xFFE1, 'alt': 0xFFE9, 'space': 0x20,
           'caps': 0xFFE5, 'z': 0x7A, 'v': 0x76, 's': 0x73, 'l': 0x6C, 'esc': 0xFF1B, 'p': 0x70}


def _lib():
    global _x
    if _x is None:
        if os.environ.get('DISPLAY') != ':73': raise SystemExit('xtest: private display :73 only')
        x = ctypes.CDLL('libX11.so.6'); t = ctypes.CDLL('libXtst.so.6')
        x.XOpenDisplay.restype = ctypes.c_void_p; x.XOpenDisplay.argtypes = [ctypes.c_char_p]
        x.XKeysymToKeycode.restype = ctypes.c_ubyte; x.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
        x.XFlush.argtypes = [ctypes.c_void_p]; x.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
        x.XDefaultRootWindow.restype = ctypes.c_ulong; x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
        x.XQueryPointer.argtypes = [ctypes.c_void_p, ctypes.c_ulong] + [ctypes.c_void_p] * 7
        t.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        t.XTestFakeButtonEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
        t.XTestFakeRelativeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
        t.XTestFakeMotionEvent.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_ulong]
        d = x.XOpenDisplay(b':73')
        if not d: raise SystemExit('xtest: cannot open :73')
        _x = (x, t, d)
    return _x


def key(name, down):
    x, t, d = _lib()
    t.XTestFakeKeyEvent(d, x.XKeysymToKeycode(d, KEYSYMS[name]), 1 if down else 0, 0); x.XSync(d, 0)


def tap(name, hold=0.06):
    key(name, True); time.sleep(hold); key(name, False)


def rel(dx, dy, n=1, gap=0.016):
    """n relative motions of (dx, dy) X pixels each (real pointer motion: XI2 raw events)"""
    x, t, d = _lib()
    for _ in range(n):
        t.XTestFakeRelativeMotionEvent(d, int(dx), int(dy), 0); x.XSync(d, 0)
        if gap: time.sleep(gap)


def to(px, py):
    """absolute pointer position on the display"""
    x, t, d = _lib()
    t.XTestFakeMotionEvent(d, -1, int(px), int(py), 0); x.XSync(d, 0)


def button(b, down):
    x, t, d = _lib()
    t.XTestFakeButtonEvent(d, int(b), 1 if down else 0, 0); x.XSync(d, 0)


def click(b=1, hold=0.05):
    button(b, True); time.sleep(hold); button(b, False)


def pointer():
    x, t, d = _lib()
    r = x.XDefaultRootWindow(d)
    a = [ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_int(), ctypes.c_int(), ctypes.c_int(), ctypes.c_int(), ctypes.c_uint()]
    x.XQueryPointer(d, r, *[ctypes.byref(v) for v in a])
    return a[2].value, a[3].value


def release_all():
    for k in ('lctrl', 'rctrl', 'shift', 'alt', 'space'):
        try: key(k, False)
        except Exception: pass
    for b in (1, 2, 3):
        try: button(b, False)
        except Exception: pass
