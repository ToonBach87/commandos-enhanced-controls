/* H-2 cursor rendering (Stage 5.3-5.4; G.14). Names are analyst-assigned; decompiler output is not source code.
 *
 * What the original code does (FUN_00636F30, thiscall on the display object *(0x7B72E8), called only by the
 * per-frame cursor draw FUN_00636FC0 and the mouse-move redraw FUN_00637390): it pushes the cursor sprite's fields
 * and calls the generic image draw FUN_00636D60:
 *   0x636FA3  55              push ebp                (image object = sprite+8)
 *   0x636FA4  51              push ecx                (surface: 0 = the display itself)
 *   0x636FA5  8b 4c 24 30     mov ecx,[esp+0x30]      (display)
 *   0x636FA9  e8 b2 fd ff ff  call 0x636D60           -> clip (FUN_00635080), RLE blitter FUN_00635170 (lock,
 *   0x636FAE  5f              pop edi                    palette FUN_00625F40, span blitter, unlock), and a tail
 * The patch changes only the rel32 of that call (0x636FAA..0x636FAD), so it goes to h2_draw, a thiscall function
 * with the same eight arguments. h2_draw always calls 0x636D60 with the same arguments; only while the DLL shows a
 * pending contextual action, and only for the Move arrow image C_FLECHA.RLE drawn plainly (display surface, normal
 * shade 0x10, no flip/effect flags, no palette override), the image argument is the DLL's substitute: a copy of the
 * game's own C_FLECHA image object whose pixel data, row table and palette are the composed cursor (same size
 * 42x32, same format). The game's own code clips, locks, draws and unlocks; the hotspot, position and save-under
 * box are the game's (unchanged, same size). No game data is written; nothing else is called. */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "cec_h2.h"
#include "cec_game.h"
#include "cec_log.h"

/* bytes the patch relies on (comandos.exe 349fab97...0dd7) */
/* verified by SHA-256 below (136 bytes: 0x636F30..0x636FB7: FUN_00636F30 (whole function)) */
/* verified by SHA-256 below (32 bytes: 0x636D60: DrawImage prologue (image 0 -> return 0; copies rect/src)) */
/* verified by SHA-256 below (32 bytes: 0x635170: RLE blitter prologue) */
/* verified by SHA-256 below (27 bytes: 0x6351EA: palette object = p7 ? p7 : image+0x30; call 0x625F40) */
/* verified by SHA-256 below (20 bytes: 0x625F40: shade 0x10 -> return [this+0xA4]) */
/* verified by SHA-256 below (32 bytes: 0x647C10: span blitter (FF skip / FE translucent / k opaque)) */
static const int32_t k_orig_rel = (int32_t)0xFFFFFDB2; /* 0x636FAE + rel = 0x636D60 */

/* image object fields (the in-memory WAD entry; G.14.3) */
#define IMG_DATA 0x20
#define IMG_TABLE 0x28
#define IMG_LUT 0x2C
#define IMG_PAL 0x30
#define IMG_SIZE 0x34
#define IMG_FIRST 0x3C
#define IMG_TSIZE 0x40
#define IMG_H 0x48
#define IMG_W 0x4C
#define IMG_RLE 0x54
#define IMG_COPY 0x58
#define PAL_LUT 0xA4

typedef int(__attribute__((thiscall)) * blit_fn)(void *disp, uint32_t surf, uint32_t image, int32_t *rect,
                                                   int32_t *src, int32_t shade, uint32_t flags, uint32_t p7, uint32_t p8);

static volatile LONG g_installed, g_was_installed;
static volatile int g_show;           /* item shown (0 none) */
static int g_on_screen;               /* item whose substitute the last draw used (0 = the original image) */
static int g_unusable;                /* a check failed: never substitute again in this process */
static const char *g_unusable_why = "";
static int g_logged_unusable;
static unsigned long g_draws, g_subst, g_refused;
/* the composed cursors in the game's format, one per item (Stage 5.5: decoy and shovel) */
typedef struct {
    int item;
    unsigned long subst;
    uint8_t rle[CEC_ART_RLE_MAX];
    uint32_t rle_size;
    uint32_t table[3 + CEC_ART_CUR_H];
    uint16_t lut[256];
    uint8_t fake_pal[0x200];          /* palette object: only +0xA4 (the normal-shade table) is read for shade 0x10 */
    uint8_t fake_img[IMG_COPY];       /* copy of the live C_FLECHA image object with this cursor's data */
} h2_cursor;
static h2_cursor g_cur[CEC_H2_MAX_ITEMS];
static int g_ncur;
static uint16_t g_file_lut[256];      /* the cursor archive's palette: must equal the game's live palette */
static uint32_t g_live_img, g_live_data; /* the validated live image object and its pixel data pointer */

