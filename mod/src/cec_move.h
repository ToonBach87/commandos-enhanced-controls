/* Stage 5.1 movement observation (read-only) and the Stage 5.2 experimental decoy activation (one guarded call of
 * the game's own OnCommand(5, 0x25), the knapsack button / hot key Q path). Game thread only. comandos.exe SHA-256
 * 349fab97...0dd7 only. Names are analyst-assigned; static basis G.13, runtime F.17. */
#ifndef CEC_MOVE_H
#define CEC_MOVE_H
#include <stdint.h>
#include "cec_game.h"
#include "cec_seq.h"

#define CEC_VT_AU_GOTO 0x006DD1B4u        /* ClassAUGoto::vftable (RTTI) */
#define CEC_VT_AU_SEGNUELO 0x006DD82Cu    /* ClassAUManejaSegnuelo::vftable (RTTI): the decoy action */
#define CEC_OFF_ENGINE_STEP 0x60          /* logic steps: +1 per FUN_0059BAD0 call that runs the world (G.13.1) */
#define CEC_OFF_ENGINE_CURSOR 0xBC        /* the game's cursor element; +8/+0xC = world point under the cursor */
#define CEC_ITEM_DECOY 0x25               /* knapsack slot type of the decoy (ACCION 0x33) */
#define CEC_ITEM_DECOY_OFF 0x26           /* decoy on/off slots: DISPONIBLE 1 once a decoy is out */
#define CEC_ITEM_DECOY_ON 0x27
/* Stage 5.5: the shovel ("Camuflarse", hot key F; G.15) */
#define CEC_VT_AU_CAMUFLARSE 0x006DC90Cu  /* ClassAUCamuflarse::vftable (RTTI): the shovel action */
#define CEC_ITEM_SHOVEL 0x21              /* knapsack slot type of the shovel (ACCION 0x35, BEMPIEZAACTIVA 1) */
#define CEC_OFF_UNIT_SECTOR 0xE4          /* unit -> terrain sector it stands on (+0 type: 2 = SNOW; FUN_00612B50) */
#define CEC_OFF_UNIT_SEEN 0x230           /* unit: latched FL_VISTOAUX (0x228 & 0x2000; in an enemy's view) */
#define CEC_OFF_UNIT_BURIED 0x21C         /* unit: 1 while dug in (set by the shovel step's phase 4, cleared by cancel) */
#define CEC_SECTOR_SNOW 2

/* code checks (once per session, logged): the Goto slots the observer relies on; the decoy action's slots */
int cec_move_observer_verified(void);
int cec_move_decoy_verified(void);

/* logic step and play mode only (3 reads); returns 0 if there is no engine */
int cec_move_step(uint32_t *step, int *play);
/* one observation of the selected commando's order; the input counters are filled by the caller */
void cec_move_observe(cec_mv_obs *o);
/* the game's applied pointer position equals the client point (x, y) and the world point under its cursor;
 * returns 1 and fills wx/wy if so */
int cec_move_click_point(int x, int y, float *wx, float *wy);

/* decoy slot rules for the sequencer (Green Beret panel): decoy slot present and DISPONIBLE, its ACCION 0x33,
 * BEMPIEZAACTIVA 1, empty PARAM (not the on/off branch, G.13.3), no decoy out (on/off slots not DISPONIBLE: with a
 * decoy lying within reach the same call would pick it up instead of dropping). 1 = ok, else why */
int cec_move_decoy_check(const cec_snapshot *s, char *why, unsigned n);
/* one call of OnCommand(5, 0x25, 0) (the caller has passed cec_int_guard(automatic) and cec_move_decoy_check);
 * returns 1 if the game started the drop (the unit's order is the decoy action in its drop phase 4) */
int cec_move_decoy_perform(const cec_snapshot *s, uint32_t *decoy_action, char *why, unsigned n);
/* result after the call: 1 placed (decoy slot no longer DISPONIBLE and an on/off slot DISPONIBLE; element position
 * of the placed decoy if found), 0 still dropping, -1 the decoy action ended without placing */
int cec_move_decoy_result(uint32_t subif, uint32_t unit, uint32_t decoy_action, float *ex, float *ey, char *why,
                          unsigned n);

/* ------------------------------------------------------------------------------------- Stage 5.5: the shovel (G.15)
 * Original rules (activate 0x4231D0, Confirmed by disassembly): the shovel acts in place; it starts only if the
 * unit's own terrain sector (unit+0xE4) has type 2 (SNOW) and the unit is not in an enemy's view (unit+0x230 == 0);
 * otherwise the game refuses (voice 3) and the order finishes at once. Step 0x4234C0: phase 1 -> 7 (dig animation,
 * aborted if the unit is seen) -> 4 -> 5 = dug in (unit+0x21C = 1, unit leaves two element lists). Phase 5 lasts
 * until the order is cancelled (the player's right-click: CanInterrupt 0x423090 + Cancel 0x423010). */
int cec_move_shovel_verified(void);
/* shovel slot rules: slot 0x21 present and DISPONIBLE, ACCION 0x35, BEMPIEZAACTIVA 1, empty PARAM. 1 = ok */
int cec_move_shovel_check(const cec_snapshot *s, char *why, unsigned n);
/* the unit's own terrain: sector type (or -1 if none) and the seen latch */
void cec_move_unit_terrain(uint32_t unit, int *sector_type, int *seen);
/* the unit's order is the shovel action: returns its phase (>= 0) and the dug-in flag, -1 if the order is not the
 * shovel action */
int cec_move_shovel_phase(uint32_t unit, int *buried);
/* one call of OnCommand(5, 0x21, 0) (the caller has passed cec_int_guard(automatic), cec_move_shovel_check and the
 * terrain revalidation); returns 1 if the game started digging (the unit's order is the shovel action, phase 1) */
