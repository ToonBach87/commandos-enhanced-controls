/* Stage 5.1 movement-order tracker and Stage 5.2 sequencer: pure logic. See cec_seq.h for the game facts used. */
#include <string.h>
#include "cec_seq.h"

const char *cec_mv_outcome_name(int o)
{
    static const char *n[] = {"none", "arrived", "arrived (finish not seen at the next step)", "failed",
                              "cancelled by the player", "replaced", "missed (a logic step was not observed)",
                              "lost (gameplay, mission or commando changed)"};
    return o >= 0 && o < (int)(sizeof n / sizeof n[0]) ? n[o] : "?";
}

const char *cec_seq_state_name(int s)
{
    static const char *n[] = {"idle", "pending", "clicked", "moving", "confirmed", "verify"};
    return s >= 0 && s < (int)(sizeof n / sizeof n[0]) ? n[s] : "?";
}

static float dist2(float ax, float ay, float bx, float by)
{
    float dx = ax - bx, dy = ay - by;
    return dx * dx + dy * dy;
}

static int later(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; } /* a after b (wrap-safe) */

void cec_mv_init(cec_mv_tracker *t)
{
    memset(t, 0, sizeof *t);
    t->next_id = 1;
}

static void start(cec_mv_tracker *t, const cec_mv_obs *o, cec_mv_event *ev)
{
    cec_mv_inst *c = &t->cur;
    memset(c, 0, sizeof *c);
    c->id = t->next_id++;
    c->engine = o->engine;
    c->subif = o->subif;
    c->unit = o->unit;
    c->order = o->order;
    c->dest_x = o->dest_x;
    c->dest_y = o->dest_y;
    c->run = o->run;
    c->start_step = c->last_step = o->step;
    c->lclick = o->lclick;
    c->rclick = o->rclick;
    c->other = o->other;
    c->last_x = o->pos_x;
    c->last_y = o->pos_y;
    t->active = 1;
    t->n_started++;
    ev->started = 1;
}

void cec_mv_update(cec_mv_tracker *t, const cec_mv_obs *o, cec_mv_event *ev)
{
    memset(ev, 0, sizeof *ev);
    /* observation statistics: logic steps seen vs steps that passed without an observation */
    if (o->play) {
        if (t->have_step && later(o->step, t->last_step)) {
            uint32_t d = o->step - t->last_step;
            t->steps_seen++;
            if (d > 1) t->steps_gap += d - 1;
        }
        if (!t->have_step || later(o->step, t->last_step)) t->last_step = o->step;
        t->have_step = 1;
    } else {
        t->have_step = 0; /* no logic steps outside gameplay; a gap across a menu is not a missed step */
    }

    int end = CEC_MV_NONE;
    if (t->active) {
        cec_mv_inst *c = &t->cur;
        if (!o->play || o->engine != c->engine || o->subif != c->subif || o->unit != c->unit || o->dead) {
            end = CEC_MV_LOST;
        } else if (later(o->step, c->last_step)) {
            int gap = o->step - c->last_step > 1;
            if (gap) c->gaps++;
            int same = o->order == c->order && o->is_goto && o->phase == 2;
            if (!same) {
                if (o->order && o->order != c->order) end = CEC_MV_REPLACED;
                else if (c->arrival_seen) end = o->step == c->arrival_step + 1 ? CEC_MV_ARRIVED : CEC_MV_ARRIVED_LATE;
                else if (o->rclick != c->rclick || o->lclick != c->lclick || o->other != c->other) end = CEC_MV_CANCELLED;
                else end = gap ? CEC_MV_MISSED : CEC_MV_FAILED;
            } else if (o->lclick != c->lclick) {
                end = CEC_MV_REPLACED; /* a left click was applied and the order is (again) under way */
            } else if (!o->arrived && c->arrival_seen) {
                end = CEC_MV_REPLACED; /* re-issued after its arrival flag */
            } else if (!o->arrived && o->moving && dist2(o->dest_x, o->dest_y, c->dest_x, c->dest_y) > 1e-4f) {
                end = CEC_MV_REPLACED; /* new destination while moving */
            } else {
                if (o->arrived && !c->arrival_seen) {
                    c->arrival_seen = 1;
                    c->arrival_step = o->step;
                    c->arr_x = o->pos_x;
                    c->arr_y = o->pos_y;
                    c->arr_have_goal = o->have_goal;
                    c->arr_goal_x = o->goal_x;
                    c->arr_goal_y = o->goal_y;
                    c->arr_radius = o->radius;
                }
                if (dist2(o->pos_x, o->pos_y, c->last_x, c->last_y) > 0.0025f) {
                    c->moved = 1;
                    c->still_since = 0;
                } else if (!c->still_since) {
                    c->still_since = o->step ? o->step : 1;
                }
                c->last_x = o->pos_x;
                c->last_y = o->pos_y;
                c->last_step = o->step;
            }
        }
        if (end) {
            c->outcome = end;
            c->end_step = o->step;
            ev->ended = 1;
            ev->done = *c;
            t->n_out[end]++;
            t->active = 0;
        }
    }
    if (!t->active && o->play && !o->dead && o->unit && o->is_goto && o->phase == 2 && !o->arrived && o->moving)
        start(t, o, ev);
}

