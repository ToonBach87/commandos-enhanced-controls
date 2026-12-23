#include <string.h>
#include "cec_context.h"

const char *cec_op_name(int op)
{
    static const char *n[] = {"none", "select", "deselect"};
    return op >= 0 && op <= CEC_OP_DESELECT ? n[op] : "?";
}

const char *cec_why_name(int why)
{
    static const char *n[] = {"ok", "already", "unavailable", "move-not-selectable-over-armed-item", "guard",
                              "selection-not-ours", "player-lock", "wheel-choice", "no-context", "no-default",
                              "tried", "player-armed-another-weapon", "armed-order-not-finished", "carrying-a-body"};
    return why >= 0 && why <= CEC_WHY_CARRYING ? n[why] : "?";
}

const char *cec_owner_name(int o)
{
    static const char *n[] = {"none", "auto", "wheel", "player"};
    return o >= 0 && o <= CEC_OWN_PLAYER ? n[o] : "?";
}

static int usable(const cec_view *v, int type)
{
    for (int i = 0; i < v->slot_count && i < CEC_MAX_VIEW_SLOTS; i++)
        if (v->slots[i].type == type) return v->slots[i].disponible != 0;
    return 0;
}

int cec_view_guard(const cec_view *v)
{
    if (!v->ally_panel || !v->gameplay || !cec_list_for_token(v->token)) return CEC_WHY_GUARD;
    if (v->state < 2 || v->state > 5) return CEC_WHY_GUARD;
    if (v->uflags & CEC_UFLAGS_BLOCKING) return CEC_WHY_GUARD;
    /* +0xF84 = the item whose slot +0x34 flag is set (FUN_005dea50 sets both, FUN_005deab0 clears both; SelectItemSlot
     * sets it for the selected item, Deselect for the armed one): anything else is a state we have not seen */
    if (v->toggle && v->toggle != v->sel_type && v->toggle != v->armed_type) return CEC_WHY_GUARD;
    return CEC_WHY_OK;
}

static cec_step mk(int op, int type, int why)
{
    cec_step s = {op, type, why};
    return s;
}

static int armed_is_move(const cec_view *v) { return v->armed_type == 0 && v->armed_accion == CEC_ACCION_GOTO; }

cec_step cec_plan_to(const cec_view *v, int want)
{
    int g = cec_view_guard(v);
    if (g != CEC_WHY_OK) return mk(CEC_OP_NONE, 0, g);
    if (want == CEC_WANT_MOVE) {
        switch (v->state) {
        case 2: return mk(CEC_OP_NONE, 0, CEC_WHY_ALREADY);
        case 3: return mk(CEC_OP_DESELECT, 0, CEC_WHY_OK);
        case 4: return mk(CEC_OP_NONE, 0, armed_is_move(v) ? CEC_WHY_ALREADY : CEC_WHY_MOVE_OVER_ARMED);
        default: /* 5 */
            return armed_is_move(v) ? mk(CEC_OP_DESELECT, 0, CEC_WHY_OK) : mk(CEC_OP_NONE, 0, CEC_WHY_MOVE_OVER_ARMED);
        }
    }
    const cec_action_list *l = cec_list_for_token(v->token);
    if ((cec_list_index(l, want) < 0 && want != l->body_default) || !usable(v, want))
        return mk(CEC_OP_NONE, want, CEC_WHY_UNAVAILABLE);
    if (v->sel_type == want) return mk(CEC_OP_NONE, want, CEC_WHY_ALREADY);
    if (v->state == 4 && v->armed_type == want) return mk(CEC_OP_NONE, want, CEC_WHY_ALREADY);
    if (v->state == 5 && v->armed_type == want) return mk(CEC_OP_DESELECT, want, CEC_WHY_OK); /* back to the armed item */
    /* never the selected or the armed item (OnItemPressed's same-item branch = toggle/cancel path): excluded above */
    return mk(CEC_OP_SELECT, want, CEC_WHY_OK);
}

int cec_mode_allows_internal(int mode, uint32_t net_session, int flag110)
{
    return mode == 0 && net_session == 0 && flag110 != 1;
}

/* ------------------------------------------------------------------ context */