static h2_cursor *cur_for(int item)
{
    for (int i = 0; i < g_ncur; i++)
        if (g_cur[i].item == item) return &g_cur[i];
    return NULL;
}

static int32_t rel_now(void)
{
    int32_t r = 0;
    return cec_read(CEC_H2_SITE + 1, &r, 4) ? r : 0;
}

static void unusable(const char *why)
{
    g_unusable = 1;
    g_unusable_why = why;
}

/* validates the live Move arrow image object once (and again if it changes) and builds the substitute from it */
static int prepare(uint32_t img)
{
    uint8_t s[IMG_COPY];
    uint32_t tb[3];
    uint16_t live_lut[256];
    if (!cec_read(img, s, sizeof s)) return 0;
    if (memcmp(s, "C_FLECHA.RLE\0", 13) != 0) return 0; /* another image: not ours to replace */
    uint32_t data, table, lutp, pal, h, w, rle, first, tsize;
    memcpy(&data, s + IMG_DATA, 4);
    memcpy(&table, s + IMG_TABLE, 4);
    memcpy(&lutp, s + IMG_LUT, 4);
    memcpy(&pal, s + IMG_PAL, 4);
    memcpy(&h, s + IMG_H, 4);
    memcpy(&w, s + IMG_W, 4);
    memcpy(&rle, s + IMG_RLE, 4);
    memcpy(&first, s + IMG_FIRST, 4);
    memcpy(&tsize, s + IMG_TSIZE, 4);
    if (w != CEC_ART_CUR_W || h != CEC_ART_CUR_H || !rle || first != 3 || tsize != (3 + h) * 4 || !data || !table) {
        unusable("the game's Move arrow image is not the expected 42x32 RLE image");
        return 0;
    }
    if (!cec_read(table, tb, sizeof tb) || tb[1] != w || tb[2] != h) {
        unusable("the Move arrow's row table is not the expected one");
        return 0;
    }
    uint32_t pal_lut = 0;
    if (!pal || !cec_read(pal + PAL_LUT, &pal_lut, 4) || pal_lut != lutp || !cec_read(lutp, live_lut, sizeof live_lut) ||
        memcmp(live_lut, g_file_lut, sizeof live_lut) != 0) {
        unusable("the game's cursor palette differs from the install's cursor archive (other pixel format or modified "
                 "files): the substitute colours could not be trusted");
        return 0;
    }
    for (int i = 0; i < g_ncur; i++) {
        h2_cursor *c = &g_cur[i];
        memcpy(c->fake_img, s, sizeof c->fake_img);
        c->table[0] = tb[0];
        c->table[1] = w;
        c->table[2] = h;
        uint32_t v;
        v = (uint32_t)(uintptr_t)c->rle;      memcpy(c->fake_img + IMG_DATA, &v, 4);
        v = (uint32_t)(uintptr_t)c->table;    memcpy(c->fake_img + IMG_TABLE, &v, 4);
        v = (uint32_t)(uintptr_t)c->lut;      memcpy(c->fake_img + IMG_LUT, &v, 4);
        v = (uint32_t)(uintptr_t)c->fake_pal; memcpy(c->fake_img + IMG_PAL, &v, 4);
        memcpy(c->fake_img + IMG_SIZE, &c->rle_size, 4);
        memset(c->fake_pal, 0, sizeof c->fake_pal);
        v = (uint32_t)(uintptr_t)c->lut;
        memcpy(c->fake_pal + PAL_LUT, &v, 4);
    }
    g_live_img = img;
    g_live_data = data;
    return 1;
}