/* ------------------------------------------------------------------------------------------------ sequencer */
void cec_seq_init(cec_seq *q, unsigned dbl_ms)
{
    memset(q, 0, sizeof *q);
    q->dbl_ms = dbl_ms;
}

static void seq_end(cec_seq *q, const char *why, int ok)
{
    if (q->state == CEC_SEQ_IDLE) return;
    q->why = why;
    if (ok) q->n_succeeded++;
    else q->n_cancelled++;
    q->state = CEC_SEQ_IDLE;
}

void cec_seq_cancel(cec_seq *q, const char *why) { seq_end(q, why, 0); }

int cec_seq_arm(cec_seq *q, const cec_mv_obs *o, int item)
{
    if (q->state != CEC_SEQ_IDLE || !o->play || o->dead || !o->unit || o->state != 2 || o->order) return 0;
    unsigned dbl = q->dbl_ms;
    unsigned long a = q->n_armed, c = q->n_confirmed, p = q->n_performed, s = q->n_succeeded, x = q->n_cancelled;
    memset(q, 0, sizeof *q);
    q->dbl_ms = dbl;
    q->n_armed = a + 1;
    q->n_confirmed = c;
    q->n_performed = p;
    q->n_succeeded = s;
    q->n_cancelled = x;
    q->state = CEC_SEQ_PENDING;
    q->item = item;
    q->engine = o->engine;
    q->subif = o->subif;
    q->unit = o->unit;
    return 1;
}

int cec_seq_switch(cec_seq *q, int item)
{
    if (q->state != CEC_SEQ_PENDING || !item) return 0;
    q->item = item;
    return 1;
}

