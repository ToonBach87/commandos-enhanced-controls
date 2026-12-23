/* H-1 (Stage 4.6 experiment; default on since Stage 5.1, CEC_CURSOR_H1=0 disables): present a newly resolved cursor record in the frame it
 * is resolved. Runtime-only patch of one call's rel32 at 0x5EC062 (comandos.exe SHA-256 349fab97...0dd7 only).
 * Static basis: G.11.1, G.12 (research/reverse_engineering/G_frame_selection_cursor.md). Names analyst-assigned. */
#ifndef CEC_H1_H
#define CEC_H1_H
#include <stdint.h>

#define CEC_H1_SITE 0x005EC062u       /* in FUN_005EBF00 (InterfaceCtl update): e8 e4 db e1 ff = call 0x409C4B */
#define CEC_H1_THUNK 0x00409C4Bu      /* e9 80 21 1e 00 = jmp 0x5EBDD0 (analyst: ResolveCursorWrapper), thiscall */
#define CEC_H1_ANIMATE 0x005EC3A0u    /* analyst: AnimateCursor(view, force), cdecl, caller pops */

/* verifies every byte the patch relies on and installs it; game thread only; logs the outcome. 1 = installed */
int cec_h1_install(void);
/* puts the original rel32 back if (and only if) the site still holds the DLL's patch; safe to call twice */
void cec_h1_restore(const char *why);
int cec_h1_installed(void);
/* 1 once H-1 has been installed in this process (also after its removal) */
int cec_h1_was_installed(void);
/* statistics: frames through the patched call, forced presentations, skipped (guards) */
void cec_h1_stats(unsigned long *frames, unsigned long *forced, unsigned long *skipped);

#endif
