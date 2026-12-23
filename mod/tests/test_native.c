/* Native (Linux) unit tests for the platform-independent parts: SHA-256, the exe hash guard input,
 * the action-list cycle, wheel planning against game state, wheel messages -> detent steps, the
 * synchronisation primitives, and a frame-accurate simulation of the whole wheel pipeline.
 * Usage: test_native <path to game/original/comandos.exe> <path to some other file> */
#include <stdio.h>
#include <string.h>
#include "../src/sha256.h"
#include "../src/cec_logic.h"
#include "../src/cec_context.h"
#include "../src/cec_seq.h"
#include "../src/cec_art.h"
#include "../src/cec_pan.h"
#include "../src/cec_cfg.h"
#include <stdlib.h>

#define CEC_EXE_SHA256 "349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7"
static int fails, checks;
enum { K = 7, P = 1 }; /* knife, pistol item types */
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void hash_str(const char *s, char *hex)
{
    cec_sha256 h; unsigned char d[32];
    cec_sha256_init(&h); cec_sha256_update(&h, s, strlen(s)); cec_sha256_final(&h, d); cec_sha256_hex(d, hex);
}

static int hash_file(const char *path, char *hex)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    cec_sha256 h; unsigned char d[32], buf[4096]; size_t n;
    cec_sha256_init(&h);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) cec_sha256_update(&h, buf, n);
    fclose(f);
    cec_sha256_final(&h, d); cec_sha256_hex(d, hex);
    return 1;
}


/* ------------------------------------------------------------------ pass-accurate pipeline simulation
 * Game model: the panel rules of FUN_005e16e0 for knife/pistol (F.7, runtime-confirmed) and the main
 * loop order (F.8): all messages of a pass reach the window procedure first (keys, clicks and mouse moves
 * are appended to the input queue), then the game applies and empties the queue. The 20 Hz game clock
 * (engine+0x34) ticks independently, also in the middle of a pass (EV_TICK). Mod model: the same
 * decisions cec_main.c makes, built from the same pure functions; at the start of every message it looks
 * at the queue before the game's window procedure sees the message. */
enum { EV_WHEEL, EV_KEY, EV_RCLICK, EV_CLICK, EV_FORCE, EV_MOVE, EV_TICK };
typedef struct { int kind, arg; } sim_ev;
typedef struct {
    int state, sel, armed, frame;      /* game */
    int queue[64], qn;                 /* game input queue: >0 item key, -1 right-click, -2 world click, -3 move */
    int pending, pending_frame;        /* mod */
    int user_seen, user_frame, deferred;
    int sent, rejected, dropped;
    cec_view base;
} sim;
static void game_key(sim *g, int t)
{
    if (t == g->sel || t == g->armed) return; /* "same item" branch: no-op for knife/pistol (F.7) */
    g->sel = t;
    g->state = g->state == 4 || g->state == 5 ? 5 : 3;
}
static void game_apply(sim *g)
{
    for (int i = 0; i < g->qn; i++) {
        int e = g->queue[i];
        if (e > 0) game_key(g, e);
        else if (e == -1) { /* right-click */
            if (g->state == 3) { g->state = 2; g->sel = 0; }
            else if (g->state == 5) { g->state = 4; g->sel = 0; }
            else if (g->state == 4) { g->state = 2; g->armed = 0; }
        } else if (e == -2 && (g->state == 3 || g->state == 5)) { g->armed = g->sel; g->sel = 0; g->state = 4; }
    }
    g->qn = 0;
}
static cec_view sim_view(const sim *g)
{
    cec_view v = g->base;
    v.state = g->state; v.sel_type = g->sel; v.armed_type = g->armed;
    return v;
}
static void sim_resolve(sim *g)
{
    if (!g->pending) return;
    int r = cec_pending_check(g->pending, g->qn == 0, 1,
                              g->sel, g->armed, 0, 1000);
    if (r == CEC_PENDING_IN_FLIGHT) return;
    if (r == CEC_PENDING_REJECTED) g->rejected++;
    g->pending = 0;
}
static void sim_apply_steps(sim *g, int steps)
{
    sim_resolve(g);
    cec_view v = sim_view(g);
    cec_plan p = cec_plan_wheel(&v, steps, g->pending);
    if (p.decision != CEC_SEND) return;
    g->queue[g->qn++] = p.list->actions[p.target].type;
    g->pending = p.list->actions[p.target].type;
    g->pending_frame = g->frame;
    g->sent++;
}
static int sim_ready(sim *g)
{
    if (g->user_seen && g->qn == 0) g->user_seen = 0;
    return !g->user_seen;
}
/* start of a message in the DLL: queue check, pending resolution, deferred flush */
static void sim_msg_top(sim *g)
{
    sim_ready(g);
    sim_resolve(g);
    if (g->deferred && sim_ready(g)) { int s = g->deferred; g->deferred = 0; sim_apply_steps(g, s); }
}
/* one main-loop iteration: the events of one message pass, then the game applies its queue */
static void sim_pass(sim *g, const sim_ev *ev, int n)
{
    for (int i = 0; i < n; i++) {
        const sim_ev *e = &ev[i];
        if (e->kind == EV_TICK) { g->frame++; continue; } /* game clock, not a message */
        sim_msg_top(g);
        if (e->kind == EV_MOVE) { g->queue[g->qn++] = -3; continue; }
        if (e->kind == EV_WHEEL) {
            if (!sim_ready(g)) g->deferred += e->arg;
            else sim_apply_steps(g, e->arg);
        } else if (e->kind == EV_FORCE) { /* test hook: a key the game refuses */
            g->queue[g->qn++] = e->arg; g->pending = e->arg; g->pending_frame = g->frame;
        } else {
            g->pending = 0;
            if (g->deferred) { g->deferred = 0; g->dropped++; }
            g->user_seen = 1; g->user_frame = g->frame;
            g->queue[g->qn++] = e->kind == EV_KEY ? e->arg : e->kind == EV_RCLICK ? -1 : -2;
        }
    }
    game_apply(g);
    g->frame++; /* one clock tick per pass on average (passes run at about the 20 Hz clock rate) */
    /* the mod's next look happens in the next pass (defer timer or any message) */
    if (g->deferred) { sim_msg_top(g); game_apply(g); g->frame++; }
}
static sim sim_new(const cec_view *gb, int state, int sel, int armed)
{
    sim g;
    memset(&g, 0, sizeof g);
    g.base = *gb; g.state = state; g.sel = sel; g.armed = armed; g.frame = 1000;
    return g;
}
#define W(n) {EV_WHEEL, n}
#define KEY(t) {EV_KEY, t}
#define RCL {EV_RCLICK, 0}
#define MOVE {EV_MOVE, 0}
#define TICK {EV_TICK, 0}
static void simulate_tests(const cec_view *gb)
{
    sim g;
    /* immediate application: one wheel step is applied in the same frame */
    g = sim_new(gb, 2, 0, 0);
    { sim_ev e[] = {W(1)}; sim_pass(&g, e, 1); }
    CHECK(g.sel == K && g.frame == 1001, "sim: movement + up -> knife applied in the next game frame (no delay)");
    /* rapid detents within one pass chain through the pending key */
    g = sim_new(gb, 2, 0, 0);
    { sim_ev e[] = {W(1), W(1), W(1)}; sim_pass(&g, e, 3); }
    CHECK(g.sel == K && g.sent == 3, "sim: 3 detents in one frame: knife, pistol, knife (3 keys, in order)");
    /* key then wheel in the same pass: the wheel waits exactly one frame and sees the key's result */
    g = sim_new(gb, 3, K, 0);
    { sim_ev e[] = {KEY(P), W(1)}; sim_pass(&g, e, 2); }
    CHECK(g.sel == K && g.frame == 1002, "sim: G then wheel up in one frame -> knife, applied one frame later");
    /* right-click then wheel */
    g = sim_new(gb, 3, K, 0);
    { sim_ev e[] = {RCL, W(-1)}; sim_pass(&g, e, 2); }
    CHECK(g.state == 3 && g.sel == P, "sim: right-click then wheel down -> pistol (from movement mode)");
    /* wheel then key in one pass: order kept (our key first, then the player's) */
    g = sim_new(gb, 2, 0, 0);
    { sim_ev e[] = {W(1), KEY(P)}; sim_pass(&g, e, 2); }
    CHECK(g.sel == P, "sim: wheel then G -> pistol (player's later key wins)");
    /* wheel, wheel, X, wheel in one pass (the Stage 3 ordering bug) */
    g = sim_new(gb, 2, 0, 0);
    { sim_ev e[] = {W(1), W(1), KEY(K), W(1)}; sim_pass(&g, e, 4); }
    CHECK(g.sel == P, "sim: w,w,X,w in one frame -> knife by X, then +1 -> pistol");
    /* key, wheel, key in ONE frame: the wheel step cannot be placed correctly and is dropped (logged) */
    g = sim_new(gb, 3, K, 0);
    { sim_ev e[] = {KEY(P), W(1), KEY(K)}; sim_pass(&g, e, 3); }
    CHECK(g.sel == K && g.dropped == 1, "sim: G, wheel, X in one frame -> X wins, wheel dropped, never applied late");
    /* knife armed, walking: wheel selects the pistol over it, then the wheel has nothing to do */
    g = sim_new(gb, 4, 0, K);
    { sim_ev e[] = {W(-1)}; sim_pass(&g, e, 1); }
    CHECK(g.state == 5 && g.sel == P && g.armed == K, "sim: knife armed + down -> pistol over it (state 5), knife still armed");
    int before = g.sent;
    { sim_ev e[] = {W(1)}; sim_pass(&g, e, 1); sim_pass(&g, e, 1); }
    CHECK(g.sent == before && g.state == 5, "sim: state 5 + wheel: nothing sent (original X does nothing either)");
    { sim_ev e[] = {RCL}; sim_pass(&g, e, 1); }
    { sim_ev e[] = {W(1)}; sim_pass(&g, e, 1); }
    CHECK(g.state == 5 && g.sel == P, "sim: right-click back to the armed knife, then wheel works again");
    /* action completed (armed knife finished: the game clears it) -> normal cycling resumes */
    g.state = 2; g.sel = 0; g.armed = 0;
    { sim_ev e[] = {W(1)}; sim_pass(&g, e, 1); }
    CHECK(g.state == 3 && g.sel == K, "sim: after the action ends, cycling resumes from movement mode");
    /* explicit cancellation by the player (right-click twice) */
    g = sim_new(gb, 5, P, K);
    { sim_ev e[] = {RCL, RCL}; sim_pass(&g, e, 2); }
    { sim_ev e[] = {W(-1)}; sim_pass(&g, e, 1); }
    CHECK(g.state == 3 && g.sel == P && g.armed == 0, "sim: player cancels (2 right-clicks), wheel down -> pistol");
    /* a selection the game refuses is detected at the next frame and does not block later steps */
    g = sim_new(gb, 5, P, K);
    { sim_ev e[] = {{EV_FORCE, K}}; sim_pass(&g, e, 1); }
    { sim_ev e[] = {RCL}; sim_pass(&g, e, 1); }
    { sim_ev e[] = {W(1)}; sim_pass(&g, e, 1); }
    { sim_ev e[] = {MOVE}; sim_pass(&g, e, 1); }
    CHECK(g.rejected == 1 && g.pending == 0 && g.state == 5 && g.sel == P,
          "sim: refused key reported as rejected after one frame; next wheel step works");
    /* rejection within the same frame as further wheel input: chained step from the refused item, then recover */
    g = sim_new(gb, 5, P, K);
    { sim_ev e[] = {{EV_FORCE, K}}; sim_pass(&g, e, 1); }
    { sim_ev e[] = {MOVE}; sim_pass(&g, e, 1); } /* next pass: the game applied (and ignored) it in between */
    CHECK(g.pending == 0 && g.rejected == 1 && g.frame == 1002, "sim: rejection noticed at the next pass, no timeout");
    /* Stage 3.1 regression (in-game failure "G then 3 fast detents"): the game clock ticks in the middle
     * of a pass, after the player's G was queued but before it is applied. A clock-based check took the
     * stale state (knife) and sent G again; the queue-based check waits for the pass to end. */
    g = sim_new(gb, 3, K, 0);
    { sim_ev e[] = {KEY(P), TICK, W(1), W(1), W(1)}; sim_pass(&g, e, 5); }
    { sim_ev e[] = {MOVE}; sim_pass(&g, e, 1); }
    CHECK(g.sel == K && g.sent == 1 && g.dropped == 0,
          "sim: G, clock tick, 3 detents in one pass -> held until G is applied, then net +3 from pistol -> knife (one key)");
    g = sim_new(gb, 3, K, 0);
    { sim_ev e[] = {TICK, KEY(P), TICK, W(1)}; sim_pass(&g, e, 4); }
    CHECK(g.sel == K, "sim: G with clock ticks around it, wheel up in the same pass -> knife");
    /* mouse moves fill the queue too: the first message of the next pass still sees it empty, so a wheel
     * step after a move in the next pass is applied at once, not held back */
    g = sim_new(gb, 3, K, 0);
    { sim_ev e[] = {KEY(P)}; sim_pass(&g, e, 1); }
    { sim_ev e[] = {MOVE, MOVE, W(1)}; sim_pass(&g, e, 3); }
    CHECK(g.sel == K && g.deferred == 0 && g.dropped == 0, "sim: G; next pass: mouse moves, then wheel up -> knife at once");
    /* player input and wheel arriving in consecutive passes keep their order */
    g = sim_new(gb, 2, 0, 0);
    { sim_ev e[] = {RCL, MOVE}; sim_pass(&g, e, 2); }
    { sim_ev e[] = {W(1), KEY(P)}; sim_pass(&g, e, 2); }
    CHECK(g.sel == P, "sim: right-click; next pass wheel up then G -> pistol (G last)");
}

/* ------------------------------------------------------------------ Stage 4.3: internal selection + context */
#define TGT(pl) ((pl).decision == CEC_SEND ? (pl).list->actions[(pl).target].type : 0)
#define VSET(v, st, s, a) do { (v).state = (st); (v).sel_type = (s); (v).armed_type = (a); } while (0)

static void internal_wheel_tests(const cec_view *gb)
{
    cec_view v = *gb;
    v.internal = 1;
    cec_plan p;
    VSET(v, 2, 0, 0);
    p = cec_plan_wheel(&v, 1, 0);
    CHECK(p.decision == CEC_SEND && TGT(p) == K && p.op == CEC_OP_SELECT, "4.3 wheel: movement + up -> knife (OnCommand)");
    VSET(v, 3, K, 0);
    p = cec_plan_wheel(&v, 1, 0);
    CHECK(TGT(p) == P && p.op == CEC_OP_SELECT, "4.3 wheel: knife -> pistol (OnCommand)");
    VSET(v, 4, 0, K);
    p = cec_plan_wheel(&v, 1, 0);
    CHECK(TGT(p) == P && p.op == CEC_OP_SELECT, "4.3 wheel: armed knife -> pistol over it (OnCommand, state 5)");
    VSET(v, 5, P, K);
    p = cec_plan_wheel(&v, 1, 0);
    CHECK(p.decision == CEC_SEND && TGT(p) == K && p.op == CEC_OP_DESELECT,
          "4.3 wheel: pistol over armed knife, up -> back to the armed knife via Deselect (5->4)");
    p = cec_plan_wheel(&v, -1, 0);
    CHECK(TGT(p) == K && p.op == CEC_OP_DESELECT, "4.3 wheel: same downwards (wrap)");
    VSET(v, 4, 0, P);
    p = cec_plan_wheel(&v, 1, 0);
    CHECK(TGT(p) == K && p.op == CEC_OP_SELECT, "4.3 wheel: armed pistol -> knife over it");
    VSET(v, 5, K, P);
    p = cec_plan_wheel(&v, -1, 0);
    CHECK(TGT(p) == P && p.op == CEC_OP_DESELECT, "4.3 wheel: knife over armed pistol -> back to the pistol via Deselect");
    v.armed_accion = CEC_ACCION_GOTO;
    VSET(v, 5, K, 0);
    p = cec_plan_wheel(&v, 1, 0);
    CHECK(TGT(p) == P && p.op == CEC_OP_SELECT, "4.3 wheel: knife selected during a move -> pistol (OnCommand)");
    VSET(v, 5, P, K);
    v.armed_accion = 0x25;
    v.slots[1].disponible = 0;
    p = cec_plan_wheel(&v, 1, 0);
    CHECK(p.decision != CEC_SEND, "4.3 wheel: armed knife no longer available: not offered");
    /* without verified internal functions: Stage 3 behaviour (hot keys; state 5 cannot reach the armed item) */
    v = *gb;
    VSET(v, 5, P, K);
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_ARMED_NOT_SELECTABLE, "fallback (no internal calls): Stage 3 rule kept");
}

static void plan_to_tests(const cec_view *gb)
{
    cec_view v = *gb;
    cec_step s;
    VSET(v, 2, 0, 0);
    s = cec_plan_to(&v, K); CHECK(s.op == CEC_OP_SELECT && s.type == K, "plan: idle, want knife -> select");
    s = cec_plan_to(&v, CEC_WANT_MOVE); CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_ALREADY, "plan: idle, want move -> already");
    VSET(v, 3, K, 0);
    s = cec_plan_to(&v, K); CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_ALREADY, "plan: knife selected, want knife -> nothing");
    s = cec_plan_to(&v, P); CHECK(s.op == CEC_OP_SELECT && s.type == P, "plan: knife selected, want pistol -> select");
    s = cec_plan_to(&v, CEC_WANT_MOVE); CHECK(s.op == CEC_OP_DESELECT, "plan: knife selected, want move -> deselect (3->2)");
    VSET(v, 4, 0, K);
    s = cec_plan_to(&v, K); CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_ALREADY, "plan: knife armed, want knife -> nothing");
    s = cec_plan_to(&v, P); CHECK(s.op == CEC_OP_SELECT, "plan: knife armed, want pistol -> select (4->5, order kept)");
    s = cec_plan_to(&v, CEC_WANT_MOVE);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_MOVE_OVER_ARMED, "plan: knife armed, want move -> not reachable without a cancel");
    VSET(v, 5, P, K);
    s = cec_plan_to(&v, K); CHECK(s.op == CEC_OP_DESELECT, "plan: pistol over armed knife, want knife -> deselect (5->4)");
    s = cec_plan_to(&v, P); CHECK(s.why == CEC_WHY_ALREADY, "plan: pistol over armed knife, want pistol -> nothing");
    s = cec_plan_to(&v, CEC_WANT_MOVE); CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_MOVE_OVER_ARMED, "plan: 5 over knife, want move -> not reachable");
    v.armed_accion = CEC_ACCION_GOTO;
    VSET(v, 4, 0, 0);
    s = cec_plan_to(&v, CEC_WANT_MOVE); CHECK(s.why == CEC_WHY_ALREADY, "plan: walking (Goto armed), want move -> already");
    s = cec_plan_to(&v, K); CHECK(s.op == CEC_OP_SELECT, "plan: walking, want knife -> select (4->5, walk kept)");
    VSET(v, 5, K, 0);
    s = cec_plan_to(&v, CEC_WANT_MOVE); CHECK(s.op == CEC_OP_DESELECT, "plan: knife over a walk, want move -> deselect (5->4 Goto)");
    v = *gb;
    VSET(v, 2, 0, 0);
    v.slots[1].disponible = 0;
    s = cec_plan_to(&v, K); CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_UNAVAILABLE, "plan: knife unavailable -> nothing");
    s = cec_plan_to(&v, 0x25); CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_UNAVAILABLE, "plan: item outside the list -> nothing");
    v = *gb; v.toggle = 0x21;
    CHECK(cec_plan_to(&v, K).why == CEC_WHY_GUARD, "plan: highlighted item (+0xF84) that is neither selected nor armed -> refused");
    v = *gb; VSET(v, 3, K, 0); v.toggle = K;
    CHECK(cec_plan_to(&v, P).op == CEC_OP_SELECT, "plan: +0xF84 = the selected knife (normal) -> allowed");
    v = *gb; VSET(v, 4, 0, K); v.toggle = K;
    CHECK(cec_plan_to(&v, P).op == CEC_OP_SELECT, "plan: +0xF84 = the armed knife (normal) -> allowed");
    v = *gb; v.uflags = 0x10;
    CHECK(cec_plan_to(&v, K).why == CEC_WHY_GUARD, "plan: blocking unit flags -> refused");
    v = *gb; v.token = "PILOTO";
    CHECK(cec_plan_to(&v, K).why == CEC_WHY_GUARD, "plan: other commando (no list: the pilot) -> refused");
    v = *gb; v.gameplay = 0;
    CHECK(cec_plan_to(&v, K).why == CEC_WHY_GUARD, "plan: not gameplay -> refused");
    v = *gb; v.state = 1;
    CHECK(cec_plan_to(&v, K).why == CEC_WHY_GUARD, "plan: panel state 1 -> refused");
    /* multiplayer / mode guard */
    CHECK(cec_mode_allows_internal(0, 0, 0), "mode: single-player gameplay allowed");
    CHECK(!cec_mode_allows_internal(0xE, 0, 0) && !cec_mode_allows_internal(0xE, 0x1234, 0), "mode: 0xE (network game) excluded");
    CHECK(!cec_mode_allows_internal(0, 0x1234, 0), "mode: network session present -> excluded");
    CHECK(!cec_mode_allows_internal(0x11, 0, 0), "mode: 0x11 (not understood) excluded");
    CHECK(!cec_mode_allows_internal(1, 0, 0) && !cec_mode_allows_internal(4, 0, 0), "mode: menu / pause excluded");
    CHECK(!cec_mode_allows_internal(0, 0, 1), "mode: flag110 = 1 (input blocked) excluded");
}

