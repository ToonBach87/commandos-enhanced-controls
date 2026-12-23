/* Stage 5.3-5.4: original knapsack artwork for contextual cursors, loaded at runtime from the player's own install
 * (WARGAME.DIR, read-only). Nothing is extracted to disk and nothing is distributed. Pure decoding and composition
 * (no Windows calls) except cec_art_load_install (file reading). Formats (analyst readings, G.14.2; names
 * analyst-assigned):
 *   WARGAME.DIR  tree of 0x2C-byte entries {name[32], type u8 (1 dir, 0 file, 0xFF end), 3 pad, size u32, offset u32};
 *                a directory's offset points to its first child entry; offsets are absolute in the file.
 *   .WAD         contains named entries; an image entry is name[32] (NUL-terminated), then u32 data size, u32 0,
 *                u32 3, u32 pad, u32 height, u32 width, u32 (low 16 bits 8), u32 4 (RLE), then the RLE data, then
 *                u32 table size and the table {u32 tag, u32 width, u32 height, height x u32 row offsets}.
 *                The game keeps the data and the table byte for byte in memory (runtime F.18).
 *   RLE rows     per row, until `width` pixels: FF k = k transparent; FE k + k indices = translucent pixels (the game's
 *                blitter 0x647C10 averages them 50 % with the background); k (0..FD) + k indices = opaque pixels.
 *   palette      item palettes P_*.PAL: 256 x RGB565 right after the 13-byte name field. The cursor archive holds its
 *                palette at offset 404; the game uses these values unconverted on its 16-bit surface (F.17). */
#ifndef CEC_ART_H
#define CEC_ART_H
#include <stdint.h>
#include <stddef.h>

#define CEC_ART_MAX_DIM 128       /* largest image accepted (the knapsack art is 73x101 / 81x80) */
#define CEC_ART_CUR_W 42          /* the game's Move cursor box (C_FLECHA.RLE), see G.14 */
#define CEC_ART_CUR_H 32
/* larger canvases are for preview mock-ups only: the game sizes the cursor's save-under and draw rectangle from the
 * image it selects (0x637230, G.15.5), so H-2 draws exactly 42x32 */
#define CEC_ART_BOX_MAX_W 64
#define CEC_ART_BOX_MAX_H 48

enum { CEC_A_CLEAR = 0, CEC_A_HALF = 1, CEC_A_OPAQUE = 2 };

/* reader for a random-access file: returns 1 if n bytes were read at off */
typedef int (*cec_art_read_fn)(void *ctx, uint32_t off, void *buf, uint32_t n);

/* walks the WARGAME.DIR tree for "A/B/C.WAD" (case-insensitive); bounded (depth 12, 4096 entries per directory,
 * file_size checks). Returns 1 and the absolute offset and size of the file. */
int cec_dir_find(cec_art_read_fn rd, void *ctx, uint32_t file_size, const char *path, uint32_t *off, uint32_t *size);

typedef struct {
    int w, h;
    const uint8_t *rle;          /* the entry's RLE data (points into the WAD buffer) */
    uint32_t rle_size;
} cec_wad_img;
/* finds the image entry `name` (exactly one occurrence as a whole entry name) and validates its header. 1 = ok */
int cec_wad_image(const uint8_t *wad, size_t n, const char *name, cec_wad_img *img, char *why, unsigned whyn);
/* item palette `name` (P_*.PAL): 256 RGB565 values from the WAD's palette records (data, then the name). 1 = ok */
int cec_wad_palette(const uint8_t *wad, size_t n, const char *name, uint16_t lut[256], char *why, unsigned whyn);
/* palette at a fixed offset of a WAD (the cursor archive: 404) */
int cec_wad_palette_at(const uint8_t *wad, size_t n, uint32_t off, uint16_t lut[256]);

/* decodes the RLE rows exactly (every row ends exactly at the width; the data must be consumed exactly).
 * idx/alpha: w*h each. 1 = ok */
int cec_rle_decode(const uint8_t *d, uint32_t size, int w, int h, uint8_t *idx, uint8_t *alpha);

/* a cursor composed in the game's own image format (G.14.3): palette-indexed RLE rows with the row table */
#define CEC_ART_RLE_MAX (CEC_ART_BOX_MAX_H * (CEC_ART_BOX_MAX_W * 2 + 8))
typedef struct {
    int ok;
    int w, h;                    /* the layout's box (CEC_ART_CUR_W x CEC_ART_CUR_H for the game) */
    uint16_t lut[256];           /* RGB565 */
    int colours;                 /* entries used */
    uint8_t rle[CEC_ART_RLE_MAX];
    uint32_t rle_size;
    uint32_t rows[CEC_ART_BOX_MAX_H];/* row offsets into rle */
    /* the composite as pixels (tests, previews), stride w */
    uint16_t rgb[CEC_ART_BOX_MAX_W * CEC_ART_BOX_MAX_H];
    uint8_t alpha[CEC_ART_BOX_MAX_W * CEC_ART_BOX_MAX_H];
    int icon_x, icon_y, icon_w, icon_h; /* where the item art was placed */
    int gap;                     /* clear pixels between the item art and the arrow (8-neighbour), as placed */
    int specks;                  /* isolated single pixels dropped after scaling */
    int arrow_px;                /* pixels of the arrow */
} cec_art_cursor;

