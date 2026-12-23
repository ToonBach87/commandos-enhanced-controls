#include <string.h>
#include "cec_logic.h"

/* ------------------------------------------------------------------ registry
 * Stage 3 supports the Green Beret only. Adding a commando = adding a table here (types and keys
 * must be verified against the game's knapsack item table first). */
static const cec_action_def green_beret_actions[] = {
    {0x07, 'X', "CUCHILLO"}, /* knife: item table 0x771E08 */
    {0x01, 'G', "PISTOLA"},  /* pistol: item table 0x771DE0 */
};
/* Stage 5.7, shared targeted weapons (capability-based). Each commando lists the targeted weapons the game's item
 * table gives him a hot key for (0x771868); an item missing from his knapsack, unavailable (+0x2C) or with a disabled
 * button (+0x3C) is skipped at runtime, so the lists may name every weapon of the family. Mechanisms (slot action
 * +0x48, runtime, Mission 1): 0x25 melee (knife: Goto-derived approach), 0x28 shot (pistol, SMG, harpoon). */
static const cec_action_def marine_actions[] = {
    {0x07, 'X', "CUCHILLO"},
    {0x01, 'G', "PISTOLA"},
    {0x48, 'J', "ARPON"},    /* harpoon: item table 0x771BD8, action 0x28 like the pistol (runtime) */
};
static const cec_action_def driver_actions[] = {
    {0x01, 'G', "PISTOLA"},
    {0x20, 'M', "METRALLETA"}, /* SMG: item table 0x771F20, action 0x28 like the pistol (runtime) */
};
/* Stage 6.1 (runtime, missions 3 and 4, F.22): the Sniper's knapsack holds the pistol and the sniper rifle MIRILLA
 * (0x0C, hot key R, item table 0x771EA8, action 0x28 like the pistol); FUSIL 0x1F is not in it. The Sapper holds the
 * pistol and the grenade (0x06, hot key E, item table 0x771D68, action 0x28). The Spy's syringe has action 0x26. */
static const cec_action_def sniper_actions[] = {
    {0x01, 'G', "PISTOLA"},
    {0x0C, 'R', "MIRILLA"},  /* sniper rifle */
};
static const cec_action_def sapper_actions[] = {
    {0x01, 'G', "PISTOLA"},
    {0x06, 'E', "GRANADA"},  /* grenade */
};
static const cec_action_def spy_actions[] = {
    {0x23, 'L', "JERINGUILLA"}, /* lethal syringe: item table 0x771FC0 */
    {0x01, 'G', "PISTOLA"},
    {0x24, 'D', "INSIGNIA"},    /* 6.2 (D136): the insignia (ClassAUInsignia, Goto-derived: walks to the soldier and
                                   distracts him); usable only while he wears the uniform (the game's own button) */
};
#define N_(a) (int)(sizeof a / sizeof a[0])
/* enemy default: the silent melee item where the commando has one (knife, syringe), else the pistol (D121); the
 * Sniper's rifle and the Sapper's grenade are wheel choices only (limited ammunition, noise).
 * Body default: the Hand for every commando (Stage 6.1, D125); whether he carries bodies is the game's own unit bit
 * +0x304 & 0x20 (Green Beret 0xA9, Spy 0x69; the others lack it), checked at runtime (cec_hand_body_ok). */
static const cec_action_list lists[] = {
    {"COMANDO", green_beret_actions, N_(green_beret_actions), 0x07 /* knife */, CEC_ITEM_HAND, 1},
    {"LANCHERO", marine_actions, N_(marine_actions), 0x07 /* knife */, CEC_ITEM_HAND, 1},
    {"CONDUC", driver_actions, N_(driver_actions), 0x01 /* pistol */, CEC_ITEM_HAND, 1},
    {"FRANCOT", sniper_actions, N_(sniper_actions), 0x01 /* pistol */, CEC_ITEM_HAND, 1},
    {"ARTIFIC", sapper_actions, N_(sapper_actions), 0x01 /* pistol */, CEC_ITEM_HAND, 1},
    {"ESPIA", spy_actions, N_(spy_actions), 0x23 /* syringe */, CEC_ITEM_HAND, 1},
};
static int g_allow_unverified;

