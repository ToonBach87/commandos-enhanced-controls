/* Stage 7: mouse camera panning, pure logic (no Windows or game access; unit-tested by test_native).
 * The game-facing part (raw input, the held pointer, the game's own camera setter 0x61D4D0) is in cec_main.c and
 * cec_internal.c. Names are analyst-assigned. */
#ifndef CEC_PAN_H
#define CEC_PAN_H

typedef struct {
    float sens;       /* camera pixels per mouse count (default 1.0) */
    int inv_x, inv_y; /* 1 = that axis inverted (default: the camera moves the way the mouse moves) */
} cec_pan_cfg;

void cec_pan_cfg_default(cec_pan_cfg *c);
/* CEC_PAN_SENS: a number 0.05..20 (1 ok, 0 not understood: unchanged) */
int cec_pan_parse_sens(const char *s, cec_pan_cfg *c);
/* CEC_PAN_INVERT: 0 | 1 / xy / both | x | y (1 ok, 0 not understood: unchanged) */
int cec_pan_parse_invert(const char *s, cec_pan_cfg *c);

/* Mouse counts (relative, as accumulated since the last step) -> camera displacement in map pixels. zoom is the
 * game's projection scale (1.0 normally; screen pixels per map pixel), clamped to 0.1..10. */
void cec_pan_delta(const cec_pan_cfg *c, long dx, long dy, float zoom, float *mx, float *my);

/* The held pointer stays out of the game's edge-scroll band (x or y <= 0, x >= w-2, y >= h-2: FUN_00602980) with a
 * margin: returns 1 if (x, y) had to be moved inward, the anchor in *ax, *ay. */
#define CEC_PAN_EDGE_MARGIN 6
int cec_pan_anchor(int x, int y, int w, int h, int *ax, int *ay);

/* The decision at the key press (pointer position at the press; the hold keeps it): panning only with the game window
 * in front in single-player gameplay, no mouse button held, no other modifier (Alt: the game's camera mode, Shift: its
 * eye mode), and the pointer over the world view (the game's own world mouse has applied it there). Over the portraits
 * or the interface, the key stays the game's own Ctrl for the whole hold (Ctrl+click grouping).
 * Stage 8.2: while the mouse moves, the live pointer is always ahead of the position the game has applied (one frame
 * or more), so the world mouse never equals it; the world mouse is therefore also compared with the applied position
 * (which must itself be over the world view by geometry). Panning then starts at once during continuous motion. */
enum {
    CEC_PAN_ENGAGE = 0,
    CEC_PAN_WAIT,        /* over the world view by geometry, but the game has not applied the pointer yet */
    CEC_PAN_NOT_PLAY,
    CEC_PAN_BACKGROUND,
    CEC_PAN_BUTTON,
    CEC_PAN_MODIFIER,
    CEC_PAN_INTERFACE,   /* portraits (top bar) or outside the world view */
    CEC_PAN_NOT_APPLIED, /* the game did not apply the pointer over the world view in time */
    CEC_PAN_NO_VIEW,     /* (set by the caller) the world view is not the game's current view */
};
typedef struct {
    int play, foreground, button_held, other_modifier;
    int cx, cy;            /* pointer, client coordinates */
    int w, h;              /* game screen (640x480) */
    int world_known;       /* the game's world mouse has a client position */
    int world_x, world_y;  /* its client position (world mouse +0x124 + 2) */
    int applied_known;     /* Stage 8.2: the pointer position the game has applied (the DLL's last position handed to */
    int applied_x, applied_y; /* the game when its input queue was last seen empty), client coordinates */
    unsigned moved_ms;     /* Stage 8.2: since the last pointer move handed to the game (the applied position is used
                              only while the pointer is moving: never a stale one, e.g. after the focus came back) */
    unsigned waited_ms;    /* since the press */
} cec_pan_press;
#define CEC_PAN_TOP 45        /* the portrait bar: client y < 45 (cec_over_world) */
#define CEC_PAN_WAIT_MS 250
#define CEC_PAN_MOTION_MS 200 /* Stage 8.2: a pointer move within this time = the pointer is moving */
int cec_pan_decide(const cec_pan_press *p);
const char *cec_pan_why(int d);

#endif
