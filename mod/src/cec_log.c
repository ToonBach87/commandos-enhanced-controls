#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include "cec_log.h"
#include "proxy.h"

static HANDLE g_file = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_lock;
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static DWORD g_t0;
static LONG g_lines;
#define CEC_LOG_MAX_LINES 100000 /* hard cap (about 15 MB): a runaway log can never fill the disk; a full mission fits */

/* one-time, thread-safe initialisation; whichever thread logs first opens the file */
static BOOL CALLBACK open_once(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once; (void)param; (void)ctx;
    InitializeCriticalSection(&g_lock);
    g_t0 = GetTickCount();
    char path[MAX_PATH], prev[MAX_PATH];
    DWORD n = GetModuleFileNameA(cec_self, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return TRUE;
    char *slash = strrchr(path, '\\');
    if (!slash || (size_t)(slash - path) > MAX_PATH - 24) return TRUE;
    lstrcpyA(slash + 1, "cec_mod.prev.log");
    lstrcpyA(prev, path);
    lstrcpyA(slash + 1, "cec_mod.log");
    MoveFileExA(path, prev, MOVEFILE_REPLACE_EXISTING);
    g_file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    return TRUE;
}

void cec_log_open(void)
{
    InitOnceExecuteOnce(&g_once, open_once, NULL, NULL);
}

void cec_log(const char *fmt, ...)
{
    cec_log_open();
    if (g_file == INVALID_HANDLE_VALUE) return;
    char buf[1024];
    DWORD t = GetTickCount() - g_t0;
    int n = _snprintf(buf, sizeof buf - 2, "[%5lu.%03lu] ", (unsigned long)(t / 1000), (unsigned long)(t % 1000));
    va_list ap;
    va_start(ap, fmt);
    int m = _vsnprintf(buf + n, sizeof buf - 2 - n, fmt, ap);
    va_end(ap);
    if (m < 0 || m > (int)(sizeof buf - 2 - n)) m = (int)(sizeof buf - 2 - n);
    n += m;
    buf[n++] = '\r';
    buf[n++] = '\n';
    EnterCriticalSection(&g_lock);
    LONG c = InterlockedIncrement(&g_lines);
    DWORD w;
    if (c <= CEC_LOG_MAX_LINES) WriteFile(g_file, buf, (DWORD)n, &w, NULL);
    if (c == CEC_LOG_MAX_LINES) {
        static const char full[] = "(log limit reached: no further lines are written in this run)\r\n";
        WriteFile(g_file, full, sizeof full - 1, &w, NULL);
    }
    LeaveCriticalSection(&g_lock);
}
