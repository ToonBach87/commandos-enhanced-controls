/* Stage 4.3: guarded production calls of OnCommand and Deselect (see cec_internal.c). Game thread only. */
#ifndef CEC_INTERNAL_H
#define CEC_INTERNAL_H
#include <windows.h>
#include "cec_game.h"
#include "cec_logic.h"

#define CEC_VA_ONCOMMAND 0x005EB370u      /* FUN_005eb370 (analyst: InterfaceCtl::OnCommand) */
#define CEC_VA_DESELECT 0x005DFDE0u       /* FUN_005dfde0 (analyst: Deselect) */
#define CEC_VA_DESELECT_THUNK 0x00405DF3u /* jmp 0x5DFDE0 */

void cec_int_set_thread(DWORD tid);
int cec_int_available(void);              /* code verified once per session (logged) */
void cec_int_view(const cec_snapshot *s, cec_view *v);
/* all guards; automatic = 1 adds: game input queue empty, no key/button message waiting, no button held;
 * automatic = 2 (Stage 4.4): the same, except that the game's input queue may hold pointer moves (the caller has
 * established that nothing else is pending) */
int cec_int_guard(const cec_snapshot *s, HWND h, int automatic, char *why, unsigned n);
int cec_int_select(const cec_snapshot *s, int type, char *why, unsigned n);
int cec_int_deselect(const cec_snapshot *s, char *why, unsigned n);

/* Stage 4.5 K1 (experiment, CEC_IDLE_DISARM=1, D64): the knife order and the panel's own right-click handler */
#define CEC_VA_PANEL_RCLICK 0x005DFF80u   /* FUN_005dff80, ClassSubInterfaceAliado slot 24 (analyst: CancelOrDeselect):
                                             state 4 -> order CanInterrupt (+0x28) then Cancel (+0x34) (G.11.2) */
#define CEC_VT_AU_ACUCHILLAR 0x006DC40Cu  /* ClassAUAcuchillar::vftable (RTTI) */
#define CEC_VA_KNIFE_CANCEL 0x0041F080u   /* knife Cancel (vtable +0x34 via thunk 0x40B172): phase 0, sheathe */
typedef struct {
    uint32_t addr;                         /* the order object (unit +0x33C), 0 if not a verified knife order */
    int phase, arrived, hit;               /* +0x160, +0x168, +0x16C */
    uint32_t path, target;                 /* +0x40, +0x174 */
} cec_knife_order;
int cec_int_k1_available(void);           /* K1 code verified once per session (logged); K1 off if not */
/* reads the unit's active order if it is a knife order the panel's handler would cancel (same object via the panel
 * +0xF80 path and unit +0x33C, knife vtable); returns 1 and fills o, else 0 */
int cec_int_knife_order(const cec_snapshot *s, cec_knife_order *o);
/* K1 call: state 4, knife armed, verified knife order; the caller has decided it is idle (cec_k1_decide) */
int cec_int_disarm_knife(const cec_snapshot *s, char *why, unsigned n);

/* Stage 5.6 (read-only) */
#define CEC_VT_AU_COGER 0x006DCB9Cu       /* ClassAUCoger::vftable (RTTI): the Hand (item 0xF, action 0x2D) */
#define CEC_VT_AU_GARFIO 0x006DD0ACu      /* ClassAUGarfio::vftable (RTTI): carrying a body (action 0x37, G.16.2) */
#define CEC_OFF_UNIT_CAPS 0x304           /* unit capability bits; 0x20 = can carry bodies (FUN_004245a0) */
#define CEC_OFF_UNIT_CONTAINER 0x130      /* id a carried body stores at its +0x134 (FUN_00559d60) */
/* Whether the knapsack menu button for an item is enabled: InterfaceCtl(engine+0x1428)+0x320, buttons +0x7C, count
 * +0x11C; per button id +0x2C (low word = item), enabled +0x3C (G.15.3). 1 enabled, 0 disabled, -1 not found. */
int cec_int_item_enabled(int item);
/* Stage 5.7: all knapsack buttons of the current panel: item id (+0x2C low word) and enabled (+0x3C); returns the count */
int cec_int_buttons(uint32_t *ids, uint32_t *enabled, int max);
/* The unit's active order is the carry order (ClassAUGarfio): *phase (+0x160: 2 picking up, 3 carrying) and *body
 * (+0x170). 1 if so. */
