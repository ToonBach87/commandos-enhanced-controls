/* Stage 4.3: production use of two verified original functions (option E, approved 2026-12-17, D48).
 *
 *   FUN_005eb370  (analyst: InterfaceCtl::OnCommand) thiscall(controller, short 5, uint item type, int 0), `ret 0xC`.
 *                 The function the knapsack menu (ClassVentanaMenuUsar slot 0, FUN_00608180) calls for an item button
 *                 or its hot key. Single player: -> panel slot 4 FUN_005e0520 -> OnItemPressed FUN_005e16e0 ->
 *                 SelectItemSlot FUN_005dfeb0: 2->3, 3->3, 4->5, 5->5; never cancels (runtime F.11 E3).
 *   FUN_005dfde0  (analyst: Deselect) thiscall(panel), no stack arguments. 3->2 and 5->4 (restores the armed slot's
 *                 cursor set); never cancels (runtime F.11 E2). Called by the original right-click handler in 3/5.
 *
 * Exe SHA-256 349fab97...0dd7 only (the DLL's hash gate). Every call passes cec_int_guard():
 *   code bytes of both functions (and the Deselect thunk) as in the original exe; game thread (the window's owner
 *   thread); single-player gameplay (engine+0x108 == 0, no network session at engine+0xF4, flag110 != 1); engine and
 *   panel vtables; Green Beret panel with its unit, which is the commando the engine has selected (unit id ==
 *   engine+0x64); panel state 2..5; no blocking unit flags; highlighted item (+0xF84) none, the selected or the armed item; game window in the
 *   foreground; for automatic calls also: game input queue empty, no key or mouse-button message waiting in the
 *   window's queue, no mouse button held (wheel calls keep the input order through cec_main.c's deferral).
 * Item rules: knife/pistol of the commando's list only, DISPONIBLE, never the selected or the armed item (that is
 * OnItemPressed's toggle/cancel branch). Deselect: states 3 and 5 only. Names are analyst-assigned. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "cec_game.h"
#include "cec_logic.h"
#include "cec_context.h"
#include "cec_internal.h"
#include "cec_log.h"

/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (5 bytes: 0x405DF3: jmp 0x5DFDE0) */

static int g_verified;     /* 0 unchecked, 1 ok, -1 failed (internal calls off for the session) */
static DWORD g_game_tid;

void cec_int_set_thread(DWORD tid) { g_game_tid = tid; }

int cec_int_available(void)
{
    if (!g_verified) {
        int ok = cec_code_ok(CEC_VA_ONCOMMAND, 16, "f698f4f0d747e9de6277e4c53bbbe9c97eab2e8ef79babf20d3448ad8f5d6b25") && cec_code_ok(CEC_VA_DESELECT, 16, "3b77183877331cfa9fbb8f19cd4262c6da24f0b08e5e165e4b7577df558b3562") &&
                 cec_code_ok(CEC_VA_DESELECT_THUNK, 5, "b67b1d0dc10ebda184dfc1f3a2f6197d5e6f99b5494e824efc7023652c0150be");
        g_verified = ok ? 1 : -1;
        cec_log("internal selection functions (OnCommand 0x%06X, Deselect 0x%06X): %s", CEC_VA_ONCOMMAND,
                CEC_VA_DESELECT, ok ? "code verified, in use" : "CODE MISMATCH: not used (hot keys only, no context)");
    }
    return g_verified > 0;
}

void cec_int_view(const cec_snapshot *s, cec_view *v)
{
    memset(v, 0, sizeof *v);
    v->gameplay = s->gameplay;
    v->ally_panel = s->phase == CEC_PH_ALLY;
    v->token = s->token;
    v->state = s->state;
    v->uflags = s->uflags;
    v->sel_type = s->sel_type;
    v->armed_type = s->armed_type;
    v->armed_accion = s->armed_accion;
    v->toggle = s->toggle;
    v->slot_count = s->slot_count < CEC_MAX_VIEW_SLOTS ? s->slot_count : CEC_MAX_VIEW_SLOTS;
    /* Stage 5.7: an item whose knapsack button the game has disabled (+0x3C: no ammunition, dug in, ...) counts as
     * unavailable, like the original hot key (C.1). Items without a button (movement slots) keep slot +0x2C. */
    uint32_t bid[48], ben[48];
    int nb = cec_int_buttons(bid, ben, 48);
    for (int i = 0; i < v->slot_count; i++) {
        v->slots[i].type = s->slots[i].type;
        v->slots[i].disponible = s->slots[i].disponible;
        for (int j = 0; j < nb; j++)
            if ((int)bid[j] == s->slots[i].type && !ben[j]) v->slots[i].disponible = 0;
    }
    v->carrying = v->ally_panel && cec_int_carrying(s->unit);
}