void cec_ctx_reset(cec_ctx *c)
{
    int memory_on = c->memory_on; /* configuration survives; the memory itself does not (new panel = new mission
                                     state, other commando, load or restart) */
    memset(c, 0, sizeof *c);
    c->memory_on = memory_on;
}

/* ------------------------------------------------------------------ target-specific wheel memory */

static cec_ctx_mem *mem_find(cec_ctx *c, uint32_t elem, uint32_t id, int kind)
{
    if (!elem) return NULL;
    for (int i = 0; i < CEC_CTX_MEMORY; i++)
        if (c->mem[i].elem == elem && c->mem[i].id == id && c->mem[i].kind == kind && c->mem[i].item) return &c->mem[i];
    return NULL;
}

int cec_ctx_remembered(const cec_ctx *c)
{
    if (!c->memory_on || !c->have_key || c->key_cls != CEC_TGT_ENEMY_ALIVE) return 0;
    cec_ctx_mem *m = mem_find((cec_ctx *)c, c->key_elem, c->key_id, c->key_kind);
    return m ? m->item : 0;
}

int cec_ctx_memory_count(const cec_ctx *c)
{
    int n = 0;
    for (int i = 0; i < CEC_CTX_MEMORY; i++) n += c->mem[i].item != 0;
    return n;
}

const cec_ctx_mem *cec_ctx_memory_at(const cec_ctx *c, int i)
{
    return i >= 0 && i < CEC_CTX_MEMORY && c->mem[i].item ? &c->mem[i] : NULL;
}

void cec_ctx_forget(cec_ctx *c, uint32_t elem, uint32_t id)
{
    for (int i = 0; i < CEC_CTX_MEMORY; i++)
        if (c->mem[i].item && c->mem[i].elem == elem && c->mem[i].id == id) memset(&c->mem[i], 0, sizeof c->mem[i]);
}

void cec_ctx_forget_all(cec_ctx *c)
{
    memset(c->mem, 0, sizeof c->mem);
    c->mem_restored = 0;
}

static void mem_store_for(cec_ctx *c, uint32_t elem, uint32_t id, int kind, int item)
{
    cec_ctx_mem *m = mem_find(c, elem, id, kind);
    if (!m) {
        m = &c->mem[0];
        for (int i = 0; i < CEC_CTX_MEMORY; i++) {
            if (!c->mem[i].item) { m = &c->mem[i]; break; }
            if (c->mem[i].stamp < m->stamp) m = &c->mem[i];
        }
    }
    m->elem = elem; m->id = id; m->kind = kind; m->item = item;
    m->stamp = ++c->mem_clock;
}

static void mem_store(cec_ctx *c, int item) { mem_store_for(c, c->key_elem, c->key_id, c->key_kind, item); }

void cec_ctx_remember(cec_ctx *c, uint32_t elem, uint32_t id, int kind, int item)
{
    if (elem && item) mem_store_for(c, elem, id, kind, item);
}

