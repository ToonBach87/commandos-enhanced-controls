/* Stage 4.3: intended-next-action model (option E, D48). Pure logic, no Windows dependencies; unit-tested natively.
 *
 * The game's own panel selection IS the intended next action (docs/stage4_2_architecture.md §9). This module only
 * decides which of the two approved original functions to call (if any):
 *   SELECT(type)  FUN_005eb370 OnCommand(5, type, 0): 2->3, 3->3 (other item), 4->5, 5->5 (other item); never cancels;
 *   DESELECT      FUN_005dfde0 Deselect: 3->2 and 5->4 only; never cancels.
 * It never asks for anything that could execute, cancel, redirect or interrupt an order. Names are analyst-assigned.
 *
 * Move ("no item": the original movement / interaction mode) can only be reached by DESELECT from state 3, or from
 * state 5 when the armed slot is the built-in Goto slot. While a weapon is ARMED (state 4) the game has no way to
 * select Move without cancelling the armed action (Goto lives in an embedded panel slot that the selection functions
 * cannot reach; FUN_005de440 arms it only after Cancel): reported as CEC_WHY_MOVE_OVER_ARMED, nothing is done. */
#ifndef CEC_CONTEXT_H
#define CEC_CONTEXT_H
#include <stdint.h>
#include "cec_logic.h"

#define CEC_ACCION_GOTO 0x23 /* slot +0x48 of the built-in movement slot (panel +0xDC4) */

enum cec_op { CEC_OP_NONE = 0, CEC_OP_SELECT, CEC_OP_DESELECT };
enum cec_why {
    CEC_WHY_OK = 0,
    CEC_WHY_ALREADY,          /* the game already shows the wanted action */
    CEC_WHY_UNAVAILABLE,      /* item missing or not DISPONIBLE */
    CEC_WHY_MOVE_OVER_ARMED,  /* Move wanted while a weapon is armed: not reachable without a cancel */
    CEC_WHY_GUARD,            /* panel/commando/state/unit flags/highlighted item do not allow a call */
    CEC_WHY_NOT_OURS,         /* the current selection belongs to the player: never changed automatically */
    CEC_WHY_PLAYER_LOCK,      /* the player made or cleared a selection: automatic selection suspended */
    CEC_WHY_WHEEL,            /* the player chose with the wheel for this target */
    CEC_WHY_NO_CONTEXT,       /* interface / not gameplay: never automatic */
    CEC_WHY_NO_DEFAULT,       /* this target class has no contextual default (original behaviour) */
    CEC_WHY_TRIED,            /* an automatic call for this target was refused by the game: not repeated */
    CEC_WHY_ARMED_CHOICE,     /* the player has another weapon armed (an explicit, still active choice): kept */
    CEC_WHY_ARMED_BUSY,       /* 5.6: a weapon is armed and its order is not positively finished: the Hand is not offered */
    CEC_WHY_CARRYING,         /* 5.6: he carries a body: no automatic selection (a new order would make him drop it) */
};
typedef struct { int op, type, why; } cec_step;
const char *cec_op_name(int op);
const char *cec_why_name(int why);

#define CEC_WANT_MOVE 0

/* Guards shared by every internal call (besides the DLL-side checks: exe hash, code bytes, thread, focus, input
 * queue, multiplayer). Returns CEC_WHY_OK or CEC_WHY_GUARD. */
int cec_view_guard(const cec_view *v);

/* What to call to make `want` (an item type of the commando's list, or CEC_WANT_MOVE) the intended next action. */
cec_step cec_plan_to(const cec_view *v, int want);

/* Production guard on the engine mode: single-player gameplay only (engine+0x108 == 0, no network session at
 * engine+0xF4; mode 0xE = network game: FUN_00593ce0 then pumps the session's own input queue and FUN_005e6d40
 * serialises commands; mode 0x11 is not understood). flag110 == 1 blocks input (FUN_00594590). */
int cec_mode_allows_internal(int mode, uint32_t net_session, int flag110);