/* test element identity: id and kind derived from the address (0 = ground) */
#define TID(e) ((e) ? (uint32_t)(e) + 7u : 0u)
#define TKIND(e) ((e) ? 1 : 0)

/* the DLL's sequence per evaluation: observe, target, decide, call, after_call */
static cec_step ctx_step(cec_ctx *c, cec_view *v, int cls, uint32_t elem, int rclick)
{
    cec_ctx_observe(c, v, 0x1000, rclick);
    cec_ctx_target(c, cls, elem, TID(elem), TKIND(elem));
    return cec_ctx_decide(c, v);
}

static void apply_step(cec_ctx *c, cec_view *v, cec_step s)
{
    /* game model for the two calls (F.11 E2/E3) */
    if (s.op == CEC_OP_SELECT) {
        if (v->state == 2) v->state = 3;
        else if (v->state == 4) v->state = 5;
        v->sel_type = s.type;
    } else if (s.op == CEC_OP_DESELECT) {
        v->sel_type = 0;
        v->state = v->state == 3 ? 2 : 4;
    }
    if (s.op != CEC_OP_NONE) cec_ctx_after_call(c, v, 1, 0);
}

/* a wheel step as the DLL does it: observe, the game applies the selection, after_call(by_wheel) */
static void wheel_to(cec_ctx *c, cec_view *v, int item)
{
    cec_ctx_observe(c, v, 0x1000, 0);
    if (item) { if (v->state == 2) v->state = 3; else if (v->state == 4) v->state = 5; v->sel_type = item; }
    cec_ctx_after_call(c, v, 1, 1);
}

/* Stage 5.6: the contextual Hand over bodies and the carrying guard */
/* Stage 5.6 (D117): over an eligible body (one action: the Hand) the wheel keeps the selection */
static void single_action_tests(const cec_view *gb)
{
    static const int states[][3] = {{3, CEC_ITEM_HAND, 0}, {5, CEC_ITEM_HAND, K}, {2, 0, 0}, {3, P, 0}, {4, 0, K}};
    int bad = 0;
    for (int internal = 0; internal < 2; internal++)
        for (unsigned i = 0; i < sizeof states / sizeof states[0]; i++)
            for (int steps = -2; steps <= 2; steps++) {
                if (!steps) continue;
                cec_view v = *gb;
                v.internal = internal;
                VSET(v, states[i][0], states[i][1], states[i][2]);
                v.single_action = CEC_ITEM_HAND;
                if (cec_plan_wheel(&v, steps, 0).decision != CEC_SKIP_SINGLE_ACTION) bad++;
            }
    CHECK(bad == 0, "single action: over an eligible body the wheel (up/down, every state, both modes) keeps the selection");
    cec_view v = *gb; v.internal = 1; VSET(v, 3, CEC_ITEM_HAND, 0);
    v.single_action = 0;
    cec_plan p = cec_plan_wheel(&v, 1, 0);
    CHECK(p.decision == CEC_SEND && TGT(p) == K, "single action: off the body the wheel cycles the weapons again (Hand -> knife)");
    v.single_action = CEC_ITEM_HAND; v.carrying = 1;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_CARRYING, "single action: carrying takes precedence (no selection)");
    CHECK(strcmp(cec_decision_name(CEC_SKIP_SINGLE_ACTION), "skip:single-action-context") == 0, "single action: decision named");
}

/* Stage 5.7: the shared targeted-weapon lists, parameterised over every commando (D119-D121) */
/* Stage 6.2: the Hand on objects (D133), first aid (D134) */
static void stage62_rule_tests(void)
{
    static const struct { uint32_t m; const char *n; } cases[] = {{1, "bomb"}, {2, "Zodiac"}, {4, "decoy"}, {8, "grenades"},
        {0x10, "SMG ammunition"}, {0x20, "rifle ammunition"}, {0x40, "trap"}, {0x80, "barrel"}};
    int ok = 1;
    for (unsigned i = 0; i < 8; i++) ok &= cec_hand_case(cases[i].m) && !strcmp(cec_hand_case(cases[i].m), cases[i].n);
    ok &= !cec_hand_case(0) && !cec_hand_case(0x41) && !cec_hand_case(0x100) && !cec_hand_case(0x101);
    CHECK(ok, "6.2 hand: exactly the single values the game's arrival switch handles (0x100 and two bits: nothing)");
    const uint32_t V = CEC_MEMBER_VISIBLES;
    CHECK(cec_hand_object_ok(0x141, 0, 0, V, 0, 0, 0x40), "6.2 hand: Sapper (0x141) on his placed trap (0x40)");
    CHECK(cec_hand_object_ok(0x141, 0, 0, V, 0, 0, 0x01), "6.2 hand: Sapper on a placed bomb (1)");
    CHECK(cec_hand_object_ok(0x02, 0, 0, V, 0, 0, 0x02), "6.2 hand: Marine (2) on the Zodiac (2)");
    CHECK(!cec_hand_object_ok(0x84, 0, 0, V, 0, 0, 0x40), "6.2 hand: Green Beret on a trap: not his (0x84 & 0x40 = 0)");
    CHECK(!cec_hand_object_ok(0x149, 0, 0, V, 0, 0, 0x101), "6.2 hand: AND with two bits (0x101): the game does nothing");
    CHECK(!cec_hand_object_ok(0x141, 0, 0, V, 0, 0x1234, 0x40) && !cec_hand_object_ok(0x141, 0, 0, V, 7, 0, 0x40) &&
          cec_hand_object_ok(0x141, 0, 0, 0xE, 0, 0, 0x40) && !cec_hand_object_ok(0x141, 0, CEC_FL_MUERTO, V, 0, 0, 0x40) &&
          !cec_hand_object_ok(0x141, 5, 0, V, 0, 0, 0x40),
          "6.2 hand: held, inside, dead (exploded) or the commando inside: no Hand; outside VISIBLES is normal for objects");
    CHECK(cec_aid_target_ok(2, 0, 0, 40, 100) && !cec_aid_target_ok(2, 0, 0, 100, 100) && !cec_aid_target_ok(1, 0, 0, 40, 100) &&
          !cec_aid_target_ok(2, CEC_FL_MUERTO, 0, 40, 100) && !cec_aid_target_ok(2, 0, 3, 40, 100) && !cec_aid_target_ok(2, 0, 0, 0, 100),
          "6.2 first aid: wounded living commando outside only (not unhurt, not a soldier, not dead, not inside)");
    CHECK(cec_friend_wheel(1, 0) == 1 && cec_friend_wheel(1, 0x01) == 1 && cec_friend_wheel(1, CEC_ITEM_FIRSTAID) == 0 &&
          cec_friend_wheel(0, CEC_ITEM_FIRSTAID) == 0 && cec_friend_wheel(0, 0) == -1,
          "6.2 first aid wheel: select / take away again / nothing (no weapon cycling over a friend)");
}

static void weapon_batch_tests(void)
{
    static const struct { const char *tok; int verified; int def; int items[4]; char keys[4]; } want[] = {
        {"COMANDO", 1, 0x07, {0x07, 0x01, 0}, {'X', 'G', 0}},
        {"LANCHERO", 1, 0x07, {0x07, 0x01, 0x48}, {'X', 'G', 'J'}},
        {"CONDUC", 1, 0x01, {0x01, 0x20, 0}, {'G', 'M', 0}},
        {"FRANCOT", 1, 0x01, {0x01, 0x0C, 0}, {'G', 'R', 0}},   /* Stage 6.1: verified, sniper rifle MIRILLA */
        {"ARTIFIC", 1, 0x01, {0x01, 0x06, 0}, {'G', 'E', 0}},   /* Stage 6.1: verified, grenade */
        {"ESPIA", 1, 0x23, {0x23, 0x01, 0x24, 0}, {'L', 'G', 'D', 0}}, /* Stage 6.1: verified; 6.2: insignia */
    };
    int bad = 0;
    for (unsigned w = 0; w < sizeof want / sizeof want[0]; w++) {
        cec_lists_allow_unverified(0);
        const cec_action_list *l = cec_list_for_token(want[w].tok);
        if (want[w].verified ? !l : l != NULL) { printf("  list %s: verified filter wrong\n", want[w].tok); bad++; }
        cec_lists_allow_unverified(1);
        l = cec_list_for_token(want[w].tok);
        int n = 0;
        while (n < 3 && want[w].items[n]) n++;
        if (!l || l->count != n || l->enemy_default != want[w].def || l->verified != want[w].verified ||
            l->body_default != CEC_ITEM_HAND) { printf("  list %s: shape wrong\n", want[w].tok); bad++; continue; }
        for (int i = 0; i < n; i++)
            if (l->actions[i].type != want[w].items[i] || l->actions[i].key != want[w].keys[i]) { printf("  list %s: item %d\n", want[w].tok, i); bad++; }
        if (cec_list_index(l, l->enemy_default) < 0) { printf("  list %s: default not in the list\n", want[w].tok); bad++; }

        /* the commando's knapsack holds the whole list, all available, plus the Hand */
        cec_view v;
        memset(&v, 0, sizeof v);
        v.gameplay = 1; v.ally_panel = 1; v.token = want[w].tok; v.state = 2; v.internal = 1;
        for (int i = 0; i < n; i++) { v.slots[i].type = want[w].items[i]; v.slots[i].disponible = 1; }
        v.slots[n].type = 0x0F; v.slots[n].disponible = 1; v.slot_count = n + 1;
        /* internal mode: up from Move visits every item in list order and wraps */
        int cur = 0;
        for (int k = 0; k < n + 1; k++) {
            cec_view u = v;
            if (cur) VSET(u, 3, cur, 0);
            cec_plan p = cec_plan_wheel(&u, 1, 0);
            int exp = want[w].items[(k) % n];
            if (n == 1 && cur) { if (p.decision != CEC_SKIP_NO_CHANGE) { printf("  %s: single item wrap\n", want[w].tok); bad++; } break; }
            if (TGT(p) != exp || p.op != CEC_OP_SELECT) { printf("  %s: step %d -> 0x%x (want 0x%x)\n", want[w].tok, k, TGT(p), exp); bad++; break; }
            cur = exp;
        }
        /* each item unavailable (no ammunition / disabled button folded into +0x2C by cec_int_view) is skipped */
        for (int x = 0; x < n && n > 1; x++) {
            cec_view u = v;
            u.slots[x].disponible = 0;
            for (int k = 0; k < n; k++) {
                VSET(u, k == x ? 2 : 3, k == x ? 0 : want[w].items[k], 0);
                cec_plan p = cec_plan_wheel(&u, 1, 0);
                if (p.decision == CEC_SEND && TGT(p) == want[w].items[x]) { printf("  %s: unavailable 0x%x offered\n", want[w].tok, want[w].items[x]); bad++; }
            }
        }
        /* hot-key mode (network game): items without a hot key (the rifle) are never offered */
        for (int k = -1; k < n; k++) {
            cec_view u = v; u.internal = 0;
            if (k >= 0) VSET(u, 3, want[w].items[k], 0);
            for (int st = -2; st <= 2; st++) {
                if (!st) continue;
                cec_plan p = cec_plan_wheel(&u, st, 0);
                if (p.decision == CEC_SEND && !l->actions[p.target].key) { printf("  %s: keyless item in hot-key mode\n", want[w].tok); bad++; }
            }
        }
        /* carrying (D114/D116) and a single-action context (D117) apply to every commando */
        {
            cec_view u = v; u.carrying = 1;
            if (cec_plan_wheel(&u, 1, 0).decision != CEC_SKIP_CARRYING) { printf("  %s: carrying\n", want[w].tok); bad++; }
            u = v; u.single_action = 0x0F;
            if (cec_plan_wheel(&u, -1, 0).decision != CEC_SKIP_SINGLE_ACTION) { printf("  %s: single\n", want[w].tok); bad++; }
        }
        /* context: over a living enemy the commando's default is selected (Move -> default), the wheel then cycles */
        {
            cec_ctx c;
            memset(&c, 0, sizeof c);
            cec_ctx_reset(&c);
            cec_view u = v;
            cec_step s = ctx_step(&c, &u, CEC_TGT_ENEMY_ALIVE, 0x400, 0);
            if (s.op != CEC_OP_SELECT || s.type != want[w].def) { printf("  %s: enemy default %d/0x%x\n", want[w].tok, s.op, s.type); bad++; }
            u.slots[cec_list_index(l, want[w].def)].disponible = 0;
            memset(&c, 0, sizeof c); cec_ctx_reset(&c);
            s = ctx_step(&c, &u, CEC_TGT_ENEMY_ALIVE, 0x400, 0);
            if (s.op != CEC_OP_NONE) { printf("  %s: unavailable default still selected\n", want[w].tok); bad++; }
        }
        /* Stage 6.1 (D125): a body -> the Hand for every commando whose unit carries (hand_target, decided by the
         * game's unit bit at runtime); without it nothing is selected */
        {
            cec_ctx c;
            memset(&c, 0, sizeof c);
            cec_ctx_reset(&c);
            cec_view u = v;
            u.hand_target = 1;
            cec_step s = ctx_step(&c, &u, CEC_TGT_ENEMY_DEAD, 0x401, 0);
            if (s.op != CEC_OP_SELECT || s.type != CEC_ITEM_HAND) { printf("  %s: body -> Hand %d/0x%x\n", want[w].tok, s.op, s.type); bad++; }
            memset(&c, 0, sizeof c); cec_ctx_reset(&c);
            u.hand_target = 0;
            s = ctx_step(&c, &u, CEC_TGT_ENEMY_DEAD, 0x401, 0);
            if (s.op != CEC_OP_NONE) { printf("  %s: body without carrying bit selected 0x%x\n", want[w].tok, s.type); bad++; }
        }
    }
    cec_lists_allow_unverified(0);
    CHECK(bad == 0, "5.7 weapons: six commandos (lists, verified filter, full cycle, unavailable skipped, keyless rifle "
                    "only internal, carrying/single-action guards, enemy default) - parameterised");
    CHECK(cec_list_for_token("FRANCOT") && cec_list_for_token("ARTIFIC") && cec_list_for_token("ESPIA") &&
          !cec_list_for_token("PILOTO") && cec_list_for_token("CONDUC"),
          "6.1 weapons: all six commandos verified and on by default, unknown tokens unsupported");
    CHECK(cec_list_at(6) == NULL && cec_list_at(0) && strcmp(cec_list_at(0)->token, "COMANDO") == 0, "5.7 weapons: registry of six");
}

/* Stage 5.7: Hand on a deployed decoy (the Hand's own element test, D120) */
static void hand_decoy_tests(const cec_view *gb)
{
    CHECK(cec_hand_decoy_ok(0x84, 1, 0x101, 0x1A, 0, 0, 0x4), "decoy: Green Beret (+0x308 0x84) + visible decoy (+0x238 4) -> Hand");
    CHECK(!cec_hand_decoy_ok(0x02, 1, 0x101, 0x1A, 0, 0, 0x4), "decoy: Marine (+0x308 0x2) -> no");
    CHECK(!cec_hand_decoy_ok(0x84, 1, 0x101, 0x0A, 0, 0, 0x4), "decoy: not in VISIBLES -> no");
    CHECK(!cec_hand_decoy_ok(0x84, 1, 0x101, 0x1A, 0x55, 0, 0x4), "decoy: inside a building/vehicle -> no");
    CHECK(!cec_hand_decoy_ok(0x84, 1, 0x101, 0x1A, 0, 0x3021018, 0x4), "decoy: held -> no");
    CHECK(!cec_hand_decoy_ok(0x84, 1, 0x1101, 0x1A, 0, 0, 0x4), "decoy: destroyed (FL_MUERTO) -> no");
    CHECK(!cec_hand_decoy_ok(0x84, 1, 0x1, 0x1A, 0, 0, 0x4), "decoy: not a decoy (no FL_VIS_SENUELO) -> no");
    CHECK(!cec_hand_decoy_ok(0x84, 2, 0x101, 0x1A, 0, 0, 0x4), "decoy: not a ClassBicho -> no");
    cec_ctx c;
    memset(&c, 0, sizeof c);
    cec_ctx_reset(&c);
    cec_view v = *gb;
    v.internal = 1; v.hand_target = 1;
    VSET(v, 2, 0, 0);
    cec_step s = ctx_step(&c, &v, CEC_TGT_DECOY, 0x700, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == CEC_ITEM_HAND, "decoy: Move over his decoy -> the Hand");
    apply_step(&c, &v, s);
    CHECK(ctx_step(&c, &v, CEC_TGT_DECOY, 0x700, 0).op == CEC_OP_NONE, "decoy: staying -> nothing (never executes)");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_DESELECT, "decoy: leaving to ground -> own Hand undone");
    apply_step(&c, &v, s);
    v.hand_target = 0;
    CHECK(ctx_step(&c, &v, CEC_TGT_DECOY, 0x700, 0).op == CEC_OP_NONE, "decoy: not eligible -> original (nothing)");
    v.hand_target = 1; v.single_action = CEC_ITEM_HAND; VSET(v, 3, CEC_ITEM_HAND, 0);
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_SINGLE_ACTION && cec_plan_wheel(&v, -1, 0).decision == CEC_SKIP_SINGLE_ACTION,
          "decoy: the wheel keeps the Hand (on/off is never selected by the wheel: it would switch at once)");
    v.carrying = 1; VSET(v, 2, 0, 0); v.single_action = 0;
    memset(&c, 0, sizeof c); cec_ctx_reset(&c);
    CHECK(ctx_step(&c, &v, CEC_TGT_DECOY, 0x700, 0).op == CEC_OP_NONE, "decoy: carrying a body -> nothing");
}

/* Stage 5.6 refinement (D116): the wheel selects nothing while the commando carries a body */
static void carry_wheel_tests(const cec_view *gb)
{
    CHECK(cec_carry_active(1, 3), "carry guard: carry order carrying (phase 3) -> on");
    CHECK(cec_carry_active(1, 2), "carry guard: carry order lifting (phase 2) -> on");
    CHECK(cec_carry_active(1, 1), "carry guard: carry order just activated (phase 1) -> on");
    CHECK(!cec_carry_active(1, 0), "carry guard: carry order finished (phase 0) -> off");
    CHECK(!cec_carry_active(0, 3), "carry guard: no carry order -> off (normal controls)");
    static const int states[][3] = {{2, 0, 0}, {3, K, 0}, {3, P, 0}, {4, 0, K}, {5, P, K}, {3, CEC_ITEM_HAND, 0}};
    int bad = 0;
    for (int internal = 0; internal < 2; internal++)
        for (unsigned i = 0; i < sizeof states / sizeof states[0]; i++)
            for (int steps = -3; steps <= 3; steps++) {
                if (!steps) continue;
                cec_view v = *gb;
                v.internal = internal;
                VSET(v, states[i][0], states[i][1], states[i][2]);
                v.carrying = 1;
                cec_plan p = cec_plan_wheel(&v, steps, 0);
                if (p.decision != CEC_SKIP_CARRYING) bad++;
                p = cec_plan_wheel(&v, steps, K); /* an in-flight hot key (Stage 3 mode) changes nothing */
                if (p.decision != CEC_SKIP_CARRYING) bad++;
            }
    CHECK(bad == 0, "carry guard: wheel up/down (1-3 steps) in every panel state, internal and hot-key mode -> nothing selected");
    CHECK(strcmp(cec_decision_name(CEC_SKIP_CARRYING), "skip:carrying-a-body") == 0, "carry guard: decision named in the log");
    cec_view v = *gb;
    v.internal = 1;
    VSET(v, 2, 0, 0);
    v.carrying = 1;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_CARRYING, "carry guard: Move while carrying, wheel -> nothing");
    v.carrying = 0;
    cec_plan p = cec_plan_wheel(&v, 1, 0);
    CHECK(p.decision == CEC_SEND && TGT(p) == K, "carry guard: body put down -> the wheel cycles again (Move -> knife)");
    /* a commando the wheel does not support stays original (no list), carrying or not */
    v.token = "PILOTO";
    v.carrying = 1;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_UNSUPPORTED_COMMANDO, "carry guard: unsupported commando -> original (no wheel)");
    /* automatic selection: nothing while carrying, over any target (D114), and it resumes afterwards */
    {
        cec_ctx c; memset(&c, 0, sizeof c); cec_ctx_reset(&c);
        cec_view u = *gb; u.internal = 1; VSET(u, 2, 0, 0); u.carrying = 1; u.hand_target = 1;
        static const int cls[] = {CEC_TGT_ENEMY_ALIVE, CEC_TGT_ENEMY_DEAD, CEC_TGT_GROUND};
        int moved = 0;
        for (int r = 0; r < 3; r++)
            for (unsigned i = 0; i < 3; i++) if (ctx_step(&c, &u, cls[i], 0x400 + i, 0).op != CEC_OP_NONE) moved++;
        CHECK(moved == 0, "carry guard: living enemy / body / ground while carrying -> no automatic selection");
        u.carrying = 0; u.hand_target = 0;
        cec_step s = ctx_step(&c, &u, CEC_TGT_ENEMY_ALIVE, 0x400, 0);
        CHECK(s.op == CEC_OP_SELECT && s.type == K, "carry guard: after the drop, a living enemy -> knife again");
    }
}

