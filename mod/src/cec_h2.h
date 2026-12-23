/* H-2 (Stage 5.3-5.4, narrowly scoped cursor-rendering hook; default on, CEC_CURSOR_H2=0 disables and with it the
 * player-facing contextual decoy): while the DLL shows a pending contextual action, the game's own cursor sprite
 * draw is given a substitute image (the original Move arrow plus the item's original knapsack art, cec_art.c) in
 * place of the Move arrow C_FLECHA.RLE. Runtime-only patch of one call's rel32 at 0x636FA9 (comandos.exe SHA-256
 * 349fab97...0dd7 only). Everything is drawn by the game's own code (clip, lock, RLE blitter, unlock). Static
 * basis: research/reverse_engineering/G_frame_selection_cursor.md G.14. Names analyst-assigned. */
#ifndef CEC_H2_H
#define CEC_H2_H
#include <stdint.h>
#include "cec_art.h"

#define CEC_H2_SITE 0x00636FA9u   /* in FUN_00636F30 (analyst: DrawCursorSprite): e8 b2 fd ff ff = call 0x636D60 */
#define CEC_H2_BLIT 0x00636D60u   /* analyst: DrawImage(display; surface, image, rect*, src*, shade, flags, p7, p8),
                                     thiscall, callee pops 0x20 */

/* Stage 5.5: one composed cursor per item (decoy 0x25, shovel 0x21); an item without a composed cursor is skipped
 * (and must not be offered: cec_h2_has) */
#define CEC_H2_MAX_ITEMS 6 /* Stage 6.1: decoy, shovel, trap, time bomb, remote bomb; 6.4: Zodiac */
typedef struct {
    int item;
    const cec_art_cursor *cur;   /* NULL or not ok: no cursor for this item */
} cec_h2_item;
/* takes the composed cursors (copied) and the cursor archive palette, verifies every byte the patch relies on and
 * installs it (if at least one cursor is usable); game thread only; logs the outcome. 1 = installed */
/* for_pan: install also without any item cursor, for the Stage 7 move-camera cursor alone (cursor_lut may be NULL);
 * no item cursor is then ever substituted */
int cec_h2_install(const cec_h2_item *items, int n, const uint16_t cursor_lut[256], int for_pan);
/* puts the original rel32 back if (and only if) the site still holds the DLL's patch; safe to call twice */
void cec_h2_restore(const char *why);
int cec_h2_installed(void);
int cec_h2_was_installed(void);
/* the pending contextual action to show (0 = none: the original cursor). Game thread. */
void cec_h2_show(int item);
int cec_h2_showing(void);
/* the item whose substitute the most recent cursor draw used, if it is the item shown (the player saw that cursor);
 * 0 otherwise */
int cec_h2_on_screen(void);
/* 1 if H-2 is installed with a cursor for this item */
int cec_h2_has(int item);
/* draws that used this item's cursor */
unsigned long cec_h2_item_draws(int item);
/* 1 while the substitute can be used (the C_FLECHA image and the game's palette passed the checks, or not seen yet);
 * 0 once a check failed: the contextual action must not be offered (why) */
int cec_h2_usable(const char **why);
void cec_h2_stats(unsigned long *draws, unsigned long *substituted, unsigned long *refused);

/* Stage 7 (approved 2026-12-22): while camera panning, the per-frame cursor draw on the display is given the game's
 * own move-camera cursor image (record CUR_DESPLAZA, index 0x22 of the cursor table 0x7B3640; its image object
 * C_CAM2.RLE, 35x35, hotspot 16,17), drawn centred on the pointer by its own hotspot with the game's clipping,
 * blitter and palette, the rectangle limited to clip (the world view). Nothing is written to the game. */
#define CEC_H2_PAN_RECORD 0x22
/* validates the record and its image (game thread, once the cursor table is loaded); 1 = usable */
int cec_h2_pan_prepare(char *why, unsigned n);
/* on: show it from the next cursor draw (clip = x, y, w, h in screen pixels); off: the game's own cursor again */
void cec_h2_pan_show(int on, const int32_t clip[4]);
/* draws that used the move-camera cursor; 1 if the most recent cursor draw used it */
unsigned long cec_h2_pan_draws(void);
int cec_h2_pan_on_screen(void);
/* mouse-move redraws (into the game's temporary buffer) seen while panning; empty = none of the image fell inside */
unsigned long cec_h2_pan_redraws(unsigned long *empty, int32_t sample[8]);

#endif