/* the live image is still the validated Move arrow (cheap check on every substituted draw) */
static int still_arrow(uint32_t img)
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)img;
    uint32_t data;
    if (img != g_live_img) return 0;
    memcpy(&data, p + IMG_DATA, 4);
    return data == g_live_data && memcmp(p, "C_FLECHA.RLE\0", 13) == 0;
}

/* ---- Stage 7: the move-camera cursor while panning ---- */
#define CUR_TABLE 0x007B3640u
#define CUR_STRIDE 0xD4u
static volatile int g_pan_show;
static uint32_t g_pan_img;            /* the record's own image object (C_CAM2.RLE), validated */
static int32_t g_pan_hot[2], g_pan_wh[2], g_pan_clip[4];
static unsigned long g_pan_draws;
static int g_pan_last;                /* the most recent cursor draw used it */
/* the mouse-move redraw FUN_00637390 (pointer moved, G.23.7) draws the cursor through the same call, also with surface
 * 0, but with the display redirected into a temporary buffer (display +0x24 = 2, +0x2C buffer, +0x28 its width, +0x34
 * = 1 during the call). The rectangle is then in buffer coordinates and sized by the game to fit the buffer. */
#define DISP_REDIRECT 0x24
#define DISP_TEMPBUF 0x2C
#define DISP_INTEMP 0x34
static unsigned long g_pan_redraws, g_pan_redraws_empty;
static int32_t g_pan_redraw_sample[8];  /* first redraw: rect x,y,w,h, box x,y, buffer width, drawn w */

int cec_h2_pan_prepare(char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; g_pan_img = 0; return 0; } while (0)
    uint32_t rec = CUR_TABLE + CUR_STRIDE * CEC_H2_PAN_RECORD, namep = 0, img = 0, data = 0, table = 0, lutp = 0, pal = 0,
             pal_lut = 0, rle = 0, tb[3];
    int32_t fr[2], hot[2], w = 0, h = 0;
    char name[16] = "", iname[16] = "";
    if (!g_installed) NO("H-2 is not installed");
    if (!cec_read(rec + 8, &namep, 4) || !namep || !cec_read(namep, name, 13) || memcmp(name, "CUR_DESPLAZA\0", 13) != 0)
        NO("cursor record 0x%x is not CUR_DESPLAZA", CEC_H2_PAN_RECORD);
    if (!cec_read(rec + 0x20, fr, 8) || fr[1] != -1 || !cec_read(rec + 0x34, hot, 8))
        NO("CUR_DESPLAZA is not a single-frame cursor");
    if (!cec_read(rec + 0x78, &img, 4) || !img || !cec_read(img, iname, 11) || memcmp(iname, "C_CAM2.RLE\0", 11) != 0)
        NO("CUR_DESPLAZA's image is not C_CAM2.RLE");
    if (!cec_read(img + IMG_W, &w, 4) || !cec_read(img + IMG_H, &h, 4) || w < 8 || h < 8 || w > 64 || h > 64 ||
        hot[0] < 0 || hot[1] < 0 || hot[0] >= w || hot[1] >= h)
        NO("C_CAM2.RLE has an unexpected size %dx%d or hotspot %d,%d", (int)w, (int)h, (int)hot[0], (int)hot[1]);
    if (!cec_read(img + IMG_RLE, &rle, 4) || !rle || !cec_read(img + IMG_DATA, &data, 4) || !data ||
        !cec_read(img + IMG_TABLE, &table, 4) || !table || !cec_read(table, tb, sizeof tb) || tb[1] != (uint32_t)w ||
        tb[2] != (uint32_t)h)
        NO("C_CAM2.RLE is not the expected RLE image");
    if (!cec_read(img + IMG_LUT, &lutp, 4) || !cec_read(img + IMG_PAL, &pal, 4) || !pal ||
        !cec_read(pal + PAL_LUT, &pal_lut, 4) || pal_lut != lutp)
        NO("C_CAM2.RLE's palette object is not the expected one");
    g_pan_img = img;
    g_pan_hot[0] = hot[0];
    g_pan_hot[1] = hot[1];
    g_pan_wh[0] = w;
    g_pan_wh[1] = h;
    _snprintf(why, n, "CUR_DESPLAZA: image C_CAM2.RLE %dx%d, hotspot %d,%d", (int)w, (int)h, (int)hot[0], (int)hot[1]);
    why[n - 1] = 0;
    return 1;