int cec_ctx_observe(cec_ctx *c, const cec_view *v, uint32_t subif, int rclick_seen)
{
    if (!c->have_panel || c->subif != subif) {
        /* first sight of this panel (start, load, restart, other commando): origin of any selection unknown */
        cec_ctx_reset(c);
        c->subif = subif;
        c->have_panel = 1;
        c->state = v->state; c->sel = v->sel_type; c->armed = v->armed_type;
        c->owner = v->sel_type ? CEC_OWN_PLAYER : CEC_OWN_NONE;
        c->lock = v->sel_type ? CEC_LOCK_UNTIL_CONSUMED : CEC_LOCK_NONE;
        return 1;
    }
    if (v->state == c->state && v->sel_type == c->sel && v->armed_type == c->armed) return 0;
    /* a change the DLL did not make: the player's input, or the game itself (order finished, auto-disarm) */
    if (v->sel_type && v->sel_type != c->sel) {
        c->owner = CEC_OWN_PLAYER; /* a new selection: hot key or knapsack */
        c->lock = CEC_LOCK_UNTIL_CONSUMED;
    } else if (!v->sel_type && c->sel) {
        if (v->armed_type == c->sel && v->state == 4) {
            c->owner = CEC_OWN_NONE; /* consumed: the click armed the selected item */
            c->lock = CEC_LOCK_NONE;
        } else if (rclick_seen) {
            c->owner = CEC_OWN_NONE; /* cleared by the player's right-click: respected until the player moves on */
            c->lock = CEC_LOCK_TARGET;
            c->moved_since_mark = 0;
            /* the player cleared the choice on this enemy: its remembered wheel choice goes too (4.4) */
            if ((rclick_seen & CEC_RCLICK_ON_TARGET) && c->have_key && c->key_cls == CEC_TGT_ENEMY_ALIVE)
                cec_ctx_forget(c, c->key_elem, c->key_id);
        } else {
            c->owner = CEC_OWN_NONE; /* consumed or cleared by the game (e.g. an order that arms differently) */
            c->lock = CEC_LOCK_NONE;
        }
    } else if (!v->sel_type && rclick_seen && v->state != c->state) {
        c->lock = CEC_LOCK_TARGET; /* right-click cancelled an armed order: nothing automatic until the player moves on */
        c->moved_since_mark = 0;
    }
    /* same selection with a different armed item/state (order finished under a selection: 5->3): owner kept */
    c->state = v->state; c->sel = v->sel_type; c->armed = v->armed_type;
    return 1;
}

void cec_ctx_pointer_moved(cec_ctx *c)
{
    c->moved_since_mark = 1;
}

void cec_ctx_target(cec_ctx *c, int cls, uint32_t elem, uint32_t id, int kind)
{
    if (c->have_key && c->key_cls == cls && c->key_elem == elem && c->key_id == id && c->key_kind == kind) return;
    c->have_key = 1;
    c->key_cls = cls;
    c->key_elem = elem;
    c->key_id = id;
    c->key_kind = kind;
    c->tried = 0;
    c->mem_restored = 0;
    if (!c->moved_since_mark) return; /* the world moved under a still pointer: the player's lock/wheel choice stays */
    if (c->lock == CEC_LOCK_TARGET) c->lock = CEC_LOCK_NONE; /* moved on by the player */
    if (c->owner == CEC_OWN_WHEEL) { /* the wheel's scope ended */
        if (!c->sel) c->owner = CEC_OWN_NONE;
        else if (c->wheel_on_default) c->owner = CEC_OWN_AUTO; /* it adjusted the automatic default of that target */
        else {
            c->owner = CEC_OWN_PLAYER; /* an explicit choice like a hot key: never undone automatically */
            c->lock = CEC_LOCK_UNTIL_CONSUMED;
        }
    }
}

