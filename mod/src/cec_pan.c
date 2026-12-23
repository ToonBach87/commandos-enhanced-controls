/* Stage 7: mouse camera panning, pure logic (see cec_pan.h). */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "cec_pan.h"

void cec_pan_cfg_default(cec_pan_cfg *c)
{
    c->sens = 1.0f;
    c->inv_x = c->inv_y = 0;
}

int cec_pan_parse_sens(const char *s, cec_pan_cfg *c)
{
    if (!s || !*s) return 0;
    char *e = NULL;
    double v = strtod(s, &e);
    if (!e || *e || !(v >= 0.05 && v <= 20.0)) return 0;
    c->sens = (float)v;
    return 1;
}

static int ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

int cec_pan_parse_invert(const char *s, cec_pan_cfg *c)
{
    if (!s) return 0;
    if (ieq(s, "0") || ieq(s, "no") || ieq(s, "off")) { c->inv_x = c->inv_y = 0; return 1; }
    if (ieq(s, "1") || ieq(s, "xy") || ieq(s, "both") || ieq(s, "on")) { c->inv_x = c->inv_y = 1; return 1; }
    if (ieq(s, "x")) { c->inv_x = 1; c->inv_y = 0; return 1; }
    if (ieq(s, "y")) { c->inv_x = 0; c->inv_y = 1; return 1; }
    return 0;
}

void cec_pan_delta(const cec_pan_cfg *c, long dx, long dy, float zoom, float *mx, float *my)
{
    if (!(zoom >= 0.1f)) zoom = zoom > 0 ? 0.1f : 1.0f; /* also NaN and 0: 1.0 */
    if (zoom > 10.0f) zoom = 10.0f;
    float k = c->sens / zoom;
    *mx = (float)dx * k * (c->inv_x ? -1.0f : 1.0f);
    *my = (float)dy * k * (c->inv_y ? -1.0f : 1.0f);
}

int cec_pan_anchor(int x, int y, int w, int h, int *ax, int *ay)
{
    int lo = CEC_PAN_EDGE_MARGIN, hx = w - 3 - CEC_PAN_EDGE_MARGIN, hy = h - 3 - CEC_PAN_EDGE_MARGIN;
    int nx = x < lo ? lo : x > hx ? hx : x, ny = y < lo ? lo : y > hy ? hy : y;
    *ax = nx;
    *ay = ny;
    return nx != x || ny != y;
}

int cec_pan_decide(const cec_pan_press *p)
{
    if (!p->play) return CEC_PAN_NOT_PLAY;
    if (!p->foreground) return CEC_PAN_BACKGROUND;
    if (p->button_held) return CEC_PAN_BUTTON;
    if (p->other_modifier) return CEC_PAN_MODIFIER;
    if (p->cy < CEC_PAN_TOP || p->cx < 0 || p->cy < 0 || p->cx >= p->w || p->cy >= p->h) return CEC_PAN_INTERFACE;
    /* the game updates its world mouse only for pointer positions over the world view (cec_over_world, F.10) */
    if (p->world_known && abs(p->world_x - p->cx) <= 2 && abs(p->world_y - p->cy) <= 2) return CEC_PAN_ENGAGE;
    /* Stage 8.2: a moving pointer - the world mouse holds the position the game applied last (one frame behind) */
    if (p->world_known && p->applied_known && p->moved_ms <= CEC_PAN_MOTION_MS && p->applied_y >= CEC_PAN_TOP && p->applied_x >= 0 && p->applied_x < p->w &&
        p->applied_y < p->h && abs(p->world_x - p->applied_x) <= 2 && abs(p->world_y - p->applied_y) <= 2)
        return CEC_PAN_ENGAGE;
    return p->waited_ms < CEC_PAN_WAIT_MS ? CEC_PAN_WAIT : CEC_PAN_NOT_APPLIED;
}

const char *cec_pan_why(int d)
{
    switch (d) {
    case CEC_PAN_ENGAGE: return "engaged";
    case CEC_PAN_WAIT: return "waiting for the game to apply the pointer";
    case CEC_PAN_NOT_PLAY: return "not single-player gameplay (menu, pause, loading, network game)";
    case CEC_PAN_BACKGROUND: return "game window not in the foreground";
    case CEC_PAN_BUTTON: return "a mouse button is held";
    case CEC_PAN_MODIFIER: return "another modifier is held (Alt/Shift: the game's own camera/eye modes; Ctrl: the game's own Ctrl+click)";
    case CEC_PAN_INTERFACE: return "the pointer is over the portraits or the interface (the key stays the game's own, e.g. Ctrl+click grouping)";
    case CEC_PAN_NOT_APPLIED: return "the pointer is not over the world view (the game did not apply it there)";
    case CEC_PAN_NO_VIEW: return "the world view is not the game's current view";
    }
    return "?";
}