int cec_int_guard(const cec_snapshot *s, HWND h, int automatic, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    if (!cec_int_available()) NO("functions not verified");
    if (GetCurrentThreadId() != g_game_tid) NO("not on the game thread");
    if (s->phase != CEC_PH_ALLY) NO("no commando panel");
    if (!cec_mode_allows_internal(s->mode, s->net_session, s->flag110))
        NO(s->net_session || s->mode == 0xE ? "network game (excluded)" : "not single-player gameplay (mode 0x%x)", s->mode);
    if (!cec_list_for_token(s->token)) NO("commando %s not supported", s->token);
    if (!s->unit || !s->ctl) NO("no unit/controller");
    if (s->unit_id != s->engine_sel_id) NO("panel unit is not the selected commando");
    cec_view v;
    cec_int_view(s, &v);
    if (cec_view_guard(&v) != CEC_WHY_OK) NO("panel state %d / unit flags 0x%x / highlighted item 0x%x", s->state, (unsigned)s->uflags, (unsigned)s->toggle);
    if (GetForegroundWindow() != h) NO("game window not in the foreground");
    if (automatic) {
        /* automatic: never ahead of anything the player did (the wheel instead waits for the player's
         * selection-relevant input to be applied and keeps the order of input, cec_main.c) */
        uint32_t frame;
        int qe;
        cec_sync_read(&frame, &qe);
        if (!qe && automatic != 2) NO("game input queue not empty"); /* 2: only pointer moves pending (4.4) */
        if (HIWORD(GetQueueStatus(QS_KEY | QS_MOUSEBUTTON))) NO("key or mouse button waiting in the window queue");
        if (GetKeyState(VK_LBUTTON) < 0 || GetKeyState(VK_RBUTTON) < 0 || GetKeyState(VK_MBUTTON) < 0) NO("mouse button held");
    }
    return 1;
#undef NO
}

typedef void(__fastcall *oncmd_fn)(uint32_t ecx_ctl, uint32_t edx_unused, int code, uint32_t id, int flag);
typedef void(__fastcall *desel_fn)(uint32_t ecx_panel);

int cec_int_select(const cec_snapshot *s, int type, char *why, unsigned n)
{
    const cec_action_list *l = cec_list_for_token(s->token);
    int usable = 0;
    for (int i = 0; i < s->slot_count; i++)
        if (s->slots[i].type == type) usable = s->slots[i].disponible != 0;
    /* Stage 6.2 (D134): first aid is a contextual item of every commando that holds a kit (not in the weapon lists) */
    int contextual = type == CEC_ITEM_FIRSTAID || type == CEC_ITEM_HAND; /* D140: the Hand by the wheel on objects */
    if (cec_list_index(l, type) < 0 && type != l->body_default && !contextual) {
        _snprintf(why, n, "refused by CEC: item 0x%x is not a contextual item of this commando", type);
        return 0;
    }
    if (!usable) { _snprintf(why, n, "refused by CEC: item 0x%x not available (slot DISPONIBLE 0 or absent)", type); return 0; }
    if (type == s->sel_type || type == s->armed_type) { _snprintf(why, n, "item 0x%x already selected or armed", type); return 0; }
    /* Stage 5.7: OnCommand bypasses a disabled knapsack button (D103); the original hot key and click do not */
    if (cec_int_item_enabled(type) == 0) { _snprintf(why, n, "item 0x%x: its knapsack button is disabled", type); return 0; }
    ((oncmd_fn)(uintptr_t)CEC_VA_ONCOMMAND)(s->ctl, 0, 5, (uint32_t)type, 0);
    return 1;
}