#undef NO
}

void cec_h2_pan_show(int on, const int32_t clip[4])
{
    if (on && clip) memcpy(g_pan_clip, clip, sizeof g_pan_clip);
    g_pan_show = on && g_installed && g_pan_img;
    if (!g_pan_show) g_pan_last = 0;
}

unsigned long cec_h2_pan_draws(void) { return g_pan_draws; }

unsigned long cec_h2_pan_redraws(unsigned long *empty, int32_t sample[8])
{
    if (empty) *empty = g_pan_redraws_empty;
    if (sample) memcpy(sample, g_pan_redraw_sample, sizeof g_pan_redraw_sample);
    return g_pan_redraws;
}

int cec_h2_pan_on_screen(void) { return g_pan_show && g_pan_last; }

static int play_mode(void)
{
    uint32_t eng = 0, mode = 1;
    return cec_read(CEC_VA_ENGINE_PTR, &eng, 4) && eng && cec_read(eng + CEC_OFF_ENGINE_MODE, &mode, 4) && mode == 0;
}

/* the patched call lands here, on the game thread, with ECX = the display object, as the original call did */
static int __attribute__((thiscall)) h2_draw(void *disp, uint32_t surf, uint32_t image, int32_t *rect, int32_t *src,
                                             int32_t shade, uint32_t flags, uint32_t p7, uint32_t p8)
{
    uint32_t use = image;
    int drawn = 0;
    g_draws++;
    if (g_pan_show && g_pan_img && image && !surf && play_mode()) {
        /* Stage 7: the pointer = the cursor box (rect) + the current cursor's hotspot (display +0x4C/+0x50, G.15.5);
         * the move-camera image is drawn centred there by its own hotspot. While panning the current cursor's image is
         * never drawn (D158, corrected D159). */
        const uint8_t *d = (const uint8_t *)disp;
        int32_t hx, hy, redirect = 0, intemp = 0, bx = 0, by = 0;
        memcpy(&hx, d + 0x4C, 4);
        memcpy(&hy, d + 0x50, 4);
        memcpy(&redirect, d + DISP_REDIRECT, 4);
        memcpy(&intemp, d + DISP_INTEMP, 4);
        memcpy(&bx, d + 0x3C, 4);
        memcpy(&by, d + 0x40, 4);
        int temp = redirect == 2 && intemp == 1;
        int32_t r[4] = {rect[0] + hx - g_pan_hot[0], rect[1] + hy - g_pan_hot[1], g_pan_wh[0], g_pan_wh[1]};
        int32_t sp[2] = {0, 0};
        int32_t cx, cy, cr, cb;
        if (temp) {
            /* buffer coordinates: only inside the rectangle the game itself gave for this draw (it fits the buffer),
             * and inside the world view translated by the box's screen offset */
            int32_t ox = bx - rect[0], oy = by - rect[1];
            cx = rect[0]; cy = rect[1]; cr = rect[0] + rect[2]; cb = rect[1] + rect[3];
            if (g_pan_clip[0] - ox > cx) cx = g_pan_clip[0] - ox;
            if (g_pan_clip[1] - oy > cy) cy = g_pan_clip[1] - oy;
            if (g_pan_clip[0] + g_pan_clip[2] - ox < cr) cr = g_pan_clip[0] + g_pan_clip[2] - ox;
            if (g_pan_clip[1] + g_pan_clip[3] - oy < cb) cb = g_pan_clip[1] + g_pan_clip[3] - oy;
        } else {
            cx = g_pan_clip[0]; cy = g_pan_clip[1]; cr = g_pan_clip[0] + g_pan_clip[2]; cb = g_pan_clip[1] + g_pan_clip[3];
        }
        if (r[0] < cx) { sp[0] += cx - r[0]; r[2] -= cx - r[0]; r[0] = cx; }
        if (r[1] < cy) { sp[1] += cy - r[1]; r[3] -= cy - r[1]; r[1] = cy; }
        if (r[0] + r[2] > cr) r[2] = cr - r[0];
        if (r[1] + r[3] > cb) r[3] = cb - r[1];
        g_on_screen = 0;
        if (temp) {
            if (!g_pan_redraws) {
                int32_t tw = 0;
                memcpy(&tw, d + 0x28, 4);
                int32_t smp[8] = {rect[0], rect[1], rect[2], rect[3], bx, by, tw, r[2] > 0 && r[3] > 0 ? r[2] : 0};
                memcpy(g_pan_redraw_sample, smp, sizeof smp);
            }
            g_pan_redraws++;
        }
        if (r[2] > 0 && r[3] > 0) {
            g_pan_draws++;
            g_pan_last = 1;
            return ((blit_fn)(uintptr_t)CEC_H2_BLIT)(disp, 0, g_pan_img, r, sp, 0x10, 0, 0, 0);
        }
        if (temp) g_pan_redraws_empty++;
        return 0;   /* nothing of it falls inside: draw nothing (never the current cursor while panning) */
    }
    g_pan_last = 0;
    h2_cursor *c = g_show ? cur_for(g_show) : NULL;
    if (c && !g_unusable && image && !surf && shade == 0x10 && !flags && !p7 && !p8 && play_mode()) {
        if (still_arrow(image) || prepare(image)) {
            use = (uint32_t)(uintptr_t)c->fake_img;
            drawn = c->item;
            g_subst++;
            c->subst++;
        } else {
            g_refused++;
        }
    }
    g_on_screen = drawn;
    return ((blit_fn)(uintptr_t)CEC_H2_BLIT)(disp, surf, use, rect, src, shade, flags, p7, p8);
}