int cec_move_shovel_perform(const cec_snapshot *s, uint32_t *shovel_action, char *why, unsigned n);
/* result after the call: 1 dug in (phase 5 and unit+0x21C = 1), 0 still digging, -1 refused, interrupted or
 * aborted (the shovel order ended or changed) */
int cec_move_shovel_result(uint32_t unit, uint32_t shovel_action, char *why, unsigned n);

/* ------------------------------------------------------------------- Stage 6.1: ground-deployed equipment (G.18)
 * The Sapper's trap and bombs act in place like the decoy: with the knapsack PARAM "SUELTA" the game's own action
 * drops the item beside the commando (the decoy's 16-direction placement FUN_00559ED0, radius sum + 1), turns, plays
 * PONEBOMBA and releases it. Trap ClassAUManejaCepo (Activate 0x42FF50: "SUELTA" -> phase +0x28 = 2; step 0x430830:
 * 2 place (FUN_004303B0) -> 5 turn -> 6 animation -> finished); bombs ClassAUManejaBomba (Activate 0x42FED0:
 * "SUELTA" -> FUN_0042F030 places a held bomb (FUN_0042E820) -> phase +0x38 = 4; step 0x42EBE0: 4 turn -> 5
 * animation -> finished; "ACTIVA" = remote detonation: never called by the DLL). Without "SUELTA" the bomb action
 * picks a bomb up: the slot PARAM is checked before every call. */
#define CEC_VT_AU_CEPO 0x006DD78Cu        /* ClassAUManejaCepo::vftable (RTTI): the trap action */
#define CEC_VT_AU_BOMBA 0x006DD6B4u       /* ClassAUManejaBomba::vftable (RTTI): time bomb and remote bomb */
#define CEC_ITEM_TRAP 0x05                /* CEPO, hot key J (ACCION 0x34, BEMPIEZAACTIVA 1, PARAM SUELTA) */
#define CEC_ITEM_TIMEBOMB 0x49            /* BOMBATIEMPO, hot key B (ACCION 0x31, PARAM SUELTA) */
#define CEC_ITEM_REMOTEBOMB 0x04          /* CARTUCHO, hot key B; its detonator ACTIVADOR 0x0D (A) stays original */
#define CEC_ITEM_ZODIAC 0x03            /* BALSA (IT_BALSA), hot key T: the Marine's Zodiac (Stage 6.4, G.21) */
#define CEC_VT_AU_MANEJAITEM 0x006DD5F4u  /* ClassAUManejaItem::vftable (RTTI): the Zodiac action (deploy / fold) */
typedef struct {
    int item;
    const char *token;           /* the commando whose knapsack holds it */
    const char *name, *Name;
    int accion;
    uint32_t vt;                 /* the action's vtable */
    unsigned ph_off;             /* the action's phase field */
    int start_ph;                /* phase right after the call: the drop has started */
    int place_lo, place_hi;      /* phases after the item was put down (turn, animation) */
    const char *param;           /* the slot's PARAM (+0x50): "SUELTA" (drop) or the Zodiac's "IT_BALSA" */
    int zodiac;                  /* 6.4: the Zodiac: placed when the held boat leaves his container (boat +0x134 = 0) */
} cec_deploy_def;
/* the definition of a ground-deployed item, NULL if the item is not one */
const cec_deploy_def *cec_deploy_def_for(int item);
/* code checks of the item's action (once per session, logged); 1 = verified */
int cec_deploy_verified(int item);
/* slot rules: the commando of the item, slot present and DISPONIBLE, ACCION, BEMPIEZAACTIVA 1, PARAM "SUELTA", button
 * enabled. 1 = ok, else why */
int cec_deploy_check(const cec_snapshot *s, int item, char *why, unsigned n);
/* one call of OnCommand(5, item, 0) (the caller has passed cec_int_guard(automatic) and cec_deploy_check); returns 1 if
 * the game started the drop (the unit's order is the item's action in its start phase) */
int cec_deploy_perform(const cec_snapshot *s, int item, uint32_t *action, char *why, unsigned n);
/* result, once per logic step after the call: 1 placed (the put-down phases were seen and the action finished), 0
 * still running, -1 the action ended without putting the item down. *seen keeps the put-down observation. */
int cec_deploy_result(uint32_t unit, int item, uint32_t action, int *seen, char *why, unsigned n);

/* ------------------------------------------------------------------- Stage 6.4: contextual Zodiac (G.21, D148)
 * Read-only terrain sector lookup FUN_00612B50 (thiscall on the map *(*(0x7B72F0)+0x150), float x, float y; returns
 * the sector record or 0; no stores outside its stack frame, callees 0x6115F0, 0x610870, _ftol2 likewise; code bytes
 * checked). The Zodiac deploys beside the Marine (FUN_00559ED0): 32 directions at his radius + the boat's radius + 1,
 * each needing a sector of type 1 or 3 without flag 4 at that point and a floor height within 20 of his. The DLL
 * offers it where at least one direction passes from the clicked point; height spread over the boat's radius, the
 * clear line and the boat-shape and object collisions are not replicated: the game may still refuse (voice 3). */
int cec_sector_lookup_verified(void);
/* the boat in the Marine's knapsack (+0x238 == 2, +0x134 == unit+0x130), 0 if none */
uint32_t cec_zodiac_held(uint32_t unit);
/* 1 if the Marine standing at (px, py) could deploy: at_unit = use his own height (+0x10, revalidation at arrival),
 * else the floor height of the point's own sector. why: counts and the reason */
int cec_zodiac_here(uint32_t unit, uint32_t boat, float px, float py, int at_unit, char *why, unsigned n);
#endif
