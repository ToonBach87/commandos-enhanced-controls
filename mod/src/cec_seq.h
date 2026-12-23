/* Stage 5.1 movement-order observation and Stage 5.2 move-and-perform sequencer: pure logic (no game reads, no
 * Windows calls; unit-tested in mod/tests/test_native.c). Names are analyst-assigned. Static basis:
 * research/reverse_engineering/G_frame_selection_cursor.md G.12.4 and G.13; runtime: F_runtime_validation.md F.17.
 *
 * The game runs one logic step per main-loop iteration, after the Win32 message drain (G.1, G.13.1); engine+0x60
 * counts logic steps. The DLL observes at the start of every message, i.e. between two logic steps, and processes
 * each logic step once. An ordinary Move is the unit's ClassAUGoto order (vtable 0x6DD1B4, one object per unit,
 * reused for every move):
 *   start      phase +0x160 = 2, arrived +0x164 = 0, moving +0x28 = 1, destination +0x30/+0x34 (after the game's
 *              own adjustment), run +0x3C
 *   arrival    step a: the base step sees the path state 2 and calls the arrival callback (+0x164 = 1), then stops
 *              (moving 0, destination overwritten with the unit position); phase stays 2
 *              step a+1: the Goto step sees phase 2 + arrived, plays voice 2 and finishes (phase 0); the unit's
 *              order pointer is cleared and the panel returns 4 -> 2 in the same step
 *   failure    the base step raises flag 0x20 without arrival (path failed) or bit 2 (blocked): voice 3, finish in
 *              the SAME step; the arrived flag is never set
 * So "phase 2 + arrived 1" exists between exactly two logic steps. It is accepted as arrival only if it is seen,
 * and the order is seen finished at the very next logic step, with every step in between observed. */
#ifndef CEC_SEQ_H
#define CEC_SEQ_H
#include <stdint.h>

/* one observation, taken at the start of a message (between two logic steps) */
typedef struct {
    uint32_t step;                   /* engine+0x60: logic steps */
    int play;                        /* single-player gameplay, mode 0 (not paused, no menu, not loading) */
    uint32_t engine, subif, unit;    /* identity: engine, the commando's panel, its unit */
    int dead;                        /* unit +0x228 & 0x1000 */
    int state;                       /* panel state +0xDB4 */
    uint32_t order;                  /* unit +0x33C (0 = no order) */
    int is_goto;                     /* order vtable == ClassAUGoto */
    int phase, arrived, moving, run; /* Goto +0x160, +0x164, +0x28, +0x3C (valid if is_goto) */
    float dest_x, dest_y;            /* Goto +0x30, +0x34 */
    float pos_x, pos_y;              /* unit +0x8, +0xC */
    float goal_x, goal_y;            /* the Goto's path follower (embedded at +0xA4): its goal point +0xBC, +0xC0 */
    int have_goal;
    float radius;                    /* unit +0x54 (the base step's distance check: 1.2 x radius, 0x41E4E0) */
    /* player input the game has applied (DLL counters, advanced only once the game's input queue was seen empty) */
    uint32_t lclick, rclick, other;
} cec_mv_obs;

enum cec_mv_outcome {
    CEC_MV_NONE = 0,
    CEC_MV_ARRIVED,      /* arrived flag seen at step a, order finished at a+1 (every step observed) */
    CEC_MV_ARRIVED_LATE, /* arrived flag seen, but the finish was first observed later than a+1: not confirmed */
    CEC_MV_FAILED,       /* finished without the arrived flag; every step observed; no player input applied */
    CEC_MV_CANCELLED,    /* finished without arrival after the player's input was applied (right-click etc.) */
    CEC_MV_REPLACED,     /* a new order before the end: another order object, a left click applied, a new
                            destination while moving, or the order re-issued after its arrival flag */
    CEC_MV_MISSED,       /* finished without the arrived flag seen, but a logic step was not observed */
    CEC_MV_LOST          /* gameplay left (menu, pause, loading, restart), unit/panel/engine changed, unit dead */
};
const char *cec_mv_outcome_name(int o);

typedef struct {
    uint32_t id;                     /* instance number, 1, 2, ... (0 = none) */
    uint32_t engine, subif, unit, order;
    float dest_x, dest_y;            /* accepted destination at the start */
    int run;
    uint32_t start_step, last_step, arrival_step;
    int arrival_seen;
    float arr_x, arr_y;              /* unit position when the arrived flag was seen */
    int arr_have_goal;
    float arr_goal_x, arr_goal_y;    /* the path follower's goal at that moment */
    float arr_radius;                /* the unit's radius +0x54 at that moment */
    uint32_t lclick, rclick, other;  /* input counters at the start */
    uint32_t gaps;                   /* observations more than one step after the previous one */
    float last_x, last_y;
    uint32_t still_since;            /* step since which the unit has not moved (0 = moving) */
    int moved;                       /* the unit has moved since the start */
    int outcome;                     /* set when the instance ends */
    uint32_t end_step;
} cec_mv_inst;

typedef struct {
    int active;
    cec_mv_inst cur;
    uint32_t next_id;
    uint32_t last_step;              /* last step observed (any instance), for the observation statistics */
    int have_step;
    /* statistics */
    unsigned long steps_seen, steps_gap, n_started, n_out[8];
} cec_mv_tracker;

typedef struct {
    int ended;                       /* an instance ended at this observation (copy in done) */
    cec_mv_inst done;
    int started;                     /* a new instance started at this observation (cur) */
} cec_mv_event;

void cec_mv_init(cec_mv_tracker *t);
/* processes one observation; at most one logic step is processed once (repeated observations of the same step only
 * check identity). Fills ev. */
