/* Stage 5.3-5.4 cursor artwork from the player's own install (see cec_art.h). Names analyst-assigned. */
#include "cec_art.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

static void say(char *why, unsigned n, const char *s)
{
    if (why && n) {
        strncpy(why, s, n - 1);
        why[n - 1] = 0;
    }
}

static uint32_t u32le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* ------------------------------------------------------------------------------------------- WARGAME.DIR */
#define DIR_ENTRY 0x2C
#define DIR_MAX_DEPTH 12
#define DIR_MAX_ENTRIES 4096

int cec_dir_find(cec_art_read_fn rd, void *ctx, uint32_t file_size, const char *path, uint32_t *off, uint32_t *size)
{
    uint32_t at = 0; /* the root directory's first entry */
    const char *p = path;
    for (int depth = 0; depth < DIR_MAX_DEPTH; depth++) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (!len || len >= 32) return 0;
        int found = 0;
        for (int i = 0; i < DIR_MAX_ENTRIES; i++, at += DIR_ENTRY) {
            uint8_t e[DIR_ENTRY];
            if (at > file_size || file_size - at < DIR_ENTRY || !rd(ctx, at, e, DIR_ENTRY)) return 0;
            uint8_t type = e[32];
            if (type == 0xFF) return 0;            /* end of this directory */
            if (type != 0 && type != 1) return 0;  /* malformed */
            int same = 1;
            for (size_t k = 0; k < len && same; k++) same = upper(e[k]) == upper((unsigned char)p[k]);
            if (!same || e[len] != 0) continue;
            uint32_t sz = u32le(e + 36), o = u32le(e + 40);
            if (slash) {
                if (type != 1 || o >= file_size) return 0;
                at = o;
            } else {
                if (type != 0 || o > file_size || sz > file_size - o) return 0;
                *off = o;
                *size = sz;
                return 1;
            }
            found = 1;
            break;
        }
        if (!found) return 0;
        p = slash + 1;
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------- WAD entries */
static int is_name_char(uint8_t c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.'; }

/* the single position where `name` + NUL stands as a whole entry name; -1 none, -2 several */
static long find_name(const uint8_t *b, size_t n, const char *name)
{
    size_t len = strlen(name);
    long hit = -1;
    if (!len || len >= 32 || n < len + 1) return -1;
    for (size_t i = 0; i + len + 1 <= n; i++) {
        if (b[i] != (uint8_t)name[0] || memcmp(b + i, name, len) != 0 || b[i + len] != 0) continue;
        if (i > 0 && is_name_char(b[i - 1])) continue;
        if (hit >= 0) return -2;
        hit = (long)i;
    }
    return hit;
}

int cec_wad_image(const uint8_t *wad, size_t n, const char *name, cec_wad_img *img, char *why, unsigned whyn)
{
    long s = find_name(wad, n, name);
    if (s < 0) { say(why, whyn, s == -2 ? "image name found more than once" : "image not found"); return 0; }
    size_t at = (size_t)s;
    if (n - at < 64) { say(why, whyn, "image header truncated"); return 0; }
    const uint8_t *h = wad + at + 32;
    uint32_t size = u32le(h), zero = u32le(h + 4), first = u32le(h + 8), height = u32le(h + 16), width = u32le(h + 20),
             eight = u32le(h + 24) & 0xFFFF, rle = u32le(h + 28);
    if (zero != 0 || first != 3 || eight != 8 || rle != 4) { say(why, whyn, "not an RLE image entry"); return 0; }
    if (!width || !height || width > CEC_ART_MAX_DIM || height > CEC_ART_MAX_DIM) { say(why, whyn, "image size out of range"); return 0; }
    if (size > n - at - 64) { say(why, whyn, "image data truncated"); return 0; }
    /* the row table after the data: u32 table size, {tag, width, height, row offsets[height]} */
    size_t t = at + 64 + size;
    if (n - t < 4) { say(why, whyn, "row table missing"); return 0; }
    uint32_t tsize = u32le(wad + t);
    if (tsize != (3 + height) * 4 || n - t - 4 < tsize) { say(why, whyn, "row table malformed"); return 0; }
    const uint8_t *tb = wad + t + 4;
    if (u32le(tb + 4) != width || u32le(tb + 8) != height) { say(why, whyn, "row table size differs"); return 0; }
    img->w = (int)width;
    img->h = (int)height;
    img->rle = wad + at + 64;
    img->rle_size = size;
    /* every row offset must be where the decoder finds the row (checked by decoding row by row) */
    uint32_t pos = 0;
    for (uint32_t r = 0; r < height; r++) {
        if (u32le(tb + 12 + 4 * r) != pos) { say(why, whyn, "row offsets disagree with the data"); return 0; }
        uint32_t x = 0;
        while (x < width) {
            if (pos >= size) { say(why, whyn, "row data truncated"); return 0; }
            uint8_t c = img->rle[pos];
            uint32_t k;
            if (c == 0xFF) {
                if (pos + 1 >= size) { say(why, whyn, "row data truncated"); return 0; }
                k = img->rle[pos + 1];
                pos += 2;
            } else if (c == 0xFE) {
                if (pos + 1 >= size) { say(why, whyn, "row data truncated"); return 0; }
                k = img->rle[pos + 1];
                pos += 2 + k;
            } else {
                k = c;
                pos += 1 + k;
            }
            x += k;
            if (pos > size || x > width) { say(why, whyn, "run crosses the row end"); return 0; }
        }
    }
    if (pos != size) { say(why, whyn, "data size disagrees with the rows"); return 0; }
    return 1;
}

int cec_wad_palette_at(const uint8_t *wad, size_t n, uint32_t off, uint16_t lut[256])
{
    if (off > n || n - off < 512) return 0;
    for (int i = 0; i < 256; i++) lut[i] = (uint16_t)(wad[off + 2 * i] | wad[off + 2 * i + 1] << 8);
    return 1;
}

/* Palette records (G.18.5, Strongly supported by all five item WADs used): u32 record count at offset 400, then
 * `count` records of {256 x RGB565, 13-byte name field (8.3 name + NUL, 0xCD padding)} from offset 404 - the name
 * FOLLOWS its data - then u32 image count and the image entries. Unnamed records (empty name field) are shared
 * palettes. The 5.3 reading "palette right after its name" took the next record and is wrong (G.13.4 corrected). */
#define WAD_PAL_COUNT_OFF 400u
#define WAD_PAL_FIRST 404u
#define WAD_PAL_REC (512u + 13u)
#define WAD_PAL_MAX 16u
int cec_wad_palette(const uint8_t *wad, size_t n, const char *name, uint16_t lut[256], char *why, unsigned whyn)
{
    size_t len = strlen(name);
    if (!len || len > 12) { say(why, whyn, "palette name invalid"); return 0; }
    if (n < WAD_PAL_FIRST + 4) { say(why, whyn, "no palette table"); return 0; }
    uint32_t cnt = u32le(wad + WAD_PAL_COUNT_OFF);
    if (cnt < 1 || cnt > WAD_PAL_MAX || n - WAD_PAL_FIRST - 4 < (size_t)cnt * WAD_PAL_REC) {
        say(why, whyn, "palette table malformed");
        return 0;
    }
    uint32_t images = u32le(wad + WAD_PAL_FIRST + cnt * WAD_PAL_REC);
    if (images < 1 || images > 64) { say(why, whyn, "palette table not followed by the image count"); return 0; }
    int found = -1;
    for (uint32_t k = 0; k < cnt; k++) {
        const uint8_t *nm = wad + WAD_PAL_FIRST + k * WAD_PAL_REC + 512;
        if (memcmp(nm, name, len) || nm[len] != 0) continue;
        if (found >= 0) { say(why, whyn, "palette name found more than once"); return 0; }
        found = (int)k;
    }
    if (found < 0) { say(why, whyn, "palette not found"); return 0; }
    return cec_wad_palette_at(wad, n, WAD_PAL_FIRST + (uint32_t)found * WAD_PAL_REC, lut);
}

int cec_rle_decode(const uint8_t *d, uint32_t size, int w, int h, uint8_t *idx, uint8_t *alpha)
{
    uint32_t pos = 0;
    if (w <= 0 || h <= 0 || w > CEC_ART_MAX_DIM || h > CEC_ART_MAX_DIM) return 0;
    for (int y = 0; y < h; y++) {
        int x = 0;
        while (x < w) {
            if (pos >= size) return 0;
            uint8_t c = d[pos];
            int k, a;
            const uint8_t *lit = NULL;
            if (c == 0xFF) {
                if (pos + 1 >= size) return 0;
                k = d[pos + 1];
                a = CEC_A_CLEAR;
                pos += 2;
            } else if (c == 0xFE) {
                if (pos + 1 >= size) return 0;
                k = d[pos + 1];
                a = CEC_A_HALF;
                lit = d + pos + 2;
                pos += 2 + (uint32_t)k;
            } else {
                k = c;
                a = CEC_A_OPAQUE;
                lit = d + pos + 1;
                pos += 1 + (uint32_t)k;
            }
            if (pos > size || x + k > w) return 0;
            for (int i = 0; i < k; i++) {
                idx[y * w + x + i] = lit ? lit[i] : 0;
                alpha[y * w + x + i] = (uint8_t)a;
            }
            x += k;
        }
    }
    return pos == size;
}

/* ------------------------------------------------------------------------------------------- composition */
static void rgb_of(uint16_t v, int *r, int *g, int *b)
{
    *r = (v >> 11) * 255 / 31;
    *g = ((v >> 5) & 63) * 255 / 63;
    *b = (v & 31) * 255 / 31;
}

static int add_colour(cec_art_cursor *c, uint16_t v)
{
    for (int i = 0; i < c->colours; i++)
        if (c->lut[i] == v) return i;
    if (c->colours >= 256) return -1;
    c->lut[c->colours] = v;
    return c->colours++;
}

uint32_t cec_rle_encode(const uint8_t *idx, const uint8_t *alpha, int w, int h, uint8_t *out, uint32_t cap,
                        uint32_t *rows)
{
    uint32_t n = 0;
    for (int y = 0; y < h; y++) {
        rows[y] = n;
        int x = 0;
        while (x < w) {
            int a = alpha[y * w + x], k = 1;
            int maxk = a == CEC_A_CLEAR ? 255 : a == CEC_A_HALF ? 255 : 0xFD;
            while (x + k < w && alpha[y * w + x + k] == a && k < maxk) k++;
            uint32_t need = (uint32_t)(a == CEC_A_CLEAR ? 2 : a == CEC_A_HALF ? 2 + k : 1 + k);
            if (cap - n < need) return 0;
            if (a == CEC_A_CLEAR) {
                out[n++] = 0xFF;
                out[n++] = (uint8_t)k;
            } else {
                if (a == CEC_A_HALF) out[n++] = 0xFE;
                out[n++] = (uint8_t)k;
                for (int i = 0; i < k; i++) out[n++] = idx[y * w + x + i];
            }
            x += k;
        }
    }
    return n;
}

/* 1 if no visible pixel of the icon placed at (ox, oy) lies on a cell closer to the arrow than the gap */
static int clear_at(const uint8_t *icon_a, int icon_w, int icon_h, const uint8_t *near_arrow, int W, int oy, int ox)
{
    for (int j = 0; j < icon_h; j++)
        for (int i = 0; i < icon_w; i++)
            if (icon_a[j * icon_w + i] != CEC_A_CLEAR && near_arrow[(oy + j) * W + ox + i]) return 0;
    return 1;
}

int cec_art_compose(const cec_art_src arrows[4], const uint16_t arrow_lut[256], int ax, int ay,
                    const cec_art_src *item, const uint16_t item_lut[256], const cec_art_layout *L,
                    cec_art_cursor *out, char *why, unsigned whyn)
{
    enum { MW = CEC_ART_BOX_MAX_W, MH = CEC_ART_BOX_MAX_H };
    static uint8_t cidx[MW * MH], calpha[MW * MH], arrow_on[MW * MH], near_arrow[MW * MH];
    static uint16_t rgb[MW * MH], icon_rgb[MW * MH];
    static uint8_t icon_a[MW * MH];
    memset(out, 0, sizeof *out);
    if (!L || L->box_w < 1 || L->box_w > MW || L->box_h < 1 || L->box_h > MH || L->icon_h < 1 || L->icon_h > L->box_h ||
        L->gap < 0 || L->gap > 8) {
        say(why, whyn, "invalid cursor layout");
        return 0;
    }
    const int W = L->box_w, H = L->box_h, icon_h = L->icon_h;
    memset(calpha, 0, sizeof calpha);
    memset(cidx, 0, sizeof cidx);
    memset(arrow_on, 0, sizeof arrow_on);
    out->w = W;
    out->h = H;
    /* ---- arrow: common mask of the four cursors, 8-connected component of the tip */
    for (int k = 0; k < 4; k++)
        if (!arrows[k].idx || arrows[k].w <= 0 || arrows[k].h <= 0) { say(why, whyn, "arrow cursor missing"); return 0; }
    const cec_art_src *a0 = &arrows[0];
    static uint8_t mask[CEC_ART_MAX_DIM * CEC_ART_MAX_DIM], seen[CEC_ART_MAX_DIM * CEC_ART_MAX_DIM];
    static int stack[CEC_ART_MAX_DIM * CEC_ART_MAX_DIM];
    int mw = a0->w, mh = a0->h;
    if (mw > CEC_ART_MAX_DIM || mh > CEC_ART_MAX_DIM) { say(why, whyn, "arrow cursor too large"); return 0; }
    for (int y = 0; y < mh; y++)
        for (int x = 0; x < mw; x++) {
            int on = 1;
            for (int k = 0; k < 4 && on; k++)
                on = x < arrows[k].w && y < arrows[k].h && arrows[k].alpha[y * arrows[k].w + x] != CEC_A_CLEAR;
            mask[y * mw + x] = (uint8_t)on;
        }
    if (!mask[0]) { say(why, whyn, "arrow tip not at 0,0"); return 0; }
    memset(seen, 0, (size_t)(mw * mh));
    static uint16_t arrow_rgb[MW * MH];
    static uint8_t arrow_a[MW * MH];
    int sp = 0, count = 0;
    stack[sp++] = 0;
    seen[0] = 1;
    while (sp) {
        int p = stack[--sp], x = p % mw, y = p / mw;
        int tx = ax + x, ty = ay + y;
        if (tx < 0 || ty < 0 || tx >= W || ty >= H) { say(why, whyn, "arrow does not fit the cursor box"); return 0; }
        arrow_on[ty * W + tx] = 1;
        arrow_rgb[ty * W + tx] = arrow_lut[a0->idx[p]];
        arrow_a[ty * W + tx] = a0->alpha[p];
        count++;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++) {
                int nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= mw || ny >= mh) continue;
                int q = ny * mw + nx;
                if (seen[q] || !mask[q]) continue;
                seen[q] = 1;
                stack[sp++] = q;
            }
    }
    out->arrow_px = count;
    if (count < 50) { say(why, whyn, "arrow too small"); return 0; }
    /* cells closer to the arrow than the gap (8-neighbour distance <= gap) */
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int n = 0;
            for (int dy = -L->gap; dy <= L->gap && !n; dy++)
                for (int dx = -L->gap; dx <= L->gap && !n; dx++) {
                    int qx = x + dx, qy = y + dy;
                    n = qx >= 0 && qy >= 0 && qx < W && qy < H && arrow_on[qy * W + qx];
                }
            near_arrow[y * W + x] = (uint8_t)n;
        }
    /* ---- item art: box filter to icon_w x icon_h, then snap to the colours the art itself uses */
    if (!item || item->w <= 0 || item->h <= 0) { say(why, whyn, "item art missing"); return 0; }
    int icon_w = (item->w * icon_h * 2 + item->h) / (2 * item->h);
    if (icon_w < 1) icon_w = 1;
    if (icon_w > W) { say(why, whyn, "item art too wide"); return 0; }
    memset(icon_a, 0, sizeof icon_a);
    uint8_t used[256] = {0};
    for (int i = 0; i < item->w * item->h; i++)
        if (item->alpha[i] != CEC_A_CLEAR) used[item->idx[i]] = 1;
    int visible = 0;
    for (int j = 0; j < icon_h; j++) {
        for (int i = 0; i < icon_w; i++) {
            /* source area [x0,x1) x [y0,y1) in units of 1/(icon_w) and 1/(icon_h) source pixels (exact integers) */
            long x0 = (long)i * item->w, x1 = (long)(i + 1) * item->w; /* scaled by icon_w */
            long y0 = (long)j * item->h, y1 = (long)(j + 1) * item->h; /* scaled by icon_h */
            double tot = 0, cov = 0, half = 0, r = 0, g = 0, b = 0;
            for (int sy = (int)(y0 / icon_h); sy < item->h && (long)sy * icon_h < y1; sy++) {
                long oy0 = (long)sy * icon_h > y0 ? (long)sy * icon_h : y0;
                long oy1 = (long)(sy + 1) * icon_h < y1 ? (long)(sy + 1) * icon_h : y1;
                if (oy1 <= oy0) continue;
                for (int sx = (int)(x0 / icon_w); sx < item->w && (long)sx * icon_w < x1; sx++) {
                    long ox0 = (long)sx * icon_w > x0 ? (long)sx * icon_w : x0;
                    long ox1 = (long)(sx + 1) * icon_w < x1 ? (long)(sx + 1) * icon_w : x1;
                    if (ox1 <= ox0) continue;
                    double wgt = (double)(ox1 - ox0) * (double)(oy1 - oy0);
                    tot += wgt;
                    int s = sy * item->w + sx;
                    if (item->alpha[s] == CEC_A_CLEAR) continue;
                    int pr, pg, pb;
                    rgb_of(item_lut[item->idx[s]], &pr, &pg, &pb);
                    cov += wgt;
                    if (item->alpha[s] == CEC_A_HALF) half += wgt;
                    r += pr * wgt;
                    g += pg * wgt;
                    b += pb * wgt;
                }
            }
            if (tot <= 0 || cov < 0.4 * tot) continue;
            r /= cov;
            g /= cov;
            b /= cov;
            int best = -1;
            double bd = 0;
            for (int k = 0; k < 256; k++) {
                if (!used[k]) continue;
                int pr, pg, pb;
                rgb_of(item_lut[k], &pr, &pg, &pb);
                double d = (pr - r) * (pr - r) + (pg - g) * (pg - g) + (pb - b) * (pb - b);
                if (best < 0 || d < bd) { best = k; bd = d; }
            }
            if (best < 0) continue;
            icon_rgb[j * icon_w + i] = item_lut[best];
            icon_a[j * icon_w + i] = half * 2 > cov ? CEC_A_HALF : CEC_A_OPAQUE;
            visible++;
        }
    }
    /* isolated single pixels (remnants of thin detail such as the decoy's sound arcs) are dropped: at this size they
     * read as noise and would decide the spacing to the arrow instead of the item itself */
    out->specks = 0;
    for (int j = 0; j < icon_h; j++)
        for (int i = 0; i < icon_w; i++) {
            if (icon_a[j * icon_w + i] == CEC_A_CLEAR) continue;
            int n = 0;
            for (int dy = -1; dy <= 1 && !n; dy++)
                for (int dx = -1; dx <= 1 && !n; dx++) {
                    int qx = i + dx, qy = j + dy;
                    n = (dx || dy) && qx >= 0 && qy >= 0 && qx < icon_w && qy < icon_h &&
                        icon_a[qy * icon_w + qx] != CEC_A_CLEAR;
                }
            if (!n) { icon_a[j * icon_w + i] = CEC_A_CLEAR; visible--; out->specks++; }
        }
    if (!visible) { say(why, whyn, "item art empty after scaling"); return 0; }
    /* ---- placement: bottom-aligned, slid in from the right edge until the gap to the arrow is reached */
    int oy = H - icon_h, ox = W - icon_w;
    if (!clear_at(icon_a, icon_w, icon_h, near_arrow, W, oy, ox)) { say(why, whyn, "item art does not fit beside the arrow with the gap"); return 0; }
    while (ox > 0 && clear_at(icon_a, icon_w, icon_h, near_arrow, W, oy, ox - 1)) ox--;
    /* the gap as placed: 8-neighbour distance from the nearest arrow pixel, minus one */
    int dmin = 1 << 20;
    for (int j = 0; j < icon_h; j++)
        for (int i = 0; i < icon_w; i++) {
            if (icon_a[j * icon_w + i] == CEC_A_CLEAR) continue;
            int px = ox + i, py = oy + j;
            for (int y = 0; y < H; y++)
                for (int x = 0; x < W; x++) {
                    if (!arrow_on[y * W + x]) continue;
                    int dx = abs(x - px), dy = abs(y - py), d = dx > dy ? dx : dy;
                    if (d < dmin) dmin = d;
                }
        }
    out->gap = dmin - 1;
    for (int j = 0; j < icon_h; j++)
        for (int i = 0; i < icon_w; i++) {
            if (icon_a[j * icon_w + i] == CEC_A_CLEAR) continue;
            int p = (oy + j) * W + ox + i;
            rgb[p] = icon_rgb[j * icon_w + i];
            calpha[p] = icon_a[j * icon_w + i];
        }
    for (int p = 0; p < W * H; p++)
        if (arrow_on[p]) {
            rgb[p] = arrow_rgb[p];
            calpha[p] = arrow_a[p];
        }
    out->icon_x = ox;
    out->icon_y = oy;
    out->icon_w = icon_w;
    out->icon_h = icon_h;
    /* ---- palette of the composite and the game-format encoding */
    for (int p = 0; p < W * H; p++) {
        if (calpha[p] == CEC_A_CLEAR) continue;
        int k = add_colour(out, rgb[p]);
        if (k < 0) { say(why, whyn, "more than 256 colours"); return 0; }
        cidx[p] = (uint8_t)k;
    }
    out->rle_size = cec_rle_encode(cidx, calpha, W, H, out->rle, sizeof out->rle, out->rows);
    if (!out->rle_size) { say(why, whyn, "encoding does not fit"); return 0; }
    for (int p = 0; p < W * H; p++) {
        out->rgb[p] = calpha[p] ? rgb[p] : 0;
        out->alpha[p] = calpha[p];
    }
    out->ok = 1;
    return 1;
}