int cec_seq_input(cec_seq *q, int kind, int x, int y, uint32_t tick, int req_known, float req_x, float req_y,
                  uint32_t lclick_count_after)
{
    switch (q->state) {
    case CEC_SEQ_IDLE:
    case CEC_SEQ_VERIFY: /* the game is performing the action: its outcome is observed, not influenced */
        return 0;
    case CEC_SEQ_PENDING:
        if (kind != CEC_IN_LDOWN) {
            seq_end(q, "player input before the destination click", 0);
            return 1;
        }
        if (!req_known) {
            seq_end(q, "requested point unknown: the game had not applied the pointer at the click position", 0);
            return 1;
        }
        q->click_x = x;
        q->click_y = y;
        q->click_tick = tick;
        q->req_known = 1;
        q->req_x = req_x;
        q->req_y = req_y;
        q->lclick_want = lclick_count_after;
        q->state = CEC_SEQ_CLICKED;
        return 0;
    default:
        if (kind == CEC_IN_LDBL && !q->dbl && x - q->click_x <= CEC_SEQ_DBL_PX && q->click_x - x <= CEC_SEQ_DBL_PX &&
            y - q->click_y <= CEC_SEQ_DBL_PX && q->click_y - y <= CEC_SEQ_DBL_PX && tick - q->click_tick <= q->dbl_ms) {
            q->dbl = 1; /* the second click of a double-click at the destination: the game's run order */
            q->lclick_want = lclick_count_after;
            return 0;
        }
        seq_end(q, kind == CEC_IN_RDOWN ? "right-click during the sequence"
                   : kind == CEC_IN_LDOWN || kind == CEC_IN_LDBL ? "another click during the sequence (new order)"
                   : kind == CEC_IN_KEY ? "key pressed during the sequence"
                   : kind == CEC_IN_WHEEL ? "wheel used during the sequence" : "player input during the sequence", 0);
        return 1;
    }
}

int cec_seq_observe(cec_seq *q, const cec_mv_tracker *t, const cec_mv_event *ev, const cec_mv_obs *o)
{
    if (q->state == CEC_SEQ_IDLE) return 0;
    if (!o->play || o->engine != q->engine || o->subif != q->subif || o->unit != q->unit || o->dead) {
        seq_end(q, o->dead ? "commando dead" : !o->play ? "gameplay left (menu, pause, loading or mission end)"
                                                         : "mission or commando changed", 0);
        return 1;
    }
    switch (q->state) {
    case CEC_SEQ_CLICKED:
        if ((int32_t)(o->lclick - q->lclick_want) < 0) return 0; /* the game has not applied the click yet */
        if (!q->applied_step) q->applied_step = o->step ? o->step : 1;
        if (t->active && t->cur.unit == q->unit && t->cur.lclick == q->lclick_want) {
            if (dist2(t->cur.dest_x, t->cur.dest_y, q->req_x, q->req_y) > CEC_SEQ_REQ_TOL * CEC_SEQ_REQ_TOL) {
                seq_end(q, "the game's destination differs from the clicked point (adjusted destination, or not a "
                           "ground Move)", 0);
                return 1;
            }
            q->inst = t->cur.id;
            q->acc_x = t->cur.dest_x;
            q->acc_y = t->cur.dest_y;
            q->state = CEC_SEQ_MOVING;
            return 1;
        }
        if (o->step - q->applied_step > CEC_SEQ_BIND_STEPS) {
            seq_end(q, "no Move order for the destination click", 0);
            return 1;
        }
        return 0;
    case CEC_SEQ_MOVING:
        if (ev->ended && ev->done.id == q->inst) {
            if (ev->done.outcome == CEC_MV_ARRIVED) {
                const cec_mv_inst *d = &ev->done;
                q->pos_tol = CEC_SEQ_POS_TOL;
                q->native_arrival = 0;
                if (dist2(d->arr_x, d->arr_y, q->acc_x, q->acc_y) > CEC_SEQ_POS_TOL * CEC_SEQ_POS_TOL) {
                    /* D132: the game's own completion radius, only for its path towards the accepted destination */
                    int goal_is_dest = d->arr_have_goal &&
                                       dist2(d->arr_goal_x, d->arr_goal_y, q->acc_x, q->acc_y) <= CEC_SEQ_REQ_TOL * CEC_SEQ_REQ_TOL;
                    if (!goal_is_dest) {
                        seq_end(q, "arrival flag away from the accepted destination, and the game's path goal is not "
                                   "the destination", 0);
                        return 1;
                    }
                    float nr = cec_seq_native_radius(d->arr_radius);
                    if (dist2(d->arr_x, d->arr_y, d->arr_goal_x, d->arr_goal_y) >= nr * nr) {
                        seq_end(q, "arrival flag outside the game's own completion radius", 0);
                        return 1;
                    }
                    q->pos_tol = nr;
                    q->native_arrival = 1;
                }
                q->arr_x = ev->done.arr_x;
                q->arr_y = ev->done.arr_y;
                q->confirm_step = o->step ? o->step : 1;
                q->state = CEC_SEQ_CONFIRMED;
                q->n_confirmed++;
                return 1;
            }
            if (ev->done.outcome == CEC_MV_REPLACED && q->dbl && ev->started && t->active &&
                t->cur.lclick == q->lclick_want &&
                dist2(t->cur.dest_x, t->cur.dest_y, q->acc_x, q->acc_y) <= 1e-4f) {
                q->inst = t->cur.id; /* the double-click's run order for the same destination */
                return 1;
            }
            static char why[96];
            const char *n = cec_mv_outcome_name(ev->done.outcome);
            unsigned i = 0;
            for (const char *p = "movement ended without confirmed arrival: "; *p && i < sizeof why - 1;) why[i++] = *p++;
            for (const char *p = n; *p && i < sizeof why - 1;) why[i++] = *p++;
            why[i] = 0;
            seq_end(q, why, 0);
            return 1;
        }
        if (!t->active || t->cur.id != q->inst) {
            seq_end(q, "the tracked Move order was lost", 0);
            return 1;
        }
        if (!t->cur.moved && o->step - t->cur.start_step > CEC_SEQ_START_STEPS) {
            seq_end(q, "the commando did not start moving", 0);
            return 1;
        }
        if (t->cur.moved && t->cur.still_since && !t->cur.arrival_seen &&
            o->step - t->cur.still_since >= CEC_SEQ_STALL_STEPS) {
            seq_end(q, "the commando stopped before arriving (temporary stop or obstruction)", 0);
            return 1;
        }
        return 0;
    case CEC_SEQ_VERIFY:
        if (o->step - q->verify_step > CEC_SEQ_VERIFY_STEPS) {
            seq_end(q, "the equipment result was not seen in time", 0);
            return 1;
        }
        return 0;
    default:
        return 0;
    }
}