cec_step cec_ctx_decide(const cec_ctx *c, const cec_view *v)
{
    if (!c->have_key || !c->have_panel) return mk(CEC_OP_NONE, 0, CEC_WHY_NO_CONTEXT);
    int cls = c->key_cls;
    if (cls == CEC_TGT_INTERFACE || cls == CEC_TGT_NOT_GAMEPLAY) return mk(CEC_OP_NONE, 0, CEC_WHY_NO_CONTEXT);
    int g = cec_view_guard(v);
    if (g != CEC_WHY_OK) return mk(CEC_OP_NONE, 0, g);
    if (c->lock != CEC_LOCK_NONE) return mk(CEC_OP_NONE, 0, CEC_WHY_PLAYER_LOCK);
    if (c->owner == CEC_OWN_WHEEL) return mk(CEC_OP_NONE, 0, CEC_WHY_WHEEL);
    if (c->tried) return mk(CEC_OP_NONE, 0, CEC_WHY_TRIED);
    /* 5.6: while he carries a body every new order makes him drop it first (FUN_00560100 cancels the carry order):
     * an automatic selection would change what the next click does (G.16.4). Nothing automatic, nothing undone. */
    if (v->carrying) return mk(CEC_OP_NONE, 0, CEC_WHY_CARRYING);
    int ours = c->owner == CEC_OWN_AUTO;
    cec_step s;
    if (cls == CEC_TGT_ENEMY_ALIVE) {
        int def = cec_list_for_token(v->token)->enemy_default;
        /* 4.4: the wheel choice remembered for THIS enemy replaces the default (only while still usable) */
        int rem = cec_ctx_remembered(c);
        if (rem && cec_list_index(cec_list_for_token(v->token), rem) >= 0 && usable(v, rem)) def = rem;
        if (!def || !usable(v, def)) return mk(CEC_OP_NONE, def, CEC_WHY_NO_DEFAULT); /* never a guessed alternative */
        /* an armed weapon (not the built-in movement slot) is the player's explicit choice, still in force after its
         * use (e.g. the pistol stays armed after a shot): never replaced by the default */
        if ((v->state == 4 || v->state == 5) && v->armed_type && v->armed_type != def && !ours)
            return mk(CEC_OP_NONE, def, CEC_WHY_ARMED_CHOICE);
        s = cec_plan_to(v, def);
    } else if (cls == CEC_TGT_GROUND) {
        s = cec_plan_to(v, CEC_WANT_MOVE);
        /* Move not reachable over an armed weapon: at least undo our own selection on top of it (back to the
         * player's armed item, 5 -> 4), never the armed item itself */
        if (s.op == CEC_OP_NONE && s.why == CEC_WHY_MOVE_OVER_ARMED && v->state == 5 && ours)
            s = mk(CEC_OP_DESELECT, 0, CEC_WHY_OK);
    } else if ((cls == CEC_TGT_ENEMY_DEAD || cls == CEC_TGT_DECOY || cls == CEC_TGT_OBJECT || cls == CEC_TGT_UNKNOWN ||
                cls == CEC_TGT_BUILDING) && v->hand_target &&
               cec_list_for_token(v->token)->body_default &&
               usable(v, cec_list_for_token(v->token)->body_default)) {
        /* 5.6: a body the original Hand picks up: the Hand (the game then shows its own CUR_COGER; the click is the
         * original pickup). Over an armed weapon only when its order is positively finished (a completed stab or an
         * arrived idle knife, the K1 verdict): selecting over it never cancels it (4 -> 5), the click replaces it */
        int def = cec_list_for_token(v->token)->body_default;
        if ((v->state == 4 || v->state == 5) && v->armed_type && v->armed_type != def &&
            !(v->armed_type == 0x07 /* knife: the only armed item with a finished verdict (K1) */ && v->armed_done))
            return mk(CEC_OP_NONE, def, CEC_WHY_ARMED_BUSY);
        s = cec_plan_to(v, def);
    } else {
        /* friendly commando, other bodies, buildings, objects, decoys the Hand does not take, dogs, unknown: original */
        if (ours && (v->state == 3 || v->state == 5)) s = mk(CEC_OP_DESELECT, 0, CEC_WHY_OK);
        else s = mk(CEC_OP_NONE, 0, CEC_WHY_NO_DEFAULT);
    }
    /* automatic selection may only replace nothing or its own selection */
    if (s.op != CEC_OP_NONE && v->sel_type && !ours) return mk(CEC_OP_NONE, s.type, CEC_WHY_NOT_OURS);
    return s;
}

void cec_ctx_combat_release(cec_ctx *c, int mine)
{
    c->tried = 0;
    if (!mine) return;
    c->owner = CEC_OWN_AUTO;
    c->lock = CEC_LOCK_NONE;
    c->mem_restored = 0;
}

void cec_ctx_after_call(cec_ctx *c, const cec_view *after, int ok, int by_wheel)
{
    c->state = after->state; c->sel = after->sel_type; c->armed = after->armed_type;
    if (by_wheel) {
        c->owner = CEC_OWN_WHEEL; /* explicit choice for this target, even when it returned to the armed item */
        c->lock = CEC_LOCK_NONE;
        c->wheel_on_default = c->have_key && c->key_cls == CEC_TGT_ENEMY_ALIVE;
        c->moved_since_mark = 0;
        c->mem_restored = 0;
        if (ok && c->memory_on && c->wheel_on_default && c->key_elem) {
            /* 4.4: remember the choice for this enemy; back on the default = nothing to remember */
            const cec_action_list *l = cec_list_for_token(after->token);
            int eff = after->sel_type ? after->sel_type : ((after->state == 4 || after->state == 5) ? after->armed_type : 0);
            if (!l || !eff || eff == l->enemy_default) cec_ctx_forget(c, c->key_elem, c->key_id);
            else mem_store(c, eff);
        }
        return;
    }
    if (!ok) { c->tried = 1; return; }
    c->owner = after->sel_type ? CEC_OWN_AUTO : CEC_OWN_NONE;
    c->mem_restored = after->sel_type && after->sel_type == cec_ctx_remembered(c);
    if (c->mem_restored) {
        cec_ctx_mem *m = mem_find(c, c->key_elem, c->key_id, c->key_kind);
        if (m) m->stamp = ++c->mem_clock;
    }
}

