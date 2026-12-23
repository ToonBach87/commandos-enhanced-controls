/* Pure logic for the wheel action cycle (Stage 3). No Windows dependencies; unit-tested natively.
 *
 * Model (runtime-validated, research/reverse_engineering/F_runtime_validation.md):
 *   - The game's own panel state is authoritative: selected slot (+0xDC0), armed slot (+0xDBC).
 *     The mod keeps NO selection index of its own; the only extra state is the item whose hot key
 *     was posted but not yet observed ("pending"), because the game applies keys one frame later.
 *   - An action is selected by delivering its original hot key, which only has an effect when the item
 *     is neither the selected nor the armed one (FUN_005e16e0 "same item" branch is a no-op for
 *     items with BITDESACTIVA = 0, e.g. knife and pistol).
 */
#ifndef CEC_LOGIC_H
#define CEC_LOGIC_H
#include <stdint.h>

/* ------------------------------------------------------------------ action lists */
typedef struct {
    int type;          /* knapsack item type (slot +0x20), e.g. 0x07 knife */
    char key;          /* original hot key that selects it, e.g. 'X'; 0 = none (the rifle): internal selection only */
    const char *name;  /* for logs */
} cec_action_def;

typedef struct {
    const char *token;            /* commando token at panel +0x8, e.g. "COMANDO" (Green Beret) */
    const cec_action_def *actions;
    int count;
    int enemy_default;            /* Stage 4.3: contextual default over a living hostile soldier (item type, 0 = none) */
    int body_default;             /* Stage 5.6: contextual default over a body he can pick up (the original Hand), 0 = none.
                                     Selected only by the context, never part of the wheel cycle. Stage 5.7: also over a
                                     deployed decoy the original Hand retrieves */
    int verified;                 /* Stage 5.7: 1 = the knapsack and the items were verified at runtime (Mission 1);
                                     0 = from the item table only, used only with cec_lists_allow_unverified(1) */
} cec_action_list;
#define CEC_ITEM_HAND 0x0F        /* Hand (H): knapsack slot action 0x2D AuCoger, ClassAUCoger (G.16) */

/* List for the given commando token, or NULL if the commando is not supported. */
const cec_action_list *cec_list_for_token(const char *token);
/* Stage 5.7: also return lists not yet verified at runtime (CEC_UNVERIFIED_COMMANDOS=1); default off */
void cec_lists_allow_unverified(int on);
/* Stage 5.7: list by index (offline tests, startup log); NULL past the end. Ignores the verified filter */
const cec_action_list *cec_list_at(int i);

/* Stage 6.4 Combat Modifier (D144): the commando's combat weapons, default first (Green Beret pistol, Sniper rifle,
 * Marine pistol, Sapper pistol, Driver SMG, Spy pistol), then his other weapons. NULL/0 for other tokens. */
const int *cec_combat_list(const char *token, int *count);
/* Combat Modifier step: usable[i] marks the list entries the commando can use now; current = the effective item (the
 * selected one, else the armed one; 0 = none). steps == 0: the press (the first usable entry, i.e. the default unless
 * it is unavailable); otherwise the wheel (cycle over the usable entries, from the current one; from an item outside
 * the list the first step enters at either end). Returns the item to select, 0 if nothing is to be done. */
int cec_combat_pick(const int *list, int count, const int *usable, int current, int steps);

/* Index in the list of an item type, -1 if absent. */
int cec_list_index(const cec_action_list *l, int type);

/* Core cycle step. eligible[i] != 0 marks entries that may be selected. current = index of the
 * current action (-1 = none / movement mode). steps > 0 = forward (wheel up), < 0 = backward.
 * From -1 the first forward step lands on the first eligible entry, the first backward step on the
 * last eligible entry. Both directions wrap. Returns the target index, or -1 if nothing is eligible
 * or the result equals current (nothing to do). */
int cec_cycle(int count, const int *eligible, int current, int steps);

