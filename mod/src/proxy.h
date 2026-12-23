/* Commandos Enhanced Controls: winmm.dll forwarding layer (see gen_proxy.py). */
#ifndef CEC_PROXY_H
#define CEC_PROXY_H

struct cec_export {
    int ordinal;
    const char *name; /* NULL = forward by ordinal */
};

extern const int cec_export_count;
extern const struct cec_export cec_exports[];

#ifdef _WIN32
#include <windows.h>
extern HMODULE cec_self;           /* our own module (set in DllMain) */
HMODULE cec_real_winmm(void);      /* loads the system winmm.dll once; never ourselves */
void *__cdecl cec_resolve_export(int idx);
#endif

#endif