static void hand_tests(const cec_view *gb)
{
    enum { BODY = 0x300, EN = 0x400, H = CEC_ITEM_HAND };
    CHECK(cec_hand_body_ok(1, 0x500, 0x500, 1, 0), "hand: finder body = eligible enemy body, not carried -> ok");
    CHECK(!cec_hand_body_ok(0, 0x500, 0x500, 1, 0), "hand: commando cannot carry (+0x304 bit 0x20 clear) -> no");
    CHECK(!cec_hand_body_ok(1, 0, 0x500, 1, 0), "hand: the game's finder returns nothing here -> no");
    CHECK(!cec_hand_body_ok(1, 0x600, 0x500, 1, 0), "hand: the finder returns another body (frontmost differs) -> no");
    CHECK(!cec_hand_body_ok(1, 0x500, 0, 1, 0), "hand: the conservative rule rejected it (hidden / in a building) -> no");
    CHECK(!cec_hand_body_ok(1, 0x500, 0x500, 2, 0), "hand: not an enemy soldier's body -> no");
    CHECK(!cec_hand_body_ok(1, 0x500, 0x500, 1, 0x3021018), "hand: carried (+0x134 set) -> no");
    CHECK(cec_list_index(cec_list_for_token("COMANDO"), H) < 0, "hand: the Hand is not in the wheel cycle");

    cec_ctx c;
    cec_view v = *gb;
    cec_step s;
    memset(&c, 0, sizeof c);
    cec_ctx_reset(&c);
    v.hand_target = 1;
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_DEAD, BODY, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == H, "hand: Move + eligible body -> select the Hand");
    apply_step(&c, &v, s);
    CHECK(v.state == 3 && v.sel_type == H && c.owner == CEC_OWN_AUTO, "hand: 2 -> 3, Hand, owned by the context");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_DEAD, BODY, 0);
    CHECK(s.op == CEC_OP_NONE, "hand: still on the body -> nothing");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_DESELECT, "hand: leaving to ground -> own Hand undone (Move)");
    apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_DEAD, BODY, 0); apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, EN, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "hand: body -> living enemy -> knife replaces the own Hand");
    apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_DEAD, BODY, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == H, "hand: living enemy -> body -> the own knife becomes the Hand");
    apply_step(&c, &v, s);
    /* an ineligible body (hidden, carried, another body in front): original behaviour, own selection undone */
    v.hand_target = 0;
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_DEAD, BODY + 1, 0);
    CHECK(s.op == CEC_OP_DESELECT, "hand: ineligible body -> the own Hand undone, nothing offered");
    apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_DEAD, BODY + 1, 0);
    CHECK(s.op == CEC_OP_NONE && v.state == 2, "hand: ineligible body in Move -> nothing (original)");
    v.hand_target = 1;
    /* Hand unusable (slot not available) */
    {
        cec_view u = v;
        for (int i = 0; i < u.slot_count; i++) if (u.slots[i].type == H) u.slots[i].disponible = 0;
        cec_ctx c2; memset(&c2, 0, sizeof c2); cec_ctx_reset(&c2);
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_DEAD, BODY, 0);
        CHECK(s.op == CEC_OP_NONE, "hand: Hand slot not available -> nothing");
    }
    /* the player's explicit selection is kept */
    {
        cec_ctx c2; memset(&c2, 0, sizeof c2); cec_ctx_reset(&c2);
        cec_view u = v; VSET(u, 2, 0, 0);
        ctx_step(&c2, &u, CEC_TGT_GROUND, 0, 0);
        VSET(u, 3, P, 0); /* the player pressed G */
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_DEAD, BODY, 0);
        CHECK(s.op == CEC_OP_NONE && u.sel_type == P, "hand: the player's pistol over a body -> kept");
    }
    /* armed knife: the Hand over it only when its order is positively finished (K1 verdict) */
    {
        cec_ctx c2; memset(&c2, 0, sizeof c2); cec_ctx_reset(&c2);
        cec_view u = v; VSET(u, 4, 0, K);
        u.armed_done = 0;
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_DEAD, BODY, 0);
        CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_ARMED_BUSY, "hand: armed knife still busy (approach/stab) -> no Hand");
        u.armed_done = 1;
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_DEAD, BODY, 0);
        CHECK(s.op == CEC_OP_SELECT && s.type == H, "hand: armed knife finished (stab done) -> Hand over it (4 -> 5, no cancel)");
        apply_step(&c2, &u, s);
        CHECK(u.state == 5 && u.armed_type == K && u.sel_type == H, "hand: knife stays armed underneath");
        s = ctx_step(&c2, &u, CEC_TGT_GROUND, 0, 0);
        CHECK(s.op == CEC_OP_DESELECT, "hand: off the body -> own Hand undone (5 -> 4, back to the armed knife)");
        apply_step(&c2, &u, s);
        CHECK(u.state == 4 && u.armed_type == K, "hand: the knife is armed again (K1 decides as before)");
        VSET(u, 4, 0, P); u.armed_done = 1;
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_DEAD, BODY, 0);
        CHECK(s.op == CEC_OP_NONE, "hand: armed pistol (explicit) -> no Hand");
        VSET(u, 4, 0, H); u.armed_done = 0;
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_DEAD, BODY, 0);
        CHECK(s.op == CEC_OP_NONE, "hand: Hand already armed (walking to the body) -> nothing");
        s = ctx_step(&c2, &u, CEC_TGT_GROUND, 0, 0);
        CHECK(s.op == CEC_OP_NONE, "hand: armed Hand + ground -> nothing (the pickup walk is never cancelled)");
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_ALIVE, EN, 0);
        CHECK(s.op == CEC_OP_NONE, "hand: armed Hand + living enemy -> no knife over it");
    }
    /* carrying: nothing automatic anywhere */
    {
        cec_ctx c2; memset(&c2, 0, sizeof c2); cec_ctx_reset(&c2);
        cec_view u = v; VSET(u, 4, 0, 0);
        u.carrying = 1;
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_ALIVE, EN, 0);
        CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_CARRYING, "carry: living enemy -> no automatic knife");
        s = ctx_step(&c2, &u, CEC_TGT_ENEMY_DEAD, BODY, 0);
        CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_CARRYING, "carry: another body -> no Hand");
        s = ctx_step(&c2, &u, CEC_TGT_GROUND, 0, 0);
        CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_CARRYING, "carry: ground -> nothing");
        VSET(u, 5, K, 0); /* the player pressed X while carrying */
        s = ctx_step(&c2, &u, CEC_TGT_GROUND, 0, 0);
        CHECK(s.op == CEC_OP_NONE, "carry: the player's X while carrying is kept (original)");
    }
    CHECK(strcmp(cec_why_name(CEC_WHY_CARRYING), "carrying-a-body") == 0 &&
          strcmp(cec_why_name(CEC_WHY_ARMED_BUSY), "armed-order-not-finished") == 0, "hand: why names");
}

static void memory_tests(const cec_view *gb)
{
    cec_ctx c;
    cec_view v = *gb;
    cec_step s;
    enum { A = 0x100, B = 0x200 };
    memset(&c, 0, sizeof c);
    c.memory_on = 1;
    cec_ctx_reset(&c);
    CHECK(c.memory_on == 1, "mem: reset keeps the configuration");
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0); apply_step(&c, &v, s);
    CHECK(v.sel_type == K, "mem: enemy A -> knife (default)");
    wheel_to(&c, &v, P);
    CHECK(v.sel_type == P && cec_ctx_memory_count(&c) == 1, "mem: wheel on A -> pistol, remembered for A");
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_DESELECT, "mem: A's silhouette lost (pointer moved) -> ground -> Move (the pistol is not kept over terrain)");
    apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == P, "mem: back on A -> pistol restored");
    apply_step(&c, &v, s);
    CHECK(c.owner == CEC_OWN_AUTO && c.mem_restored, "mem: the restored pistol is automatic (undone on terrain like the knife)");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, B, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "mem: a different enemy B -> knife (default, not the pistol)");
    apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == P, "mem: A again -> pistol (directly from B's knife)");
    apply_step(&c, &v, s);
    /* object reuse: same address, different id */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(s.op == CEC_OP_NONE, "mem: still A -> nothing to do");
    cec_ctx_observe(&c, &v, 0x1000, 0);
    cec_ctx_target(&c, CEC_TGT_ENEMY_ALIVE, A, TID(A) + 1, 1);
    s = cec_ctx_decide(&c, &v);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "mem: same address but another element id (object reused) -> knife, memory not applied");
    apply_step(&c, &v, s);
    /* wheel back to the default forgets */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0); apply_step(&c, &v, s);
    CHECK(v.sel_type == P, "mem: A -> pistol");
    wheel_to(&c, &v, K);
    CHECK(cec_ctx_memory_count(&c) == 0, "mem: wheel back to the knife on A -> nothing remembered");
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0); apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "mem: A after the wheel returned to the default -> knife");
    apply_step(&c, &v, s);
    /* right-click on A clears A's memory */
    wheel_to(&c, &v, P);
    CHECK(cec_ctx_memory_count(&c) == 1, "mem: pistol remembered for A again");
    {
        cec_ctx c2 = c;
        cec_view v2 = v;
        VSET(v2, 2, 0, 0); /* a right-click made elsewhere (e.g. on terrain just after leaving A) */
        s = ctx_step(&c2, &v2, CEC_TGT_ENEMY_ALIVE, A, 1);
        CHECK(s.why == CEC_WHY_PLAYER_LOCK && cec_ctx_memory_count(&c2) == 1,
              "mem: right-click not on A (still A's evaluation) -> lock, A's memory kept");
    }
    VSET(v, 2, 0, 0); /* the player's right-click on A deselects */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 1 | CEC_RCLICK_ON_TARGET);
    CHECK(s.why == CEC_WHY_PLAYER_LOCK && cec_ctx_memory_count(&c) == 0, "mem: right-click on A -> lock, A's memory cleared");
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "mem: back on A after the right-click -> knife");
    apply_step(&c, &v, s);
    /* death / disappearance reported by the caller */
    wheel_to(&c, &v, P);
    cec_ctx_forget(&c, A, TID(A));
    CHECK(cec_ctx_memory_count(&c) == 0, "mem: A dead or gone (caller) -> forgotten");
    /* panel change (load, restart, other commando) clears everything */
    wheel_to(&c, &v, P);
    CHECK(cec_ctx_memory_count(&c) == 1, "mem: remembered again");
    cec_ctx_observe(&c, &v, 0x2000, 0);
    CHECK(cec_ctx_memory_count(&c) == 0 && c.memory_on, "mem: new panel object -> memory cleared, configuration kept");
    /* gameplay ended (caller) */
    cec_ctx_reset(&c); VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0); apply_step(&c, &v, s); wheel_to(&c, &v, P);
    cec_ctx_forget_all(&c);
    CHECK(cec_ctx_memory_count(&c) == 0, "mem: forget_all (gameplay ended) -> empty");
    /* the remembered pistol unavailable -> default knife */
    cec_ctx_reset(&c); VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0); apply_step(&c, &v, s); wheel_to(&c, &v, P);
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0); apply_step(&c, &v, s);
    v.slots[0].disponible = 0;
    for (int i = 0; i < v.slot_count; i++) if (v.slots[i].type == P) v.slots[i].disponible = 0;
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "mem: remembered pistol not available -> knife");
    v = *gb;
    /* capacity: least recently used replaced */
    cec_ctx_reset(&c); VSET(v, 2, 0, 0);
    for (int i = 0; i < CEC_CTX_MEMORY + 1; i++) {
        cec_ctx_pointer_moved(&c);
        s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, 0x1000 + 0x10 * (unsigned)i, 0); apply_step(&c, &v, s);
        wheel_to(&c, &v, P);
        cec_ctx_pointer_moved(&c);
        s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0); apply_step(&c, &v, s);
    }
    CHECK(cec_ctx_memory_count(&c) == CEC_CTX_MEMORY, "mem: at most CEC_CTX_MEMORY entries");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, 0x1000, 0);
    CHECK(s.type == K, "mem: the oldest entry was replaced -> knife for that enemy");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, 0x1000 + 0x10 * CEC_CTX_MEMORY, 0);
    CHECK(s.type == P, "mem: the newest entry is kept -> pistol");
    /* explicit choices over terrain are not target memory */
    cec_ctx_reset(&c); VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    wheel_to(&c, &v, P);
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(cec_ctx_memory_count(&c) == 0 && c.owner == CEC_OWN_PLAYER && s.op == CEC_OP_NONE,
          "mem: wheel choice over terrain = explicit choice (kept as the player's), not remembered for any enemy");
    /* hot key over an enemy: the player's choice, not target memory */
    cec_ctx_reset(&c); VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0); apply_step(&c, &v, s);
    VSET(v, 3, P, 0); /* the player pressed G */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(cec_ctx_memory_count(&c) == 0 && c.owner == CEC_OWN_PLAYER, "mem: hot key over an enemy -> the player's choice, not remembered");
    /* memory disabled: 4.3 behaviour */
    memset(&c, 0, sizeof c); cec_ctx_reset(&c); VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0); apply_step(&c, &v, s); wheel_to(&c, &v, P);
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0); apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, A, 0);
    CHECK(cec_ctx_memory_count(&c) == 0 && s.type == K, "mem: disabled -> nothing remembered, knife on A (Stage 4.3 behaviour)");
}

static void context_tests(const cec_view *gb)
{
    cec_ctx c;
    cec_view v = *gb;
    cec_step s;
    enum { E1 = 0x100, E2 = 0x200, F1 = 0x300, B1 = 0x400 };
    cec_ctx_reset(&c);
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_ALREADY, "ctx: ground, idle -> Move already");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "ctx: hover enemy -> knife selected automatically");
    apply_step(&c, &v, s);
    CHECK(c.owner == CEC_OWN_AUTO && v.state == 3, "ctx: the knife selection is the DLL's (auto)");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: same enemy -> no repeated call");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_DESELECT, "ctx: back on ground -> own knife undone (Move)");
    apply_step(&c, &v, s);
    CHECK(v.state == 2 && c.owner == CEC_OWN_NONE, "ctx: movement mode again");
    s = ctx_step(&c, &v, CEC_TGT_INTERFACE, 0, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_NO_CONTEXT, "ctx: interface -> nothing automatic");

    /* player key: never overridden until consumed */
    VSET(v, 3, P, 0); /* the player pressed G */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_PLAYER_LOCK && c.owner == CEC_OWN_PLAYER, "ctx: player's G is kept over an enemy");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_PLAYER_LOCK, "ctx: player's G is kept over ground too");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: ... and over another enemy");
    VSET(v, 4, 0, P); /* the player's click armed the pistol */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(c.lock == CEC_LOCK_NONE && s.op == CEC_OP_NONE && s.why == CEC_WHY_ARMED_CHOICE,
          "ctx: after the click (consumed) the armed pistol is the player's choice: no knife over it on the next enemy");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_ARMED_CHOICE, "ctx: ... nor on another enemy");
    /* the knife over the armed pistol made by the DLL is only possible from an earlier automatic state; model it */
    VSET(v, 5, K, P);
    c.state = 5; c.sel = K; c.armed = P; c.owner = CEC_OWN_AUTO;
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_DESELECT, "ctx: ground: Move not reachable over the pistol, own knife undone (back to the armed pistol)");
    apply_step(&c, &v, s);
    CHECK(v.state == 4 && v.armed_type == P, "ctx: back to the armed pistol (order kept)");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_MOVE_OVER_ARMED && v.state == 4, "ctx: armed pistol on ground: limitation reported, nothing done");

    /* right-click applied by the game one pass after the button-down (runtime, 4.3.4): the caller keeps the flag set
     * until observe reports the change */
    cec_ctx_reset(&c);
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    apply_step(&c, &v, s);
    CHECK(cec_ctx_observe(&c, &v, 0x1000, 1) == 0, "ctx: right-button down, game has not applied it yet: no change reported (flag kept)");
    VSET(v, 2, 0, 0); /* the game applies the right-click */
    CHECK(cec_ctx_observe(&c, &v, 0x1000, 1) == 1 && c.lock == CEC_LOCK_TARGET, "ctx: change seen with the kept flag -> target lock");
    cec_ctx_target(&c, CEC_TGT_ENEMY_ALIVE, E1, TID(E1), TKIND(E1));
    s = cec_ctx_decide(&c, &v);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_PLAYER_LOCK, "ctx: delayed right-click on the soldier -> knife not re-selected");

    /* right-click respected for the current target */
    cec_ctx_reset(&c);
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    apply_step(&c, &v, s);
    VSET(v, 2, 0, 0); /* player's right-click deselected */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 1);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_PLAYER_LOCK, "ctx: right-click on the same enemy -> knife not re-selected");
    /* a second soldier walks under the still pointer (runtime 4.3.4: the patrol's partner) */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_PLAYER_LOCK, "ctx: right-click, another soldier under the still pointer -> not re-selected");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_PLAYER_LOCK, "ctx: ... ground under the still pointer -> still locked");
    cec_ctx_pointer_moved(&c); /* the player moves the pointer */
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_PLAYER_LOCK, "ctx: ... moved within the same ground target -> still locked");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(s.op == CEC_OP_SELECT, "ctx: player moved to another enemy -> knife offered again");
    apply_step(&c, &v, s);

    /* wheel choice kept for the target, then the context applies */
    VSET(v, 3, P, 0);
    cec_ctx_after_call(&c, &v, 1, 1);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_WHEEL, "ctx: wheel to pistol on this enemy is kept");
    /* the soldier walks away from under the still pointer (runtime 4.3.4): ground, then his partner */
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_WHEEL, "ctx: wheel pistol, soldier walks away from the still pointer -> kept");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_WHEEL, "ctx: ... another soldier walks under it -> still kept");
    cec_ctx_pointer_moved(&c); /* the player moves the pointer */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_WHEEL, "ctx: ... moved within the same target -> still kept");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "ctx: player moved to another enemy -> its default (knife)");
    apply_step(&c, &v, s);

    /* wheel choice made on ground (no automatic default): an explicit choice, never undone by a later target change
     * (runtime 4.3.4: the commando walked under the still pointer and the wheel's knife was undone) */
    cec_ctx_reset(&c);
    VSET(v, 4, 0, 0); /* plain walk */
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    VSET(v, 5, K, 0);
    cec_ctx_after_call(&c, &v, 1, 1); /* wheel -> knife over the walk */
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_SELECTED_COMMANDO, F1, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: wheel knife on ground, own commando walks under the pointer -> kept");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: ... and back on ground -> still kept");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: ... and on an enemy -> kept (not replaced)");
    VSET(v, 3, K, 0); /* the walk ended (5 -> 3): still the player's */
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: walk ended, the wheel's knife stays selected on ground");
    VSET(v, 2, 0, 0); /* player cleared it */
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "ctx: after it is cleared, the automatic selection works again");
    apply_step(&c, &v, s);
    /* wheel on a commando target (no default): same */
    cec_ctx_reset(&c);
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_SELECTED_COMMANDO, F1, 0);
    VSET(v, 3, K, 0);
    cec_ctx_after_call(&c, &v, 1, 1);
    cec_ctx_pointer_moved(&c);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_NONE && c.owner == CEC_OWN_PLAYER, "ctx: wheel knife over the own commando, player moves to ground -> kept (player's)");
    /* restore the state the next checks start from: the DLL's own knife on enemy E1 */
    cec_ctx_reset(&c);
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    apply_step(&c, &v, s);

    /* other classes: only the DLL's own selection is undone */
    s = ctx_step(&c, &v, CEC_TGT_FRIENDLY_COMMANDO, F1, 0);
    CHECK(s.op == CEC_OP_DESELECT, "ctx: friendly commando -> own knife undone (original interaction)");
    apply_step(&c, &v, s);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_DEAD, B1, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_NO_DEFAULT, "ctx: body -> nothing (original behaviour)");
    s = ctx_step(&c, &v, CEC_TGT_UNKNOWN, 0x500, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: unknown -> nothing");
    VSET(v, 3, P, 0); /* player's G */
    s = ctx_step(&c, &v, CEC_TGT_BUILDING, 0x600, 0);
    CHECK(s.op == CEC_OP_NONE, "ctx: building with the player's pistol -> kept");

    /* walking (Goto armed) */
    cec_ctx_reset(&c);
    v = *gb;
    v.armed_accion = CEC_ACCION_GOTO;
    VSET(v, 4, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_SELECT && s.type == K, "ctx: walking, hover enemy -> knife over the walk (4->5)");
    apply_step(&c, &v, s);
    VSET(v, 3, K, 0); /* the walk ended: the game disarmed 5->3 under the selection */
    v.armed_accion = 0;
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE && c.owner == CEC_OWN_AUTO, "ctx: walk ended under the knife: still the DLL's knife");
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    CHECK(s.op == CEC_OP_DESELECT, "ctx: ... undone on ground");

    /* refused call is not repeated for the same target */
    cec_ctx_reset(&c);
    v = *gb;
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    cec_ctx_after_call(&c, &v, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_TRIED, "ctx: refused by the game -> not repeated on this target");
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E2, 0);
    CHECK(s.op == CEC_OP_SELECT, "ctx: new target -> tried again");

    /* panel replaced (load, restart, other commando) with a selection of unknown origin */
    cec_ctx_reset(&c);
    VSET(v, 3, P, 0);
    cec_ctx_observe(&c, &v, 0x2000, 0);
    cec_ctx_target(&c, CEC_TGT_GROUND, 0, 0, 0);
    s = cec_ctx_decide(&c, &v);
    CHECK(s.op == CEC_OP_NONE && c.owner == CEC_OWN_PLAYER, "ctx: new panel with a selection -> treated as the player's");
    VSET(v, 2, 0, 0);
    s = ctx_step(&c, &v, CEC_TGT_GROUND, 0, 0);
    cec_ctx_observe(&c, &v, 0x3000, 0);
    CHECK(c.subif == 0x3000 && c.owner == CEC_OWN_NONE, "ctx: panel change resets the tracking");
    /* knife unavailable: no default */
    v = *gb;
    v.slots[1].disponible = 0;
    cec_ctx_reset(&c);
    s = ctx_step(&c, &v, CEC_TGT_ENEMY_ALIVE, E1, 0);
    CHECK(s.op == CEC_OP_NONE && s.why == CEC_WHY_NO_DEFAULT, "ctx: knife unavailable -> no automatic selection (no pistol guess)");
}