/* ------------------------------------------------------------------ Stage 4.5 K1: experimental idle knife disarm */

const char *cec_k1_why_name(int w)
{
    switch (w) {
    case CEC_K1_OFF: return "K1 off";
    case CEC_K1_NOT_ARMED_KNIFE: return "no knife armed (state 4)";
    case CEC_K1_SELECTED_OVER: return "an item is selected over the armed knife (state 5): the player's choice";
    case CEC_K1_NOT_KNIFE_ORDER: return "the active order is not the armed knife's";
    case CEC_K1_APPROACHING: return "knife order still approaching its target (phase 3)";
    case CEC_K1_ATTACKING: return "stab animation in progress (phase 5)";
    case CEC_K1_WALKING: return "knife walk still under way (phase 2, path active)";
    case CEC_K1_NOT_ARRIVED: return "knife walk stopped without arriving (phase 2, not arrived): waiting, blocked or unreachable";
    case CEC_K1_CANCELLED: return "order already cancelled (phase 0): the game disarms by itself";
    case CEC_K1_UNKNOWN_PHASE: return "unknown order phase";
    case CEC_K1_NOT_TERRAIN: return "pointer not over open terrain";
    case CEC_K1_PLAYER_LOCK: return "a player choice or right-click lock is active";
    case CEC_K1_EXPLICIT: return "the knife was the player's explicit choice and its purpose is not consumed";
    case CEC_K1_UNSTABLE: return "idle state not yet confirmed in a second frame";
    case CEC_K1_DISARM_ARRIVED: return "knife walk arrived (phase 2, arrived flag set)";
    case CEC_K1_DISARM_ATTACK_DONE: return "attack completed (stab seen, phase 1)";
    case CEC_K1_DISARM_TARGET_LOST: return "order ended without a stab (phase 1: target lost or dead)";
    }
    return "?";
}

int cec_k1_decide(const cec_k1_in *k)
{
    if (!k->enabled) return CEC_K1_OFF;
    if (k->state == 5) return CEC_K1_SELECTED_OVER;
    if (k->state != 4 || k->armed_type != 7 /* knife */) return CEC_K1_NOT_ARMED_KNIFE;
    if (!k->knife_order) return CEC_K1_NOT_KNIFE_ORDER;
    int idle;
    switch (k->phase) {
    case 0: return CEC_K1_CANCELLED;
    case 3: return CEC_K1_APPROACHING;
    case 5: return CEC_K1_ATTACKING;
    case 2:
        if (k->path) return CEC_K1_WALKING;
        if (!k->arrived) return CEC_K1_NOT_ARRIVED;
        idle = CEC_K1_DISARM_ARRIVED;
        break;
    case 1:
        if (k->target) return CEC_K1_UNKNOWN_PHASE; /* phase 1 always clears the target (0x41ED10): be strict */
        idle = k->saw_stab ? CEC_K1_DISARM_ATTACK_DONE : CEC_K1_DISARM_TARGET_LOST;
        break;
    default: return CEC_K1_UNKNOWN_PHASE;
    }
    if (!k->over_terrain) return CEC_K1_NOT_TERRAIN;
    if (k->player_lock) return CEC_K1_PLAYER_LOCK;
    /* an explicit choice (keys, knapsack, wheel, unknown origin) is consumed only by a completed stab */
    if (k->origin != CEC_K1_ORIGIN_AUTO && idle != CEC_K1_DISARM_ATTACK_DONE) return CEC_K1_EXPLICIT;
    if (!k->stable) return CEC_K1_UNSTABLE;
    return idle;
}