/* ------------------------------------------------------------------------------------------- items */
static const cec_art_item k_items[] = {
    {0x25, "DATOS/RECURSOS/BMPS/SYSTEM/OPCIONES/SENUELO.WAD", "SENUEL.RLE", "P_SENUEL.PAL", 0, 0, 0}, /* decoy (Stage 5.3) */
    {0x21, "DATOS/RECURSOS/BMPS/SYSTEM/OPCIONES/CAMUFLAR.WAD", "PALA.RLE", "P_PALA.PAL", 0, 0, 0},   /* shovel (Stage 5.5) */
    /* Stage 6.1: the Sapper's ground-deployed equipment (item table 0x771868: image and palette names per item) */
    {0x05, "DATOS/RECURSOS/BMPS/SYSTEM/OPCIONES/CEPO.WAD", "CEPO.RLE", "P_CEPO.PAL", 0, 0, 0},             /* trap */
    {0x49, "DATOS/RECURSOS/BMPS/SYSTEM/OPCIONES/CARTUCHO.WAD", "CARTUCH.RLE", "P-CARTUC.PAL", 33, 31, 0},    /* time bomb: the timer end (columns 33-63) at 16 rows, D131 (the item table says P_CARTUC.PAL; the WAD holds P-CARTUC.PAL) */
    {0x04, "DATOS/RECURSOS/BMPS/SYSTEM/OPCIONES/CARTUCH2.WAD", "CARTUCH2.RLE", "P_CARTU2.PAL", 0, 0, 0},   /* remote bomb (the item table says P-CARTU2.PAL; the WAD holds P_CARTU2.PAL) */
    {0x03, "DATOS/RECURSOS/BMPS/SYSTEM/OPCIONES/BALSA.WAD", "BOTE.RLE", "P_BOTE.PAL", 0, 0, 0},            /* Stage 6.4: the Marine's Zodiac (item table 0x771DB8) */
};

