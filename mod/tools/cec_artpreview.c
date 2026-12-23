/* Native developer tool: builds the contextual cursor for an item from the player's own WARGAME.DIR with the very
 * code the DLL uses (cec_art.c) and writes previews as binary PPM files (native size and enlarged, on two
 * backgrounds). The output contains the game's artwork: write it to a private scratch folder, never to the
 * repository, and do not distribute it.
 * Usage: cec_artpreview <WARGAME.DIR> <item type, e.g. 0x25> <output prefix> [scale [icon_h [gap [box_w box_h]]]]
 * (without the layout arguments: the DLL's layout, CEC_ART_LAYOUT_GAME; a larger box is a mock-up only) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/cec_art.h"

static int rd(void *ctx, uint32_t off, void *buf, uint32_t n)
{
    FILE *f = (FILE *)ctx;
    return fseek(f, (long)off, SEEK_SET) == 0 && fread(buf, 1, n, f) == n;
}

static void put(FILE *o, uint16_t v)
{
    fputc((v >> 11) * 255 / 31, o);
    fputc(((v >> 5) & 63) * 255 / 63, o);
    fputc((v & 31) * 255 / 31, o);
}

/* the game's translucent pixels: (dst & 0xF7DE) / 2 + (src & 0xF7DE) / 2 (blitter 0x647C10) */
static uint16_t blend(uint16_t d, uint16_t s) { return (uint16_t)(((d & 0xF7DE) >> 1) + ((s & 0xF7DE) >> 1)); }

static int write_ppm(const char *path, const cec_art_cursor *c, int scale, uint16_t bg)
{
    FILE *o = fopen(path, "wb");
    if (!o) return 0;
    fprintf(o, "P6\n%d %d\n255\n", c->w * scale, c->h * scale);
    for (int y = 0; y < c->h * scale; y++)
        for (int x = 0; x < c->w * scale; x++) {
            int p = (y / scale) * c->w + x / scale;
            put(o, c->alpha[p] == CEC_A_CLEAR ? bg : c->alpha[p] == CEC_A_HALF ? blend(bg, c->rgb[p]) : c->rgb[p]);
        }
    fclose(o);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s <WARGAME.DIR> <item> <output prefix> [scale [icon_h [gap [box_w box_h]]]]\n", argv[0]);
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    static cec_art_cursor c;
    uint16_t lut[256];
    char why[256];
    cec_art_layout lay = CEC_ART_LAYOUT_GAME;
    if (argc > 5) lay.icon_h = atoi(argv[5]);
    if (argc > 6) lay.gap = atoi(argv[6]);
    if (argc > 8) { lay.box_w = atoi(argv[7]); lay.box_h = atoi(argv[8]); }
    int ok = cec_art_load_layout(rd, f, (uint32_t)size, (int)strtol(argv[2], NULL, 0), &lay, &c, lut, why, sizeof why);
    fclose(f);
    printf("%s: %s\n", ok ? "ok" : "FAILED", why);
    if (!ok) return 1;
    int scale = argc > 4 ? atoi(argv[4]) : 8;
    const struct { const char *name; uint16_t bg; } bgs[] = {{"grass", 0x4C46}, {"sand", 0xC5EC}};
    char out[512];
    for (int b = 0; b < 2; b++) {
        snprintf(out, sizeof out, "%s_%s_1x.ppm", argv[3], bgs[b].name);
        write_ppm(out, &c, 1, bgs[b].bg);
        snprintf(out, sizeof out, "%s_%s_%dx.ppm", argv[3], bgs[b].name, scale);
        write_ppm(out, &c, scale, bgs[b].bg);
    }
    /* raw composite for the in-game presentation test: "w h\n" then RGBA (alpha 0 clear, 128 translucent, 255 opaque) */
    snprintf(out, sizeof out, "%s.rgba", argv[3]);
    FILE *o = fopen(out, "wb");
    if (o) {
        fprintf(o, "%d %d\n", c.w, c.h);
        for (int p = 0; p < c.w * c.h; p++) {
            put(o, c.rgb[p]);
            fputc(c.alpha[p] == CEC_A_CLEAR ? 0 : c.alpha[p] == CEC_A_HALF ? 128 : 255, o);
        }
        fclose(o);
    }
    printf("icon box %d %d %d %d\n", c.icon_x, c.icon_y, c.icon_w, c.icon_h);
    int half = 0, opaque = 0;
    for (int p = 0; p < c.w * c.h; p++) half += c.alpha[p] == CEC_A_HALF, opaque += c.alpha[p] == CEC_A_OPAQUE;
    printf("cursor %dx%d: arrow %d px, art %dx%d at %d,%d, gap %d, %d opaque + %d translucent px, %d colours, RLE %lu bytes\n",
           c.w, c.h, c.arrow_px, c.icon_w, c.icon_h, c.icon_x, c.icon_y, c.gap, opaque, half, c.colours,
           (unsigned long)c.rle_size);
    return 0;
}