float cec_seq_native_radius(float unit_radius)
{
    float r = unit_radius > 0 && unit_radius < 100 ? 1.2f * unit_radius : 0;
    if (r < CEC_SEQ_NATIVE_RADIUS) r = CEC_SEQ_NATIVE_RADIUS;
    return r > CEC_SEQ_NATIVE_RADIUS_MAX ? CEC_SEQ_NATIVE_RADIUS_MAX : r;
}

int cec_seq_ready(cec_seq *q, const cec_mv_obs *o)
{
    if (q->state != CEC_SEQ_CONFIRMED) return 0;
    if (o->step - q->confirm_step > CEC_SEQ_EXPIRE_STEPS) {
        seq_end(q, "confirmed arrival could not be acted on in time", 0);
        return -1;
    }
    float tol = q->pos_tol > 0 ? q->pos_tol : CEC_SEQ_POS_TOL;
    if (dist2(o->pos_x, o->pos_y, q->acc_x, q->acc_y) > tol * tol) {
        seq_end(q, "the commando is no longer at the destination", 0);
        return -1;
    }
    if (o->order || o->state != 2) return 0; /* the game finishes the order and disarms the panel itself */
    return 1;
}

void cec_seq_performed(cec_seq *q, const cec_mv_obs *o, int accepted, const char *why)
{
    if (q->state != CEC_SEQ_CONFIRMED) return;
    q->attempted = 1;
    q->n_performed++;
    if (!accepted) {
        seq_end(q, why, 0);
        return;
    }
    q->verify_step = o->step ? o->step : 1;
    q->state = CEC_SEQ_VERIFY;
}

void cec_seq_verified(cec_seq *q, int ok, const char *why)
{
    if (q->state != CEC_SEQ_VERIFY) return;
    seq_end(q, why, ok);
}