const cec_art_item *cec_art_item_for(int item)
{
    for (unsigned i = 0; i < sizeof k_items / sizeof k_items[0]; i++)
        if (k_items[i].item == item) return &k_items[i];
    return NULL;
}

/* ------------------------------------------------------------------------------------------- loading */
#define WAD_MAX (256u * 1024u)

static uint8_t *load_wad(cec_art_read_fn rd, void *ctx, uint32_t fsize, const char *path, uint32_t *n, char *why,
                         unsigned whyn)
{
    uint32_t off = 0, size = 0;
    if (!cec_dir_find(rd, ctx, fsize, path, &off, &size)) {
        snprintf(why, whyn, "%s not found in WARGAME.DIR", path);
        return NULL;
    }
    if (!size || size > WAD_MAX) { say(why, whyn, "archive member size out of range"); return NULL; }
    uint8_t *b = (uint8_t *)malloc(size);
    if (!b) { say(why, whyn, "out of memory"); return NULL; }
    if (!rd(ctx, off, b, size)) {
        free(b);
        say(why, whyn, "archive read failed");
        return NULL;
    }
    *n = size;
    return b;
}

typedef struct { uint8_t idx[CEC_ART_MAX_DIM * CEC_ART_MAX_DIM], alpha[CEC_ART_MAX_DIM * CEC_ART_MAX_DIM]; } pix_buf;