void cec_lists_allow_unverified(int on) { g_allow_unverified = on != 0; }

const cec_action_list *cec_list_at(int i)
{
    return i >= 0 && i < N_(lists) ? &lists[i] : NULL;
}

const cec_action_list *cec_list_for_token(const char *token)
{
    if (!token) return NULL;
    for (int i = 0; i < N_(lists); i++)
        if (strcmp(lists[i].token, token) == 0) return lists[i].verified || g_allow_unverified ? &lists[i] : NULL;
    return NULL;
}

/* ------------------------------------------------------------------ Stage 6.4: Combat Modifier lists (D144) */
static const int combat_gb[] = {0x01 /* pistol */, 0x07 /* knife */};
static const int combat_sniper[] = {0x0C /* sniper rifle */, 0x01};
static const int combat_marine[] = {0x01, 0x48 /* harpoon */, 0x07};
static const int combat_sapper[] = {0x01, 0x06 /* grenade: selected only, never thrown by the DLL */};
static const int combat_driver[] = {0x20 /* SMG */, 0x01};
static const int combat_spy[] = {0x01, 0x23 /* syringe */};
static const struct { const char *token; const int *items; int n; } combat[] = {
    {"COMANDO", combat_gb, N_(combat_gb)},       {"FRANCOT", combat_sniper, N_(combat_sniper)},
    {"LANCHERO", combat_marine, N_(combat_marine)}, {"ARTIFIC", combat_sapper, N_(combat_sapper)},
    {"CONDUC", combat_driver, N_(combat_driver)},  {"ESPIA", combat_spy, N_(combat_spy)},
};

const int *cec_combat_list(const char *token, int *count)
{
    *count = 0;
    if (!token || !cec_list_for_token(token)) return NULL;
    for (int i = 0; i < N_(combat); i++)
        if (strcmp(combat[i].token, token) == 0) { *count = combat[i].n; return combat[i].items; }
    return NULL;
}

int cec_combat_pick(const int *list, int count, const int *usable, int current, int steps)
{
    if (!list || count <= 0) return 0;
    if (count > CEC_MAX_LIST) count = CEC_MAX_LIST;
    int cur = -1;
    for (int i = 0; i < count; i++)
        if (list[i] == current) cur = i;
    if (steps == 0) {
        for (int i = 0; i < count; i++)
            if (usable[i]) return list[i] == current ? 0 : list[i];
        return 0;
    }
    int t = cec_cycle(count, usable, cur, steps);
    return t < 0 ? 0 : list[t];
}

int cec_list_index(const cec_action_list *l, int type)
{
    if (!l || !type) return -1;
    for (int i = 0; i < l->count; i++)
        if (l->actions[i].type == type) return i;
    return -1;
}

/* ------------------------------------------------------------------ cycle */
static int next_eligible(int count, const int *eligible, int from, int dir)
{
    /* from may be -1 (before first) or count (after last); returns -1 if none */
    for (int k = 1; k <= count; k++) {
        int i = ((from + dir * k) % count + count) % count;
        if (eligible[i]) return i;
    }
    return -1;
}

int cec_cycle(int count, const int *eligible, int current, int steps)
{
    if (count <= 0 || steps == 0) return -1;
    int m = 0;
    for (int i = 0; i < count; i++) m += eligible[i] != 0;
    if (m == 0) return -1;
    int dir = steps > 0 ? 1 : -1;
    int n = steps > 0 ? steps : -steps;
    int pos = current;
    if (pos < 0 || pos >= count) pos = dir > 0 ? -1 : count; /* movement mode: enter at either end */
    pos = next_eligible(count, eligible, pos, dir);
    n -= 1;
    n %= m; /* the eligible entries form a ring of m: whole turns change nothing */
    while (n-- > 0) pos = next_eligible(count, eligible, pos, dir);
    return pos == current ? -1 : pos;
}

/* ------------------------------------------------------------------ planning */
static int slot_usable(const cec_view *v, int type)
{
    for (int i = 0; i < v->slot_count && i < CEC_MAX_VIEW_SLOTS; i++)
        if (v->slots[i].type == type) return v->slots[i].disponible != 0;
    return 0; /* not in the knapsack */
}