int cec_int_deselect(const cec_snapshot *s, char *why, unsigned n)
{
    if (s->state != 3 && s->state != 5) { _snprintf(why, n, "Deselect refused in state %d", s->state); return 0; }
    ((desel_fn)(uintptr_t)CEC_VA_DESELECT)(s->subif);
    return 1;
}

/* ------------------------------------------------------------------ Stage 4.5 K1 (G.11.2) */
/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (6 bytes: 0x41EDA0: return 1) */
/* verified by SHA-256 below (5 bytes: 0x402E73: jmp 0x41EDA0) */
/* verified by SHA-256 below (5 bytes: 0x40B172: jmp 0x41F080) */
static int g_k1_verified;

int cec_int_k1_available(void)
{
    if (!g_k1_verified) {
        uint32_t s28 = 0, s34 = 0;
        int ok = cec_int_available() && cec_code_ok(CEC_VA_PANEL_RCLICK, 16, "da22722242e42c6243476c296791b432b9f5192fb665378fc5ee00455a1fa413") &&
                 cec_code_ok(CEC_VA_KNIFE_CANCEL, 16, "2e7d795884f7d1eef59bc71f2d70c5a5d839351fe2d380fd574b05cd0c8f5a2e") && cec_code_ok(0x0041EDA0u, 6, "2db31f4e09597946e56e859813bfdad7046d457c32332c3a882654d1e3ffdf67") &&
                 cec_code_ok(0x00402E73u, 5, "10091f5cc02b9887c9c914d47a48e30c5e783a38c9afdd301188bcf67f5612bf") && cec_code_ok(0x0040B172u, 5, "23ffb0fa2dca8b950be5e9a90159c8794a69a444fc3fc57f3df6cbe4736d6bb4") &&
                 cec_read(CEC_VT_AU_ACUCHILLAR + 0x28, &s28, 4) && s28 == 0x00402E73u &&
                 cec_read(CEC_VT_AU_ACUCHILLAR + 0x34, &s34, 4) && s34 == 0x0040B172u;
        g_k1_verified = ok ? 1 : -1;
        cec_log("K1 idle knife disarm (panel handler 0x%06X, knife Cancel 0x%06X): %s", CEC_VA_PANEL_RCLICK,
                CEC_VA_KNIFE_CANCEL, ok ? "code verified" : "CODE MISMATCH: K1 not used");
    }
    return g_k1_verified > 0;
}

int cec_int_knife_order(const cec_snapshot *s, cec_knife_order *o)
{
    memset(o, 0, sizeof *o);
    uint32_t a = s->action, vt = 0, f80 = 0, via = 0;
    if (!a || !s->subif || !cec_read(a, &vt, 4) || vt != CEC_VT_AU_ACUCHILLAR) return 0;
    /* the handler cancels *(*(panel+0xF80)+0x14); panel+0xF80 = unit+0x328, so that is unit+0x33C (F.3) */
    if (!cec_read(s->subif + 0xF80, &f80, 4) || !f80 || !cec_read(f80 + 0x14, &via, 4) || via != a) return 0;
    uint32_t f[6];
    if (!cec_read(a + 0x160, f, 0x18) || !cec_read(a + 0x40, &o->path, 4)) return 0;
    o->phase = (int)f[0];       /* +0x160 */
    o->arrived = (int)f[2];     /* +0x168 */
    o->hit = (int)f[3];         /* +0x16C */
    o->target = f[5];           /* +0x174 */
    o->addr = a;
    return 1;
}

int cec_int_disarm_knife(const cec_snapshot *s, char *why, unsigned n)
{
    cec_knife_order o;
    if (!cec_int_k1_available()) { _snprintf(why, n, "K1 functions not verified"); return 0; }
    if (s->state != 4 || s->armed_type != CEC_ITEM_CUCHILLO) { _snprintf(why, n, "state %d / armed 0x%x", s->state, s->armed_type); return 0; }
    if (!cec_int_knife_order(s, &o)) { _snprintf(why, n, "the active order is not a verified knife order"); return 0; }
    ((desel_fn)(uintptr_t)CEC_VA_PANEL_RCLICK)(s->subif);
    return 1;
}