/* Stage 4.5 K1 (experimental idle knife disarm): pure decision, every state of the knife order */
static void k1_tests(void)
{
    cec_k1_in base = {0};
    base.enabled = 1; base.state = 4; base.armed_type = 7; base.knife_order = 1;
    base.over_terrain = 1; base.stable = 1; base.origin = CEC_K1_ORIGIN_AUTO;
    cec_k1_in k;
#define K1(field_set, want, msg) do { k = base; field_set; int w = cec_k1_decide(&k); \
        CHECK(w == (want), "K1 %s: got %s", msg, cec_k1_why_name(w)); } while (0)
    /* completed states */
    K1((k.phase = 2, k.arrived = 1), CEC_K1_DISARM_ARRIVED, "auto knife walk arrived -> disarm");
    K1((k.phase = 1, k.saw_stab = 1), CEC_K1_DISARM_ATTACK_DONE, "auto stab completed -> disarm");
    K1((k.phase = 1), CEC_K1_DISARM_TARGET_LOST, "auto order ended without a stab -> disarm");
    /* never while the order is active or uncertain */
    K1((k.phase = 3, k.target = 0x1000), CEC_K1_APPROACHING, "approaching its target");
    K1((k.phase = 3, k.target = 0x1000, k.over_terrain = 1), CEC_K1_APPROACHING, "approaching, pointer on terrain");
    K1((k.phase = 5, k.target = 0x1000, k.saw_stab = 1), CEC_K1_ATTACKING, "stab animation");
    K1((k.phase = 2, k.path = 1), CEC_K1_WALKING, "walking to the point");
    K1((k.phase = 2, k.path = 1, k.arrived = 1), CEC_K1_WALKING, "arrived flag but path still active");
    K1((k.phase = 2), CEC_K1_NOT_ARRIVED, "temporarily stationary / unreachable destination (not arrived)");
    K1((k.phase = 1, k.target = 0x1000), CEC_K1_UNKNOWN_PHASE, "phase 1 with a target (not the game's idle form)");
    K1((k.phase = 4), CEC_K1_UNKNOWN_PHASE, "unknown phase");
    K1((k.phase = 0), CEC_K1_CANCELLED, "already cancelled: the game disarms");
    /* panel and order identity */
    K1((k.phase = 1, k.saw_stab = 1, k.state = 5), CEC_K1_SELECTED_OVER, "pistol selected over the knife (state 5)");
    K1((k.phase = 1, k.saw_stab = 1, k.state = 3), CEC_K1_NOT_ARMED_KNIFE, "nothing armed");
    K1((k.phase = 1, k.saw_stab = 1, k.armed_type = 1), CEC_K1_NOT_ARMED_KNIFE, "pistol armed");
    K1((k.phase = 1, k.saw_stab = 1, k.knife_order = 0), CEC_K1_NOT_KNIFE_ORDER, "active order is another one");
    /* context */
    K1((k.phase = 2, k.arrived = 1, k.over_terrain = 0), CEC_K1_NOT_TERRAIN, "pointer on an enemy/object/interface");
    K1((k.phase = 2, k.arrived = 1, k.player_lock = 1), CEC_K1_PLAYER_LOCK, "player lock (key choice / right-click)");
    /* explicit choices: consumed only by a completed stab */
    K1((k.phase = 2, k.arrived = 1, k.origin = CEC_K1_ORIGIN_EXPLICIT), CEC_K1_EXPLICIT, "explicit knife walk arrived: kept");
    K1((k.phase = 1, k.origin = CEC_K1_ORIGIN_EXPLICIT), CEC_K1_EXPLICIT, "explicit knife, target lost: kept");
    K1((k.phase = 1, k.saw_stab = 1, k.origin = CEC_K1_ORIGIN_EXPLICIT), CEC_K1_DISARM_ATTACK_DONE, "explicit knife used for a completed stab: consumed");
    K1((k.phase = 2, k.arrived = 1, k.origin = CEC_K1_ORIGIN_UNKNOWN), CEC_K1_EXPLICIT, "unknown origin treated as explicit");
    /* stability and the switch */
    K1((k.phase = 2, k.arrived = 1, k.stable = 0), CEC_K1_UNSTABLE, "first observation only");
    K1((k.phase = 2, k.arrived = 1, k.enabled = 0), CEC_K1_OFF, "K1 off (default): K0 behaviour");
    K1((k.phase = 5, k.enabled = 0), CEC_K1_OFF, "K1 off during an attack");
    /* only the three idle verdicts act */
    int acting = 0;
    for (int w = CEC_K1_OFF; w <= CEC_K1_DISARM_TARGET_LOST; w++) acting += CEC_K1_DISARMS(w);
    CHECK(acting == 3, "exactly three acting verdicts (%d)", acting);
#undef K1
}

/* ---------------------------------------------------------------- Stage 5.1 tracker / 5.2 sequencer simulation
 * One observation per logic step, as the DLL makes them between two logic steps. The game model follows G.13/F.17:
 * a Move order is phase 2 / arrived 0 / moving 1 with its destination; at step a the arrival flag is set (moving 0),
 * at step a+1 the order is finished (unit order pointer cleared, panel 4 -> 2). */
typedef struct { cec_mv_obs o; cec_mv_tracker t; cec_seq q; cec_mv_event ev; int changed; uint32_t in_l; } sim5;
static void s5_init(sim5 *s)
{
    memset(s, 0, sizeof *s);
    cec_mv_init(&s->t);
    cec_seq_init(&s->q, 500);
    s->o.step = 100; s->o.play = 1; s->o.engine = 0xE0; s->o.subif = 0x50; s->o.unit = 0x10; s->o.state = 2;
}
static void s5_obs(sim5 *s) { cec_mv_update(&s->t, &s->o, &s->ev); s->changed = cec_seq_observe(&s->q, &s->t, &s->ev, &s->o); }
static void s5_step(sim5 *s) { s->o.step++; s5_obs(s); }
static void s5_goto(sim5 *s, float x, float y, int run)
{
    s->o.order = 0x900; s->o.is_goto = 1; s->o.phase = 2; s->o.arrived = 0; s->o.moving = 1; s->o.run = run;
    s->o.dest_x = x; s->o.dest_y = y; s->o.state = 4;
}
static void s5_walk(sim5 *s, int n)
{
    for (int i = 0; i < n; i++) {
        float dx = s->o.dest_x - s->o.pos_x, dy = s->o.dest_y - s->o.pos_y, d2 = dx * dx + dy * dy;
        if (d2 > 1.0f) { s->o.pos_x += dx > 0 ? 1.0f : dx < 0 ? -1.0f : 0; s->o.pos_y += dy > 0 ? 1.0f : dy < 0 ? -1.0f : 0; }
        s5_step(s);
    }
}
static void s5_arrival_flag(sim5 *s) { s->o.pos_x = s->o.dest_x; s->o.pos_y = s->o.dest_y; s->o.arrived = 1; s->o.moving = 0; s5_step(s); }
static void s5_finish(sim5 *s) { s->o.order = 0; s->o.is_goto = 0; s->o.phase = 0; s->o.arrived = 0; s->o.moving = 0; s->o.state = 2; }
static void s5_click(sim5 *s, int kind, int x, int y, unsigned tick, int known, float rx, float ry)
{
    if (s->in_l < s->o.lclick) s->in_l = s->o.lclick;
    if (kind == CEC_IN_LDOWN || kind == CEC_IN_LDBL) s->in_l++; /* counted at the message; applied by the game later */
    cec_seq_input(&s->q, kind, x, y, tick, known, rx, ry, s->in_l);
}
static void s5_armed_walk(sim5 *s, float x, float y)
{
    CHECK(cec_seq_arm(&s->q, &s->o, 0x25), "seq: armed");
    s5_click(s, CEC_IN_LDOWN, 300, 200, 1000, 1, x, y);
    s->o.lclick++;          /* the game applies the click: the Move order appears */
    s5_goto(s, x, y, 0);
    s5_step(s);
}

