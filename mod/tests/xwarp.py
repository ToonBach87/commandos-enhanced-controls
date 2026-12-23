"""Fast pointer moves on the private test display (:73) through the system's libX11 (ctypes; nothing installed).
A Wine helper launch (cec_sendkey W:) takes about a second; this takes milliseconds. Wine turns the X pointer motion
into the game window's own WM_MOUSEMOVE. Private display only: never the user's desktop."""
import ctypes, os

_x = None


def _lib():
    global _x
    if _x is None:
        if os.environ.get('DISPLAY') != ':73': raise SystemExit('xwarp: private display :73 only')
        x = ctypes.CDLL('libX11.so.6')
        x.XOpenDisplay.restype = ctypes.c_void_p; x.XOpenDisplay.argtypes = [ctypes.c_char_p]
        x.XDefaultRootWindow.restype = ctypes.c_ulong; x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
        x.XWarpPointer.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint, ctypes.c_uint, ctypes.c_int, ctypes.c_int]
        x.XQueryPointer.argtypes = [ctypes.c_void_p, ctypes.c_ulong] + [ctypes.c_void_p] * 7
        x.XFlush.argtypes = [ctypes.c_void_p]
        d = x.XOpenDisplay(b':73')
        if not d: raise SystemExit('xwarp: cannot open :73')
        _x = (x, d, x.XDefaultRootWindow(d))
    return _x


def pointer():
    x, d, r = _lib()
    a = [ctypes.c_ulong(), ctypes.c_ulong(), ctypes.c_int(), ctypes.c_int(), ctypes.c_int(), ctypes.c_int(), ctypes.c_uint()]
    x.XQueryPointer(d, r, *[ctypes.byref(v) for v in a])
    return a[2].value, a[3].value


def warp(rx, ry):
    x, d, r = _lib()
    x.XWarpPointer(d, 0, r, 0, 0, 0, 0, int(rx), int(ry)); x.XFlush(d)