int cec_int_buttons(uint32_t *ids, uint32_t *enabled, int max)
{
    uint32_t eng = 0, ctl = 0, menu = 0, n = 0, arr[48];
    if (!cec_read(CEC_VA_ENGINE_PTR, &eng, 4) || !eng || !cec_read(eng + CEC_OFF_ENGINE_CTL, &ctl, 4) || !ctl ||
        !cec_read(ctl + 0x320, &menu, 4) || !menu || !cec_read(menu + 0x11C, &n, 4))
        return 0;
    if (n > 48) n = 48;
    if (!n || !cec_read(menu + 0x7C, arr, n * 4)) return 0;
    int k = 0;
    for (uint32_t i = 0; i < n && k < max; i++) {
        uint32_t b[5]; /* +0x2C item id ... +0x3C enabled: one read per button */
        if (!arr[i] || !cec_read(arr[i] + 0x2C, b, sizeof b)) continue;
        ids[k] = b[0] & 0xFFFF; enabled[k] = b[4] != 0; k++;
    }
    return k;
}

int cec_int_item_enabled(int item)
{
    uint32_t ids[48], en[48];
    int n = cec_int_buttons(ids, en, 48);
    for (int i = 0; i < n; i++)
        if ((int)ids[i] == item) return (int)en[i];
    return -1;
}

int cec_int_carry_order(uint32_t unit, int *phase, uint32_t *body)
{
    uint32_t a = 0, vt = 0, ph = 0, b = 0;
    *phase = -1; *body = 0;
    if (!unit || !cec_read(unit + CEC_OFF_UNIT_ACTION, &a, 4) || !a || !cec_read(a, &vt, 4) || vt != CEC_VT_AU_GARFIO ||
        !cec_read(a + 0x160, &ph, 4) || !cec_read(a + 0x170, &b, 4))
        return 0;
    *phase = (int)ph; *body = b;
    return 1;
}

int cec_int_carrying(uint32_t unit)
{
    int ph;
    uint32_t b;
    int order = cec_int_carry_order(unit, &ph, &b); /* sets ph: evaluate before cec_carry_active reads it */
    return cec_carry_active(order, ph);
}

/* ------------------------------------------------------------------ Stage 6.4 Group Combat Mode (G.22)
 * The game's own group pistol command: with the group panel (ClassSubInterfaceMultiple, vtable 0x6F9054) current,
 * OnCommand(5, pistol) reaches its slot +0x10 FUN_005e2790, which sets the group pistol mode (+0xDCC = 2, cursors
 * 0x1C/0x1D) and passes the command to every selected member's panel (FUN_005e8490 -> FUN_005e6d40 -> member slot
 * +0x10 -> OnItemPressed): each member selects his pistol without any cancel. A left click on an element in that mode
 * is passed to every member (FUN_005e40f0), and each member's own shoot action checks range, ammunition and line of
 * sight. The calls below are the same original functions: FUN_005e6d40 for one member (the Driver's SMG), Deselect
 * for one member, and the group panel's slot +0x28 FUN_005e1b30 (the reset the game itself makes whenever the group is
 * selected again: +0xDCC = 0). Names are analyst-assigned. */
/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (11 bytes) */
static int g_grp_verified;

static int thunk_to(uint32_t vt_slot, uint32_t thunk, uint32_t target)
{
    uint32_t t = 0;
    unsigned char b[5];
    if (!cec_read(vt_slot, &t, 4) || t != thunk || !cec_read(thunk, b, 5) || b[0] != 0xE9) return 0;
    int32_t rel;
    memcpy(&rel, b + 1, 4);
    return thunk + 5 + (uint32_t)rel == target;
}