static void test_stage5(void)
{
    sim5 s;
    /* ---- tracker */
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s);
    CHECK(s.ev.started && s.t.active && s.t.cur.id == 1, "5.1: a Move order in phase 2 starts an instance");
    s5_walk(&s, 10); s5_arrival_flag(&s);
    CHECK(s.t.active && s.t.cur.arrival_seen && !s.ev.ended, "5.1: arrival flag seen, not finished yet");
    s5_finish(&s); s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_ARRIVED && s.ev.done.gaps == 0 && !s.t.active,
          "5.1: finished at the step after the arrival flag -> ARRIVED");
    s5_step(&s);
    CHECK(!s.ev.ended && !s.ev.started, "5.1: nothing after the end");

    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 5); s5_finish(&s); s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_FAILED, "5.1: finished without the arrival flag, every step seen -> FAILED");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 5); s5_finish(&s); s.o.step += 2; s5_obs(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_MISSED, "5.1: finished without the flag after an unobserved step -> MISSED");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 3); s5_arrival_flag(&s); s5_finish(&s); s.o.step += 2; s5_obs(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_ARRIVED_LATE, "5.1: flag seen, finish first seen two steps later -> ARRIVED_LATE");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 3); s.o.rclick++; s5_finish(&s); s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_CANCELLED, "5.1: right-click applied, finished -> CANCELLED");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 3); s.o.lclick++; s5_goto(&s, 40, 5, 0); s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_REPLACED && s.ev.started && s.t.cur.id == 2 && s.t.cur.dest_x == 40,
          "5.1: a left click applied while moving -> REPLACED, the new order is a new instance");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 3); s.o.lclick++; s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_REPLACED && s.ev.started,
          "5.1: a left click applied, same destination (re-issued) -> REPLACED + new instance");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 3); s.o.dest_x = 30; s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_REPLACED, "5.1: new destination while moving -> REPLACED");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 3); s.o.order = 0x777; s.o.is_goto = 0; s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_REPLACED && !s.ev.started && !s.t.active,
          "5.1: another order object (e.g. knife) -> REPLACED, no new Move instance");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 3); s5_arrival_flag(&s); s.o.arrived = 0; s.o.moving = 1; s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_REPLACED, "5.1: re-issued after the arrival flag -> REPLACED (not arrival)");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s.o.play = 0; s5_obs(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_LOST, "5.1: gameplay left (menu/pause/loading) -> LOST");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s.o.subif = 0x51; s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_LOST, "5.1: panel replaced (restart/load) -> LOST");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s.o.dead = 1; s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_LOST && !s.t.active, "5.1: commando dead -> LOST, no new instance");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_walk(&s, 2); s5_arrival_flag(&s); s5_finish(&s); s5_obs(&s);
    CHECK(!s.ev.ended, "5.1: a repeated observation of the same step changes nothing");
    s5_step(&s);
    CHECK(s.ev.ended && s.ev.done.outcome == CEC_MV_ARRIVED, "5.1: ... and the next step is processed normally");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s.o.arrived = 1; s.o.moving = 0; s5_obs(&s);
    CHECK(!s.t.active, "5.1: an order already carrying the arrival flag is not adopted (its start was not seen)");
    s5_init(&s); s5_goto(&s, 20, 0, 0); s5_obs(&s); s5_step(&s); s.o.step += 3; s5_obs(&s);
    CHECK(s.t.steps_gap == 2 && s.t.cur.gaps == 1, "5.1: unobserved steps are counted");

    /* ---- sequencer */
    s5_init(&s); s.o.state = 3;
    CHECK(!cec_seq_arm(&s.q, &s.o, 0x25), "5.2: not armed outside panel state 2");
    s5_init(&s); s5_goto(&s, 20, 0, 0);
    CHECK(!cec_seq_arm(&s.q, &s.o, 0x25), "5.2: not armed while an order runs");
    s5_init(&s);
    s5_armed_walk(&s, 20, 0);
    CHECK(s.q.state == CEC_SEQ_MOVING && s.q.inst == 1 && s.q.acc_x == 20, "5.2: click applied, Move order bound");
    CHECK(!cec_seq_arm(&s.q, &s.o, 0x25), "5.2: cannot arm twice");
    CHECK(cec_seq_ready(&s.q, &s.o) == 0, "5.2: nothing to perform while moving");
    s5_walk(&s, 19); s5_arrival_flag(&s);
    CHECK(s.q.state == CEC_SEQ_MOVING, "5.2: arrival flag alone is not confirmation");
    s5_finish(&s); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_CONFIRMED, "5.2: flag + finish at the next step -> CONFIRMED");
    CHECK(cec_seq_ready(&s.q, &s.o) == 1, "5.2: ready at panel 2, no order, at the destination");
    cec_seq_performed(&s.q, &s.o, 1, "drop started");
    CHECK(s.q.state == CEC_SEQ_VERIFY && s.q.n_performed == 1 && cec_seq_ready(&s.q, &s.o) == 0, "5.2: performed once -> VERIFY");
    CHECK(cec_seq_input(&s.q, CEC_IN_RDOWN, 0, 0, 2000, 0, 0, 0, s.o.lclick) == 0 && s.q.state == CEC_SEQ_VERIFY,
          "5.2: input during VERIFY is the player's (observed only)");
    cec_seq_verified(&s.q, 1, "decoy placed");
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_succeeded == 1, "5.2: verified -> done");
    s5_goto(&s, 50, 0, 0); s.o.lclick++; s5_step(&s); s5_walk(&s, 30); s5_arrival_flag(&s); s5_finish(&s); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_performed == 1 && cec_seq_ready(&s.q, &s.o) == 0,
          "5.2: a later Move order does not inherit anything (one action per arming)");

    /* never perform after ... */
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 3);
    CHECK(cec_seq_input(&s.q, CEC_IN_RDOWN, 1, 1, 1100, 0, 0, 0, s.o.lclick) == 1 && s.q.state == CEC_SEQ_IDLE,
          "5.2: right-click during the walk ends the sequence");
    s.o.rclick++; s5_finish(&s); s5_step(&s); s5_goto(&s, 20, 0, 0); s.o.lclick++; s5_step(&s); s5_walk(&s, 25);
    s5_arrival_flag(&s); s5_finish(&s); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_confirmed == 0, "5.2: ... and a new order to the same point never re-binds");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 3);
    CHECK(cec_seq_input(&s.q, CEC_IN_LDOWN, 50, 50, 1100, 1, 9, 9, s.o.lclick + 1) == 1, "5.2: replacement click ends it");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 3);
    CHECK(cec_seq_input(&s.q, CEC_IN_KEY, 0, 0, 1100, 0, 0, 0, s.o.lclick) == 1, "5.2: a key (e.g. P pause, X) ends it");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 3);
    CHECK(cec_seq_input(&s.q, CEC_IN_WHEEL, 0, 0, 1100, 0, 0, 0, s.o.lclick) == 1, "5.2: the wheel ends it");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    CHECK(cec_seq_input(&s.q, CEC_IN_KEY, 0, 0, 900, 0, 0, 0, 0) == 1 && s.q.state == CEC_SEQ_IDLE,
          "5.2: input before the destination click ends the pending action");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    CHECK(cec_seq_input(&s.q, CEC_IN_LDOWN, 300, 200, 1000, 0, 0, 0, 1) == 1, "5.2: requested point unknown -> ended");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 5); s5_finish(&s); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_confirmed == 0, "5.2: movement failure -> no action");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 18); s5_arrival_flag(&s); s5_finish(&s); s.o.step += 2; s5_obs(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_confirmed == 0, "5.2: finish not seen at the next step (missed step) -> no action");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 5); s5_finish(&s); s.o.step += 3; s5_obs(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_confirmed == 0, "5.2: ambiguous end (steps not observed) -> no action");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 5); s.o.arrived = 1; s.o.moving = 0; s5_step(&s); s5_finish(&s); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_confirmed == 0, "5.2: arrival flag away from the destination -> no action");
    /* D132: the game's own completion radius (path follower goal +0xBC/+0xC0, FUN_0048D750: |unit - goal| < 10) */
    {
        struct { float stop, gx, gy; int want_ok; const char *what; } c[] = {
            {9.5f, 20, 0, 1, "9.5 short, path goal = the destination -> confirmed by the native radius"},
            {10.5f, 20, 0, 0, "10.5 short (outside the game's radius) -> no action"},
            {9.0f, 26, 0, 0, "9 short but the path goal is another point (a substitute) -> no action"},
            {7.0f, 20, 0, 1, "7 short: inside the 8-unit rule, as before"},
            {11.77f, 20, 0, 1, "11.77 short with unit radius 10 (runtime, mission 2 trap): inside 1.2 x radius = 12"},
            {12.5f, 20, 0, 0, "12.5 short with unit radius 10: outside 12 -> no action"},
        };
        for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
            s5_init(&s); s5_armed_walk(&s, 20, 0); s.o.have_goal = 1; s.o.goal_x = c[i].gx; s.o.goal_y = c[i].gy;
            s.o.radius = c[i].stop > 11 ? 10.0f : 0.0f;
            s5_walk(&s, 5); s.o.pos_x = 20 - c[i].stop; s.o.pos_y = 0; s.o.arrived = 1; s.o.moving = 0; s5_step(&s);
            s5_finish(&s); s5_step(&s);
            int ok = s.q.state == CEC_SEQ_CONFIRMED;
            CHECK(ok == c[i].want_ok && (!ok || s.q.native_arrival == (c[i].stop > CEC_SEQ_POS_TOL)), "6.2: %s (state %d)", c[i].what, s.q.state);
            if (ok && i == 0) {
                CHECK(cec_seq_ready(&s.q, &s.o) == 1, "6.2: native-radius arrival: ready while the commando stands there");
                s.o.pos_x = 20 - 10.5f; s5_step(&s);
                CHECK(cec_seq_ready(&s.q, &s.o) == -1, "6.2: native-radius arrival: moved outside the radius -> ended");
            }
        }
        CHECK(cec_seq_native_radius(0) == 10.0f && cec_seq_native_radius(5) == 10.0f &&
              cec_seq_native_radius(10) > 11.99f && cec_seq_native_radius(10) < 12.01f && cec_seq_native_radius(50) == 16.0f &&
              cec_seq_native_radius(-1) == 10.0f, "6.2: native radius = max(10, 1.2 x unit radius), capped at 16");
        {
        }
    }
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    s5_click(&s, CEC_IN_LDOWN, 300, 200, 1000, 1, 0, 0); s.o.lclick++; s5_goto(&s, 14, 22, 0); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: the game adjusted the destination (14,22 for a click at 0,0) -> no action");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    s5_click(&s, CEC_IN_LDOWN, 300, 200, 1000, 1, 5, 5); s.o.lclick++;
    for (int i = 0; i <= CEC_SEQ_BIND_STEPS + 1; i++) s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: no Move order after the click (interface / element) -> ended");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    s5_click(&s, CEC_IN_LDOWN, 300, 200, 1000, 1, 5, 5); s5_step(&s); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_CLICKED, "5.2: waits while the game has not applied the click");
    /* stops */
    s5_init(&s); s5_armed_walk(&s, 60, 0); s5_walk(&s, 5);
    for (int i = 0; i < CEC_SEQ_STALL_STEPS + 1; i++) s5_step(&s); /* the unit stands still, the order stays */
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: stationary while not arrived (temporary stop) -> ended");
    s5_init(&s); s5_armed_walk(&s, 60, 0);
    for (int i = 0; i < CEC_SEQ_START_STEPS + 2; i++) s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: never started moving -> ended");
    /* lifecycle */
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 3); s.o.play = 0; s5_obs(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: menu / pause / mission end -> ended");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s.o.subif = 0x77; s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: restart / load (new panel) -> ended");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm"); s.o.unit = 0x11; s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: other commando selected while pending -> ended");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s.o.dead = 1; s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE, "5.2: commando dead -> ended");
    /* double-click: run order for the same destination */
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    s5_click(&s, CEC_IN_LDOWN, 300, 200, 1000, 1, 20, 0); s.o.lclick++; s5_goto(&s, 20, 0, 0); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_MOVING && s.q.inst == 1, "5.2 dbl: first click bound");
    s5_click(&s, CEC_IN_LDBL, 301, 201, 1200, 1, 20, 0);
    CHECK(s.q.state == CEC_SEQ_MOVING && s.q.dbl, "5.2 dbl: second click at the destination within the double-click time");
    s.o.lclick++; s.o.run = 1; s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_MOVING && s.q.inst == 2, "5.2 dbl: rebound to the run order (same destination)");
    s5_walk(&s, 19); s5_arrival_flag(&s); s5_finish(&s); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_CONFIRMED, "5.2 dbl: run order arrival confirmed");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    s5_click(&s, CEC_IN_LDOWN, 300, 200, 1000, 1, 20, 0);
    CHECK(cec_seq_input(&s.q, CEC_IN_LDBL, 330, 200, 1100, 1, 20, 0, 2) == 1, "5.2 dbl: double-click elsewhere ends it");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    s5_click(&s, CEC_IN_LDOWN, 300, 200, 1000, 1, 20, 0);
    CHECK(cec_seq_input(&s.q, CEC_IN_LDBL, 300, 200, 1700, 1, 20, 0, 2) == 1, "5.2 dbl: too late for a double-click ends it");
    s5_init(&s); CHECK(cec_seq_arm(&s.q, &s.o, 0x25), "arm");
    s5_click(&s, CEC_IN_LDOWN, 300, 200, 1000, 1, 20, 0); s5_click(&s, CEC_IN_LDBL, 300, 200, 1100, 1, 20, 0);
    s.o.lclick += 2; s5_goto(&s, 20, 0, 1); s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_MOVING, "5.2 dbl: both clicks applied in one frame -> bound to the run order");
    /* confirmed but not actionable */
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 19); s5_arrival_flag(&s); s5_finish(&s); s.o.state = 3; s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_CONFIRMED && cec_seq_ready(&s.q, &s.o) == 0, "5.2: confirmed, panel not idle -> wait");
    s.o.step += CEC_SEQ_EXPIRE_STEPS + 1;
    CHECK(cec_seq_ready(&s.q, &s.o) == -1 && s.q.state == CEC_SEQ_IDLE, "5.2: not actionable in time -> ended");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 19); s5_arrival_flag(&s); s5_finish(&s); s5_step(&s);
    s.o.pos_x += 20;
    CHECK(cec_seq_ready(&s.q, &s.o) == -1, "5.2: commando no longer at the destination -> ended");
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 19); s5_arrival_flag(&s); s5_finish(&s); s5_step(&s);
    cec_seq_performed(&s.q, &s.o, 0, "revalidation failed");
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_performed == 1 && cec_seq_ready(&s.q, &s.o) == 0,
          "5.2: failed activation is not retried");
    /* Stage 5.5: the terrain cycle 0 Move, 1 Shovel, 2 Decoy (cec_cycle; actions not offered are skipped) and the
     * pending switch Shovel <-> Decoy (DLL state only, PENDING only) */
    {
        int snow[3] = {1, 1, 1}, land[3] = {1, 0, 1}, snow_out[3] = {1, 1, 0}, none[3] = {1, 0, 0};
        CHECK(cec_cycle(3, snow, 0, 1) == 1 && cec_cycle(3, snow, 1, 1) == 2 && cec_cycle(3, snow, 2, 1) == 0,
              "5.5 snow: Move -> Shovel -> Decoy -> Move (up, wraps)");
        CHECK(cec_cycle(3, snow, 0, -1) == 2 && cec_cycle(3, snow, 2, -1) == 1 && cec_cycle(3, snow, 1, -1) == 0,
              "5.5 snow: Move -> Decoy -> Shovel -> Move (down, wraps)");
        CHECK(cec_cycle(3, land, 0, 1) == 2 && cec_cycle(3, land, 2, 1) == 0 && cec_cycle(3, land, 0, -1) == 2,
              "5.5 ordinary ground: Move <-> Decoy, the shovel skipped");
        CHECK(cec_cycle(3, snow_out, 0, 1) == 1 && cec_cycle(3, snow_out, 1, 1) == 0 && cec_cycle(3, snow_out, 0, -1) == 1,
              "5.5 snow with the decoy out: Move <-> Shovel");
        CHECK(cec_cycle(3, none, 0, 1) == -1 && cec_cycle(3, none, 0, -1) == -1, "5.5 nothing offered: Move stays");
        CHECK(cec_cycle(3, snow, 0, 3) == -1 && cec_cycle(3, snow, 0, 2) == 2, "5.5 snow: physical notches in one message");
        sim5 w;
        s5_init(&w);
        CHECK(cec_seq_arm(&w.q, &w.o, 0x21) && w.q.item == 0x21, "5.5: pending shovel armed (DLL state only)");
        CHECK(cec_seq_switch(&w.q, 0x25) && w.q.item == 0x25 && w.q.state == CEC_SEQ_PENDING && w.q.n_armed == 1,
              "5.5: Shovel -> Decoy switch keeps PENDING, no new arming");
        CHECK(!cec_seq_switch(&w.q, 0), "5.5: switch to nothing refused");
        s5_click(&w, CEC_IN_LDOWN, 300, 200, 1000, 1, 20, 0);
        CHECK(w.q.state == CEC_SEQ_CLICKED && !cec_seq_switch(&w.q, 0x21) && w.q.item == 0x25,
              "5.5: no switch after the destination click");
        cec_seq_cancel(&w.q, "test");
        CHECK(!cec_seq_switch(&w.q, 0x21), "5.5: no switch when idle");
        s5_init(&w); s5_armed_walk(&w, 20, 0); w.q.item = 0x21; s5_walk(&w, 19); s5_arrival_flag(&w); s5_finish(&w); s5_step(&w);
        CHECK(w.q.state == CEC_SEQ_CONFIRMED && w.q.item == 0x21 && cec_seq_ready(&w.q, &w.o) == 1,
              "5.5: shovel sequence: same confirmed-arrival rule");
        cec_seq_performed(&w.q, &w.o, 1, "digging started");
        for (int i = 0; i < 70; i++) s5_step(&w); /* the dig animation (~62 steps) fits the verification window */
        CHECK(w.q.state == CEC_SEQ_VERIFY && CEC_SEQ_VERIFY_STEPS > 70, "5.5: still verifying during the dig animation");
        CHECK(cec_seq_input(&w.q, CEC_IN_RDOWN, 1, 1, 2000, 1, 0, 0, 1) == 0 && w.q.state == CEC_SEQ_VERIFY,
              "5.5: input during the dig is observed, not acted on (the game's own right-click interrupts it)");
        cec_seq_verified(&w.q, 0, "the shovel order ended without digging in");
        CHECK(w.q.state == CEC_SEQ_IDLE && w.q.n_succeeded == 0, "5.5: failed dig ends the sequence, no retry");
    }
    s5_init(&s); s5_armed_walk(&s, 20, 0); s5_walk(&s, 19); s5_arrival_flag(&s); s5_finish(&s); s5_step(&s);
    cec_seq_performed(&s.q, &s.o, 1, "started");
    for (int i = 0; i < CEC_SEQ_VERIFY_STEPS + 2; i++) s5_step(&s);
    CHECK(s.q.state == CEC_SEQ_IDLE && s.q.n_succeeded == 0, "5.2: result not seen in time -> failure");
}

/* ------------------------------------------------------------------ Stage 5.3: artwork decoding and composition
 * Synthetic data only (no game artwork in the tests). */
static uint32_t put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; return 4; }

/* builds a WAD-like buffer with the real layout (G.18.5): u32 at 0, 0xFF filler to 400, u32 palette-record count at
 * 400, records {256 x RGB565, 13-byte name} from 404 (the name FOLLOWS its data), u32 image count, one image entry.
 * Record 0 is an unnamed shared palette with other colours, record 1 the named one, record 2 unnamed again: the reader
 * must take the data before the name, never the record after it (the 6.1 trap/bomb colour bug) */
static size_t make_wad(uint8_t *b, const char *name, const uint8_t *idx, const uint8_t *alpha, int w, int h,
                       const char *palname, const uint16_t *lut)
{
    size_t n = 0;
    put32(b, 2); memset(b + 4, 0xFF, 396); n = 400;
    n += put32(b + n, 3);
    for (int r = 0; r < 3; r++) {
        for (int i = 0; i < 256; i++) {
            uint16_t v = r == 1 ? lut[i] : (uint16_t)(0x07E0 ^ (i * 3 + r)); /* the decoys: mostly green */
            b[n++] = v & 0xFF; b[n++] = v >> 8;
        }
        memset(b + n, 0xCD, 13); b[n] = 0;
        if (r == 1) strcpy((char *)b + n, palname);
        n += 13;
    }
    n += put32(b + n, 1);
    memset(b + n, 0xCD, 32); strcpy((char *)b + n, name); n += 32;
    static uint8_t rle[65536]; uint32_t rows[CEC_ART_MAX_DIM];
    uint32_t sz = cec_rle_encode(idx, alpha, w, h, rle, sizeof rle, rows);
    n += put32(b + n, sz); n += put32(b + n, 0); n += put32(b + n, 3); n += put32(b + n, 0xCDCDCDCD);
    n += put32(b + n, h); n += put32(b + n, w); n += put32(b + n, 0xCDCD0008); n += put32(b + n, 4);
    memcpy(b + n, rle, sz); n += sz;
    n += put32(b + n, (3 + h) * 4); n += put32(b + n, 0x326F7269); n += put32(b + n, w); n += put32(b + n, h);
    for (int r = 0; r < h; r++) n += put32(b + n, rows[r]);
    return n;
}

static int mem_read(void *ctx, uint32_t off, void *buf, uint32_t n) { memcpy(buf, (uint8_t *)ctx + off, n); return 1; }

static void dir_entry(uint8_t *b, const char *name, int type, uint32_t size, uint32_t off)
{
    memset(b, 0, 0x2C); strcpy((char *)b, name); b[32] = (uint8_t)type; put32(b + 36, size); put32(b + 40, off);
}