static int write_rel(int32_t rel)
{
    DWORD old = 0, tmp = 0;
    void *p = (void *)(uintptr_t)(CEC_H2_SITE + 1);
    if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(p, &rel, 4);
    VirtualProtect(p, 4, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), (void *)(uintptr_t)CEC_H2_SITE, 5);
    return rel_now() == rel;
}

int cec_h2_install(const cec_h2_item *items, int n, const uint16_t cursor_lut[256], int for_pan)
{
    if (g_installed) return 1;
    const char *why = NULL;
    int good = 0;
    for (int i = 0; items && i < n; i++) {
        const cec_art_cursor *cur = items[i].cur;
        if (cur && cur->ok && cur->w == CEC_ART_CUR_W && cur->h == CEC_ART_CUR_H && cur->rle_size &&
            cur->rle_size <= sizeof g_cur[0].rle && items[i].item)
            good++;
    }
    if (n > CEC_H2_MAX_ITEMS) why = "more item cursors than CEC_H2_MAX_ITEMS";
    else if (!good && !for_pan) why = "no composed cursor";
    else if (good && !cursor_lut) why = "no cursor palette";
    else if (!cec_code_ok(0x00636F30u, 136, "716a210e9a6a38e0fc4bb4f313ee80e4edeb3e81a4fabb87ffeff69f50c0e1e6")) why = "FUN_00636F30 (0x636F30..0x636FB7) differs";
    else if (rel_now() != k_orig_rel) why = "call target is not 0x636D60";
    else if (!cec_code_ok(CEC_H2_BLIT, 32, "40f348a481f98ac29e6898d38ccc64ccc81b75e0ba70ee66cc822337ac74cee3")) why = "0x636D60 differs";
    else if (!cec_code_ok(0x00635170u, 32, "0792dc00d65da7d5b1927ae43d3d832b0259983595d9df848b653c5436b03242")) why = "RLE blitter 0x635170 differs";
    else if (!cec_code_ok(0x006351EAu, 27, "7b42c0982db90369980fae3165fd6bac903917c8cdf6a73e453b9eeedb63ecaf")) why = "palette selection at 0x6351EA differs";
    else if (!cec_code_ok(0x00625F40u, 20, "7d6a78eeb1048a1b93ef47fbc31728fbae3859a7d6cca5bb753e4b5e8e068676")) why = "palette lookup 0x625F40 differs";
    else if (!cec_code_ok(0x00647C10u, 32, "20b30ef736fb62b64973b936e0da4a4c5a734ba10e161c30f8f418053c1536e0")) why = "span blitter 0x647C10 differs";
    if (why) {
        cec_log("H-2 NOT installed: %s (original code left unchanged; no contextual terrain actions)", why);
        return 0;
    }
    g_ncur = 0;
    char names[64] = "";
    for (int i = 0; items && i < n; i++) {
        const cec_art_cursor *cur = items[i].cur;
        if (!cur || !cur->ok || cur->w != CEC_ART_CUR_W || cur->h != CEC_ART_CUR_H || !cur->rle_size ||
            cur->rle_size > sizeof g_cur[0].rle || !items[i].item)
            continue;
        h2_cursor *c = &g_cur[g_ncur++];
        memset(c, 0, sizeof *c);
        c->item = items[i].item;
        memcpy(c->rle, cur->rle, cur->rle_size);
        c->rle_size = cur->rle_size;
        memcpy(c->table + 3, cur->rows, sizeof cur->rows);
        memcpy(c->lut, cur->lut, sizeof c->lut);
        size_t l = strlen(names);
        _snprintf(names + l, sizeof names - l, "%s%#x", l ? ", " : "", c->item);
        names[sizeof names - 1] = 0;
    }
    if (cursor_lut) memcpy(g_file_lut, cursor_lut, sizeof g_file_lut);
    int32_t rel = (int32_t)((uint32_t)(uintptr_t)&h2_draw - (CEC_H2_SITE + 5));
    if (!write_rel(rel)) {
        write_rel(k_orig_rel);
        cec_log("H-2 NOT installed: the 4 bytes at 0x636FAA could not be written and read back (restored)");
        return 0;
    }
    InterlockedExchange(&g_installed, 1);
    g_was_installed = 1;
    cec_log("H-2 installed: call rel32 at 0x636FAA %08x -> %08x (call 0x636D60 -> %08x in the DLL, which calls 0x636D60 "
            "with the same arguments; only while a pending contextual action is shown is the Move arrow image "
            "replaced by the composed cursor, drawn by the game's own code); cursors for items %s%s",
            (unsigned)k_orig_rel, (unsigned)rel, (unsigned)(uintptr_t)&h2_draw, names[0] ? names : "none",
            for_pan ? "; the move-camera cursor while panning" : "");
    return 1;
}