int cec_int_group_available(void)
{
    if (!g_grp_verified) {
        int ok = cec_int_available() && cec_code_ok(CEC_VA_MEMBER_CMD, 16, "7780749942f3eff5a1fd99cef40877888a5202795f8ea55898106542bea61dc8") &&
                 cec_code_ok(CEC_VA_GROUP_CMD, 16, "c198f6cd3888eaebb8364b8ffb2959997097c7638d4636e614533c0df839294f") && cec_code_ok(CEC_VA_GROUP_RESET, 11, "68f9124c715241398092ea2637d0ec49845db0eaea45fcdd2fad3430db2ca898") &&
                 thunk_to(CEC_VT_SUBIF_MULTIPLE + 0x10, 0x0040A623u, CEC_VA_GROUP_CMD) &&
                 thunk_to(CEC_VT_SUBIF_MULTIPLE + 0x28, 0x004052FEu, CEC_VA_GROUP_RESET);
        g_grp_verified = ok ? 1 : -1;
        cec_log("group functions (group command 0x%06X, member command 0x%06X, group reset 0x%06X): %s",
                CEC_VA_GROUP_CMD, CEC_VA_MEMBER_CMD, CEC_VA_GROUP_RESET,
                ok ? "code verified" : "CODE MISMATCH: Group Combat Mode off");
    }
    return g_grp_verified > 0;
}

int cec_int_group_members(uint32_t group, uint32_t *out, int max)
{
    int k = 0;
    for (int i = 0; i < 16; i++) {
        uint32_t e[2]; /* {member panel, flags}: 1 end, 4 left out, 8 selected (G.22) */
        if (!cec_read(group + CEC_OFF_GROUP_LIST + 8u * (uint32_t)i, e, 8)) return -1;
        if (e[1] & 1) break;
        if ((e[1] & 8) && !(e[1] & 4) && e[0]) {
            if (k >= max) return -1;
            out[k++] = e[0];
        }
    }
    return k;
}

int cec_int_group_mode(uint32_t group)
{
    uint32_t v = 0;
    return cec_read(group + CEC_OFF_GROUP_MODE, &v, 4) ? (int)v : -1;
}

int cec_int_group_guard(const cec_snapshot *s, HWND h, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    if (!cec_int_group_available()) NO("group functions not verified");
    if (GetCurrentThreadId() != g_game_tid) NO("not on the game thread");
    if (!s->group || !s->ctl || !s->subif) NO("no group panel");
    if (!cec_mode_allows_internal(s->mode, s->net_session, s->flag110))
        NO(s->net_session || s->mode == 0xE ? "network game (excluded)" : "not single-player gameplay (mode 0x%x)", s->mode);
    if (GetForegroundWindow() != h) NO("game window not in the foreground");
    return 1;
#undef NO
}

typedef void(__fastcall *member_fn)(uint32_t ecx_ctl, uint32_t edx_unused, uint32_t member, int code, uint32_t id, int flag);

void cec_int_group_pistol(const cec_snapshot *s)
{
    ((oncmd_fn)(uintptr_t)CEC_VA_ONCOMMAND)(s->ctl, 0, 5, CEC_ITEM_PISTOLA, 0);
}

void cec_int_member_select(const cec_snapshot *s, uint32_t member, int item)
{
    ((member_fn)(uintptr_t)CEC_VA_MEMBER_CMD)(s->ctl, 0, member, 5, (uint32_t)item, 0);
}

void cec_int_member_deselect(uint32_t member)
{
    ((desel_fn)(uintptr_t)CEC_VA_DESELECT)(member);
}

void cec_int_group_reset(uint32_t group)
{
    ((desel_fn)(uintptr_t)CEC_VA_GROUP_RESET)(group);
}