cec_plan cec_plan_wheel(const cec_view *v, int steps, int pending)
{
    cec_plan p;
    memset(&p, 0, sizeof p);
    p.current = p.target = -1;
    if (!v->ally_panel) { p.decision = CEC_SKIP_NO_PANEL; return p; }
    if (!v->gameplay) { p.decision = CEC_SKIP_NOT_GAMEPLAY; return p; }
    p.list = cec_list_for_token(v->token);
    if (!p.list) { p.decision = CEC_SKIP_UNSUPPORTED_COMMANDO; return p; }
    if (v->state < 2 || v->state > 5) { p.decision = CEC_SKIP_STATE; return p; }
    if (v->uflags & CEC_UFLAGS_BLOCKING) { p.decision = CEC_SKIP_UNIT_FLAGS; return p; }
    if (v->carrying) { p.current = cec_list_index(p.list, v->sel_type ? v->sel_type : v->armed_type);
                       p.decision = CEC_SKIP_CARRYING; return p; }
    if (v->single_action) { p.current = cec_list_index(p.list, v->sel_type ? v->sel_type : v->armed_type);
                            p.decision = CEC_SKIP_SINGLE_ACTION; return p; }

    /* Effective selection: the in-flight key if any, else the game's selected slot. */
    int sel = pending ? pending : v->sel_type;
    /* Current action for cycling: what the next world click would perform = the selected item,
     * else the armed item (state 4). Items outside the list (e.g. decoy) count as "none". */
    int cur_type = sel ? sel : v->armed_type;
    p.current = cec_list_index(p.list, cur_type);

    int n = p.list->count < CEC_MAX_LIST ? p.list->count : CEC_MAX_LIST;
    for (int i = 0; i < n; i++) {
        int t = p.list->actions[i].type;
        int e = slot_usable(v, t);
        /* The armed item cannot be re-selected with its hot key while another item is selected
         * over it (state 5): the game takes the "same item" branch (no-op for knife/pistol).
         * Runtime-confirmed 2026-12-16 (F.3). Exclude it instead of sending a useless key. */
        if (t == v->armed_type && sel && sel != t && !v->internal) e = 0;
        /* Stage 5.7: an item without a hot key (the rifle) cannot be selected in hot-key mode */
        if (!v->internal && !p.list->actions[i].key) e = 0;
        p.eligible[i] = e;
    }
    p.target = cec_cycle(n, p.eligible, p.current, steps);
    if (p.target < 0) {
        int any = 0, armed_blocked = 0;
        for (int i = 0; i < n; i++) {
            int t = p.list->actions[i].type;
            any |= p.eligible[i];
            if (!p.eligible[i] && t == v->armed_type && sel && sel != t && slot_usable(v, t)) armed_blocked = 1;
        }
        p.decision = armed_blocked ? CEC_SKIP_ARMED_NOT_SELECTABLE : any ? CEC_SKIP_NO_CHANGE : CEC_SKIP_NONE_ELIGIBLE;
        return p;
    }
    /* never post the key of the effective selection or of the armed item (both would hit the
     * "same item" branch); cec_cycle + eligibility already guarantee this, keep it explicit */
    int tt = p.list->actions[p.target].type;
    if (v->internal && tt == v->armed_type && v->state == 5 && sel && sel != tt) {
        /* Stage 4.3: back to the armed item through the original Deselect (5->4, order untouched; F.11 E2) */
        p.decision = CEC_SEND;
        p.op = 2;
        return p;
    }
    if (tt == sel || tt == v->armed_type) { p.decision = CEC_SKIP_NO_CHANGE; p.target = -1; return p; }
    p.decision = CEC_SEND;
    p.op = 1;
    return p;
}

const char *cec_decision_name(int d)
{
    static const char *n[] = {"SEND", "skip:no-ally-panel", "skip:menu-or-non-gameplay-mode",
                              "skip:commando-not-supported", "skip:panel-state", "skip:unit-flags",
                              "skip:no-eligible-action", "skip:no-change", "skip:armed-item-not-selectable",
                              "skip:carrying-a-body", "skip:single-action-context"};
    return (d >= 0 && d < (int)(sizeof n / sizeof n[0])) ? n[d] : "?";
}

