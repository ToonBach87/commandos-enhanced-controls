/* Stage 4.1: read-only target detection diagnostics (CEC_TARGET_DIAG=1). Nothing here changes game state,
 * input, cursors or selection. Addresses/offsets: research/reverse_engineering/F_runtime_validation.md F.10.
 * Names are analyst-assigned unless they are RTTI class names or the game's own strings. */
#ifndef CEC_TARGET_H
#define CEC_TARGET_H
#include <stdint.h>
#include "cec_logic.h"

/* static addresses (exe SHA-256 349fab97...0dd7, no relocations) */
#define CEC_VA_MOUSE_OBJ 0x007B7328u    /* 'this' of FUN_00645d00/FUN_00645e00: the game's world-mouse object */
#define CEC_VA_ELEMS_PTR 0x007B72F0u    /* -> element manager (lists below) */
#define CEC_VA_CURSOR_REC_PTR 0x007B3638u /* -> current cursor record (table 0x7B3640, stride 0xD4) */
#define CEC_VT_BICHO 0x006F0EC4u        /* ClassBicho::vftable (element kind 1) */
#define CEC_VT_BICHO_ALIADO 0x006F18ECu /* ClassBichoAliado::vftable (element kind 2) */

/* world-mouse object offsets (updated by FUN_00645e00/FUN_0061c610 on world mouse events and scrolling) */
#define CEC_MO_VIEWPORT 0x11C   /* int x, y: position in the world viewport (client y - 45) */
#define CEC_MO_CLIENT 0x124     /* int x, y: client position as the game sees it (window client - 2) */
#define CEC_MO_PICK_FILT 0x12C  /* index of the filtered pick (ClassEngineJuego slot +0x24, cursor mask), -1 none */
#define CEC_MO_PICK_UNF 0x130   /* index of the unfiltered pick (ClassEngineJuego slot +0x28), -1 none */
#define CEC_MO_WORLD 0x14C      /* float x, y, z: world point under the mouse */
#define CEC_MO_PICK_TIP 0x134   /* index of the pick over the "4 TIP" (tooltip) list +0x258 (FUN_00618f60), -1 none */
#define CEC_MO_MAP 0x164        /* int x, y: map-pixel point (viewport + camera) */
#define CEC_MO_SECTOR 0x16C     /* -> terrain sector under the point (FUN_00612b50): +0 type, +0x50 flags */
/* element manager lists: {count, array} */
#define CEC_EM_ALL_COUNT 0x1DC  /* all elements; pick indices refer to this array */
#define CEC_EM_ALL 0x1E0
#define CEC_EM_PICK_COUNT 0x23C /* elements the world picks consider (FUN_00598430 / FUN_005985f0) */
#define CEC_EM_PICK 0x240       /* the game calls this list "4 SELECCIONABLES" (debug dumper FUN_00645380) */
#define CEC_EM_VIS_COUNT 0x26C  /* "5 VISIBLES": what enemy sentries can see (bodies outside buildings) */
#define CEC_EM_VIS 0x270
/* element offsets */
#define CEC_EL_ID 0x4
#define CEC_EL_X 0x8
#define CEC_EL_Y 0xC            /* world y: the picks prefer the largest (frontmost) */
#define CEC_EL_NAME 0x14
#define CEC_EL_MEMBER 0x38      /* list-membership word: 8 SELECCIONABLES, 0x10 VISIBLES, 2 CHOCABLES, 0x80 TIP */
#define CEC_EL_COMPART 0x138    /* building/vehicle the element is inside (0 = outside; FUN_005375c0) */
#define CEC_EL_CARRIER 0x134    /* container the element is in: a carried body holds its carrier's +0x130 (FUN_00559d60) */
/* Stage 5.6: the engine's body list, scanned by the Hand's body finder FUN_00598360 (G.16.1) */
#define CEC_ENG_BODIES_COUNT 0x14D4
#define CEC_ENG_BODIES 0x14D8
#define CEC_EL_RECT 0xE8        /* int x, y, w, h in map pixels */
#define CEC_EL_FLAGS 0x228
#define CEC_EL_MASK 0x234       /* target-type mask matched against the cursor's mask */
#define CEC_EL_HANDBITS 0x238   /* 5.7: matched against unit +0x308 by the Hand's target test FUN_004245a0 (decoy: 4) */
#define CEC_EL_IMASK 0x23C
#define CEC_EL_HP 0x1F0
#define CEC_EL_HP_MAX 0x1F4
#define CEC_EL_BLOCK 0x240      /* bytes read per element (one VirtualQuery) */
#define CEC_OFF_ENGINE_SELECTED_ID 0x64 /* id (+0x4) of the selected commando */

typedef struct {
    uint32_t addr;
    int kind;            /* 1 ClassBicho, 2 ClassBichoAliado, 0 other */
    uint32_t id, flags, mask, imask, hand_bits;
    float x, y;
    uint32_t member, compart, carrier;
    int32_t hp, hp_max;  /* 6.2: health +0x1F0 / maximum +0x1F4 (first aid target test 0x4216C0, G.19.3) */
    int32_t rect[4];
    char name[20];
} cec_elem;

typedef struct {
    int ok;                       /* world-mouse object and element manager readable */
    int mouse_known, mouse_x, mouse_y; /* last WM_MOUSEMOVE seen by the DLL (client coordinates) */
    int over_world;
    int game_x, game_y, vp_x, vp_y, map_x, map_y, cam_x, cam_y;
    float wx, wy, wz;
    uint32_t cursor_id, cursor_mask;
    char cursor_name[24];
    uint32_t selected_id;
    int all_count, pick_count;
    cec_elem unf, filt;           /* the game's stored picks (element 0 = none) */
    int unf_stale;                /* stored unfiltered element no longer contains the point (units moved) */
    cec_elem live;                /* the unfiltered rule re-evaluated now on the same list (comparison) */
    cec_elem body;                /* frontmost eligible body under the point (cec_body_eligible; never picked by the game) */
    cec_elem body_rejected;       /* a dead element the 4.1 rule would have reported but the 4.2 rule rejects */
    cec_elem tip;                 /* the game's stored pick over the tooltip list (+0x134) */
    cec_elem hand;                /* 5.6: the body the original Hand's finder (FUN_00598360) returns at the point, any
                                     visibility or carrier (the contextual Hand checks those: cec_hand_body_ok) */
    int body_list_count;          /* entries read from the engine's body list */
    int sector_known;
    uint32_t sector_type, sector_flags;
    int walk;                     /* cec_walk_class */
    int cls, cls_live;            /* cec_target_class for the game pick and for the live re-evaluation */
} cec_target;

#ifdef _WIN32
void cec_target_read(cec_target *t, int gameplay, int mouse_known, int mouse_x, int mouse_y);
void cec_elem_str(const cec_elem *e, char *out, unsigned n);
int cec_elem_read(uint32_t addr, cec_elem *e);
/* Stage 4.4 lifetime check for a remembered target: 1 if the address is still in the game's element list (+0x1E0)
 * with the same element id and kind, and *alive tells whether it is not dead (FL_MUERTO). Reads only the list and,
 * if present, that element (never a stored address that the list no longer holds). */
int cec_elem_present(uint32_t addr, uint32_t id, int kind, int *alive);
#endif
#endif
