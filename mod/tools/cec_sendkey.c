/* cec_sendkey.exe: Stage 2.1 external synthetic-keyboard experiment helper.
 *
 * Runs inside the same Wine prefix as the game and delivers a key to the running
 * comandos.exe in one of two ways:
 *   post      PostMessageA(WM_KEYDOWN/WM_KEYUP) addressed to the game window only.
 *             Never reaches other applications; works without focus.
 *   sendinput SendInput() into the (Wine) input system; goes to whatever window has
 *             keyboard focus. Used only to compare behaviour; it prints the foreground window.
 *
 * Usage: cec_sendkey.exe <post|sendinput> <KEY|ESC|RET|LEFT|RIGHT|UP|DOWN> [hold_ms=0] [count=1] [gap_ms=200]
 *        cec_sendkey.exe wheel <delta> [count] [gap_ms] [mk_flags] | click|rclick|dblclick|move <x> <y> | restore
 *   KEY is a single letter A-Z or a digit. Output: file %CEC_TOOL_OUT% (GUI tool, no console).
 * Exit codes: 0 ok, 2 usage, 3 game window not found.
 */
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
/* GUI-subsystem tool (no console window in the game's Wine desktop): output goes to the file named by
 * %CEC_TOOL_OUT% (default cec_tool_out.txt in the current directory). */