int cec_int_firearm(uint32_t unit, int item, int *ammo)
{
    /* the unit's shoot action (ClassAUDisparar, action 0x28; FindAction 0x55FF90 searches unit+0x35C, count +0x358,
     * end -1): weapon index (pistol 1, rifle 2, SMG 3) owned at +0x98 + 4i and ammunition at +0x48 + 4i, the same
     * fields its fire-time test 0x426CF0 reads */
    int idx = item == CEC_ITEM_PISTOLA ? 1 : item == 0x0C ? 2 : item == 0x20 ? 3 : 0;
    uint32_t arr = 0, cnt = 0, a = 0, t = 0, own = 0;
    int32_t am = 0;
    *ammo = 0;
    if (!idx || !unit || !cec_read(unit + 0x35C, &arr, 4) || !arr || !cec_read(unit + 0x358, &cnt, 4)) return 0;
    for (uint32_t i = 0; i < cnt && i < 64; i++) {
        if (!cec_read(arr + 4 * i, &a, 4) || a == 0xFFFFFFFFu) return 0;
        if (a && cec_read(a + 0xC, &t, 4) && t == 0x28) break;
        a = 0;
    }
    if (!a || !cec_read(a + 0x98 + 4u * (uint32_t)idx, &own, 4) || !cec_read(a + 0x48 + 4u * (uint32_t)idx, &am, 4))
        return 0;
    *ammo = am;
    return own != 0 && am > 0;
}

/* ------------------------------------------------------------------ Stage 7 camera panning (G.23, see the header) */
/* verified by SHA-256 below (24 bytes) */
static int g_cam_verified;

int cec_int_camera_available(void)
{
    if (!g_cam_verified) {
        int ok = cec_code_ok(CEC_VA_CAMERA_SET, 24, "5571312d3358f387f964cbe7763b20a1e22dffb5d8f77ee12a17a4fd6b5f4092");
        g_cam_verified = ok ? 1 : -1;
        cec_log("camera setter (FUN_0061d4d0, the world view's own SetCameraPos): %s",
                ok ? "code verified" : "CODE MISMATCH: camera panning off");
    }
    return g_cam_verified > 0;
}

int cec_int_camera_read(cec_camera *c)
{
    memset(c, 0, sizeof *c);
    uint32_t eng = 0, ve = 0, w = 0, vt = 0, proj = 0, rm = 0, curv = 0;
    int32_t vp[2];
    if (!cec_read(CEC_VA_ENGINE_PTR, &eng, 4) || !eng || !cec_read(eng + 0x142C, &ve, 4) || !ve ||
        !cec_read(ve + 0x14, &w, 4) || !w || !cec_read(w, &vt, 4) || vt != CEC_VT_VENTANA_ENGINE ||
        !cec_read(w + 0x99C, &c->view, 4) || !c->view || !cec_read(c->view, &vt, 4) ||
        (vt != CEC_VT_VISOR_COMANDOS && vt != CEC_VT_VISOR_MUNDO))
        return 0;
    if (!cec_read(c->view + 0xA0, &c->x, 4) || !cec_read(c->view + 0xA4, &c->y, 4) || !cec_read(c->view + 0x8C, vp, 8) ||
        !cec_read(c->view + 0x94, &proj, 4) || !proj || !cec_read(proj + 0x2C, &c->zoom, 4))
        return 0;
    c->vw = vp[0];
    c->vh = vp[1];
    if (cec_read(0x007B7304u, &rm, 4) && rm && cec_read(rm + 0x14, &curv, 4)) c->cur = curv == c->view;
    return 1;
}

typedef void(__fastcall *camset_fn)(uint32_t ecx_view, uint32_t edx_unused, const float *pos);

int cec_int_camera_set(const cec_snapshot *s, HWND h, const cec_camera *c, float x, float y, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    if (!cec_int_camera_available()) NO("camera setter not verified");
    if (GetCurrentThreadId() != g_game_tid) NO("not on the game thread");
    if (!s->gameplay || !cec_mode_allows_internal(s->mode, s->net_session, s->flag110))
        NO(s->net_session || s->mode == 0xE ? "network game (excluded)" : "not single-player gameplay (mode 0x%x)", s->mode);
    if (GetForegroundWindow() != h) NO("game window not in the foreground");
    if (!c->view || !c->cur) NO("the world view is not the current view");
    if (!(x == x) || !(y == y) || x < -100000.0f || x > 100000.0f || y < -100000.0f || y > 100000.0f) NO("bad position");
    float pos[2] = {x, y};
    ((camset_fn)(uintptr_t)CEC_VA_CAMERA_SET)(c->view, 0, pos);
    return 1;
#undef NO
}
