/* H-1 cursor presentation (Stage 4.6 experiment D77; default on since Stage 5.1, CEC_CURSOR_H1=0 disables; D82). Names are analyst-assigned; decompiler output is not
 * source code. Static evidence: research/reverse_engineering/G_frame_selection_cursor.md G.11.1 and G.12.
 *
 * What the original frame does (FUN_005EBF00, the InterfaceCtl update, once per game frame):
 *   0x5EC042  8b 8e 88 03 00 00   mov ecx,[esi+0x388]      view object
 *   0x5EC048  57 51               push edi(=0); push ecx
 *   0x5EC04A  e8 6e 0a e2 ff      call 0x40CABD            -> AnimateCursor(view, 0): pushes the CURRENT record's
 *   0x5EC04F  83 c4 08            add esp,8                   image only when its frame time is over (every 2nd
 *   0x5EC052  8b ce / e8 ...      two interface updates       frame for a still cursor)
 *   0x5EC060  8b ce               mov ecx,esi
 *   0x5EC062  e8 e4 db e1 ff      call 0x409C4B            -> 0x5EBDD0 -> ResolveCursor 0x5EB270: the NEW record
 *   0x5EC067  39 be e0 02 00 00   cmp [esi+0x2e0],edi      (eax is not used afterwards; esi/edi are callee-saved)
 * So a new record is shown only by a later frame's AnimateCursor: one or two frames late (F.13, G.11.1).
 *
 * The patch: only the rel32 of the call at 0x5EC062 changes (bytes 0x5EC063..0x5EC066), so the call goes to
 * h1_resolve, a thiscall function with the same contract. It calls the original target 0x409C4B unchanged and then,
 * if the record the game has just resolved is not the one on the display layer, calls AnimateCursor(view, 1) - the
 * forced push the engine itself makes on mode changes (FUN_00596F70). Instruction boundaries, the stack and every
 * other instruction are unchanged. Nothing else is called; no game data is written by the DLL; no input is touched.
 */
#include <windows.h>
#include <stdint.h>
#include <string.h>
#include "cec_h1.h"
#include "cec_game.h"
#include "cec_log.h"

#define H1_CURREC 0x007B3638u      /* calculated cursor record (G.11.1) */
#define H1_RMGR 0x007B7304u        /* render manager; +0x1C = record + 0x70 of the image on the display layer */
#define H1_TABLE 0x007B3640u       /* cursor record table, stride 0xD4 (47 records in this exe) */
#define H1_STRIDE 0xD4u
#define H1_TABLE_MAX 64u

/* the whole block the patch relies on: 0x5EC042..0x5EC066 (37 bytes, ends with the call being redirected) */
/* verified by SHA-256 below (37 bytes) */
/* verified by SHA-256 below (6 bytes: 0x5EC067 cmp [esi+0x2e0],edi) */
/* verified by SHA-256 below (5 bytes: 0x409C4B jmp 0x5EBDD0) */
/* verified by SHA-256 below (5 bytes: 0x40CABD jmp 0x5EC3A0) */
/* verified by SHA-256 below (16 bytes: 0x5EBDD0) */
/* verified by SHA-256 below (16 bytes: 0x5EC3A0) */
static const int32_t k_orig_rel = (int32_t)0xFFE1DBE4; /* 0x5EC067 + rel = 0x409C4B */

typedef void(__attribute__((thiscall)) * resolve_fn)(void *ctl);
typedef void(__cdecl *animate_fn)(uint32_t view, int force);

static volatile LONG g_installed, g_was_installed;
static unsigned long g_frames, g_forced, g_skipped;

static int32_t rel_now(void)
{
    int32_t r = 0;
    return cec_read(CEC_H1_SITE + 1, &r, 4) ? r : 0;
}

static int valid_record(uint32_t rec)
{
    return rec >= H1_TABLE && rec < H1_TABLE + H1_TABLE_MAX * H1_STRIDE && (rec - H1_TABLE) % H1_STRIDE == 0;
}