static int decode_img(const uint8_t *wad, uint32_t n, const char *name, pix_buf *pb, cec_art_src *src, char *why,
                      unsigned whyn)
{
    cec_wad_img im;
    char w2[96] = "";
    if (!cec_wad_image(wad, n, name, &im, w2, sizeof w2) || !cec_rle_decode(im.rle, im.rle_size, im.w, im.h, pb->idx, pb->alpha)) {
        snprintf(why, whyn, "%s: %s", name, w2[0] ? w2 : "RLE data malformed");
        return 0;
    }
    src->idx = pb->idx;
    src->alpha = pb->alpha;
    src->w = im.w;
    src->h = im.h;
    return 1;
}

int cec_art_load(cec_art_read_fn rd, void *ctx, uint32_t fsize, int item, cec_art_cursor *out,
                 uint16_t cursor_lut[256], char *why, unsigned whyn)
{
    static const cec_art_layout game = CEC_ART_LAYOUT_GAME;
    return cec_art_load_layout(rd, ctx, fsize, item, &game, out, cursor_lut, why, whyn);
}

int cec_art_load_layout(cec_art_read_fn rd, void *ctx, uint32_t fsize, int item, const cec_art_layout *layout,
                        cec_art_cursor *out, uint16_t cursor_lut[256], char *why, unsigned whyn)
{
    static pix_buf bufs[5];
    const cec_art_item *it = cec_art_item_for(item);
    memset(out, 0, sizeof *out);
    if (!it) { say(why, whyn, "no artwork defined for this item"); return 0; }
    int ok = 0;
    uint8_t *cw = NULL, *iw = NULL;
    uint32_t cn = 0, in = 0;
    cw = load_wad(rd, ctx, fsize, CEC_ART_CURSORS_WAD, &cn, why, whyn);
    if (!cw) goto done;
    iw = load_wad(rd, ctx, fsize, it->wad, &in, why, whyn);
    if (!iw) goto done;
    {
        static const char *arrow_names[4] = {"C_TIERRA.RLE", "C_INTROG.RLE", "C_AGUA.RLE", "C_AIRE.RLE"};
        cec_art_src arrows[4], art;
        uint16_t item_lut[256];
        for (int k = 0; k < 4; k++)
            if (!decode_img(cw, cn, arrow_names[k], &bufs[k], &arrows[k], why, whyn)) goto done;
        if (!cec_wad_palette_at(cw, cn, CEC_ART_CURSORS_LUT_OFF, cursor_lut)) { say(why, whyn, "cursor palette missing"); goto done; }
        if (!decode_img(iw, in, it->image, &bufs[4], &art, why, whyn)) goto done;
        int full_w = art.w, full_h = art.h;
        if (it->crop_w) { /* a part of the original art (D131): columns crop_x .. crop_x + crop_w - 1, all rows */
            static pix_buf cropped;
            if (it->crop_x < 0 || it->crop_x + it->crop_w > art.w) { say(why, whyn, "crop outside the art"); goto done; }
            for (int y = 0; y < art.h; y++) {
                memcpy(cropped.idx + y * it->crop_w, art.idx + y * art.w + it->crop_x, (size_t)it->crop_w);
                memcpy(cropped.alpha + y * it->crop_w, art.alpha + y * art.w + it->crop_x, (size_t)it->crop_w);
            }
            art.idx = cropped.idx;
            art.alpha = cropped.alpha;
            art.w = it->crop_w;
        }
        cec_art_layout lay = *layout;
        if (it->icon_h && it->icon_h < lay.icon_h) lay.icon_h = it->icon_h; /* a wide item drawn smaller (D131) */
        layout = &lay;
        char w2[96] = "";
        if (!cec_wad_palette(iw, in, it->palette, item_lut, w2, sizeof w2)) {
            snprintf(why, whyn, "%s: %s", it->palette, w2);
            goto done;
        }
        /* the game's Move arrow (C_FLECHA) has its tip at 1,1: the composite's arrow is placed there */
        if (!cec_art_compose(arrows, cursor_lut, 1, 1, &art, item_lut, layout, out, why, whyn)) goto done;
        snprintf(why, whyn, "%s %s (%dx%d%s) + the arrow: art %dx%d at %d,%d (gap %d px to the arrow, %d isolated "
                 "pixels dropped), %d colours, %lu bytes of RLE", strrchr(it->wad, '/') + 1, it->image, full_w, full_h, it->crop_w ? ", cropped" : "",
                 out->icon_w, out->icon_h, out->icon_x, out->icon_y, out->gap, out->specks, out->colours,
                 (unsigned long)out->rle_size);
        ok = 1;
    }
done:
    free(cw);
    free(iw);
    if (!ok) out->ok = 0;
    return ok;
}