int cec_int_carry_order(uint32_t unit, int *phase, uint32_t *body);
/* Stage 5.6 (D116): the carrying guard for any unit: his order is ClassAUGarfio and not finished (cec_carry_active).
 * Read-only; also fills cec_view.carrying in cec_int_view, so every wheel plan and context decision sees it. */
int cec_int_carrying(uint32_t unit);
/* Stage 6.4 Group Combat Mode (G.22): the game's own group pistol command and its member/reset functions */
#define CEC_VA_GROUP_CMD 0x005E2790u      /* ClassSubInterfaceMultiple slot +0x10 (analyst: GroupCommand) */
#define CEC_VA_MEMBER_CMD 0x005E6D40u     /* thiscall(ctl, member panel, 5, item, 0), ret 0x10 (OnCommand's inner call) */
#define CEC_VA_GROUP_RESET 0x005E1B30u    /* ClassSubInterfaceMultiple slot +0x28: +0xDCC = 0 (group mode off) */
#define CEC_OFF_GROUP_LIST 0xD7C          /* {member panel, flags} entries */
#define CEC_OFF_GROUP_MODE 0xDCC          /* 2 = group pistol mode */
int cec_int_group_available(void);
int cec_int_group_members(uint32_t group, uint32_t *out, int max); /* selected members; -1 unreadable */
int cec_int_group_mode(uint32_t group);
int cec_int_group_guard(const cec_snapshot *s, HWND h, char *why, unsigned n);
void cec_int_group_pistol(const cec_snapshot *s);                   /* OnCommand(5, pistol) on the group panel */
void cec_int_member_select(const cec_snapshot *s, uint32_t member, int item);
void cec_int_member_deselect(uint32_t member);
void cec_int_group_reset(uint32_t group);
int cec_int_firearm(uint32_t unit, int item, int *ammo);           /* owned and loaded (read-only) */

/* Stage 7 camera panning (G.23): the game's own camera setter. The world view (ClassVisorComandos, a ClassVisorMundo)
 * is ClassVentanaEngine(*(engine+0x142C)+0x14)+0x99C; its camera is at view+0x80: +0x20/+0x24 float map position (top
 * left, map pixels), +0x4/+0x8 the same as integers, +0xC/+0x10 viewport (610x435), +0x14 projection (+0x2C scale).
 * FUN_0061d4d0 (analyst: VisorMundo::SetCameraPos) thiscall(view, float pos[2]), ret 4: sets the position, clamps it to
 * the map (FUN_0061bd30), refreshes the world pick (FUN_0061cd80(0x2a)) when the view is the current one and sets the
 * view's "modified" flag (+0x100, saved as MODIFICADO). The game calls it itself (savegame load 0x603360, mission start
 * 0x604F00, ClassVentanaEngine 0x600850). No inertia: the arrow keys instead add velocity (0x61CAF0 -> 0x61C240). */
#define CEC_VA_CAMERA_SET 0x0061D4D0u
#define CEC_VT_VENTANA_ENGINE 0x006FB01Cu /* ClassVentanaEngine::vftable (RTTI) */
#define CEC_VT_VISOR_COMANDOS 0x006F3AE4u /* ClassVisorComandos::vftable (RTTI) */
#define CEC_VT_VISOR_MUNDO 0x006FBE5Cu    /* ClassVisorMundo::vftable (RTTI) */
typedef struct {
    uint32_t view;
    float x, y;       /* camera map position (top left) */
    float zoom;       /* projection scale */
    int vw, vh;       /* viewport */
    int cur;          /* the view is the render manager's current view (*(0x7B7304)+0x14) */
} cec_camera;
int cec_int_camera_available(void);       /* code verified once per session (logged) */
int cec_int_camera_read(cec_camera *c);   /* read-only; 0 if the view or its camera cannot be read */
/* guarded call (game thread, single-player gameplay, foreground); returns 1 if called */
int cec_int_camera_set(const cec_snapshot *s, HWND h, const cec_camera *c, float x, float y, char *why, unsigned n);

#endif