/* ------------------------------------------------------------------ wheel planning */
#define CEC_MAX_VIEW_SLOTS 32
typedef struct {
    int gameplay;            /* FUN_00594590 predicate (0 while any menu is open) */
    int ally_panel;          /* current sub-interface is a ClassSubInterfaceAliado */
    const char *token;       /* commando token */
    int state;               /* panel state +0xDB4 (2 idle, 3 selected, 4 armed, 5 selected while armed) */
    uint32_t uflags;         /* unit +0x338 */
    int sel_type;            /* type of the selected slot, 0 = none */
    int armed_type;          /* type of the armed slot, 0 = none (also 0 for the built-in move slot) */
    int armed_accion;        /* armed slot +0x48 (0x23 = built-in Goto slot) */
    int toggle;              /* panel +0xF84 (highlighted item: the selected or armed item), 0 = none */
    int internal;            /* Stage 4.3: the verified internal functions are in use, so the armed item is reachable
                                from state 5 through Deselect (otherwise Stage 3 hot-key rules) */
    int slot_count;
    struct { int type, disponible; } slots[CEC_MAX_VIEW_SLOTS];
    /* Stage 5.6 (filled by the caller after cec_int_view; 0 = not established) */
    int hand_target;         /* the hovered point holds a body the original Hand would pick up, and the body passes the
                                conservative visibility rule (cec_hand_body_ok) */
    int armed_done;          /* the armed knife's order is positively finished (the K1 verdict, any pointer) */
    int carrying;            /* the commando carries a body (cec_carry_active; set by cec_int_view) */
    int single_action;       /* Stage 5.6 (D117): the pointed context has exactly one action (item type, e.g. the Hand
                                over an eligible body): the wheel must not fall back to the commando's weapon list */
} cec_view;

enum cec_decision {
    CEC_SEND = 0,
    CEC_SKIP_NO_PANEL,
    CEC_SKIP_NOT_GAMEPLAY,
    CEC_SKIP_UNSUPPORTED_COMMANDO,
    CEC_SKIP_STATE,
    CEC_SKIP_UNIT_FLAGS,
    CEC_SKIP_NONE_ELIGIBLE,
    CEC_SKIP_NO_CHANGE,
    CEC_SKIP_ARMED_NOT_SELECTABLE, /* only the armed item is left, and the original game cannot re-select it
                                      while another item is selected over it (state 5; F.7) */
    CEC_SKIP_CARRYING,             /* Stage 5.6 (D116): the commando carries a body; any new item and click would
                                      make him drop it (G.16.3), so the wheel selects nothing until he has put it down */
    CEC_SKIP_SINGLE_ACTION,        /* Stage 5.6 (D117): the context has one action (v->single_action); the wheel keeps
                                      the current selection instead of cycling an unrelated list */
};

typedef struct {
    int decision;
    const cec_action_list *list;
    int current;      /* index of the effective current action, -1 = none */
    int target;       /* index to select (valid when decision == CEC_SEND) */
    int op;           /* with v->internal: 1 = OnCommand(target), 2 = Deselect (back to the armed item); see cec_context.h */
    int eligible[16]; /* per list entry (diagnostics) */
} cec_plan;

#define CEC_MAX_LIST 16

/* pending_type: item whose hot key was posted but not yet observed (0 = none). It is treated as the
 * current selection, which keeps rapid wheel input correct before the game has processed it. */
cec_plan cec_plan_wheel(const cec_view *v, int steps, int pending_type);
const char *cec_decision_name(int d);

/* ------------------------------------------------------------------ wheel input -> detent steps
 * One physical wheel detent = one cycle step. The size of a WM_MOUSEWHEEL message is NOT a reliable
 * detent count (Stage 3.1 root cause, docs/stage3_wheel_cycling.md):
 *   - desktop scroll scaling (here KDE ScrollFactor=1.5) turns one detent into 1 or 2 Windows notches
 *     (XWayland emits whole button clicks from the scaled scroll value, alternating 1, 2, 1, 2 ...);
 *   - Wine delivers wheel input that queued up during a game frame as one message (240, 360, 720 ...).
 * Rules:
 *   - a message, or several partial messages adding up to one notch (high-resolution wheels), is
 *     at most ONE step in its direction; any excess in the same message is discarded;
 *   - a whole-notch message in the same direction whose input time is within CEC_DETENT_SAME_MS of
 *     the previous step belongs to the same physical detent and is absorbed;
 *   - a direction reversal drops a stale partial remainder. */