#ifdef _WIN32
static int file_read(void *ctx, uint32_t off, void *buf, uint32_t n)
{
    HANDLE f = (HANDLE)ctx;
    LARGE_INTEGER li;
    li.QuadPart = off;
    DWORD got = 0;
    return SetFilePointerEx(f, li, NULL, FILE_BEGIN) && ReadFile(f, buf, n, &got, NULL) && got == n;
}

int cec_art_load_install(const char *dir_path, int item, cec_art_cursor *out, uint16_t cursor_lut[256], char *why,
                         unsigned whyn)
{
    char path[MAX_PATH];
    memset(out, 0, sizeof *out);
    if (dir_path) {
        snprintf(path, sizeof path, "%s", dir_path);
    } else {
        DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
        char *s = n && n < sizeof path ? strrchr(path, '\\') : NULL;
        if (!s || (size_t)(s - path) + 13 >= sizeof path) { say(why, whyn, "install folder unknown"); return 0; }
        strcpy(s + 1, "WARGAME.DIR");
    }
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { say(why, whyn, "WARGAME.DIR cannot be opened"); return 0; }
    LARGE_INTEGER fs;
    int ok = 0;
    if (!GetFileSizeEx(f, &fs) || fs.QuadPart <= 0 || fs.QuadPart > 0x7FFFFFFF) say(why, whyn, "WARGAME.DIR size unusable");
    else ok = cec_art_load(file_read, f, (uint32_t)fs.QuadPart, item, out, cursor_lut, why, whyn);
    CloseHandle(f);
    return ok;
}
#endif