void cec_h2_restore(const char *why)
{
    g_show = 0;
    if (!InterlockedExchange(&g_installed, 0)) return;
    int32_t ours = (int32_t)((uint32_t)(uintptr_t)&h2_draw - (CEC_H2_SITE + 5));
    if (rel_now() != ours) {
        cec_log("H-2: site no longer holds the DLL's patch (%08x); left as it is (%s)", (unsigned)rel_now(), why);
        return;
    }
    int ok = write_rel(k_orig_rel);
    cec_log("H-2 removed (%s): original rel32 %08x %s; %lu cursor draws, %lu with the contextual cursor, %lu refused",
            why, (unsigned)k_orig_rel, ok ? "restored and verified" : "RESTORE FAILED", g_draws, g_subst, g_refused);
}

int cec_h2_installed(void) { return g_installed != 0; }

int cec_h2_was_installed(void) { return g_was_installed != 0; }

void cec_h2_show(int item)
{
    g_show = g_installed && cur_for(item) ? item : 0;
    if (!g_show) g_on_screen = 0;
}

int cec_h2_has(int item) { return g_installed && cur_for(item) != NULL; }

unsigned long cec_h2_item_draws(int item)
{
    h2_cursor *c = cur_for(item);
    return c ? c->subst : 0;
}

int cec_h2_showing(void) { return g_show; }

int cec_h2_on_screen(void) { return g_show && g_on_screen == g_show ? g_on_screen : 0; }

int cec_h2_usable(const char **why)
{
    if (g_unusable && !g_logged_unusable) {
        g_logged_unusable = 1;
        cec_log("H-2: contextual cursor disabled: %s", g_unusable_why);
    }
    if (why) *why = g_unusable ? g_unusable_why : "";
    return g_installed && !g_unusable;
}

void cec_h2_stats(unsigned long *draws, unsigned long *substituted, unsigned long *refused)
{
    *draws = g_draws;
    *substituted = g_subst;
    *refused = g_refused;
}