#define CEC_WHEEL_DELTA 120
#define CEC_DETENT_SAME_MS 8
typedef struct {
    int acc;            /* partial delta carried towards the next notch */
    int last_dir;       /* direction of the last step (+1 up, -1 down), 0 = none yet */
    uint32_t last_time; /* input time (GetMessageTime) of the last step */
} cec_wheel_norm;
enum cec_wheel_why { CEC_WN_STEP = 0, CEC_WN_PARTIAL, CEC_WN_SAME_DETENT, CEC_WN_ZERO };
/* returns +1 (up/forward), -1 (down/backward) or 0; *why (optional) says why */
int cec_wheel_step(cec_wheel_norm *w, int delta, uint32_t msg_time, int *why);

/* ------------------------------------------------------------------ synchronisation with the game
 * Runtime- and statically confirmed (F.8): each main-loop iteration (FUN_0059bf40) first dispatches
 * every queued window message (FUN_0062eb10 -> FUN_0062b880); the window procedure appends keys, clicks
 * and mouse moves to the game's input queue (0x7B72DC). Then the frame applies and empties that queue
 * completely. Input handed to the game is therefore applied when the queue is seen EMPTY at the start
 * of a later message (checked before the game's window procedure sees that message, so input of the
 * new pass is not in it yet). The frame counters engine+0x34/+0x60 must NOT be used: they are a 20 Hz
 * clock that can tick while a pass is still being pumped, before its input is applied (runtime: the
 * counter changed between the entries of one key press). */

enum cec_pending_result {
    CEC_PENDING_NONE = 0,       /* nothing in flight */
    CEC_PENDING_IN_FLIGHT,      /* not applied yet: treat it as the current selection */
    CEC_PENDING_CONFIRMED,      /* applied, the game shows it selected (or armed) */
    CEC_PENDING_REJECTED,       /* applied, but the game did not select it */
    CEC_PENDING_PANEL_CHANGED,  /* other commando / menu / mission reloaded */
    CEC_PENDING_TIMEOUT,        /* game loop not advancing for timeout_ms (safety net) */
};
int cec_pending_check(int pending_type, int applied, int panel_same, int sel_type, int armed_type,
                      uint32_t age_ms, uint32_t timeout_ms);
const char *cec_pending_name(int r);

#define CEC_UFLAGS_BLOCKING 0x18u /* 0x8: panel resync pending, 0x10: special unit mode (FUN_005e16e0) */

/* ------------------------------------------------------------------ Stage 4.1: target classification
 * Read-only diagnostics only (CEC_TARGET_DIAG=1). Inputs come from the game's own data (F.10):
 *   element kind  : vtable+8 = 1 for ClassBicho, 2 for ClassBichoAliado (commandos);
 *   flags (+0x228): developer names from the game's own flag dump (FUN at line "FL_MUERTO"):
 *                   0x4 FL_VIS_SOLDADOALEMAN, 0x8 FL_VIS_ALIADO, 0x10 FL_VIS_OBJETO, 0x20 FL_VIS_ALEMANMUERTO,
 *                   0x40 FL_VIS_ALIADOMUERTO, 0x80 FL_VIS_PERRO, 0x100 FL_VIS_SENUELO, 0x200 FL_VIS_CASA,
 *                   0x1000 FL_MUERTO;
 *   id (+0x4) compared with engine+0x64 (id of the selected commando).
 * Walkability is not part of the class; Stage 4.2 adds cec_walk_class (terrain sector) separately. */
#define CEC_FL_VIS_SOLDADOALEMAN 0x4u
#define CEC_FL_VIS_ALIADO 0x8u
#define CEC_FL_VIS_OBJETO 0x10u
#define CEC_FL_VIS_ALEMANMUERTO 0x20u
#define CEC_FL_VIS_ALIADOMUERTO 0x40u
#define CEC_FL_VIS_PERRO 0x80u
#define CEC_FL_VIS_SENUELO 0x100u
#define CEC_FL_VIS_CASA 0x200u
#define CEC_FL_MUERTO 0x1000u