static void test_art(void)
{
    enum { W = 30, H = 20 };
    static uint8_t idx[W * H], al[W * H], idx2[CEC_ART_MAX_DIM * CEC_ART_MAX_DIM], al2[CEC_ART_MAX_DIM * CEC_ART_MAX_DIM], buf[200000];
    srand(7);
    for (int i = 0; i < W * H; i++) { idx[i] = rand() & 0xFF; al[i] = (i / 7 + i / 50) % 3; if (!al[i]) idx[i] = 0; }
    uint8_t rle[8192]; uint32_t rows[H];
    uint32_t sz = cec_rle_encode(idx, al, W, H, rle, sizeof rle, rows);
    CHECK(sz > 0 && cec_rle_decode(rle, sz, W, H, idx2, al2) && !memcmp(al, al2, sizeof al), "art: RLE round trip (alpha)");
    int same = 1;
    for (int i = 0; i < W * H; i++) if (al[i] && idx[i] != idx2[i]) same = 0;
    CHECK(same, "art: RLE round trip (indices)");
    CHECK(!cec_rle_decode(rle, sz - 1, W, H, idx2, al2), "art: truncated RLE rejected");
    CHECK(!cec_rle_decode(rle, sz, W, H - 1, idx2, al2), "art: extra RLE data rejected");
    uint8_t bad[4] = {0xFF, 40, 0, 0}; /* a skip longer than the row */
    CHECK(!cec_rle_decode(bad, 2, W, 1, idx2, al2), "art: run across the row end rejected");
    CHECK(sz == cec_rle_encode(idx, al, W, H, rle, sizeof rle, rows) && !cec_rle_encode(idx, al, W, H, rle, 10, rows),
          "art: encoder refuses a too small buffer");
    /* opaque runs never use the codes FE/FF */
    static uint8_t lidx[300], lal[300];
    memset(lal, CEC_A_OPAQUE, sizeof lal);
    sz = cec_rle_encode(lidx, lal, 300, 1, rle, sizeof rle, rows);
    CHECK(sz == 1 + 0xFD + 1 + (300 - 0xFD) && rle[0] == 0xFD && cec_rle_decode(rle, sz, 300, 1, idx2, al2) == 0,
          "art: long opaque runs split at 0xFD (300 px > CEC_ART_MAX_DIM is rejected by the decoder)");
    /* WAD entries */
    uint16_t lut[256];
    for (int i = 0; i < 256; i++) lut[i] = (uint16_t)(i * 257);
    size_t n = make_wad(buf, "TEST.RLE", idx, al, W, H, "P_TEST.PAL", lut);
    cec_wad_img im; char why[96]; uint16_t l2[256];
    CHECK(cec_wad_image(buf, n, "TEST.RLE", &im, why, sizeof why) && im.w == W && im.h == H, "art: WAD image found (%s)", why);
    CHECK(cec_rle_decode(im.rle, im.rle_size, im.w, im.h, idx2, al2), "art: WAD image decodes");
    CHECK(!cec_wad_image(buf, n, "EST.RLE", &im, why, sizeof why), "art: partial names do not match");
    CHECK(!cec_wad_image(buf, n, "NONE.RLE", &im, why, sizeof why), "art: missing image reported");
    CHECK(cec_wad_palette(buf, n, "P_TEST.PAL", l2, why, sizeof why) && !memcmp(l2, lut, sizeof lut),
          "art: palette read = the record whose name follows the data (%s)", why);
    CHECK(!cec_wad_palette(buf, n, "P_TEST", l2, why, sizeof why) && !cec_wad_palette(buf, n, "TEST.PAL", l2, why, sizeof why),
          "art: partial palette names do not match");
    {
        static uint8_t b3[200000];
        memcpy(b3, buf, n);
        put32(b3 + 400, 0);
        int r0 = cec_wad_palette(b3, n, "P_TEST.PAL", l2, why, sizeof why);
        put32(b3 + 400, 4000);
        int r1 = cec_wad_palette(b3, n, "P_TEST.PAL", l2, why, sizeof why);
        put32(b3 + 400, 3);
        memcpy(b3 + 404 + 2 * 525 + 512, "P_TEST.PAL", 11); /* the same name twice */
        int r2 = cec_wad_palette(b3, n, "P_TEST.PAL", l2, why, sizeof why);
        CHECK(!r0 && !r1 && !r2, "art: palette table with no records, too many records or a duplicate name rejected");
    }
    CHECK(!cec_wad_image(buf, n - 8, "TEST.RLE", &im, why, sizeof why), "art: truncated row table rejected");
    static uint8_t b2[200000];
    enum { WAD_ENT = 404 + 3 * 525 + 4 }; /* the image entry in make_wad's layout */
    memcpy(b2, buf, n);
    size_t at = WAD_ENT + 32 + 32 + 2; /* corrupt one byte of the first row */
    b2[at - 2] ^= 0x01;
    CHECK(!cec_wad_image(b2, n, "TEST.RLE", &im, why, sizeof why), "art: corrupted row data rejected (%s)", why);
    memcpy(b2, buf, n); memcpy(b2 + n, buf + WAD_ENT, n - WAD_ENT);
    CHECK(!cec_wad_image(b2, n + n - WAD_ENT, "TEST.RLE", &im, why, sizeof why), "art: duplicate entry rejected");
    memcpy(b2, buf, n); put32(b2 + WAD_ENT + 32 + 16, 500);
    CHECK(!cec_wad_image(b2, n, "TEST.RLE", &im, why, sizeof why), "art: oversized image rejected");
    /* WARGAME.DIR tree: root {A (dir), Z.WAD}; A {B.WAD, X (dir)}; X {C.WAD} */
    memset(buf, 0, 4096);
    dir_entry(buf + 0x000, "A", 1, 0, 0x100);
    dir_entry(buf + 0x02C, "Z.WAD", 0, 10, 0x800);
    dir_entry(buf + 0x058, "", 0xFF, 0, 0);
    dir_entry(buf + 0x100, "B.WAD", 0, 20, 0x900);
    dir_entry(buf + 0x12C, "X", 1, 0, 0x200);
    dir_entry(buf + 0x158, "", 0xFF, 0, 0);
    dir_entry(buf + 0x200, "C.WAD", 0, 30, 0xA00);
    dir_entry(buf + 0x22C, "", 0xFF, 0, 0);
    uint32_t o = 0, s = 0;
    CHECK(cec_dir_find(mem_read, buf, 4096, "A/X/C.WAD", &o, &s) && o == 0xA00 && s == 30, "art: dir path found");
    CHECK(cec_dir_find(mem_read, buf, 4096, "a/b.wad", &o, &s) && o == 0x900, "art: dir lookup case-insensitive");
    CHECK(!cec_dir_find(mem_read, buf, 4096, "A/Y.WAD", &o, &s) && !cec_dir_find(mem_read, buf, 4096, "Z.WAD/C", &o, &s),
          "art: missing path / file used as a directory rejected");
    CHECK(!cec_dir_find(mem_read, buf, 0xA10, "A/X/C.WAD", &o, &s), "art: member beyond the file end rejected");
    dir_entry(buf + 0x200, "C.WAD", 7, 30, 0xA00);
    CHECK(!cec_dir_find(mem_read, buf, 4096, "A/X/C.WAD", &o, &s), "art: unknown entry type rejected");
    /* composition: four synthetic "arrow + icon" cursors share a triangle; each has its own icon */
    enum { AW = 40, AH = 32 };
    static uint8_t ai[4][AW * AH], aa[4][AW * AH];
    cec_art_src arrows[4];
    int tri = 0;
    for (int k = 0; k < 4; k++) {
        memset(aa[k], 0, AW * AH);
        for (int y = 0; y < AH; y++)
            for (int x = 0; x < AW; x++) {
                int p = y * AW + x;
                ai[k][p] = (uint8_t)(10 + k);
                if (x <= 20 - y && y < 20) aa[k][p] = y == 3 ? CEC_A_HALF : CEC_A_OPAQUE, ai[k][p] = 1;
                if (x >= 24 && y >= 14 + 3 * k && x < 24 + 4 + k * 3) aa[k][p] = CEC_A_OPAQUE; /* icons differ */
            }
        aa[k][(AH - 1) * AW + 30] = CEC_A_OPAQUE; /* a stray shared pixel away from the arrow */
        arrows[k].idx = ai[k]; arrows[k].alpha = aa[k]; arrows[k].w = AW; arrows[k].h = AH;
    }
    for (int y = 0; y < 20; y++) for (int x = 0; x <= 20 - y; x++) tri++;
    enum { IW = 50, IH = 70 };
    static uint8_t ii[IW * IH], ia[IW * IH];
    for (int p = 0; p < IW * IH; p++) { ii[p] = (uint8_t)(100 + (p % IW) / 10); ia[p] = CEC_A_OPAQUE; }
    for (int y = 0; y < 10; y++) for (int x = 0; x < IW; x++) ia[y * IW + x] = CEC_A_CLEAR; /* transparent top band */
    cec_art_src item = {ii, ia, IW, IH};
    uint16_t alut[256], ilut[256];
    for (int i = 0; i < 256; i++) { alut[i] = (uint16_t)(0xF800 | i); ilut[i] = (uint16_t)(i << 5); }
    static cec_art_cursor c;
    /* layout (D108): 14 rows, bottom-aligned, slid in from the right until 2 clear pixels remain to the arrow.
     * The art is 50x70 with a transparent top band (10 rows -> 2 of 14), so its first visible row is 20; the
     * arrow's nearest pixel there is (4,18), so the art stops at x 7 (8-neighbour distance 3 = a gap of 2) */
    cec_art_layout lay = {CEC_ART_CUR_W, CEC_ART_CUR_H, 14, 2};
    int ok = cec_art_compose(arrows, alut, 1, 1, &item, ilut, &lay, &c, why, sizeof why);
    CHECK(ok && c.ok, "art: compose (%s)", why);
    CHECK(c.icon_w == 10 && c.icon_h == 14 && c.icon_x == 7 && c.icon_y == 18 && c.gap == 2,
          "art: icon 10x14 (aspect kept) slid to the gap: %dx%d at %d,%d, gap %d", c.icon_w, c.icon_h, c.icon_x, c.icon_y, c.gap);
    CHECK(c.alpha[(CEC_ART_CUR_H - 1) * CEC_ART_CUR_W + 7] != CEC_A_CLEAR &&
          c.alpha[(CEC_ART_CUR_H - 1) * CEC_ART_CUR_W + 6] == CEC_A_CLEAR, "art: bottom-aligned, left edge at the gap");
    CHECK(c.arrow_px == tri, "art: arrow = the connected common mask only (%d, want %d; the stray pixel is dropped)", c.arrow_px, tri);
    CHECK(c.alpha[0] == CEC_A_CLEAR && c.alpha[1 * CEC_ART_CUR_W + 1] == CEC_A_OPAQUE && c.alpha[4 * CEC_ART_CUR_W + 1] == CEC_A_HALF,
          "art: arrow tip placed at 1,1 with its translucent row kept");
    CHECK(c.alpha[19 * CEC_ART_CUR_W + 10] == CEC_A_CLEAR && c.alpha[20 * CEC_ART_CUR_W + 10] != CEC_A_CLEAR,
          "art: transparent band of the item art stays transparent");
    int touch = 0; /* item pixels with an arrow pixel at 8-neighbour distance <= 2 */
    for (int y = 0; y < CEC_ART_CUR_H; y++)
        for (int x = 0; x < CEC_ART_CUR_W; x++) {
            int in_arrow = x >= 1 && y >= 1 && y <= 20 && x <= 22 - y;
            if (in_arrow || !c.alpha[y * CEC_ART_CUR_W + x]) continue;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++) {
                    int ax2 = x + dx, ay2 = y + dy;
                    if (ax2 >= 1 && ay2 >= 1 && ay2 <= 20 && ax2 <= 22 - ay2) { touch++; dx = dy = 3; }
                }
        }
    CHECK(touch == 0, "art: no item pixel within the gap of the arrow (%d)", touch);
    int nonpal = 0, arrow_on_top = 1;
    for (int p = 0; p < CEC_ART_CUR_W * CEC_ART_CUR_H; p++) {
        if (!c.alpha[p]) continue;
        int found = 0;
        for (int k = 0; k < 256 && !found; k++) found = c.rgb[p] == ilut[k] || c.rgb[p] == alut[k];
        if (!found) nonpal++;
    }
    for (int y = 0; y < 20; y++) for (int x = 0; x <= 20 - y; x++) if (c.rgb[(y + 1) * CEC_ART_CUR_W + x + 1] != alut[1]) arrow_on_top = 0;
    CHECK(nonpal == 0, "art: every pixel uses an original palette colour (%d do not)", nonpal);
    CHECK(arrow_on_top, "art: the arrow is drawn over the item art");
    CHECK(cec_rle_decode(c.rle, c.rle_size, CEC_ART_CUR_W, CEC_ART_CUR_H, idx2, al2) &&
              !memcmp(al2, c.alpha, CEC_ART_CUR_W * CEC_ART_CUR_H),
          "art: the composite's game-format RLE decodes to the composite");
    int rows_ok = c.rows[0] == 0;
    for (int r = 1; r < CEC_ART_CUR_H; r++) rows_ok &= c.rows[r] > c.rows[r - 1] && c.rows[r] < c.rle_size;
    CHECK(rows_ok, "art: row table increasing and inside the data");
    int lut_ok = 1;
    for (int p = 0; p < CEC_ART_CUR_W * CEC_ART_CUR_H; p++) if (c.alpha[p] && c.lut[idx2[p]] != c.rgb[p]) lut_ok = 0;
    CHECK(lut_ok, "art: the composite's palette maps every index to its colour");
    /* failures: missing arrow, tip not shared, item art too wide */
    cec_art_src a2[4]; memcpy(a2, arrows, sizeof a2); a2[2].idx = NULL;
    CHECK(!cec_art_compose(a2, alut, 1, 1, &item, ilut, &lay, &c, why, sizeof why) && !c.ok, "art: missing arrow cursor -> no cursor");
    static uint8_t aa2[AW * AH]; memcpy(aa2, aa[1], sizeof aa2); aa2[0] = CEC_A_CLEAR;
    memcpy(a2, arrows, sizeof a2); a2[1].alpha = aa2;
    CHECK(!cec_art_compose(a2, alut, 1, 1, &item, ilut, &lay, &c, why, sizeof why), "art: no common tip -> no cursor (%s)", why);
    cec_art_src wide = {ii, ia, 120, 20};
    CHECK(!cec_art_compose(arrows, alut, 1, 1, &wide, ilut, &lay, &c, why, sizeof why), "art: too wide -> no cursor");
    cec_art_layout big = {CEC_ART_CUR_W, CEC_ART_CUR_H, 32, 2};
    CHECK(!cec_art_compose(arrows, alut, 1, 1, &item, ilut, &big, &c, why, sizeof why) && !c.ok,
          "art: no room beside the arrow with the gap -> no cursor (%s)", why);
    cec_art_layout bad1 = {CEC_ART_CUR_W, CEC_ART_CUR_H, 0, 2}, bad2 = {CEC_ART_CUR_W, CEC_ART_CUR_H, 14, -1},
                   bad3 = {CEC_ART_BOX_MAX_W + 1, CEC_ART_CUR_H, 14, 2};
    CHECK(!cec_art_compose(arrows, alut, 1, 1, &item, ilut, &bad1, &c, why, sizeof why) &&
          !cec_art_compose(arrows, alut, 1, 1, &item, ilut, &bad2, &c, why, sizeof why) &&
          !cec_art_compose(arrows, alut, 1, 1, &item, ilut, &bad3, &c, why, sizeof why) &&
          !cec_art_compose(arrows, alut, 1, 1, &item, ilut, NULL, &c, why, sizeof why), "art: invalid layouts rejected");
    /* isolated single pixels of the scaled art are dropped (they would decide the spacing) */
    enum { SW = 10, SH = 14 };
    static uint8_t si[SW * SH], sa[SW * SH];
    for (int p = 0; p < SW * SH; p++) { si[p] = 120; sa[p] = p / SW >= 6 ? CEC_A_OPAQUE : CEC_A_CLEAR; }
    sa[1 * SW + 0] = CEC_A_OPAQUE; /* a lone pixel at the top left, nearest to the arrow */
    cec_art_src speck = {si, sa, SW, SH};
    CHECK(cec_art_compose(arrows, alut, 1, 1, &speck, ilut, &lay, &c, why, sizeof why) && c.specks == 1 &&
          c.alpha[(c.icon_y + 1) * CEC_ART_CUR_W + c.icon_x] == CEC_A_CLEAR,
          "art: the isolated pixel is dropped (%d) and does not set the position (art at %d,%d)", c.specks, c.icon_x, c.icon_y);
    /* the game layout and a mock-up box */
    cec_art_layout game = CEC_ART_LAYOUT_GAME;
    CHECK(game.box_w == 42 && game.box_h == 32 && game.gap == 2 && game.icon_h == CEC_ART_ICON_H, "art: game layout 42x32, gap 2");
    cec_art_layout mock = {48, 34, 14, 2};
    CHECK(cec_art_compose(arrows, alut, 1, 1, &item, ilut, &mock, &c, why, sizeof why) && c.w == 48 && c.h == 34 &&
          cec_rle_decode(c.rle, c.rle_size, 48, 34, idx2, al2) && !memcmp(al2, c.alpha, 48 * 34),
          "art: a mock-up box composes and encodes (preview only)");
    CHECK(cec_art_item_for(0x25) && !strcmp(cec_art_item_for(0x25)->image, "SENUEL.RLE") && cec_art_item_for(0x21) &&
          !cec_art_item_for(0x07), "art: item table (decoy, shovel, nothing for the knife)");
    CHECK(cec_art_item_for(0x05) && !strcmp(cec_art_item_for(0x05)->image, "CEPO.RLE") && cec_art_item_for(0x49) &&
          !strcmp(cec_art_item_for(0x49)->palette, "P-CARTUC.PAL") && cec_art_item_for(0x04) &&
          !strcmp(cec_art_item_for(0x04)->palette, "P_CARTU2.PAL") && !cec_art_item_for(0x0D),
          "art: 6.1 rows (trap, time bomb, remote bomb with the palette names the WADs hold; nothing for the detonator)");
}

/* Stage 8.1: configuration helpers (cec_cfg.c) */
static void test_cfg(void)
{
    char b[64];
    strcpy(b, "  LCtrl   ; panning key");
    cec_cfg_clean(b);
    CHECK(!strcmp(b, "LCtrl"), "cfg clean: whitespace and inline comment");
    strcpy(b, "\t2.5 # faster\r");
    cec_cfg_clean(b);
    CHECK(!strcmp(b, "2.5"), "cfg clean: # comment, tab, CR");
    int v = -1;
    CHECK(cec_cfg_bool(" Off ", &v) && v == 0 && cec_cfg_bool("YES", &v) && v == 1 && cec_cfg_bool("1", &v) && v == 1 &&
          cec_cfg_bool("false", &v) && v == 0, "cfg bool: on/off yes/no 1/0 true/false, any case");
    CHECK(!cec_cfg_bool("2", &v) && !cec_cfg_bool("enabled", &v) && !cec_cfg_bool("", &v), "cfg bool: anything else refused");
    cec_key k;
    struct { const char *in; int vk; const char *label; } ok[] = {
        {"space", 0x20, "Space"}, {" LCTRL ", 0xA2, "Left Ctrl"}, {"rctrl", 0xA3, "Right Ctrl"}, {"Ctrl", 0x11, "Ctrl"},
        {"lshift", 0xA0, "Left Shift"}, {"RShift", 0xA1, "Right Shift"}, {"lalt", 0xA4, "Left Alt"}, {"RALT", 0xA5, "Right Alt"},
        {"alt", 0x12, "Alt"}, {"tab", 0x09, "Tab"}, {"CapsLock", 0x14, "Caps Lock"}, {"v", 'V', "V"}, {"Z", 'Z', "Z"},
        {"7", '7', "7"}, {"0", '0', "0"}, {"f1", 0x70, "F1"}, {"F12", 0x7B, "F12"}, {"mouse4", 0x05, "mouse button 4"},
        {"MOUSE5", 0x06, "mouse button 5"}, {"xbutton1", 0x05, "mouse button 4"}, {"0x20", 0x20, "Space"}, {"86", 'V', "V"}};
    for (unsigned i = 0; i < sizeof ok / sizeof ok[0]; i++)
        CHECK(cec_cfg_key(ok[i].in, &k) && k.vk == ok[i].vk && !strcmp(k.label, ok[i].label), "cfg key '%s' -> %s (got %s)",
              ok[i].in, ok[i].label, k.label);
    const char *bad[] = {"", "F13", "F0", "mouse3", "ctrlx", "VV", "256", "-1", "space bar", "Esc"};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) CHECK(!cec_cfg_key(bad[i], &k), "cfg key '%s' refused", bad[i]);
    const char *w;
    /* combat: free keys, cautions, refusals */
    CHECK(!cec_cfg_key_refusal(0x20, CEC_KEYFOR_COMBAT, &w) && !w, "combat: Space free");
    CHECK(!cec_cfg_key_refusal('V', CEC_KEYFOR_COMBAT, &w) && !w && !cec_cfg_key_refusal('N', CEC_KEYFOR_COMBAT, &w) &&
          !cec_cfg_key_refusal('Y', CEC_KEYFOR_COMBAT, &w) && !cec_cfg_key_refusal('Z', CEC_KEYFOR_COMBAT, &w), "combat: N V Y Z free");
    CHECK(!cec_cfg_key_refusal(0x05, CEC_KEYFOR_COMBAT, &w) && !w && !cec_cfg_key_refusal(0x14, CEC_KEYFOR_COMBAT, &w) && !w,
          "combat: mouse 4 and Caps Lock free");
    CHECK(!cec_cfg_key_refusal(0xA4, CEC_KEYFOR_COMBAT, &w) && w, "combat: Left Alt allowed with a caution");
    CHECK(!cec_cfg_key_refusal(0x70, CEC_KEYFOR_COMBAT, &w) && w && !cec_cfg_key_refusal('7', CEC_KEYFOR_COMBAT, &w) && w,
          "combat: F1 and 7 allowed with a caution (unverified)");
    CHECK(cec_cfg_key_refusal(0xA2, CEC_KEYFOR_COMBAT, &w) && cec_cfg_key_refusal(0x11, CEC_KEYFOR_COMBAT, &w),
          "combat: Ctrl refused (panning)");
    CHECK(cec_cfg_key_refusal(0xA0, CEC_KEYFOR_COMBAT, &w) && cec_cfg_key_refusal(0x10, CEC_KEYFOR_COMBAT, &w), "combat: Shift refused");
    CHECK(cec_cfg_key_refusal(0x09, CEC_KEYFOR_COMBAT, &w), "combat: Tab refused (game hot key)");
    const char *hot = "ABCDEFGHIJKLMOPQRSTUWX";
    int all = 1;
    for (const char *c = hot; *c; c++) all &= cec_cfg_key_refusal(*c, CEC_KEYFOR_COMBAT, &w) != NULL && cec_cfg_key_refusal(*c, CEC_KEYFOR_PAN, &w) != NULL;
    CHECK(all, "combat and pan: the game's letters (item hot keys, C/S, P) refused");
    all = 1;
    for (char c = '1'; c <= '6'; c++) all &= cec_cfg_key_refusal(c, CEC_KEYFOR_COMBAT, &w) != NULL;
    CHECK(all, "combat: 1-6 refused (commando selection)");
    /* pan */
    CHECK(!cec_cfg_key_refusal(0xA2, CEC_KEYFOR_PAN, &w) && !cec_cfg_key_refusal(0xA3, CEC_KEYFOR_PAN, &w) &&
          !cec_cfg_key_refusal(0x11, CEC_KEYFOR_PAN, &w), "pan: Ctrl keys allowed");
    CHECK(cec_cfg_key_refusal(0xA4, CEC_KEYFOR_PAN, &w) && cec_cfg_key_refusal(0x12, CEC_KEYFOR_PAN, &w) &&
          cec_cfg_key_refusal(0xA1, CEC_KEYFOR_PAN, &w), "pan: Alt and Shift refused (panning never starts with them held)");
    CHECK(!cec_cfg_key_refusal(0x06, CEC_KEYFOR_PAN, &w) && !cec_cfg_key_refusal('V', CEC_KEYFOR_PAN, &w),
          "pan: mouse 5 and V allowed");
    CHECK(cec_cfg_key_refusal(0x01, CEC_KEYFOR_PAN, &w) && cec_cfg_key_refusal(0x04, CEC_KEYFOR_COMBAT, &w),
          "left/middle mouse buttons refused by number");
    /* sections */
    CHECK(cec_cfg_section("PAN_KEY") == 1 && cec_cfg_section("pan_key") == 1 && cec_cfg_section("GROUND_EQUIPMENT") == 1 &&
          cec_cfg_section("DECOY_CONTEXT") == 1 && cec_cfg_section("COMBAT_KEY") == 1, "sections: player settings in [Settings]");
    CHECK(cec_cfg_section("TARGET_DIAG") == 2 && cec_cfg_section("DEBUG") == 2, "sections: diagnostics in [Diagnostics]");
    CHECK(!cec_cfg_section("TEST_HOOKS") && !cec_cfg_section("GRACE_MS") && !cec_cfg_section("SEQ_DECOY") &&
          !cec_cfg_section("EXPERIMENT_PICK") && !cec_cfg_section("UNVERIFIED_COMMANDOS") && !cec_cfg_section("TEST_ART_FILE"),
          "sections: test hooks and experiments only from the environment");
    int n1 = 0, n2 = 0;
    while (cec_cfg_known(1, n1)) n1++;
    while (cec_cfg_known(2, n2)) n2++;
    CHECK(n1 == 30 && n2 == 4 && !cec_cfg_known(3, 0), "sections: 30 player settings, 4 diagnostics");
}

/* Stage 8.1 closure: the key fallbacks can never produce a conflicting binding. The refusal rules are the DLL's own
 * (cec_cfg_key_refusal); the resolution order mirrors cec_main.c's startup (COMBAT_KEY refused -> Space; PAN_KEY refused
 * -> Left Ctrl; then PAN_KEY equal to COMBAT_KEY -> Left Ctrl). Two keys conflict when one key press would be taken by
 * both handlers (combat_key_msg / pan_key_msg / GetKeyState): the same key, or the same modifier family where either
 * is the generic key or both are the same side. */
static int key_family(int vk)
{
    switch (vk) {
    case CEC_VK_CONTROL: case CEC_VK_LCONTROL: case CEC_VK_RCONTROL: return 1;
    case CEC_VK_SHIFT: case CEC_VK_LSHIFT: case CEC_VK_RSHIFT: return 2;
    case CEC_VK_MENU: case CEC_VK_LMENU: case CEC_VK_RMENU: return 3;
    }
    return 0;
}
static int keys_conflict(int a, int b)
{
    if (a == b) return 1;
    int fa = key_family(a), fb = key_family(b);
    return fa && fa == fb && (a == CEC_VK_CONTROL || a == CEC_VK_SHIFT || a == CEC_VK_MENU ||
                              b == CEC_VK_CONTROL || b == CEC_VK_SHIFT || b == CEC_VK_MENU);
}
static void test_alias_pick(void)
{
    /* D172: environment beats cec.ini whichever name; within one source the new name wins */
    CHECK(cec_cfg_alias_pick(0, 0, 0, 0) == 0, "alias: nothing set");
    CHECK(cec_cfg_alias_pick(0, 1, 1, 0) == 2, "alias: old name in the environment beats the new name in cec.ini");
    CHECK(cec_cfg_alias_pick(1, 1, 1, 1) == 1, "alias: new name in the environment wins over everything");
    CHECK(cec_cfg_alias_pick(0, 0, 1, 1) == 3, "alias: within cec.ini the new name wins");
    CHECK(cec_cfg_alias_pick(0, 0, 0, 1) == 4, "alias: old name in cec.ini alone is used");
    int ok = 1;
    for (int m = 0; m < 16; m++) {
        int a = m & 1, b = (m >> 1) & 1, c = (m >> 2) & 1, d = (m >> 3) & 1, k = cec_cfg_alias_pick(a, b, c, d);
        int env = a || b;
        if (!m != !k) ok = 0;                                  /* something set <=> something picked */
        if (k && !((k == 1 && a) || (k == 2 && b) || (k == 3 && c) || (k == 4 && d))) ok = 0; /* picks a set one */
        if (env && k > 2) ok = 0;                              /* environment beats the file */
    }
    CHECK(ok, "alias: all 16 combinations follow the precedence");
}