int cec_wheel_step(cec_wheel_norm *w, int delta, uint32_t msg_time, int *why)
{
    int dummy;
    if (!why) why = &dummy;
    if (delta == 0) { *why = CEC_WN_ZERO; return 0; }
    int dir = delta > 0 ? 1 : -1;
    if ((w->acc > 0 && dir < 0) || (w->acc < 0 && dir > 0)) w->acc = 0; /* reversal: drop stale partial */
    int mag = delta > 0 ? delta : -delta;
    if (mag >= CEC_WHEEL_DELTA && w->last_dir == dir && (uint32_t)(msg_time - w->last_time) <= CEC_DETENT_SAME_MS) {
        w->acc = 0; /* second half of the detent that produced the last step */
        *why = CEC_WN_SAME_DETENT;
        return 0;
    }
    w->acc += delta;
    if (w->acc < CEC_WHEEL_DELTA && w->acc > -CEC_WHEEL_DELTA) { *why = CEC_WN_PARTIAL; return 0; }
    w->acc = 0; /* one step per message: the excess is not a reliable detent count */
    w->last_dir = dir;
    w->last_time = msg_time;
    *why = CEC_WN_STEP;
    return dir;
}

int cec_pending_check(int pending, int applied, int panel_same, int sel, int armed, uint32_t age_ms,
                      uint32_t timeout_ms)
{
    if (!pending) return CEC_PENDING_NONE;
    if (!panel_same) return CEC_PENDING_PANEL_CHANGED;
    /* selected, or armed with nothing selected over it (items that arm on selection, BEMPIEZAACTIVA=1).
     * "Armed" alone is not enough: in state 5 the refused key of the armed item must count as rejected. */
    if (sel == pending || (armed == pending && !sel)) return CEC_PENDING_CONFIRMED;
    if (applied) return CEC_PENDING_REJECTED;
    if (age_ms > timeout_ms) return CEC_PENDING_TIMEOUT;
    return CEC_PENDING_IN_FLIGHT;
}

const char *cec_pending_name(int r)
{
    static const char *n[] = {"none", "in-flight", "confirmed", "rejected", "panel-changed", "timeout"};
    return (r >= 0 && r < (int)(sizeof n / sizeof n[0])) ? n[r] : "?";
}

/* ------------------------------------------------------------------ Stage 4.1: target classification */

static int classify_elem(const cec_elem_facts *e, uint32_t selected_id)
{
    uint32_t f = e->flags;
    if (e->kind == 2) { /* ClassBichoAliado */
        if ((f & CEC_FL_MUERTO) || (f & CEC_FL_VIS_ALIADOMUERTO)) return CEC_TGT_COMMANDO_DEAD;
        return e->id == selected_id ? CEC_TGT_SELECTED_COMMANDO : CEC_TGT_FRIENDLY_COMMANDO;
    }
    if (e->kind != 1) return CEC_TGT_UNKNOWN;
    if (f & CEC_FL_MUERTO) return (f & CEC_FL_VIS_ALEMANMUERTO) ? CEC_TGT_ENEMY_DEAD : CEC_TGT_UNKNOWN;
    if (f & CEC_FL_VIS_SOLDADOALEMAN) return CEC_TGT_ENEMY_ALIVE;
    if (f & CEC_FL_VIS_PERRO) return CEC_TGT_DOG;
    if (f & CEC_FL_VIS_SENUELO) return CEC_TGT_DECOY;
    if (f & CEC_FL_VIS_CASA) return CEC_TGT_BUILDING;
    if (f & CEC_FL_VIS_OBJETO) return CEC_TGT_OBJECT;
    return CEC_TGT_UNKNOWN;
}

int cec_classify_target(int gameplay, int over_world, const cec_elem_facts *elem, const cec_elem_facts *body,
                        uint32_t selected_id)
{
    if (!gameplay) return CEC_TGT_NOT_GAMEPLAY;
    if (!over_world) return CEC_TGT_INTERFACE;
    if (elem && elem->present) return classify_elem(elem, selected_id);
    if (body && body->present) return classify_elem(body, selected_id);
    return CEC_TGT_GROUND;
}