void cec_mv_update(cec_mv_tracker *t, const cec_mv_obs *o, cec_mv_event *ev);

/* ------------------------------------------------------------------------------------------- Stage 5.2 sequencer */
#define CEC_SEQ_REQ_TOL 2.0f         /* requested point vs the game's accepted destination (world units) */
#define CEC_SEQ_POS_TOL 8.0f         /* unit position at the arrival flag vs the accepted destination */
/* The game's own completion radius (D132, G.19.2). The arrival callback is raised (a) when the Goto's path follower
 * (embedded at +0xA4) completes its path: the unit closer than sqrt(100) to the follower's goal (FUN_0048D750), or
 * (b) by the base step's distance check: closer than 1.2 x the unit's radius +0x54 to the destination (0x41E4E0,
 * bit 8). An arrival between POS_TOL and the larger of these radii is accepted only if the follower's goal is the
 * accepted destination (the game was heading for the player's point, not a substitute). The radius is capped */
#define CEC_SEQ_NATIVE_RADIUS 10.0f
#define CEC_SEQ_NATIVE_RADIUS_MAX 16.0f
float cec_seq_native_radius(float unit_radius);
#define CEC_SEQ_BIND_STEPS 10        /* the order must appear within this many steps after the click was applied */
#define CEC_SEQ_START_STEPS 40       /* the unit must start moving within this many steps */
#define CEC_SEQ_STALL_STEPS 20       /* stationary this many steps while moving and not arrived = stopped */
#define CEC_SEQ_EXPIRE_STEPS 10      /* confirmed arrival must be acted on within this many steps */
#define CEC_SEQ_VERIFY_STEPS 100     /* the equipment result must be seen within this many steps */
#define CEC_SEQ_DBL_PX 4             /* a double-click continuation must be within this many pixels of the click */

enum cec_seq_state {
    CEC_SEQ_IDLE = 0,
    CEC_SEQ_PENDING,   /* pending equipment action armed (DLL state only; the game is not touched) */
    CEC_SEQ_CLICKED,   /* destination click seen; waiting for the game to apply it and create the Move order */
    CEC_SEQ_MOVING,    /* bound to one Move order instance */
    CEC_SEQ_CONFIRMED, /* successful arrival positively confirmed; waiting for a safe point to act */
    CEC_SEQ_VERIFY     /* the equipment action was invoked once; verifying its result */
};
const char *cec_seq_state_name(int s);

enum cec_seq_input { CEC_IN_LDOWN = 1, CEC_IN_LDBL, CEC_IN_RDOWN, CEC_IN_MDOWN, CEC_IN_KEY, CEC_IN_WHEEL };

typedef struct {
    int state;
    int item;                        /* equipment item type (0x25 decoy, 0x21 shovel) */
    uint32_t engine, subif, unit;    /* binding: mission lifetime and commando */
    int click_x, click_y;            /* destination click (client) */
    uint32_t click_tick;
    int dbl;                         /* a double-click continuation was seen (run) */
    int req_known;
    float req_x, req_y;              /* requested world point: the game's own point under its cursor at the click */
    uint32_t lclick_want;            /* applied left-click count that includes the destination click(s) */
    uint32_t applied_step;           /* step at which the click was seen applied (0 = not yet) */
    uint32_t inst;                   /* bound tracker instance id */
    float acc_x, acc_y;              /* accepted destination of the bound order */
    uint32_t confirm_step;
    float arr_x, arr_y;
    float pos_tol;                   /* POS_TOL, or the native radius when the arrival was accepted by it */
    int native_arrival;              /* 1 = accepted by the game's own completion radius (D132) */
    uint32_t verify_step;
    int attempted;                   /* the equipment action was invoked (never again for this sequence) */
    unsigned dbl_ms;                 /* double-click time */
    const char *why;                 /* reason for the last end (static string) */
    /* statistics */
    unsigned long n_armed, n_confirmed, n_performed, n_succeeded, n_cancelled;
} cec_seq;

void cec_seq_init(cec_seq *q, unsigned dbl_ms);
/* arm a pending action (the caller has validated the panel and the item); returns 1 if armed */
int cec_seq_arm(cec_seq *q, const cec_mv_obs *o, int item);
/* Stage 5.5: changes the pending item (the terrain wheel's Shovel <-> Decoy) while PENDING; 1 = changed */
int cec_seq_switch(cec_seq *q, int item);
/* the player's input as it is passed on to the game (never changed); the requested point is the game's world point
 * under its cursor if the game's applied pointer is at the click position (req_known). Returns 1 if this input ended
 * the sequence (why set). */
int cec_seq_input(cec_seq *q, int kind, int x, int y, uint32_t tick, int req_known, float req_x, float req_y,
                  uint32_t lclick_count_after);
/* one observation plus the tracker's event for it; returns 1 if the state changed (why describes an end) */
int cec_seq_observe(cec_seq *q, const cec_mv_tracker *t, const cec_mv_event *ev, const cec_mv_obs *o);
/* CONFIRMED: may the action be performed now (end of a message pass, guards checked by the caller)? 1 = yes;
 * 0 = not yet; -1 = the sequence ended (why) */
int cec_seq_ready(cec_seq *q, const cec_mv_obs *o);
/* the caller invoked the equipment action (accepted = the game started it) */
void cec_seq_performed(cec_seq *q, const cec_mv_obs *o, int accepted, const char *why);
/* VERIFY: result seen (1 success, 0 failure); returns 1 */
void cec_seq_verified(cec_seq *q, int ok, const char *why);
/* cancel from outside (lifecycle, window destroyed, ...) */
void cec_seq_cancel(cec_seq *q, const char *why);

#endif