static void test_key_fallback(void)
{
    const char *w;
    CHECK(!cec_cfg_key_refusal(CEC_VK_SPACE, CEC_KEYFOR_COMBAT, &w) && !w, "fallback: Space is a free Combat Modifier key");
    CHECK(!cec_cfg_key_refusal(CEC_VK_Z, CEC_KEYFOR_PAN, &w) && !w, "fallback: Z is a free panning key (D170)");
    CHECK(!cec_cfg_key_refusal(CEC_VK_V, CEC_KEYFOR_PAN, &w) && !w, "fallback: V is a free panning key");
    CHECK(!cec_cfg_key_refusal(CEC_VK_LCONTROL, CEC_KEYFOR_PAN, &w) && w && strstr(w, "Ctrl+click"),
          "Left Ctrl stays allowed for panning, with the Ctrl+click caution");
    CHECK(cec_cfg_key_refusal(CEC_VK_LCONTROL, CEC_KEYFOR_COMBAT, &w) != NULL, "Ctrl is never the Combat Modifier key");
    CHECK(cec_cfg_pan_key(0, CEC_VK_SPACE) == CEC_VK_Z, "default: Z with the default Combat Modifier (Space)");
    CHECK(cec_cfg_pan_key(0, 0) == CEC_VK_Z, "default: Z with Combat Mode off");
    CHECK(cec_cfg_pan_key(0, CEC_VK_Z) == CEC_VK_V, "Combat Modifier on Z: panning falls back to V");
    CHECK(cec_cfg_pan_key(CEC_VK_Z, CEC_VK_Z) == CEC_VK_V, "PAN_KEY = Z and COMBAT_KEY = Z: V");
    CHECK(cec_cfg_pan_key(CEC_VK_V, CEC_VK_V) == CEC_VK_Z, "PAN_KEY = V and COMBAT_KEY = V: Z");
    CHECK(cec_cfg_pan_key(CEC_VK_LCONTROL, CEC_VK_SPACE) == CEC_VK_LCONTROL, "PAN_KEY = LCTRL honoured (configurable alternative)");
    /* every requested pair: 0 = not set (the default), 1..255 = any key the parser can yield (names and numbers); the
     * resolution order of cec_main.c: Combat Modifier first (refused -> Space), then cec_cfg_pan_key */
    long pairs = 0, bad_role = 0, bad_conflict = 0, bad_kept = 0, bad_pan_kept = 0, bad_ctrl = 0;
    for (int c = 0; c <= 255; c++)
        for (int p = 0; p <= 255; p++)
            for (int on = 0; on <= 1; on++) {
                int cm = CEC_VK_SPACE, req = 0;
                if (c && !cec_cfg_key_refusal(c, CEC_KEYFOR_COMBAT, &w)) cm = c;
                if (p && !cec_cfg_key_refusal(p, CEC_KEYFOR_PAN, &w)) req = p;
                int pan = cec_cfg_pan_key(req, on ? cm : 0);
                pairs++;
                if (cec_cfg_key_refusal(cm, CEC_KEYFOR_COMBAT, &w) || cec_cfg_key_refusal(pan, CEC_KEYFOR_PAN, &w)) bad_role++;
                if (on && keys_conflict(cm, pan)) bad_conflict++;
                if (c && !cec_cfg_key_refusal(c, CEC_KEYFOR_COMBAT, &w) && cm != c) bad_kept++;
                if (req && !(on && keys_conflict(cm, req)) && pan != req) bad_pan_kept++;
                if (!req && key_family(pan) == 1) bad_ctrl++; /* a fallback never lands on Ctrl */
            }
    CHECK(pairs == 2 * 256 * 256 && !bad_role, "fallback: every resolved key is allowed for its role (%ld of %ld cases refused)", bad_role, pairs);
    CHECK(!bad_conflict, "fallback: no resolved pair conflicts with the Combat Modifier key (%ld of %ld cases)", bad_conflict, pairs);
    CHECK(!bad_kept, "fallback: an accepted Combat Modifier key is never replaced (%ld)", bad_kept);
    CHECK(!bad_pan_kept, "fallback: an accepted, non-conflicting PAN_KEY is honoured exactly (%ld)", bad_pan_kept);
    CHECK(!bad_ctrl, "fallback: the pan key falls back to Ctrl in no case (%ld)", bad_ctrl);
    /* the family overlaps the equality test alone would miss are excluded by the role rules */
    int fam_ok = 1;
    for (int c = 1; c <= 255; c++)
        for (int p = 1; p <= 255; p++)
            if (c != p && keys_conflict(c, p) && !cec_cfg_key_refusal(c, CEC_KEYFOR_COMBAT, &w) &&
                !cec_cfg_key_refusal(p, CEC_KEYFOR_PAN, &w))
                fam_ok = 0;
    CHECK(fam_ok, "fallback: no two different keys of one modifier family are both accepted (Ctrl only for panning, Alt only for combat, Shift never)");
}

/* Stage 7: camera panning logic (cec_pan.c) */
static void test_pan(void)
{
    cec_pan_cfg c;
    cec_pan_cfg_default(&c);
    CHECK(c.sens == 1.0f && !c.inv_x && !c.inv_y, "pan default: sensitivity 1, not inverted");
    CHECK(cec_pan_parse_sens("2.5", &c) && c.sens == 2.5f, "pan sens 2.5");
    CHECK(!cec_pan_parse_sens("0", &c) && c.sens == 2.5f, "pan sens 0 refused, kept");
    CHECK(!cec_pan_parse_sens("25", &c) && !cec_pan_parse_sens("abc", &c) && !cec_pan_parse_sens("1x", &c) &&
          !cec_pan_parse_sens("", &c) && c.sens == 2.5f, "pan sens out of range / junk refused");
    CHECK(cec_pan_parse_sens("0.05", &c) && cec_pan_parse_sens("20", &c) && c.sens == 20.0f, "pan sens bounds");
    CHECK(cec_pan_parse_invert("x", &c) && c.inv_x && !c.inv_y, "invert x");
    CHECK(cec_pan_parse_invert("Y", &c) && !c.inv_x && c.inv_y, "invert y");
    CHECK(cec_pan_parse_invert("both", &c) && c.inv_x && c.inv_y, "invert both");
    CHECK(cec_pan_parse_invert("0", &c) && !c.inv_x && !c.inv_y, "invert off");
    CHECK(!cec_pan_parse_invert("z", &c) && !c.inv_x && !c.inv_y, "invert junk refused");
    float mx, my;
    cec_pan_cfg_default(&c);
    cec_pan_delta(&c, 10, -4, 1.0f, &mx, &my);
    CHECK(mx == 10.0f && my == -4.0f, "pan delta 1:1 in the mouse's direction (%g,%g)", mx, my);
    cec_pan_delta(&c, 10, 7, 1.0f, &mx, &my);
    CHECK(mx > 0 && my > 0, "pan diagonal down-right");
    cec_pan_delta(&c, 0, 0, 1.0f, &mx, &my);
    CHECK(mx == 0.0f && my == 0.0f, "no motion, no camera step (no inertia)");
    c.sens = 2.0f;
    cec_pan_delta(&c, 3, 3, 2.0f, &mx, &my);
    CHECK(mx == 3.0f && my == 3.0f, "sensitivity and scale: 3 counts x2 / scale 2 = 3 (%g)", mx);
    c.inv_x = 1;
    cec_pan_delta(&c, 3, 3, 2.0f, &mx, &my);
    CHECK(mx == -3.0f && my == 3.0f, "x inverted only");
    c.inv_y = 1;
    cec_pan_delta(&c, -5, 5, 1.0f, &mx, &my);
    CHECK(mx == 10.0f && my == -10.0f, "both inverted");
    cec_pan_cfg_default(&c);
    cec_pan_delta(&c, 4, 4, 0.0f, &mx, &my);
    CHECK(mx == 4.0f, "scale 0 treated as 1");
    cec_pan_delta(&c, 4, 4, 0.0f / 0.0f, &mx, &my);
    CHECK(mx == 4.0f, "scale NaN treated as 1");
    cec_pan_delta(&c, 10, 10, 100.0f, &mx, &my);
    CHECK(mx == 1.0f, "scale clamped to 10");
    int ax, ay;
    CHECK(!cec_pan_anchor(300, 200, 640, 480, &ax, &ay) && ax == 300 && ay == 200, "anchor inside unchanged");
    CHECK(cec_pan_anchor(0, 479, 640, 480, &ax, &ay) && ax == CEC_PAN_EDGE_MARGIN && ay == 480 - 3 - CEC_PAN_EDGE_MARGIN,
          "anchor at the bottom-left edge moved inward (%d,%d)", ax, ay);
    CHECK(cec_pan_anchor(639, 100, 640, 480, &ax, &ay) && ax == 640 - 3 - CEC_PAN_EDGE_MARGIN && ax < 638 && ay == 100,
          "anchor at the right edge out of the band x >= w-2");
    cec_pan_press p;
    memset(&p, 0, sizeof p);
    p.play = p.foreground = 1;
    p.w = 640; p.h = 480;
    p.cx = 300; p.cy = 200; p.world_known = 1; p.world_x = 300; p.world_y = 201;
    CHECK(cec_pan_decide(&p) == CEC_PAN_ENGAGE, "press over the world view engages");
    p.cy = 20; p.world_y = 20;
    CHECK(cec_pan_decide(&p) == CEC_PAN_INTERFACE, "press over the portraits stays native (Ctrl+click grouping)");
    p.cy = 200; p.world_x = 100;
    CHECK(cec_pan_decide(&p) == CEC_PAN_WAIT, "world mouse not applied yet: wait");
    p.waited_ms = CEC_PAN_WAIT_MS;
    CHECK(cec_pan_decide(&p) == CEC_PAN_NOT_APPLIED, "not applied in time: native (interface panel, knapsack)");
    p.world_x = 300; p.waited_ms = 0;
    p.button_held = 1;
    CHECK(cec_pan_decide(&p) == CEC_PAN_BUTTON, "button held: native (drag, Ctrl+click)");
    p.button_held = 0; p.other_modifier = 1;
    CHECK(cec_pan_decide(&p) == CEC_PAN_MODIFIER, "Alt/Shift held: native camera/eye modes");
    p.other_modifier = 0; p.foreground = 0;
    CHECK(cec_pan_decide(&p) == CEC_PAN_BACKGROUND, "background: no panning");
    p.foreground = 1; p.play = 0;
    CHECK(cec_pan_decide(&p) == CEC_PAN_NOT_PLAY, "menu/pause: no panning");
    p.play = 1; p.cx = 700;
    CHECK(cec_pan_decide(&p) == CEC_PAN_INTERFACE, "outside the screen: native");
    /* Stage 8.2: a press during continuous mouse motion (the live pointer ahead of the applied one) */
    memset(&p, 0, sizeof p);
    p.play = p.foreground = 1;
    p.w = 640; p.h = 480;
    p.cx = 330; p.cy = 365; p.world_known = 1; p.world_x = 318; p.world_y = 352;
    CHECK(cec_pan_decide(&p) == CEC_PAN_WAIT, "moving, applied position unknown: wait (as before)");
    p.applied_known = 1; p.applied_x = 318; p.applied_y = 351; p.moved_ms = 16;
    CHECK(cec_pan_decide(&p) == CEC_PAN_ENGAGE, "moving pointer: the world mouse holds the applied position: engages at once");
    p.moved_ms = CEC_PAN_MOTION_MS + 1;
    CHECK(cec_pan_decide(&p) == CEC_PAN_WAIT, "no pointer move recently (stale applied position, focus back): wait");
    p.moved_ms = CEC_PAN_MOTION_MS;
    CHECK(cec_pan_decide(&p) == CEC_PAN_ENGAGE, "a move within the motion window still counts");
    p.waited_ms = 0;
    CHECK(cec_pan_decide(&p) == CEC_PAN_ENGAGE, "no waiting time needed");
    p.applied_x = 200;
    CHECK(cec_pan_decide(&p) == CEC_PAN_WAIT, "world mouse matches neither (knapsack, stale): wait");
    p.waited_ms = CEC_PAN_WAIT_MS;
    CHECK(cec_pan_decide(&p) == CEC_PAN_NOT_APPLIED, "... and still waiting after the wait time");
    p.waited_ms = 0; p.applied_x = 318; p.applied_y = 40; p.world_y = 40;
    CHECK(cec_pan_decide(&p) == CEC_PAN_WAIT, "applied position over the portrait bar never engages");
    p.applied_y = 351; p.world_y = 352; p.cy = 30;
    CHECK(cec_pan_decide(&p) == CEC_PAN_INTERFACE, "moving into the portraits (live pointer there): native");
    p.cy = 365; p.applied_x = 650; p.world_x = 650;
    CHECK(cec_pan_decide(&p) == CEC_PAN_WAIT, "applied position outside the screen never engages");
    p.applied_x = 318; p.world_x = 318; p.world_known = 0;
    CHECK(cec_pan_decide(&p) == CEC_PAN_WAIT, "world mouse unknown: wait");
    p.world_known = 1; p.button_held = 1;
    CHECK(cec_pan_decide(&p) == CEC_PAN_BUTTON, "moving with a button held: native (drag)");
    p.button_held = 0; p.other_modifier = 1;
    CHECK(cec_pan_decide(&p) == CEC_PAN_MODIFIER, "moving with Alt/Shift: native");
    for (int d = CEC_PAN_ENGAGE; d <= CEC_PAN_NO_VIEW; d++) CHECK(strcmp(cec_pan_why(d), "?") != 0, "why %d", d);
}