enum cec_target_class {
    CEC_TGT_UNKNOWN = 0,         /* an element the rules do not recognise: reported, never guessed */
    CEC_TGT_NOT_GAMEPLAY,        /* menus, videos, no mission, no commando panel */
    CEC_TGT_INTERFACE,           /* top bar, knapsack, notebook: the game's world mouse did not follow */
    CEC_TGT_GROUND,              /* no element under the point (walkability unknown) */
    CEC_TGT_ENEMY_ALIVE,
    CEC_TGT_ENEMY_DEAD,
    CEC_TGT_SELECTED_COMMANDO,
    CEC_TGT_FRIENDLY_COMMANDO,
    CEC_TGT_COMMANDO_DEAD,
    CEC_TGT_BUILDING,            /* FL_VIS_CASA (e.g. huts with doors) */
    CEC_TGT_OBJECT,              /* FL_VIS_OBJETO without CASA (barrels, vehicles, boats, ...) */
    CEC_TGT_DECOY,
    CEC_TGT_DOG,
    CEC_TGT__COUNT
};

typedef struct {
    int present;       /* 0: no element */
    int kind;          /* 1 ClassBicho, 2 ClassBichoAliado, other values: unknown class */
    uint32_t flags;    /* +0x228 */
    uint32_t id;       /* +0x4 */
} cec_elem_facts;

/* gameplay: game in a playable mode with a commando panel; over_world: the game's world mouse follows the
 * pointer (not over the interface); elem: element under the point (game pick); body: a dead body under the
 * point (the game's picks never return bodies, F.10); selected_id: engine+0x64. */
int cec_classify_target(int gameplay, int over_world, const cec_elem_facts *elem, const cec_elem_facts *body,
                        uint32_t selected_id);
const char *cec_target_class_name(int c);

/* Whether the game's world mouse follows the pointer (runtime F.10): the game copies the pointer (window client
 * position - 2) into its world-mouse object only over the world view; over the top bar (client y < 45), the
 * notebook strip and the knapsack graphic it keeps the last world position. At the top edge it clamps by up to
 * 1 px, hence the 2 px tolerance. mouse_known = 0 (no WM_MOUSEMOVE seen yet) counts as over the world. */
int cec_over_world(int mouse_known, int mouse_x, int mouse_y, int game_x, int game_y);

/* ------------------------------------------------------------------ Stage 4.2: movement validity and bodies
 * Terrain sector under the point (world-mouse object +0x16C, FUN_00612b50; layout from the game's own debug
 * printer FUN_0055cf80): +0 type 0 LAND, 1 WATER, 2 SNOW, 3 DEEPWATER; +0x50 flags 1 INCLINADO, 2 SUPERPUESTO,
 * 4 NOTRANSITABLE, 8 (unnamed). cec_walk_class mirrors the game's own destination test FUN_00570d60 (mode 0, land
 * units): valid iff (flags & 0xC) == 0 and type != DEEPWATER. When it fails, a Goto is NOT refused: FUN_00570ea0
 * snaps the destination to the nearest valid neighbouring sector. Reachability (pathfinding) is not predicted. */
#define CEC_SECTOR_DEEPWATER 3u
#define CEC_SECTOR_NOTRANSITABLE 0x4u
enum cec_walk_class { CEC_WALK_UNKNOWN = 0, CEC_WALK_DIRECT, CEC_WALK_REDIRECTED };
int cec_walk_class(int sector_known, uint32_t type, uint32_t flags);
const char *cec_walk_class_name(int c);
const char *cec_sector_type_name(uint32_t type);

/* Conservative dead-body rule for the DLL's own body scan (the game's picks never return bodies). The game adds a
 * body to the "5 VISIBLES" list (membership bit 0x10 in elem+0x38) only when it is not inside a building or
 * vehicle (elem+0x138 == 0; ClassAcMuerte FUN_005129d0), and removes units that enter one (FUN_005375c0).
 * kind 1 needs FL_VIS_ALEMANMUERTO, kind 2 FL_VIS_ALIADOMUERTO. Anything else is not reported as a body. */
#define CEC_MEMBER_SELECCIONABLES 0x8u
#define CEC_MEMBER_VISIBLES 0x10u
int cec_body_eligible(int kind, uint32_t flags, uint32_t membership, uint32_t compartment);