/* Equipment cursor layout (the convention for every contextual equipment cursor, D108):
 * - box: the game's Move cursor box, 42x32 (the only size H-2 can draw; larger boxes = preview mock-ups);
 * - the arrow and its hotspot exactly as the game's Move arrow (tip at 1,1);
 * - item art scaled to icon_h rows, width by the art's aspect ratio;
 * - bottom-aligned to the box's last row (where the Move cursor's own star sits), then slid in from the right edge
 *   towards the arrow until `gap` clear pixels remain between any visible item pixel and any arrow pixel
 *   (8-neighbour distance), so every item keeps the same spacing from the arrow and never touches it.
 * If the art cannot be placed with that gap inside the box, there is no cursor (the action is not offered). */
typedef struct {
    int box_w, box_h;
    int icon_h;
    int gap;
} cec_art_layout;
#define CEC_ART_ICON_H 16        /* rows of item art: the largest that fits beside the arrow with the gap (D108) */
#define CEC_ART_GAP 2
#define CEC_ART_LAYOUT_GAME {CEC_ART_CUR_W, CEC_ART_CUR_H, CEC_ART_ICON_H, CEC_ART_GAP}

/* The arrow = the pixels shared by the four "arrow + icon" cursors (C_TIERRA, C_INTROG, C_AGUA, C_AIRE: their
 * common opaque mask), connected to the tip; indices and translucency of the first (C_TIERRA); placed at
 * (ax, ay) so that it coincides with the game's own Move arrow (C_FLECHA's tip is at 1,1).
 * Item art: scaled to the layout's icon_h rows (width by aspect ratio), box-filtered, then every pixel snapped to
 * the nearest colour the item's own art uses (no new colours: the original palette is kept); a target pixel is
 * drawn if at least 40 % of its area is covered; translucent if most of the covered area is translucent; isolated
 * single pixels (no visible 8-neighbour) are dropped. Placed by the layout rule above. 1 = ok (out->ok) */
typedef struct { const uint8_t *idx, *alpha; int w, h; } cec_art_src;
int cec_art_compose(const cec_art_src arrows[4], const uint16_t arrow_lut[256], int ax, int ay,
                    const cec_art_src *item, const uint16_t item_lut[256], const cec_art_layout *layout,
                    cec_art_cursor *out, char *why, unsigned whyn);

/* encodes an image (idx/alpha, w x h) in the game's RLE row format; returns the size, 0 if it does not fit */
uint32_t cec_rle_encode(const uint8_t *idx, const uint8_t *alpha, int w, int h, uint8_t *out, uint32_t cap,
                        uint32_t *rows);

/* ------------------------------------------------------------------ items (the loading architecture)
 * One table entry per knapsack item whose art may become a contextual cursor: the decoy (Stage 5.3) and the shovel
 * (Stage 5.5), both composed with the same layout rule (cec_art_layout). */
typedef struct {
    int item;                    /* knapsack slot type */
    const char *wad;             /* path inside WARGAME.DIR */
    const char *image, *palette;
    int crop_x, crop_w;          /* 0 width = the whole art; else these columns only (a compact form, D131) */
    int icon_h;                  /* 0 = the layout's height; else a smaller height for this item (D131) */
} cec_art_item;
const cec_art_item *cec_art_item_for(int item);   /* NULL if none */
#define CEC_ART_CURSORS_WAD "DATOS/RECURSOS/BMPS/SYSTEM/GLOBAL/CURSORES.WAD"
#define CEC_ART_CURSORS_LUT_OFF 404u

/* decodes and composes the cursor for `item` from an opened WARGAME.DIR of fsize bytes; also returns the cursor
 * archive palette (for the runtime check against the game's own palette). 1 = ok; why says what was made or failed */
int cec_art_load(cec_art_read_fn rd, void *ctx, uint32_t fsize, int item, cec_art_cursor *out,
                 uint16_t cursor_lut[256], char *why, unsigned whyn);
/* the same with an explicit layout (previews and tests; the DLL uses CEC_ART_LAYOUT_GAME) */
int cec_art_load_layout(cec_art_read_fn rd, void *ctx, uint32_t fsize, int item, const cec_art_layout *layout,
                        cec_art_cursor *out, uint16_t cursor_lut[256], char *why, unsigned whyn);
#ifdef _WIN32
/* reads WARGAME.DIR next to the exe (read-only, shared), decodes and composes the cursor for `item`.
 * dir_path NULL = the install's WARGAME.DIR. Also returns the cursor archive palette (for the runtime check against
 * the game's own palette). 1 = ok; why says what failed. */
int cec_art_load_install(const char *dir_path, int item, cec_art_cursor *out, uint16_t cursor_lut[256], char *why,
                         unsigned whyn);
#endif
#endif