int main(int argc, char **argv)
{
    char hex[65];
    /* FIPS 180-4 test vectors */
    hash_str("", hex);
    CHECK(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "empty: %s", hex);
    hash_str("abc", hex);
    CHECK(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "abc: %s", hex);
    hash_str("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", hex);
    CHECK(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"), "448-bit: %s", hex);

    if (argc >= 3) {
        CHECK(hash_file(argv[1], hex) && !strcmp(hex, CEC_EXE_SHA256), "supported exe hash: %s", hex);
        CHECK(hash_file(argv[2], hex) && strcmp(hex, CEC_EXE_SHA256) != 0, "other file must not match");
    } else {
        printf("note: exe hash checks skipped (no paths given)\n");
    }

    /* ---------------- generic cycle (list sizes 0, 1, 2, 3, 5) */
    {
        int e0[1] = {0};
        CHECK(cec_cycle(0, e0, -1, 1) == -1, "empty list: nothing");
        CHECK(cec_cycle(1, e0, -1, 1) == -1 && cec_cycle(1, e0, -1, -1) == -1, "single unavailable: nothing");
        int e1[1] = {1};
        CHECK(cec_cycle(1, e1, -1, 1) == 0 && cec_cycle(1, e1, -1, -1) == 0, "single, none selected: select it");
        CHECK(cec_cycle(1, e1, 0, 1) == -1 && cec_cycle(1, e1, 0, -1) == -1 && cec_cycle(1, e1, 0, 7) == -1,
              "single already selected: nothing");
        int e2[2] = {1, 1};
        CHECK(cec_cycle(2, e2, -1, 1) == 0, "2: up from none -> first");
        CHECK(cec_cycle(2, e2, -1, -1) == 1, "2: down from none -> last");
        CHECK(cec_cycle(2, e2, 0, 1) == 1 && cec_cycle(2, e2, 1, 1) == 0, "2: forward + wrap");
        CHECK(cec_cycle(2, e2, 0, -1) == 1 && cec_cycle(2, e2, 1, -1) == 0, "2: backward + wrap");
        CHECK(cec_cycle(2, e2, 0, 2) == -1 && cec_cycle(2, e2, 0, 3) == 1, "2: whole turns change nothing");
        CHECK(cec_cycle(2, e2, -1, 2) == 1 && cec_cycle(2, e2, -1, -2) == 0, "2: two notches from none");
        int e2b[2] = {0, 1};
        CHECK(cec_cycle(2, e2b, -1, 1) == 1 && cec_cycle(2, e2b, 1, 1) == -1 && cec_cycle(2, e2b, 1, -1) == -1,
              "2 with first unavailable: only the second, no change once selected");
        int e3[3] = {1, 1, 1};
        CHECK(cec_cycle(3, e3, 0, 1) == 1 && cec_cycle(3, e3, 1, 1) == 2 && cec_cycle(3, e3, 2, 1) == 0, "3: forward wrap");
        CHECK(cec_cycle(3, e3, 0, -1) == 2 && cec_cycle(3, e3, 2, -1) == 1, "3: backward wrap");
        CHECK(cec_cycle(3, e3, -1, -1) == 2 && cec_cycle(3, e3, -1, 1) == 0, "3: entry from none");
        CHECK(cec_cycle(3, e3, 0, 4) == 1 && cec_cycle(3, e3, 0, -4) == 2, "3: multi-step");
        int e3b[3] = {1, 0, 1};
        CHECK(cec_cycle(3, e3b, 0, 1) == 2 && cec_cycle(3, e3b, 2, 1) == 0 && cec_cycle(3, e3b, 2, -1) == 0,
              "3: unavailable middle skipped both ways");
        CHECK(cec_cycle(3, e3b, 1, 1) == 2 && cec_cycle(3, e3b, 1, -1) == 0, "3: from an ineligible current");
        int e5[5] = {1, 0, 1, 1, 0};
        CHECK(cec_cycle(5, e5, 3, 1) == 0 && cec_cycle(5, e5, 0, -1) == 3 && cec_cycle(5, e5, -1, -1) == 3,
              "5: wrap skipping unavailable ends");
        CHECK(cec_cycle(5, e5, 0, 1000001) == 3 && cec_cycle(5, e5, 0, -1000001) == 2, "5: huge step counts (ring 0,2,3)");
    }

    /* ---------------- wheel planning against game state (Green Beret: [knife, pistol]) */
    cec_view gb;
    memset(&gb, 0, sizeof gb);
    gb.gameplay = 1; gb.ally_panel = 1; gb.token = "COMANDO"; gb.state = 2;
    int types[] = {P, K, 0xf, 0x25, 0x26, 0x27, 0x21, 0x46, 0x47}, disp[] = {1, 1, 1, 1, 0, 0, 1, 1, 0};
    gb.slot_count = 9;
    for (int i = 0; i < 9; i++) { gb.slots[i].type = types[i]; gb.slots[i].disponible = disp[i]; }
    cec_view v;
    cec_plan pl;
    pl = cec_plan_wheel(&gb, 1, 0);
    CHECK(TGT(pl) == K, "movement mode, up -> knife (first)");
    pl = cec_plan_wheel(&gb, -1, 0);
    CHECK(TGT(pl) == P, "movement mode, down -> pistol (last)");
    v = gb; v.state = 3; v.sel_type = K;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == P && TGT(cec_plan_wheel(&v, -1, 0)) == P, "knife: up/down -> pistol (wrap)");
    v = gb; v.state = 3; v.sel_type = P;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == K && TGT(cec_plan_wheel(&v, -1, 0)) == K, "pistol: up/down -> knife (wrap)");
    v = gb; v.state = 3; v.sel_type = K;
    CHECK(cec_plan_wheel(&v, 2, 0).decision == CEC_SKIP_NO_CHANGE, "two notches from knife = full turn: nothing");
    CHECK(TGT(cec_plan_wheel(&v, -3, 0)) == P, "three notches down from knife -> pistol");
    /* original controls: the game state is the only source; pressing G manually means sel = pistol */
    v = gb; v.state = 3; v.sel_type = P;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == K, "after manual G, wheel up -> knife");
    /* item outside the list selected (decoy) counts as movement mode */
    v = gb; v.state = 3; v.sel_type = 0x25;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == K && TGT(cec_plan_wheel(&v, -1, 0)) == P, "decoy selected: enter list at ends");
    /* availability */
    v = gb; v.slots[1].disponible = 0;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == P, "knife unavailable: up -> pistol");
    v.state = 3; v.sel_type = P;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_NO_CHANGE, "only pistol available and selected: nothing");
    v = gb; v.slots[0].disponible = 0; v.slots[1].disponible = 0;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_NONE_ELIGIBLE, "nothing available: nothing");
    v = gb; v.slot_count = 2; v.slots[0].type = 0xf; v.slots[1].type = 0x46;
    CHECK(cec_plan_wheel(&v, -1, 0).decision == CEC_SKIP_NONE_ELIGIBLE, "items missing from knapsack: nothing");
    /* armed-action states (runtime-confirmed transitions, F.3) */
    v = gb; v.state = 4; v.armed_type = K;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == P && TGT(cec_plan_wheel(&v, -1, 0)) == P, "knife armed: wheel -> pistol (G -> state 5)");
    v = gb; v.state = 5; v.armed_type = K; v.sel_type = P;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_ARMED_NOT_SELECTABLE &&
              cec_plan_wheel(&v, -1, 0).decision == CEC_SKIP_ARMED_NOT_SELECTABLE,
          "pistol over armed knife: knife not reachable by hot key -> nothing (reported as armed-not-selectable)");
    v = gb; v.state = 4; v.armed_type = 0;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == K && TGT(cec_plan_wheel(&v, -1, 0)) == P, "plain move armed: like movement mode");
    v = gb; v.state = 5; v.armed_type = 0; v.sel_type = K;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == P, "knife selected during a move: -> pistol");
    v = gb; v.state = 4; v.armed_type = P;
    CHECK(TGT(cec_plan_wheel(&v, 1, 0)) == K, "pistol armed: -> knife");
    /* pending (posted, not yet applied by the game) */
    v = gb; v.state = 3; v.sel_type = K;
    CHECK(TGT(cec_plan_wheel(&v, 1, P)) == K, "pistol pending over stale knife: up -> knife again");
    CHECK(cec_plan_wheel(&gb, 1, K).decision == CEC_SEND && TGT(cec_plan_wheel(&gb, 1, K)) == P, "knife pending from idle: up -> pistol");
    v = gb; v.state = 4; v.armed_type = K;
    CHECK(cec_plan_wheel(&v, 1, P).decision == CEC_SKIP_ARMED_NOT_SELECTABLE, "pistol pending over armed knife: knife blocked");
    /* gates (Stage 2 safeguards retained) */
    v = gb; v.token = "FRANCOT";
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SEND, "sniper -> his own list (Stage 6.1, verified)");
    v = gb; v.token = "PILOTO";
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_UNSUPPORTED_COMMANDO, "unknown token (PILOTO) -> skip");
    v = gb; v.ally_panel = 0;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_NO_PANEL, "no panel -> skip");
    v = gb; v.gameplay = 0;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_NOT_GAMEPLAY, "menu open -> skip");
    v = gb; v.state = 1;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_STATE, "inactive panel -> skip");
    v = gb; v.uflags = 0x10;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_UNIT_FLAGS, "blocking flags 0x10 -> skip");
    v = gb; v.uflags = 0x8;
    CHECK(cec_plan_wheel(&v, 1, 0).decision == CEC_SKIP_UNIT_FLAGS, "resync flag 0x8 -> skip");
    CHECK(cec_list_for_token("COMANDO") && cec_list_for_token("COMANDO")->count == 2 &&
          cec_list_for_token("COMANDO")->actions[0].key == 'X' && cec_list_for_token("COMANDO")->actions[1].key == 'G',
          "Green Beret list = [knife X, pistol G]");

    /* wheel messages -> detent steps (Stage 3.1) */
    {
        cec_wheel_norm w;
        memset(&w, 0, sizeof w);
        int why;
        CHECK(cec_wheel_step(&w, 120, 1000, &why) == 1 && why == CEC_WN_STEP, "one notch up = +1");
        CHECK(cec_wheel_step(&w, 120, 1100, &why) == 1, "next detent 100 ms later = +1");
        CHECK(cec_wheel_step(&w, 120, 1100, &why) == 0 && why == CEC_WN_SAME_DETENT, "second notch, same input time = same detent");
        CHECK(cec_wheel_step(&w, 120, 1108, &why) == 0 && why == CEC_WN_SAME_DETENT, "within 8 ms = same detent");
        CHECK(cec_wheel_step(&w, 120, 1109 + 30, &why) == 1, "30 ms later = new detent");
        CHECK(cec_wheel_step(&w, -120, 1140, &why) == -1, "reversal is never absorbed");
        CHECK(cec_wheel_step(&w, -720, 1300, &why) == -1, "merged message of 6 notches = one step");
        CHECK(cec_wheel_step(&w, 240, 1400, &why) == 1, "merged 240 = one step");
        memset(&w, 0, sizeof w);
        CHECK(cec_wheel_step(&w, 60, 10, &why) == 0 && why == CEC_WN_PARTIAL, "half notch waits");
        CHECK(cec_wheel_step(&w, 60, 12, &why) == 1, "second half completes the notch (partials are never absorbed)");
        CHECK(cec_wheel_step(&w, 30, 14, &why) == 0 && cec_wheel_step(&w, 30, 16, &why) == 0 &&
                  cec_wheel_step(&w, 30, 18, &why) == 0 && cec_wheel_step(&w, 30, 20, &why) == 1,
              "high-resolution wheel: 4 x 30 = one step");
        CHECK(cec_wheel_step(&w, 90, 30, &why) == 0 && cec_wheel_step(&w, -30, 40, &why) == 0 && w.acc == -30,
              "direction reversal drops stale remainder");
        CHECK(cec_wheel_step(&w, 0, 50, &why) == 0 && why == CEC_WN_ZERO, "zero delta ignored");
        memset(&w, 0, sizeof w);
        CHECK(cec_wheel_step(&w, 120, 0xFFFFFFFCu, &why) == 1 && cec_wheel_step(&w, 120, 2, &why) == 0,
              "input time wrap-around handled");
    }
    /* KDE ScrollFactor 1.5 over XWayland: each physical detent arrives as 1 or 2 notches (alternating),
     * either merged (240) or as two messages with the same input time. Every detent must be one step. */
    {
        const int pattern_merged[] = {120, 240, 120, 240, 120};
        cec_wheel_norm w;
        memset(&w, 0, sizeof w);
        int steps = 0;
        for (int d = 0; d < 5; d++) steps += cec_wheel_step(&w, pattern_merged[d], 1000 + 150u * d, NULL);
        CHECK(steps == 5, "factor 1.5, merged: 5 detents up = 5 steps (was 7 notches)");
        memset(&w, 0, sizeof w);
        steps = 0;
        for (int d = 0; d < 5; d++) {
            steps += cec_wheel_step(&w, -120, 5000 + 150u * d, NULL);
            if (d % 2) steps += cec_wheel_step(&w, -120, 5000 + 150u * d, NULL); /* split pair */
        }
        CHECK(steps == -5, "factor 1.5, split pairs: 5 detents down = -5 steps");
        /* the user's reported failure: from movement mode the FIRST detent must select the knife (up)
         * or the pistol (down), whichever way the XWayland remainder falls */
        for (int first = 1; first <= 2; first++) {
            memset(&w, 0, sizeof w);
            int st = cec_wheel_step(&w, 120 * first, 7000, NULL);
            CHECK(TGT(cec_plan_wheel(&gb, st, 0)) == K, "movement mode, first detent up (%d notches) selects KNIFE", first);
            memset(&w, 0, sizeof w);
            st = cec_wheel_step(&w, -120 * first, 7000, NULL);
            CHECK(TGT(cec_plan_wheel(&gb, st, 0)) == P, "movement mode, first detent down (%d notches) selects PISTOL", first);
        }
    }
    /* synchronisation primitives */
    CHECK(cec_pending_check(0, 0, 1, 0, 0, 0, 1000) == CEC_PENDING_NONE, "no pending");
    CHECK(cec_pending_check(K, 0, 1, 0, 0, 10, 1000) == CEC_PENDING_IN_FLIGHT, "pending, not applied: in flight");
    CHECK(cec_pending_check(K, 1, 1, K, 0, 10, 1000) == CEC_PENDING_CONFIRMED, "applied and selected: confirmed");
    CHECK(cec_pending_check(K, 1, 1, 0, K, 10, 1000) == CEC_PENDING_CONFIRMED, "applied and armed: confirmed");
    CHECK(cec_pending_check(K, 1, 1, P, K + 0x100, 10, 1000) == CEC_PENDING_REJECTED, "applied, not selected: rejected at once");
    CHECK(cec_pending_check(K, 1, 1, P, K, 10, 1000) == CEC_PENDING_REJECTED,
          "state 5: knife key refused while the knife is armed under the pistol = rejected, not confirmed");
    CHECK(cec_pending_check(K, 0, 0, 0, 0, 10, 1000) == CEC_PENDING_PANEL_CHANGED, "panel changed: dropped");
    CHECK(cec_pending_check(K, 0, 1, 0, 0, 1001, 1000) == CEC_PENDING_TIMEOUT, "game loop stalled: timeout");
    CHECK(cec_pending_check(K, 0, 1, 0, 0, 999, 1000) == CEC_PENDING_IN_FLIGHT, "just below timeout: still in flight");

    simulate_tests(&gb);
    internal_wheel_tests(&gb);
    plan_to_tests(&gb);
    context_tests(&gb);
    memory_tests(&gb);
    hand_tests(&gb);
    carry_wheel_tests(&gb);
    single_action_tests(&gb);
    weapon_batch_tests();
    stage62_rule_tests();
    hand_decoy_tests(&gb);
    k1_tests();

    /* ---------------- Stage 4.1 target classification (flag words read from the running game, F.10) */
    {
        const uint32_t SEL = 0xE4;
        cec_elem_facts none = {0, 0, 0, 0};
        cec_elem_facts soldier = {1, 1, 0x88004, 0x10}, sentry_still = {1, 1, 0x88004, 0x11};
        cec_elem_facts dead = {1, 1, 0x9020, 0x12}, gb_e = {1, 2, 0x8008, SEL}, other = {1, 2, 0x8008, 0xE5};
        cec_elem_facts truck = {1, 1, 0x240810, 0x20}, hut = {1, 1, 0x200211, 0x21}, barrel = {1, 1, 0x200010, 0x22};
        cec_elem_facts gun = {1, 1, 0x288005, 0x23}, decoy = {1, 1, 0x101, 0x24}, odd = {1, 1, 0x0, 0x25};
        cec_elem_facts dead_ally = {1, 2, 0x9048, 0xE6}, unknown_class = {1, 0, 0x88004, 0x26};
        CHECK(cec_classify_target(0, 1, &soldier, &none, SEL) == CEC_TGT_NOT_GAMEPLAY, "tgt: menu/not playing");
        CHECK(cec_classify_target(1, 0, &soldier, &none, SEL) == CEC_TGT_INTERFACE, "tgt: pointer over interface");
        CHECK(cec_classify_target(1, 1, &none, &none, SEL) == CEC_TGT_GROUND, "tgt: nothing -> ground");
        CHECK(cec_classify_target(1, 1, NULL, NULL, SEL) == CEC_TGT_GROUND, "tgt: NULL facts -> ground");
        CHECK(cec_classify_target(1, 1, &soldier, &none, SEL) == CEC_TGT_ENEMY_ALIVE &&
              cec_classify_target(1, 1, &sentry_still, &none, SEL) == CEC_TGT_ENEMY_ALIVE, "tgt: living soldiers");
        CHECK(cec_classify_target(1, 1, &none, &dead, SEL) == CEC_TGT_ENEMY_DEAD, "tgt: dead body (not picked) -> dead");
        CHECK(cec_classify_target(1, 1, &soldier, &dead, SEL) == CEC_TGT_ENEMY_ALIVE,
              "tgt: living soldier over a body -> the living one (the game's pick wins)");
        CHECK(cec_classify_target(1, 1, &gb_e, &none, SEL) == CEC_TGT_SELECTED_COMMANDO, "tgt: selected commando");
        CHECK(cec_classify_target(1, 1, &other, &none, SEL) == CEC_TGT_FRIENDLY_COMMANDO, "tgt: other commando");
        CHECK(cec_classify_target(1, 1, &dead_ally, &none, SEL) == CEC_TGT_COMMANDO_DEAD, "tgt: dead commando");
        CHECK(cec_classify_target(1, 1, &truck, &none, SEL) == CEC_TGT_OBJECT &&
              cec_classify_target(1, 1, &barrel, &none, SEL) == CEC_TGT_OBJECT, "tgt: truck/barrel -> object");
        CHECK(cec_classify_target(1, 1, &hut, &none, SEL) == CEC_TGT_BUILDING, "tgt: hut -> building");
        CHECK(cec_classify_target(1, 1, &gun, &none, SEL) == CEC_TGT_ENEMY_ALIVE,
              "tgt: manned machine gun has FL_VIS_SOLDADOALEMAN -> enemy (documented ambiguity)");
        CHECK(cec_classify_target(1, 1, &decoy, &none, SEL) == CEC_TGT_DECOY, "tgt: decoy");
        CHECK(cec_classify_target(1, 1, &odd, &none, SEL) == CEC_TGT_UNKNOWN, "tgt: no known flag -> unknown, not guessed");
        CHECK(cec_classify_target(1, 1, &unknown_class, &none, SEL) == CEC_TGT_UNKNOWN, "tgt: unknown class -> unknown");
        CHECK(!strcmp(cec_target_class_name(CEC_TGT_ENEMY_DEAD), "enemy-dead") &&
              !strcmp(cec_target_class_name(CEC_TGT__COUNT), "?") && !strcmp(cec_target_class_name(-1), "?"),
              "tgt: names");
        /* pointer vs the game's world mouse (values from the runtime boundary probe, F.10) */
        CHECK(cec_over_world(1, 320, 240, 318, 238) && cec_over_world(1, 5, 240, 3, 238) && cec_over_world(1, 320, 478, 318, 476),
              "world: game followed the pointer (offset 2)");
        CHECK(cec_over_world(1, 320, 46, 318, 45), "world: top edge clamped by 1 px still counts");
        CHECK(!cec_over_world(1, 320, 44, 318, 238) && !cec_over_world(1, 320, 44, 318, 42), "world: top bar never");
        CHECK(!cec_over_world(1, 600, 420, 318, 238) && !cec_over_world(1, 610, 300, 558, 358),
              "world: knapsack / notebook (game kept an old position)");
        CHECK(cec_over_world(0, 0, 0, 318, 238), "world: no WM_MOUSEMOVE yet -> trust the game");
    }

    /* ---- Stage 4.2: movement validity (mirror of FUN_00570d60 mode 0) and the conservative body rule */
    {
        CHECK(cec_walk_class(1, 0, 0) == CEC_WALK_DIRECT && cec_walk_class(1, 2, 0) == CEC_WALK_DIRECT &&
              cec_walk_class(1, 1, 0) == CEC_WALK_DIRECT && cec_walk_class(1, 0, 1 | 2) == CEC_WALK_DIRECT,
              "walk: land / snow / shallow water, sloped or overlapping: valid destination");
        CHECK(cec_walk_class(1, 0, CEC_SECTOR_NOTRANSITABLE) == CEC_WALK_REDIRECTED &&
              cec_walk_class(1, 0, 8) == CEC_WALK_REDIRECTED && cec_walk_class(1, CEC_SECTOR_DEEPWATER, 0) == CEC_WALK_REDIRECTED,
              "walk: NOTRANSITABLE, flag 8, deep water: the game redirects to a neighbour");
        CHECK(cec_walk_class(0, 0, 0) == CEC_WALK_UNKNOWN && cec_walk_class(1, 7, 0) == CEC_WALK_UNKNOWN,
              "walk: no sector / implausible type: unknown");
        CHECK(!strcmp(cec_walk_class_name(CEC_WALK_REDIRECTED), "redirected") && !strcmp(cec_sector_type_name(3), "DEEPWATER") &&
              !strcmp(cec_sector_type_name(9), "?"), "walk: names");
        /* VIGI_COM0 after a stab: flags 0x9020 (F.10); membership as set by ClassAcMuerte */
        CHECK(cec_body_eligible(1, 0x9020, CEC_MEMBER_VISIBLES | 2, 0), "body: dead soldier in VISIBLES, outside");
        CHECK(!cec_body_eligible(1, 0x9020, 2, 0), "body: not in VISIBLES -> never reported");
        CHECK(!cec_body_eligible(1, 0x9020, CEC_MEMBER_VISIBLES, 0x1234), "body: inside a building/vehicle -> never reported");
        CHECK(!cec_body_eligible(1, 0x88004, CEC_MEMBER_VISIBLES, 0) && !cec_body_eligible(1, 0x1000, CEC_MEMBER_VISIBLES, 0),
              "body: alive, or dead without the dead-soldier flag -> no");
        CHECK(cec_body_eligible(2, 0x1048, CEC_MEMBER_VISIBLES, 0) && !cec_body_eligible(2, 0x1020, CEC_MEMBER_VISIBLES, 0) &&
              !cec_body_eligible(0, 0x9020, CEC_MEMBER_VISIBLES, 0), "body: dead commando needs FL_VIS_ALIADOMUERTO; unknown kind never");
    }

    test_stage5();
    test_art();
    test_pan();
    test_cfg();
    test_key_fallback();
    test_alias_pick();
    {
        /* Stage 6.4 Combat Modifier (D144): defaults and cycling over the usable combat weapons */
        static const struct { const char *tok; int def; } d[] = {{"COMANDO", 0x01}, {"FRANCOT", 0x0C}, {"LANCHERO", 0x01},
                                                                 {"ARTIFIC", 0x01}, {"CONDUC", 0x20}, {"ESPIA", 0x01}};
        for (unsigned i = 0; i < sizeof d / sizeof d[0]; i++) {
            int n = 0, all[CEC_MAX_LIST] = {1, 1, 1, 1, 1, 1, 1, 1};
            const int *l = cec_combat_list(d[i].tok, &n);
            CHECK(l && n >= 2 && l[0] == d[i].def && cec_combat_pick(l, n, all, 0, 0) == d[i].def,
                  "6.4 %s: default combat weapon 0x%02x on the press", d[i].tok, d[i].def);
            CHECK(cec_combat_pick(l, n, all, d[i].def, 0) == 0, "6.4 %s: default already current -> nothing", d[i].tok);
            int cur = d[i].def, seen = 0;
            for (int k = 0; k < n; k++) { cur = cec_combat_pick(l, n, all, cur, 1); seen += cur != 0; }
            CHECK(seen == n && cur == d[i].def, "6.4 %s: the wheel visits every combat weapon and wraps", d[i].tok);
            for (int k = 0; k < n; k++)   /* nothing in the list is a non-weapon (Hand, first aid, insignia, equipment) */
                CHECK(l[k] != CEC_ITEM_HAND && l[k] != CEC_ITEM_FIRSTAID && l[k] != 0x24 && l[k] != 0x25 && l[k] != 0x21 &&
                      l[k] != 0x05 && l[k] != 0x04 && l[k] != 0x49 && l[k] != 0x03, "6.4 %s: entry %d is a weapon", d[i].tok, k);
        }
        int n = 0;
        const int *l = cec_combat_list("FRANCOT", &n);
        int no_rifle[CEC_MAX_LIST] = {0, 1};
        CHECK(cec_combat_pick(l, n, no_rifle, 0, 0) == 0x01, "6.4 Sniper without rifle ammunition: the pistol (unavailable skipped)");
        CHECK(cec_combat_pick(l, n, no_rifle, 0x01, 1) == 0 && cec_combat_pick(l, n, no_rifle, 0x01, -1) == 0,
              "6.4 only one usable weapon: the wheel changes nothing");
        int none[CEC_MAX_LIST] = {0};
        CHECK(cec_combat_pick(l, n, none, 0, 0) == 0 && cec_combat_pick(l, n, none, 0, 1) == 0, "6.4 nothing usable: nothing");
        l = cec_combat_list("COMANDO", &n);
        int all2[CEC_MAX_LIST] = {1, 1};
        CHECK(cec_combat_pick(l, n, all2, 0x25 /* decoy selected */, 0) == 0x01 && cec_combat_pick(l, n, all2, 0x25, 1) == 0x01 &&
              cec_combat_pick(l, n, all2, 0x25, -1) == 0x07, "6.4 from equipment: the press gives the default, the wheel enters at either end");
        CHECK(cec_combat_list("BOGUS", &n) == NULL && n == 0, "6.4 unknown commando: no combat list");
        cec_ctx c;
        memset(&c, 0, sizeof c); cec_ctx_reset(&c);
        c.owner = CEC_OWN_PLAYER; c.lock = CEC_LOCK_TARGET; c.tried = 1;
        cec_ctx_combat_release(&c, 1);
        CHECK(c.owner == CEC_OWN_AUTO && c.lock == CEC_LOCK_NONE && !c.tried, "6.4 release: the modifier's weapon goes back to the context");
        c.owner = CEC_OWN_PLAYER; c.tried = 1;
        cec_ctx_combat_release(&c, 0);
        CHECK(c.owner == CEC_OWN_PLAYER && !c.tried, "6.4 release: the player's own use of it keeps its ownership");
    }
    printf("%d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