const char *cec_target_class_name(int c)
{
    static const char *n[] = {"unknown", "not-gameplay", "interface", "ground", "enemy-alive", "enemy-dead",
                              "selected-commando", "friendly-commando", "commando-dead", "building", "object",
                              "decoy", "dog"};
    return (c >= 0 && c < CEC_TGT__COUNT) ? n[c] : "?";
}

int cec_over_world(int mouse_known, int mouse_x, int mouse_y, int game_x, int game_y)
{
    if (!mouse_known) return 1;
    int dx = game_x + 2 - mouse_x, dy = game_y + 2 - mouse_y;
    return mouse_y >= 45 && dx >= -2 && dx <= 2 && dy >= -2 && dy <= 2;
}

int cec_walk_class(int sector_known, uint32_t type, uint32_t flags)
{
    if (!sector_known || type > CEC_SECTOR_DEEPWATER) return CEC_WALK_UNKNOWN;
    return ((flags & 0xCu) == 0 && type != CEC_SECTOR_DEEPWATER) ? CEC_WALK_DIRECT : CEC_WALK_REDIRECTED;
}

const char *cec_walk_class_name(int c)
{
    static const char *n[] = {"unknown", "direct", "redirected"};
    return c >= 0 && c <= CEC_WALK_REDIRECTED ? n[c] : "?";
}

const char *cec_sector_type_name(uint32_t type)
{
    static const char *n[] = {"LAND", "WATER", "SNOW", "DEEPWATER"};
    return type <= 3 ? n[type] : "?";
}

int cec_body_eligible(int kind, uint32_t flags, uint32_t membership, uint32_t compartment)
{
    if (!(flags & CEC_FL_MUERTO) || !(membership & CEC_MEMBER_VISIBLES) || compartment) return 0;
    if (kind == 1) return (flags & CEC_FL_VIS_ALEMANMUERTO) != 0;
    if (kind == 2) return (flags & CEC_FL_VIS_ALIADOMUERTO) != 0;
    return 0;
}

int cec_hand_body_ok(int unit_can_carry, uint32_t finder_body, uint32_t eligible_body, int kind, uint32_t carrier)
{
    return unit_can_carry && finder_body && finder_body == eligible_body && kind == 1 && carrier == 0;
}

int cec_hand_decoy_ok(uint32_t unit_hand_bits, int kind, uint32_t flags, uint32_t membership, uint32_t compartment,
                      uint32_t carrier, uint32_t elem_hand_bits)
{
    return kind == 1 && (flags & CEC_FL_VIS_SENUELO) && !(flags & CEC_FL_MUERTO) && (membership & CEC_MEMBER_VISIBLES) &&
           !compartment && !carrier && (unit_hand_bits & elem_hand_bits) != 0;
}

int cec_aid_target_ok(int kind, uint32_t flags, uint32_t compartment, int32_t hp, int32_t hp_max)
{
    return kind == 2 && !(flags & CEC_FL_MUERTO) && !compartment && hp > 0 && hp < hp_max;
}

int cec_friend_wheel(int aid_offered, int sel_type)
{
    if (sel_type == CEC_ITEM_FIRSTAID) return 0; /* the wheel put it there (or the player): one step takes it away */
    return aid_offered ? 1 : -1;
}

const char *cec_hand_case(uint32_t m)
{
    switch (m) {
    case 0x01: return "bomb";
    case 0x02: return "Zodiac";
    case 0x04: return "decoy";
    case 0x08: return "grenades";
    case 0x10: return "SMG ammunition";
    case 0x20: return "rifle ammunition";
    case 0x40: return "trap";
    case 0x80: return "barrel";
    default: return 0;
    }
}

int cec_hand_object_ok(uint32_t unit_hand_bits, uint32_t unit_inside, uint32_t flags, uint32_t membership,
                       uint32_t compartment, uint32_t carrier, uint32_t elem_hand_bits)
{
    (void)membership; /* placed objects are never in VISIBLES (runtime: trap, bombs +0x38 = 0xE); only units and the decoy */
    return cec_hand_case(unit_hand_bits & elem_hand_bits) && !unit_inside && !(flags & CEC_FL_MUERTO) && !compartment &&
           !carrier;
}

int cec_carry_active(int carry_order, int phase)
{
    return carry_order && phase != 0;
}