/* ------------------------------------------------------------------ automatic contextual selection
 * Contexts (Green Beret, Stage 4.3):
 *   ENEMY_ALIVE  default Knife (if available); the wheel offers Knife/Pistol
 *   GROUND       default Move
 *   INTERFACE / NOT_GAMEPLAY   nothing automatic, nothing undone
 *   every other class          original behaviour: only a selection the DLL itself made is undone
 * Ownership of the current selection decides what may be changed automatically:
 *   AUTO   made by the DLL for the current or an earlier target: may be changed/undone;
 *   WHEEL  chosen with the wheel for the CURRENT target: kept until the player moves the pointer to another target. Made on a target that has an
 *          automatic default (a living enemy) it adjusted that default and then becomes AUTO; made anywhere else
 *          (ground, a commando, objects, ...) it is an explicit choice and becomes PLAYER (4.3.4, runtime);
 *   PLAYER made by the player (keys, knapsack): kept, and nothing automatic happens until it is consumed by a
 *          click (armed) or cleared;
 *   NONE   no selection, or unknown origin (treated like PLAYER if a selection exists).
 * A selection cleared by the player's right-click suspends automatic selection until the player moves the pointer
 * away and the target changes (a soldier walking under a still pointer does not end it; 4.3.4 runtime). */
/* Stage 4.4: target-specific wheel memory. A wheel choice made on a living enemy (an adjustment of that enemy's
 * automatic default, e.g. Pistol instead of Knife) is remembered for THAT enemy only and restored automatically when
 * the player points at him again; every other enemy keeps the default. An entry identifies the enemy by the element
 * address AND the game's element id AND kind (an address alone could be reused by a new object); it is applied only
 * when the live (game-pick) target under the pointer matches all three, so stored addresses are never dereferenced
 * by this module. Entries are forgotten when the wheel returns to the default, when the player's right-click clears
 * the selection on that enemy, when the caller reports the enemy dead or gone (cec_ctx_forget), and all at once on
 * a panel change (load, restart, other commando) or when the caller ends gameplay (cec_ctx_forget_all). At most
 * CEC_CTX_MEMORY entries; the least recently used one is replaced. */
#define CEC_CTX_MEMORY 8
typedef struct {
    uint32_t elem, id;   /* element address and the game's element id (+0x4) */
    int kind;            /* cec_elem kind */
    int item;            /* remembered item type */
    unsigned stamp;      /* last use (LRU) */
} cec_ctx_mem;

#define CEC_RCLICK_ON_TARGET 2
enum cec_owner { CEC_OWN_NONE = 0, CEC_OWN_AUTO, CEC_OWN_WHEEL, CEC_OWN_PLAYER };
enum cec_lock { CEC_LOCK_NONE = 0, CEC_LOCK_UNTIL_CONSUMED, CEC_LOCK_TARGET };

typedef struct {
    uint32_t subif;           /* panel object this tracking belongs to (load/restart/other commando reset it) */
    int have_panel;
    int state, sel, armed;    /* panel as last seen (after our own calls) */
    int have_key, key_cls;    /* hovered target identity */
    uint32_t key_elem, key_id;
    int key_kind;
    int owner, lock, tried;
    int wheel_on_default;     /* the WHEEL choice was made on a target with an automatic default */
    int moved_since_mark;     /* the player moved the pointer since the last right-click lock or wheel choice: only
                                 then can a target change end that lock or the wheel's scope (a soldier walking
                                 under or away from a still pointer never does; 4.3.4 runtime) */
    int memory_on;            /* configuration (kept by cec_ctx_reset): target-specific wheel memory enabled */
    cec_ctx_mem mem[CEC_CTX_MEMORY];
    unsigned mem_clock;
    int mem_restored;         /* the current selection was restored from the memory for the current target */
} cec_ctx;

void cec_ctx_reset(cec_ctx *c);
/* Observe the panel (before deciding). rclick_seen: the player pressed a right button recently (the caller keeps it
 * set until an observation reports a change: the game applies the click a pass or more after the button-down);
 * bit CEC_RCLICK_ON_TARGET: the click was made on the current target (only then does it clear that target's
 * remembered wheel choice, 4.4).
 * Attributes every change the DLL did not make to the player. Returns 1 if the panel changed (or is new). */
int cec_ctx_observe(cec_ctx *c, const cec_view *v, uint32_t subif, int rclick_seen);
/* The player moved the pointer away from where the last right-click or wheel step was made (the caller decides; a few
 * pixels of jitter do not count). Allows a right-click lock or a wheel choice to end at the next target change. */