static void outf(const char *fmt, ...)
{
    char path[MAX_PATH];
    if (!GetEnvironmentVariableA("CEC_TOOL_OUT", path, sizeof path)) lstrcpyA(path, "cec_tool_out.txt");
    FILE *f = fopen(path, "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fclose(f);
}
#define printf(...) outf(__VA_ARGS__)
#define fprintf(stream, ...) outf(__VA_ARGS__)
#include <stdlib.h>
#include <string.h>

static DWORD find_game_pid(void)
{
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 pe;
    if (snap == INVALID_HANDLE_VALUE) return 0;
    pe.dwSize = sizeof pe;
    if (Process32First(snap, &pe)) {
        do {
            if (_stricmp(pe.szExeFile, "comandos.exe") == 0) { pid = pe.th32ProcessID; break; }
        } while (Process32Next(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

struct find_ctx { DWORD pid; HWND hwnd; };

static BOOL CALLBACK enum_cb(HWND h, LPARAM lp)
{
    struct find_ctx *c = (struct find_ctx *)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == c->pid && IsWindowVisible(h) && GetWindow(h, GW_OWNER) == NULL) { c->hwnd = h; return FALSE; }
    return TRUE;
}

static HWND find_game_window(DWORD pid)
{
    struct find_ctx c = { pid, NULL };
    EnumWindows(enum_cb, (LPARAM)&c);
    return c.hwnd;
}

static HWND game_hwnd(void)
{
    DWORD pid = find_game_pid();
    HWND hwnd = pid ? find_game_window(pid) : NULL;
    if (!hwnd) { printf("comandos.exe window not found (pid=%lu)\n", (unsigned long)pid); return NULL; }
    printf("game pid=%lu hwnd=%p foreground=%s iconic=%d\n", (unsigned long)pid, (void *)hwnd,
           GetForegroundWindow() == hwnd ? "game" : "other", IsIconic(hwnd));
    return hwnd;
}

/* mouse/window modes: all messages are posted to the game window only (client coordinates) */
static int mouse_mode(int argc, char **argv)
{
    HWND hwnd = game_hwnd();
    if (!hwnd) return 3;
    const char *m = argv[1];
    if (!strcmp(m, "cursor")) { /* where Wine (and therefore the game) believes the real pointer is */
        POINT pt; GetCursorPos(&pt);
        POINT c = pt; ScreenToClient(hwnd, &c);
        printf("cursor screen=%ld,%ld client=%ld,%ld\n", pt.x, pt.y, c.x, c.y);
        return 0;
    }
    if (!strcmp(m, "warp") && argc >= 4) { /* move the (Wine) pointer into the game window */
        POINT c = {atoi(argv[2]), atoi(argv[3])};
        ClientToScreen(hwnd, &c);
        BOOL ok = SetCursorPos(c.x, c.y);
        POINT pt; GetCursorPos(&pt); ScreenToClient(hwnd, &pt);
        printf("warp %s: cursor client=%ld,%ld\n", ok ? "ok" : "FAILED", pt.x, pt.y);
        return 0;
    }
    if (!strcmp(m, "force") && argc >= 4) {
        /* tests only (DLL started with CEC_TEST_HOOKS=1): make the DLL deliver key argv[2] for item type
         * argv[3] as if the wheel had chosen it, e.g. a selection the game refuses */
        UINT msg = RegisterWindowMessageA("CEC_TEST_FORCE_KEY");
        PostMessageA(hwnd, msg, (WPARAM)(unsigned char)toupper((unsigned char)argv[2][0]), (LPARAM)strtol(argv[3], NULL, 0));
        printf("force %c type %s\n", toupper((unsigned char)argv[2][0]), argv[3]);
        return 0;
    }
    if (!strcmp(m, "restore")) {
        ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
        printf("restore: foreground=%s\n", GetForegroundWindow() == hwnd ? "game" : "other");
        return 0;
    }
    if (!strcmp(m, "wheel") && argc >= 3) {
        int delta = atoi(argv[2]), count = argc > 3 ? atoi(argv[3]) : 1, gap = argc > 4 ? atoi(argv[4]) : 100;
        WORD mk = argc > 5 ? (WORD)strtol(argv[5], NULL, 0) : 0; /* MK_* flags, e.g. 0x4 = MK_SHIFT */
        RECT r; GetWindowRect(hwnd, &r);
        LPARAM pt = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
        if (strchr(argv[2], ',')) { /* sequence of deltas, e.g. 120,-120,120 sent <gap> ms apart */
            char *p = argv[2];
            while (*p) {
                int d = (int)strtol(p, &p, 10);
                PostMessageA(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(mk, (WORD)(short)d), pt);
                printf("wheel delta=%d\n", d);
                if (*p == ',') { p++; if (gap) Sleep(gap); } else break;
            }
            return 0;
        }
        for (int i = 0; i < count; i++) {
            PostMessageA(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(mk, (WORD)(short)delta), pt);
            printf("wheel delta=%d #%d\n", delta, i + 1);
            if (i + 1 < count && gap) Sleep(gap);
        }
        return 0;
    }
    if ((!strcmp(m, "click") || !strcmp(m, "rclick") || !strcmp(m, "move") || !strcmp(m, "dblclick")) && argc >= 4) {
        int x = atoi(argv[2]), y = atoi(argv[3]);
        LPARAM p = MAKELPARAM(x, y);
        int right = !strcmp(m, "rclick");
        PostMessageA(hwnd, WM_MOUSEMOVE, 0, p);
        Sleep(60);
        if (strcmp(m, "move")) {
            PostMessageA(hwnd, right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, right ? MK_RBUTTON : MK_LBUTTON, p);
            Sleep(60);
            PostMessageA(hwnd, right ? WM_RBUTTONUP : WM_LBUTTONUP, 0, p);
            if (!strcmp(m, "dblclick")) {
                Sleep(60);
                PostMessageA(hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, p);
                Sleep(60);
                PostMessageA(hwnd, WM_LBUTTONUP, 0, p);
            }
        }
        printf("%s %d,%d\n", m, x, y);
        return 0;
    }
    if (!strcmp(m, "seq") && argc >= 3) {
        /* precise timing: seq <gap_ms> tok... with tok = k:X (key) | K:vk[,hold_ms] (virtual key) | w:120 (wheel) | c:x,y (click) | d:x,y (double click) |
         * r:x,y (right click) | v:x,y (pointer move) | W:x,y (real pointer warp, private test display only) | p:ms (extra pause) | m:NAME[,wparam] (registered message, tests) | C:X (Ctrl+X posted) | S:X (Ctrl+X via SendInput).
         * Everything except W:, S: and h:/H: is posted to the game window only. */
        int gap = atoi(argv[2]);
        RECT r; GetWindowRect(hwnd, &r);
        LPARAM mid = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
        for (int i = 3; i < argc; i++) {
            const char *t = argv[i];
            if (t[0] == 'k' && t[1] == ':') {
                UINT vk = (UINT)(unsigned char)toupper((unsigned char)t[2]);
                LPARAM sc = (LPARAM)MapVirtualKeyA(vk, 0) << 16;
                PostMessageA(hwnd, WM_KEYDOWN, vk, 1 | sc);
                PostMessageA(hwnd, WM_KEYUP, vk, 1 | sc | (1u << 30) | (1u << 31));
            } else if (t[0] == 'K' && t[1] == ':') {
                /* K:<vk>[,hold_ms]: a virtual-key code (e.g. 37 = VK_LEFT) posted as an extended key with its scan code;
                 * the game polls the arrow keys with GetKeyState, so a hold also sets the key state (SendInput) */
                UINT vk = (UINT)atoi(t + 2);
                int hold = strchr(t, ',') ? atoi(strchr(t, ',') + 1) : 0;
                LPARAM sc = (LPARAM)MapVirtualKeyA(vk, 0) << 16 | (1u << 24);
                if (hold > 0) {
                    INPUT in[2];
                    memset(in, 0, sizeof in);
                    in[0].type = in[1].type = INPUT_KEYBOARD;
                    in[0].ki.wVk = in[1].ki.wVk = (WORD)vk;
                    in[0].ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
                    in[1].ki.dwFlags = KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP;
                    SendInput(1, &in[0], sizeof(INPUT));
                    Sleep((DWORD)hold);
                    SendInput(1, &in[1], sizeof(INPUT));
                } else {
                    PostMessageA(hwnd, WM_KEYDOWN, vk, 1 | sc);
                    PostMessageA(hwnd, WM_KEYUP, vk, 1 | sc | (1u << 30) | (1u << 31));
                }
            } else if (t[0] == 'C' && t[1] == ':') {
                /* C:X = Ctrl+X (e.g. the original quick save Ctrl+S / quick load Ctrl+L, test game only): Ctrl down,
                 * the key, Ctrl up, all posted; the game derives its modifier bits from the key events it receives */
                UINT vk = (UINT)(unsigned char)toupper((unsigned char)t[2]);
                LPARAM sc = (LPARAM)MapVirtualKeyA(vk, 0) << 16, cc = (LPARAM)MapVirtualKeyA(VK_CONTROL, 0) << 16;
                PostMessageA(hwnd, WM_KEYDOWN, VK_CONTROL, 1 | cc);
                PostMessageA(hwnd, WM_KEYDOWN, vk, 1 | sc);
                PostMessageA(hwnd, WM_KEYUP, vk, 1 | sc | (1u << 30) | (1u << 31));
                PostMessageA(hwnd, WM_KEYUP, VK_CONTROL, 1 | cc | (1u << 30) | (1u << 31));
            } else if (t[0] == 'S' && t[1] == ':') {
                /* S:X = Ctrl+X through SendInput (Wine's input system, goes to the focus window; private test display
                 * only): for when the game reads the Ctrl state from the keyboard state rather than from its messages */
                INPUT in[4];
                memset(in, 0, sizeof in);
                for (int k = 0; k < 4; k++) in[k].type = INPUT_KEYBOARD;
                in[0].ki.wVk = in[3].ki.wVk = VK_CONTROL;
                in[1].ki.wVk = in[2].ki.wVk = (WORD)toupper((unsigned char)t[2]);
                in[2].ki.dwFlags = in[3].ki.dwFlags = KEYEVENTF_KEYUP;
                SendInput(2, in, sizeof(INPUT)); Sleep(60); SendInput(2, in + 2, sizeof(INPUT));
            } else if (t[0] == 'F' && t[1] == ':') {
                /* Stage 6.4: F:<ms> = focus loss: the helper's own window takes the foreground for ms, then the game
                 * window gets it back (private test display only) */
                HWND w = CreateWindowExA(WS_EX_TOPMOST, "STATIC", "cec focus test", WS_POPUP | WS_VISIBLE, 0, 0, 40, 20,
                                         NULL, NULL, GetModuleHandleA(NULL), NULL);
                SetForegroundWindow(w);
                DWORD t0 = GetTickCount(), ms = (DWORD)atoi(t + 2);
                MSG msg;
                while (GetTickCount() - t0 < ms) {
                    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&msg);
                    Sleep(10);
                }
                outf("focus test: foreground was %p (own window %p)\n", (void *)GetForegroundWindow(), (void *)w);
                DestroyWindow(w);
                SetForegroundWindow(hwnd);
            } else if ((t[0] == 'D' || t[0] == 'U') && t[1] == ':') {
                /* Stage 6.4: D:<vk> key down / U:<vk> key up through SendInput (e.g. 164 = VK_LMENU, the Left Alt
                 * Combat Modifier): sets the keyboard state like a held key; private test display only */
                INPUT in;
                memset(&in, 0, sizeof in);
                in.type = INPUT_KEYBOARD;
                in.ki.wVk = (WORD)atoi(t + 2);
                in.ki.wScan = (WORD)MapVirtualKeyA(in.ki.wVk, 0);
                if (in.ki.wVk == VK_RMENU || in.ki.wVk == VK_RCONTROL) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
                if (t[0] == 'U') in.ki.dwFlags |= KEYEVENTF_KEYUP;
                SendInput(1, &in, sizeof(INPUT));
            } else if ((t[0] == 'y' || t[0] == 'Y' || t[0] == 'l' || t[0] == 'L') && t[1] == ':') {
                /* Stage 6.4: y:x,y right button down / Y:x,y right button up / l:x,y left down / L:x,y left up, posted
                 * separately (drags: box selection), with the held button in the move messages (MK_*) */
                int x = atoi(t + 2), y = atoi(strchr(t, ',') ? strchr(t, ',') + 1 : "0");
                LPARAM p = MAKELPARAM(x, y);
                int right = t[0] == 'y' || t[0] == 'Y', dn = t[0] == 'y' || t[0] == 'l';
                WPARAM mk = right ? MK_RBUTTON : MK_LBUTTON;
                PostMessageA(hwnd, WM_MOUSEMOVE, dn ? 0 : mk, p);
                PostMessageA(hwnd, right ? (dn ? WM_RBUTTONDOWN : WM_RBUTTONUP) : (dn ? WM_LBUTTONDOWN : WM_LBUTTONUP),
                             dn ? mk : 0, p);
            } else if (t[0] == 'R' && t[1] == ':') {
                /* Stage 6.4: R:<vk>,<n>,<ms> = n auto-repeat WM_KEYDOWNs (lParam bit 30 set, no key-up) every ms, as a
                 * held real key produces them (SendInput-held keys do not repeat); posted to the game window */
                UINT vk = (UINT)atoi(t + 2);
                const char *c1 = strchr(t, ','), *c2 = c1 ? strchr(c1 + 1, ',') : NULL;
                int n = c1 ? atoi(c1 + 1) : 10, ms = c2 ? atoi(c2 + 1) : 33;
                LPARAM sc = (LPARAM)MapVirtualKeyA(vk, 0) << 16;
                for (int k = 0; k < n; k++) {
                    PostMessageA(hwnd, WM_KEYDOWN, vk, 1 | sc | (1u << 30));
                    Sleep((DWORD)ms);
                }
            } else if (t[0] == 'w' && t[1] == ':') {
                PostMessageA(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)(short)atoi(t + 2)), mid);
            } else if ((t[0] == 'c' || t[0] == 'r') && t[1] == ':') {
                int x = atoi(t + 2), y = atoi(strchr(t, ',') ? strchr(t, ',') + 1 : "0");
                LPARAM p = MAKELPARAM(x, y);
                int right = t[0] == 'r';
                PostMessageA(hwnd, WM_MOUSEMOVE, 0, p);
                PostMessageA(hwnd, right ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, right ? MK_RBUTTON : MK_LBUTTON, p);
                PostMessageA(hwnd, right ? WM_RBUTTONUP : WM_LBUTTONUP, 0, p);
            } else if (t[0] == 'W' && t[1] == ':') {
                /* real pointer warp (SetCursorPos, client coordinates): only for the private test display */
                POINT c = {atoi(t + 2), atoi(strchr(t, ',') ? strchr(t, ',') + 1 : "0")};
                ClientToScreen(hwnd, &c);
                SetCursorPos(c.x, c.y);
            } else if (t[0] == 'v' && t[1] == ':') {
                /* pointer move only (posted WM_MOUSEMOVE; the real pointer is not moved) */
                int x = atoi(t + 2), y = atoi(strchr(t, ',') ? strchr(t, ',') + 1 : "0");
                PostMessageA(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(x, y));
            } else if (t[0] == 'd' && t[1] == ':') {
                /* double click, same messages as the "dblclick" mode, in one call */
                int x = atoi(t + 2), y = atoi(strchr(t, ',') ? strchr(t, ',') + 1 : "0");
                LPARAM p = MAKELPARAM(x, y);
                PostMessageA(hwnd, WM_MOUSEMOVE, 0, p);
                PostMessageA(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, p);
                PostMessageA(hwnd, WM_LBUTTONUP, 0, p);
                PostMessageA(hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, p);
                PostMessageA(hwnd, WM_LBUTTONUP, 0, p);
            } else if ((t[0] == 'h' || t[0] == 'H') && t[1] == ':') {
                /* hardware-path wheel: h:<delta>x<n> = n wheel inputs in ONE SendInput call through Wine's
                 * input system (like a physical wheel; goes to the focus window). 'h' gives all of them the
                 * same input time (one physical detent that XWayland turned into n notches), 'H' lets the
                 * system time-stamp them. */
                int d = atoi(t + 2), n = strchr(t, 'x') ? atoi(strchr(t, 'x') + 1) : 1;
                INPUT in[16];
                if (n < 1) n = 1;
                if (n > 16) n = 16;
                memset(in, 0, sizeof in);
                DWORD now = GetTickCount();
                for (int k = 0; k < n; k++) {
                    in[k].type = INPUT_MOUSE;
                    in[k].mi.dwFlags = MOUSEEVENTF_WHEEL;
                    in[k].mi.mouseData = (DWORD)d;
                    in[k].mi.time = t[0] == 'h' ? now : 0;
                }
                UINT sent = SendInput((UINT)n, in, sizeof(INPUT));
                if (sent != (UINT)n) printf("SendInput sent %u of %d\n", sent, n);
            } else if (t[0] == 'p' && t[1] == ':') {
                Sleep((DWORD)atoi(t + 2));
            } else if (t[0] == 'm' && t[1] == ':') {
                /* tests only: post a registered window message by name (e.g. m:CEC_TEST_INTERNAL_DESELECT); the DLL
                 * reacts only when it was started with CEC_TEST_HOOKS=1 */
                char name[96];
                lstrcpynA(name, t + 2, sizeof name);
                char *comma = strchr(name, ',');
                WPARAM wp = 0;
                if (comma) { *comma = 0; wp = (WPARAM)strtol(comma + 1, NULL, 0); }
                PostMessageA(hwnd, RegisterWindowMessageA(name), wp, 0);
            } else {
                printf("bad token %s\n", t);
                return 2;
            }
            printf("seq %s\n", t);
            if (i + 1 < argc && gap) Sleep((DWORD)gap);
        }
        return 0;
    }
    printf("bad mouse mode arguments\n");
    return 2;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && (!strcmp(argv[1], "wheel") || !strcmp(argv[1], "click") || !strcmp(argv[1], "rclick") ||
                      !strcmp(argv[1], "move") || !strcmp(argv[1], "dblclick") || !strcmp(argv[1], "restore") ||
                      !strcmp(argv[1], "cursor") || !strcmp(argv[1], "seq") || !strcmp(argv[1], "force") ||
                      !strcmp(argv[1], "warp")))
        return mouse_mode(argc, argv);
    static const struct { const char *n; UINT vk; } named[] = {
        {"ESC", VK_ESCAPE}, {"RET", VK_RETURN}, {"LEFT", VK_LEFT}, {"RIGHT", VK_RIGHT}, {"UP", VK_UP}, {"DOWN", VK_DOWN}};
    UINT named_vk = 0;
    for (unsigned i = 0; argc >= 3 && i < sizeof named / sizeof named[0]; i++)
        if (!strcmp(argv[2], named[i].n)) named_vk = named[i].vk;
    if (argc < 3 || (strlen(argv[2]) != 1 && !named_vk)) {
        printf("usage: cec_sendkey <post|sendinput> <KEY|ESC|RET|LEFT|RIGHT|UP|DOWN> [hold_ms] [count] [gap_ms]\n"
               "       cec_sendkey wheel <delta> [count] [gap_ms] [mk_flags] | click|rclick|dblclick|move <x> <y> | restore | cursor\n"
               "       cec_sendkey warp <x> <y>  (SetCursorPos, client coordinates)\n"
               "       cec_sendkey force <key> <item type>  (tests: DLL hook, needs CEC_TEST_HOOKS=1)\n"
               "       cec_sendkey seq <gap_ms> k:X|w:120|h:120x2|H:120x2|c:x,y|d:x,y|r:x,y|v:x,y|W:x,y|p:ms|m:NAME[,w] ...\n");
        return 2;
    }
    int use_post = strcmp(argv[1], "post") == 0;
    UINT vk = (UINT)(unsigned char)toupper((unsigned char)argv[2][0]);
    if (named_vk) vk = named_vk;
    int hold = argc > 3 ? atoi(argv[3]) : 0;
    int count = argc > 4 ? atoi(argv[4]) : 1;
    int gap = argc > 5 ? atoi(argv[5]) : 200;
    HWND hwnd = game_hwnd();
    if (!hwnd) return 3;
    UINT scan = MapVirtualKeyA(vk, 0);
    for (int i = 0; i < count; i++) {
        DWORD t0 = GetTickCount();
        if (use_post) {
            LPARAM down = 1 | ((LPARAM)scan << 16);
            LPARAM up = 1 | ((LPARAM)scan << 16) | (1u << 30) | (1u << 31);
            PostMessageA(hwnd, WM_KEYDOWN, vk, down);
            if (hold) Sleep(hold);
            PostMessageA(hwnd, WM_KEYUP, vk, up);
        } else {
            INPUT in[2];
            memset(in, 0, sizeof in);
            in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = (WORD)vk; in[0].ki.wScan = (WORD)scan;
            in[1] = in[0]; in[1].ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(1, &in[0], sizeof(INPUT));
            if (hold) Sleep(hold);
            SendInput(1, &in[1], sizeof(INPUT));
        }
        printf("sent %s '%c' hold=%dms #%d (t=%lu)\n", use_post ? "post" : "sendinput", (int)vk, hold, i + 1,
               (unsigned long)(GetTickCount() - t0));
        if (i + 1 < count) Sleep(gap);
    }
    return 0;
}
