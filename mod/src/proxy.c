/* Commandos Enhanced Controls: lazy forwarding of all winmm.dll exports to the system winmm.dll.
 *
 * - Nothing is resolved inside DllMain. The first call through any export stub runs
 *   cec_resolve_export(), which loads <SystemDirectory>\winmm.dll by full path and patches the stub slot.
 * - Recursion guard: if the loader hands back our own module (e.g. a misconfigured search path),
 *   resolution fails loudly instead of looping.
 */
#include <windows.h>
#include <stdio.h>
#include "proxy.h"
#include "cec_log.h"

HMODULE cec_self;
extern void *cec_slots[];
static HMODULE volatile g_real;

HMODULE cec_real_winmm(void)
{
    HMODULE h = g_real;
    if (h) return h;
    char path[MAX_PATH];
    UINT n = GetSystemDirectoryA(path, MAX_PATH - 16);
    if (n == 0 || n >= MAX_PATH - 16) return NULL;
    lstrcatA(path, "\\winmm.dll");
    h = LoadLibraryA(path);
    if (h && h == cec_self) { /* would forward to ourselves */
        FreeLibrary(h);
        cec_log("FATAL: system winmm path %s resolved to the proxy itself", path);
        return NULL;
    }
    if (!h) {
        cec_log("FATAL: cannot load system winmm.dll from %s (error %lu)", path, GetLastError());
        return NULL;
    }
    if (InterlockedCompareExchangePointer((PVOID volatile *)&g_real, h, NULL) != NULL) {
        FreeLibrary(h); /* another thread won the race; keep a single reference */
    } else {
        char got[MAX_PATH] = "";
        GetModuleFileNameA(h, got, sizeof got);
        cec_log("forwarding: real winmm loaded from %s", got);
    }
    return g_real;
}

static void __stdcall missing_export(void)
{
    MessageBoxA(NULL, "Commandos Enhanced Controls: a winmm.dll function could not be forwarded.\n"
                      "Remove winmm.dll from the game folder to play without the mod.",
                "Commandos Enhanced Controls", MB_ICONERROR);
    ExitProcess(0xCEC);
}

void *__cdecl cec_resolve_export(int idx)
{
    void *p = NULL;
    if (idx >= 0 && idx < cec_export_count) {
        HMODULE h = cec_real_winmm();
        const struct cec_export *e = &cec_exports[idx];
        if (h) p = (void *)GetProcAddress(h, e->name ? e->name : MAKEINTRESOURCEA(e->ordinal));
        if (!p) cec_log("FATAL: export %s (ordinal %d) not found in system winmm", e->name ? e->name : "-",
                        e->ordinal);
    }
    if (!p) p = (void *)missing_export;
    else InterlockedExchangePointer(&cec_slots[idx], p);
    return p;
}