/* ------------------------------------------------------------------ Stage 5.6: the original Hand on bodies (G.16)
 * The Hand's own target test (ClassAUCoger slot +0x3C, FUN_004245a0) accepts a point when the commando can carry
 * bodies (unit +0x304 bit 0x20) and the body finder FUN_00598360 returns a body there: the engine's body list
 * (+0x14C8: count +0x14D4, array +0x14D8, -1 terminated; filled at death by ClassAcMuerte FUN_005129d0 except dogs and
 * deep water, and on load) is scanned for the element whose map rectangle (+0xE8 x, y, w, h) contains the point, the
 * largest world y (+0xC) winning. That finder checks neither visibility nor whether the body is carried, so the
 * contextual Hand additionally needs: the same element is the body the DLL's conservative rule reports
 * (cec_body_eligible: in VISIBLES, outside buildings), it is an enemy soldier's body (kind 1), and nobody carries it
 * (+0x134 == 0: set to the carrier's +0x130 while carried, FUN_00559d60). Anything else: original behaviour. */
#define CEC_UNIT_CAN_CARRY 0x20u /* unit +0x304 */
int cec_hand_body_ok(int unit_can_carry, uint32_t finder_body, uint32_t eligible_body, int kind, uint32_t carrier);
/* Stage 5.7: a deployed decoy the original Hand retrieves: the Hand's own element test (FUN_004245a0: element +0x238 &
 * unit +0x308, G.17) on a living ClassBicho decoy (FL_VIS_SENUELO) the game keeps in VISIBLES, outside any building or
 * vehicle and not held by anyone (+0x134 == 0) */
#define CEC_UNIT_HAND_BITS 0x308u
int cec_hand_decoy_ok(uint32_t unit_hand_bits, int kind, uint32_t flags, uint32_t membership, uint32_t compartment,
                      uint32_t carrier, uint32_t elem_hand_bits);

/* Stage 6.2 (G.19.1, D133): the original Hand on objects. The Hand's target test (FUN_004245a0) accepts an element
 * whose +0x238 shares a bit with the commando's +0x308 (both from the action registry 0x7AF978: bomb 1, Zodiac 2,
 * decoy 4, ammunition 8/0x10/0x20, trap 0x40, barrel 0x80); its arrival handler FUN_00424ea0 acts only on an exact
 * single value of that AND (any other value: nothing). The order aborts for a held (+0x134) or dead target, and the
 * pickup needs the commando outside (+0x138 == 0). The DLL adds: outside, not held, not dead (an exploded bomb has
 * +0x228 & 0x1000). Placed objects are never in VISIBLES (runtime +0x38 = 0xE), so that list is not used here. cec_hand_case: the item picked up for an AND value, NULL if the game does nothing with it. */
const char *cec_hand_case(uint32_t and_bits);
int cec_hand_object_ok(uint32_t unit_hand_bits, uint32_t unit_inside, uint32_t flags, uint32_t membership,
                       uint32_t compartment, uint32_t carrier, uint32_t elem_hand_bits);

/* Stage 6.2 (G.19.3, D134): first aid (ClassAUBotiquin, item 0x45, K). Its target test 0x4216C0 accepts a commando
 * (kind 2) whose health +0x1F0 is below his maximum +0x1F4; the click makes him walk to the patient and heal 34 points
 * (one of the kit's uses). The DLL adds: alive, outside buildings and vehicles, health above 0. */
#define CEC_ITEM_FIRSTAID 0x45
int cec_aid_target_ok(int kind, uint32_t flags, uint32_t compartment, int32_t hp, int32_t hp_max);
/* Over a friendly commando the wheel offers first aid only: 1 = first aid is the target of this step (select it),
 * 0 = back to what was there before (deselect our first aid), -1 = nothing to do (no first aid here or no change) */
int cec_friend_wheel(int aid_offered, int sel_type);
#define CEC_ITEM_GRENADE 0x06

/* Stage 5.6 (D114, D116): the carrying guard's condition, for any commando. carry_order = his order is the carry order
 * ClassAUGarfio; phase = its +0x160 (1 activated, 2 lifting, 3 carrying, 0 finished). A refused drop leaves the order in
 * phase 3 (G.16.4), so the guard stays on until the game itself ends the carry order. */
int cec_carry_active(int carry_order, int phase);
#endif