void cec_ctx_pointer_moved(cec_ctx *c);
/* New hovered target identity (class + element address, element id and kind; 0 for ground). */
void cec_ctx_target(cec_ctx *c, int cls, uint32_t elem, uint32_t id, int kind);
/* Target-specific wheel memory (see above). remembered: the item remembered for the current target, 0 if none. */
int cec_ctx_remembered(const cec_ctx *c);
int cec_ctx_memory_count(const cec_ctx *c);
const cec_ctx_mem *cec_ctx_memory_at(const cec_ctx *c, int i); /* NULL for an empty slot */
void cec_ctx_forget(cec_ctx *c, uint32_t elem, uint32_t id);
void cec_ctx_remember(cec_ctx *c, uint32_t elem, uint32_t id, int kind, int item); /* tests only */
void cec_ctx_forget_all(cec_ctx *c);
/* Decide the automatic step for the current target. */
cec_step cec_ctx_decide(const cec_ctx *c, const cec_view *v);
/* After the DLL's own call (automatic or wheel): record the resulting panel and the new owner. ok = the game did
 * what was asked (otherwise the automatic attempt is not repeated for this target). */
void cec_ctx_after_call(cec_ctx *c, const cec_view *after, int ok, int by_wheel);
const char *cec_owner_name(int o);
/* Stage 6.4 Combat Modifier (D144): on release, the weapon the modifier selected (still selected: mine != 0) is
 * handed to the automatic context (owner AUTO, no lock, nothing tried), so the next decision restores the contextual
 * default where the game allows it. Anything the player did meanwhile (a click that armed it, a right-click) keeps
 * its ordinary ownership (mine == 0). */
void cec_ctx_combat_release(cec_ctx *c, int mine);
/* ------------------------------------------------------------------ Stage 4.5 K1 (experiment, off by default, D64)
 * Automatic clearing of a COMPLETED armed knife order when the context calls for Move. Pure decision; the caller
 * reads the order (ClassAUAcuchillar, vtable 0x6DC40C) and, on a DISARM verdict, calls the panel's own handler
 * FUN_005dff80 in state 4 (CanInterrupt + Cancel, G.11.2). Completion is taken only from the order's own state
 * (G.10.2, F.14): phase 1 = the attack ended (stab completed, or target lost/dead) with the target cleared; phase 2
 * with the arrived flag set and no path = arrived at the ground point. Never from a lack of movement.
 * Origin of the armed knife: AUTO = armed by a click made while the knife was the context's automatic selection;
 * EXPLICIT = keys, knapsack, wheel, or unknown. An explicit choice counts as consumed only by a completed stab. */
enum cec_k1_why {
    CEC_K1_OFF = 0, CEC_K1_NOT_ARMED_KNIFE, CEC_K1_SELECTED_OVER, CEC_K1_NOT_KNIFE_ORDER, CEC_K1_APPROACHING,
    CEC_K1_ATTACKING, CEC_K1_WALKING, CEC_K1_NOT_ARRIVED, CEC_K1_CANCELLED, CEC_K1_UNKNOWN_PHASE, CEC_K1_NOT_TERRAIN,
    CEC_K1_PLAYER_LOCK, CEC_K1_EXPLICIT, CEC_K1_UNSTABLE,
    CEC_K1_DISARM_ARRIVED, CEC_K1_DISARM_ATTACK_DONE, CEC_K1_DISARM_TARGET_LOST, /* the only verdicts that act */
};
#define CEC_K1_DISARMS(w) ((w) >= CEC_K1_DISARM_ARRIVED)
enum cec_k1_origin { CEC_K1_ORIGIN_UNKNOWN = 0, CEC_K1_ORIGIN_AUTO, CEC_K1_ORIGIN_EXPLICIT };
typedef struct {
    int enabled;
    int state, armed_type;     /* panel */
    int knife_order;           /* the unit's active order is the armed knife's ClassAUAcuchillar (and the panel's) */
    int phase, arrived;        /* order +0x160, +0x168 */
    uint32_t path, target;     /* order +0x40 (movement path handle), +0x174 */
    int saw_stab;              /* phase 5 was observed for this order since it started */
    int origin;                /* cec_k1_origin */
    int over_terrain;          /* the target under the applied pointer is open ground (gameplay, not the interface) */
    int player_lock;           /* the context reports a player lock (a key/knapsack choice or a right-click lock) */
    int stable;                /* the same idle state was seen in an earlier game frame too */
} cec_k1_in;
int cec_k1_decide(const cec_k1_in *k);
const char *cec_k1_why_name(int w);
#endif