/* the patched call lands here, on the game thread, with ECX = InterfaceCtl, as the original call did */
static void __attribute__((thiscall)) h1_resolve(void *ctl)
{
    ((resolve_fn)(uintptr_t)CEC_H1_THUNK)(ctl); /* the original call, unchanged */
    g_frames++;
    uint32_t eng = 0, mode = 1, rec = 0, mgr = 0, img = 0, view = 0;
    /* guards: single-player play mode only, valid records on both sides, a view object, records differ */
    if (!cec_read(CEC_VA_ENGINE_PTR, &eng, 4) || !eng || !cec_read(eng + CEC_OFF_ENGINE_MODE, &mode, 4) || mode != 0 ||
        !cec_read(H1_CURREC, &rec, 4) || !valid_record(rec) || !cec_read(H1_RMGR, &mgr, 4) || !mgr ||
        !cec_read(mgr + 0x1C, &img, 4) || !img || !valid_record(img - 0x70) ||
        !cec_read((uint32_t)(uintptr_t)ctl + 0x388, &view, 4) || !view) {
        g_skipped++;
        return;
    }
    if (img - 0x70 == rec) return; /* the display already has this record */
    ((animate_fn)(uintptr_t)CEC_H1_ANIMATE)(view, 1);
    g_forced++;
}

static int write_rel(int32_t rel)
{
    DWORD old = 0, tmp = 0;
    void *p = (void *)(uintptr_t)(CEC_H1_SITE + 1);
    if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(p, &rel, 4);
    VirtualProtect(p, 4, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), (void *)(uintptr_t)CEC_H1_SITE, 5);
    return rel_now() == rel;
}

int cec_h1_install(void)
{
    if (g_installed) return 1;
    const char *why = NULL;
    if (!cec_code_ok(CEC_H1_SITE - 0x20, 37, "9d6de4354ab04670ab86e9d4a3cfe255cd1493023ba7d1a0eeb32ec552660856")) why = "call site 0x5EC042..0x5EC066 differs";
    else if (!cec_code_ok(CEC_H1_SITE + 5, 6, "98d730b3006761cb6313038f1212a9e4d60984383444c8b27e21fdeb4a6e38b9")) why = "instruction after the call differs";
    else if (rel_now() != k_orig_rel) why = "call target is not 0x409C4B";
    else if (!cec_code_ok(CEC_H1_THUNK, 5, "7fcaec98118d0202d045dd39e89e86aafb773aa34f26953a3972c6859cd5e5ce")) why = "thunk 0x409C4B differs";
    else if (!cec_code_ok(0x005EBDD0u, 16, "7aade850eedcdf91f328de6a6a13db7ed9ea34c265b002c931204eb0cf983839")) why = "0x5EBDD0 differs";
    else if (!cec_code_ok(0x0040CABDu, 5, "68053dbc898c4f21efdf78373eae1dab01cffa29485cfff7526698d3b129a768")) why = "thunk 0x40CABD differs";
    else if (!cec_code_ok(CEC_H1_ANIMATE, 16, "2819cb7f4b4ecd49057cc6298dd398bb3370e5562083278f2733c5038e800864")) why = "AnimateCursor 0x5EC3A0 differs";
    if (why) {
        cec_log("H-1 NOT installed: %s (original code left unchanged)", why);
        return 0;
    }
    int32_t rel = (int32_t)((uint32_t)(uintptr_t)&h1_resolve - (CEC_H1_SITE + 5));
    if (!write_rel(rel)) {
        write_rel(k_orig_rel);
        cec_log("H-1 NOT installed: the 4 bytes at 0x5EC063 could not be written and read back (restored)");
        return 0;
    }
    InterlockedExchange(&g_installed, 1);
    g_was_installed = 1;
    cec_log("H-1 installed: call rel32 at 0x5EC063 %08x -> %08x (call 0x409C4B -> %08x in the DLL, which "
            "calls 0x409C4B and then presents a newly resolved cursor record with AnimateCursor(view, 1))",
            (unsigned)k_orig_rel, (unsigned)rel, (unsigned)(uintptr_t)&h1_resolve);
    return 1;
}

void cec_h1_restore(const char *why)
{
    if (!InterlockedExchange(&g_installed, 0)) return;
    int32_t ours = (int32_t)((uint32_t)(uintptr_t)&h1_resolve - (CEC_H1_SITE + 5));
    if (rel_now() != ours) {
        cec_log("H-1: site no longer holds the DLL's patch (%08x); left as it is (%s)", (unsigned)rel_now(), why);
        return;
    }
    int ok = write_rel(k_orig_rel);
    cec_log("H-1 removed (%s): original rel32 %08x %s; %lu frames, %lu forced presentations, %lu skipped by guards", why,
            (unsigned)k_orig_rel, ok ? "restored and verified" : "RESTORE FAILED", g_frames, g_forced, g_skipped);
}

int cec_h1_installed(void) { return g_installed != 0; }

int cec_h1_was_installed(void) { return g_was_installed != 0; }

void cec_h1_stats(unsigned long *frames, unsigned long *forced, unsigned long *skipped)
{
    *frames = g_frames;
    *forced = g_forced;
    *skipped = g_skipped;
}
