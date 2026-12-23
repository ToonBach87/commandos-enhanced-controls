/* Stage 5.1 movement observation (read-only) and Stage 5.2 experimental decoy activation. See cec_move.h.
 *
 * Observed fields (ClassAUGoto, one object per unit, reused; G.12.4, G.13.2; runtime F.17):
 *   +0x28 moving (1 while the approach runs; 0 after the stop), +0x2C base-step flags (1/4 arrival bits, 2 blocked,
 *   0x20 path failed / stop), +0x30/+0x34/+0x38 destination after the game's own adjustment (FUN_00570D60 test,
 *   FUN_00570EA0 replacement point; overwritten with the unit position by the stop 0x41DC60), +0x3C run,
 *   +0xA4 path request state (1 searching/following, 2 complete), +0x160 phase (2 approach, 0 done),
 *   +0x164 arrived (set only by the arrival callback 0x42ADE0).
 * Decoy action (ClassAUManejaSegnuelo, plain ClassAcUsuario; G.13.3, corrected by runtime F.17): activate +0x30 =
 *   0x431C40(PARAM): PARAM "ACTIVA"/"DESACTIVA" switch a placed decoy on/off; otherwise it first tries to PICK UP a
 *   decoy lying within reach (0x431270: entries not held, +0x24 == 0; phase +0x38 = 2 -> 3: slot 0x25 enabled, on/off
 *   slot disabled), and else DROPS a held one (0x431BB0: entries held, +0x24 != 0, and 0x431430 finds a free one of 16
 *   directions; the commando turns: phase 4 -> 5: the decoy leaves the inventory (+0x24 = 0), slot 0x25 disabled
 *   (0x55EF40), slot 0x26 enabled (0x55EF20)), finish (+0x38 = 0). */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "cec_move.h"
#include "cec_logic.h"
#include "cec_internal.h"
#include "cec_log.h"

#define MOUSE_OBJ 0x007B7328u /* world mouse object (Stage 4.1): +0x124 = game's pointer position (client - 2) */

static uint32_t u32(uint32_t a)
{
    uint32_t v = 0;
    return cec_read(a, &v, 4) ? v : 0;
}

/* vtable slot -> incremental-link thunk (e9 rel32) -> target */
static int slot_to(uint32_t vt, unsigned off, uint32_t thunk, uint32_t target)
{
    unsigned char b[5];
    int32_t rel;
    if (u32(vt + off) != thunk || !cec_read(thunk, b, 5) || b[0] != 0xE9) return 0;
    memcpy(&rel, b + 1, 4);
    return thunk + 5 + (uint32_t)rel == target;
}

static int g_obs_verified, g_decoy_verified, g_shovel_verified;

int cec_move_observer_verified(void)
{
    if (!g_obs_verified) {
        /* verified by SHA-256 below (8 bytes: 0x42AD80) */
        /* verified by SHA-256 below (11 bytes) */
        /* verified by SHA-256 below (8 bytes: 0x41E4E0) */
        int ok = slot_to(CEC_VT_AU_GOTO, 0x0C, 0x00407F81u, 0x0042AD80u) &&
                 slot_to(CEC_VT_AU_GOTO, 0x10, 0x0040D931u, 0x0042AAD0u) &&
                 slot_to(CEC_VT_AU_GOTO, 0x34, 0x004037B0u, 0x0042AAA0u) &&
                 slot_to(CEC_VT_AU_GOTO, 0x50, 0x0040835Au, 0x0042ADE0u) &&
                 slot_to(CEC_VT_AU_GOTO, 0x54, 0x0040E746u, 0x0042ADF0u) &&
                 slot_to(CEC_VT_AU_GOTO, 0x58, 0x0040681Bu, 0x0042AE30u) && cec_code_ok(0x0042AD80u, 8, "08500ac4b2baf476a7c85d777a34bd74e5f084476c8327bc7efe2d687dc07ed4") &&
                 cec_code_ok(0x0042ADE0u, 11, "60420d9c40e27521a297f3f6025c9d113413e1605c97822a0dd37ffb19202e13") && cec_code_ok(0x0041E4E0u, 8, "0849dacf96447e4e146a7aefdb523f75b3d7da167ed605c0dc5ca00e8d1bb6f8");
        g_obs_verified = ok ? 1 : -1;
        cec_log("movement observer (ClassAUGoto step 0x42AD80, arrival callback 0x42ADE0, failure callbacks 0x42ADF0/"
                "0x42AE30): %s", ok ? "code verified (read-only)" : "CODE MISMATCH: movement observation off");
    }
    return g_obs_verified > 0;
}

int cec_move_decoy_verified(void)
{
    if (!g_decoy_verified) {
        /* verified by SHA-256 below (9 bytes: 0x431C40) */
        /* verified by SHA-256 below (10 bytes: 0x430E00) */
        /* verified by SHA-256 below (9 bytes: 0x430AB0) */
        int ok = cec_int_available() && slot_to(CEC_VT_AU_SEGNUELO, 0x0C, 0x00404615u, 0x00430E00u) &&
                 slot_to(CEC_VT_AU_SEGNUELO, 0x2C, 0x0040A2C7u, 0x00430AB0u) &&
                 slot_to(CEC_VT_AU_SEGNUELO, 0x30, 0x0040DF67u, 0x00431C40u) &&
                 slot_to(CEC_VT_AU_SEGNUELO, 0x34, 0x0040A4A7u, 0x00430A90u) && cec_code_ok(0x00431C40u, 9, "3df1ab0d9c933c75f944a6d04288418f708452ea72014497374ca655ac37da47") &&
                 cec_code_ok(0x00430E00u, 10, "e4800ef53936172905d959ef8e8e3622e9cc24cda723b717923accc43e3cb2c7") && cec_code_ok(0x00430AB0u, 9, "e31f88c34e560bd7074e9cd9517a73e774586cd12a6dde20af95e53acd3a038a");
        g_decoy_verified = ok ? 1 : -1;
        cec_log("decoy action (ClassAUManejaSegnuelo activate 0x431C40, step 0x430E00) and OnCommand 0x%06X: %s",
                CEC_VA_ONCOMMAND, ok ? "code verified" : "CODE MISMATCH: sequencer experiment off");
    }
    return g_decoy_verified > 0;
}

int cec_move_step(uint32_t *step, int *play)
{
    uint32_t eng = u32(CEC_VA_ENGINE_PTR), mode = 1, net = 1, f110 = 1;
    *step = 0;
    *play = 0;
    if (!eng) return 0;
    cec_read(eng + CEC_OFF_ENGINE_STEP, step, 4);
    cec_read(eng + CEC_OFF_ENGINE_MODE, &mode, 4);
    cec_read(eng + CEC_OFF_ENGINE_NET, &net, 4);
    cec_read(eng + CEC_OFF_ENGINE_FLAG110, &f110, 4);
    *play = mode == 0 && net == 0 && f110 != 1;
    return 1;
}

void cec_move_observe(cec_mv_obs *o)
{
    uint32_t lc = o->lclick, rc = o->rclick, oc = o->other;
    memset(o, 0, sizeof *o);
    o->lclick = lc;
    o->rclick = rc;
    o->other = oc;
    if (!cec_move_step(&o->step, &o->play)) return;
    uint32_t eng = u32(CEC_VA_ENGINE_PTR);
    if (u32(eng) != CEC_VT_ENGINE) { o->play = 0; return; }
    o->engine = eng;
    uint32_t ctl = u32(eng + CEC_OFF_ENGINE_CTL), sub = ctl ? u32(ctl + CEC_OFF_CTL_SUBIF) : 0;
    if (!sub || u32(sub) != CEC_VT_SUBIF_ALIADO) return;
    o->subif = sub;
    o->state = (int)u32(sub + CEC_OFF_SUB_STATE);
    uint32_t unit = u32(sub + CEC_OFF_SUB_UNIT);
    if (!unit) return;
    o->unit = unit;
    o->dead = (u32(unit + 0x228) & 0x1000) != 0;
    float pos[2] = {0, 0};
    cec_read(unit + 0x54, &o->radius, 4); /* the base step's distance check uses 1.2 x this (G.19.2) */
    if (cec_read(unit + 8, pos, 8)) {
        o->pos_x = pos[0];
        o->pos_y = pos[1];
    }
    o->order = u32(unit + CEC_OFF_UNIT_ACTION);
    if (!o->order || u32(o->order) != CEC_VT_AU_GOTO) return;
    uint32_t f[6];
    float d[2];
    if (!cec_read(o->order + 0x28, f, sizeof f) || !cec_read(o->order + 0x30, d, 8)) return;
    o->is_goto = 1;
    o->moving = (int)f[0];
    o->dest_x = d[0];
    o->dest_y = d[1];
    o->run = (int)f[5]; /* +0x3C */
    float g[2];
    if (cec_read(o->order + 0xBC, g, 8)) { /* path follower goal (G.19.2) */
        o->goal_x = g[0];
        o->goal_y = g[1];
        o->have_goal = 1;
    }
    o->phase = (int)u32(o->order + 0x160);
    o->arrived = (int)u32(o->order + 0x164);
}

int cec_move_click_point(int x, int y, float *wx, float *wy)
{
    int32_t gp[2];
    uint32_t eng = u32(CEC_VA_ENGINE_PTR), cur = eng ? u32(eng + CEC_OFF_ENGINE_CURSOR) : 0;
    float w[2];
    if (!cur || !cec_read(MOUSE_OBJ + 0x124, gp, 8)) return 0;
    if (abs(gp[0] + 2 - x) > 1 || abs(gp[1] + 2 - y) > 1) return 0; /* the click is not where the game's pointer is */
    if (!cec_read(cur + 8, w, 8)) return 0;
    *wx = w[0];
    *wy = w[1];
    return 1;
}

typedef struct {
    int found, disp, accion, bemp;
    char param[16];
} slot_info;

static void slot_find(uint32_t sub, int type, slot_info *si)
{
    memset(si, 0, sizeof *si);
    uint32_t arr = u32(sub + CEC_OFF_SUB_SLOTS);
    for (int i = 0; arr && i < CEC_MAX_SLOTS; i++) {
        uint32_t s = arr + (uint32_t)i * CEC_SLOT_SIZE, t = u32(s + CEC_OFF_SLOT_TYPE);
        if (!t) break;
        if ((int)t != type) continue;
        si->found = 1;
        si->disp = (int)u32(s + CEC_OFF_SLOT_DISPONIBLE);
        si->accion = (int)u32(s + CEC_OFF_SLOT_ACCION);
        si->bemp = (int)u32(s + 0x74);
        cec_read(s + 0x50, si->param, sizeof si->param - 1);
        si->param[sizeof si->param - 1] = 0;
        return;
    }
}

int cec_move_decoy_check(const cec_snapshot *s, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    slot_info d, off, on;
    if (!cec_move_decoy_verified()) NO("decoy code not verified");
    if (strcmp(s->token, CEC_TOKEN_GREEN_BERET) != 0) NO("not the Green Beret (%s)", s->token);
    slot_find(s->subif, CEC_ITEM_DECOY, &d);
    slot_find(s->subif, CEC_ITEM_DECOY_OFF, &off);
    slot_find(s->subif, CEC_ITEM_DECOY_ON, &on);
    if (!d.found) NO("no decoy slot");
    if (!d.disp) NO("decoy not available (slot 0x25 DISPONIBLE 0)");
    if (d.accion != 0x33 || d.bemp != 1 || d.param[0]) NO("decoy slot differs (ACCION 0x%x, BEMPIEZAACTIVA %d, PARAM '%s')", d.accion, d.bemp, d.param);
    if ((off.found && off.disp) || (on.found && on.disp)) NO("a decoy is already out (the same call would pick it up)");
    return 1;
#undef NO
}

typedef void(__fastcall *oncmd_fn)(uint32_t ecx_ctl, uint32_t edx_unused, int code, uint32_t id, int flag);

int cec_move_decoy_perform(const cec_snapshot *s, uint32_t *decoy_action, char *why, unsigned n)
{
    *decoy_action = 0;
    ((oncmd_fn)(uintptr_t)CEC_VA_ONCOMMAND)(s->ctl, 0, 5, CEC_ITEM_DECOY, 0);
    uint32_t a = u32(s->unit + CEC_OFF_UNIT_ACTION), st = u32(s->subif + CEC_OFF_SUB_STATE);
    uint32_t vt = a ? u32(a) : 0, ph = a ? u32(a + 0x38) : 0;
    if (vt == CEC_VT_AU_SEGNUELO) *decoy_action = a;
    if (vt != CEC_VT_AU_SEGNUELO || ph != 4) { /* 4 = drop: turning to a free placement direction */
        _snprintf(why, n, "the game did not start the drop (order %08x vtable %08x phase %u, panel state %u)",
                  (unsigned)a, (unsigned)vt, (unsigned)ph, (unsigned)st);
        why[n - 1] = 0;
        return 0;
    }
    _snprintf(why, n, "drop started (decoy order %08x phase 4: turning to a free placement direction; panel state %u)",
              (unsigned)a, (unsigned)st);
    why[n - 1] = 0;
    return 1;
}

int cec_move_decoy_result(uint32_t subif, uint32_t unit, uint32_t decoy_action, float *ex, float *ey, char *why,
                          unsigned n)
{
    slot_info d, off, on;
    slot_find(subif, CEC_ITEM_DECOY, &d);
    slot_find(subif, CEC_ITEM_DECOY_OFF, &off);
    slot_find(subif, CEC_ITEM_DECOY_ON, &on);
    *ex = *ey = 0;
    if (!d.disp && (off.disp || on.disp)) {
        /* the placed decoy: an entry of the decoy action that is no longer held (+0x24 == 0) with an element */
        uint32_t cnt = u32(decoy_action + 0x28), arr = u32(decoy_action + 0x2C);
        float up[2] = {0, 0}, best = 1e30f;
        cec_read(unit + 8, up, 8);
        for (uint32_t i = 0; arr && i < cnt && i < 8; i++) {
            uint32_t e = u32(arr + i * 0x2C), held = u32(arr + i * 0x2C + 0x24);
            float p[2];
            if (!e || held || !cec_read(e + 8, p, 8)) continue;
            float dd = (p[0] - up[0]) * (p[0] - up[0]) + (p[1] - up[1]) * (p[1] - up[1]);
            if (dd < best) { best = dd; *ex = p[0]; *ey = p[1]; }
        }
        _snprintf(why, n, "decoy placed: slot 0x25 DISPONIBLE 0, on/off slot DISPONIBLE (0x26 %d, 0x27 %d)%s", off.disp,
                  on.disp, best < 1e29f ? "" : "; placed element not found in the decoy action");
        why[n - 1] = 0;
        return 1;
    }
    uint32_t a = u32(unit + CEC_OFF_UNIT_ACTION);
    if (a != decoy_action || u32(decoy_action + 0x38) == 0) {
        _snprintf(why, n, "the decoy action ended without placing a decoy (order %08x, slot 0x25 DISPONIBLE %d)",
                  (unsigned)a, d.disp);
        why[n - 1] = 0;
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------- Stage 5.5: the shovel */
int cec_move_shovel_verified(void)
{
    if (!g_shovel_verified) {
        /* 0x4231E9: mov edi,[eax+0xE4]; test edi,edi; je; ...; cmp [eax+0x230],0; jne; cmp [edi],2; jne */
        /* verified by SHA-256 below (10 bytes) */
        /* verified by SHA-256 below (15 bytes) */
        /* verified by SHA-256 below (9 bytes: 0x4230B0) */
        /* verified by SHA-256 below (8 bytes: 0x4234C0) */
        int ok = cec_int_available() && slot_to(CEC_VT_AU_CAMUFLARSE, 0x0C, 0x0040CFBDu, 0x004234C0u) &&
                 slot_to(CEC_VT_AU_CAMUFLARSE, 0x28, 0x0040A24Fu, 0x00423090u) &&
                 slot_to(CEC_VT_AU_CAMUFLARSE, 0x2C, 0x0040C3ECu, 0x004230B0u) &&
                 slot_to(CEC_VT_AU_CAMUFLARSE, 0x30, 0x00403DD7u, 0x004231D0u) &&
                 slot_to(CEC_VT_AU_CAMUFLARSE, 0x34, 0x00408940u, 0x00423010u) &&
                 cec_code_ok(0x004231E9u, 10, "16f128b8dc5cb8dd4e73af49764f2b1e7993f87b61c529feef68cf49091e71a7") && cec_code_ok(0x004231FCu, 15, "9e9117246c83d2ec36dd3771973fcd7a412a1dacd76ba9c9d901eeeed0854766") &&
                 cec_code_ok(0x004230B0u, 9, "2d41a418581f46b561434491035fb0d626cdee4a488336702bd6bae19607331b") && cec_code_ok(0x004234C0u, 8, "7ac89fa0d3b7226d20af0fc86310629fdeee97e3403a42b561efc8b8cafd61a6");
        g_shovel_verified = ok ? 1 : -1;
        cec_log("shovel action (ClassAUCamuflarse activate 0x4231D0: own sector SNOW and not seen; step 0x4234C0; cancel "
                "0x423010) and OnCommand 0x%06X: %s", CEC_VA_ONCOMMAND, ok ? "code verified" : "CODE MISMATCH: no contextual shovel");
    }
    return g_shovel_verified > 0;
}

int cec_move_shovel_check(const cec_snapshot *s, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    slot_info d;
    if (!cec_move_shovel_verified()) NO("shovel code not verified");
    if (strcmp(s->token, CEC_TOKEN_GREEN_BERET) != 0) NO("not the Green Beret (%s)", s->token);
    slot_find(s->subif, CEC_ITEM_SHOVEL, &d);
    if (!d.found) NO("no shovel slot");
    if (!d.disp) NO("shovel not available (slot 0x21 DISPONIBLE 0)");
    if (d.accion != 0x35 || d.bemp != 1 || d.param[0]) NO("shovel slot differs (ACCION 0x%x, BEMPIEZAACTIVA %d, PARAM '%s')", d.accion, d.bemp, d.param);
    return 1;
#undef NO
}

void cec_move_unit_terrain(uint32_t unit, int *sector_type, int *seen)
{
    uint32_t sec = unit ? u32(unit + CEC_OFF_UNIT_SECTOR) : 0, t = 0;
    *sector_type = sec && cec_read(sec, &t, 4) ? (int)t : -1;
    *seen = unit ? u32(unit + CEC_OFF_UNIT_SEEN) != 0 : 0;
}

int cec_move_shovel_phase(uint32_t unit, int *buried)
{
    uint32_t a = unit ? u32(unit + CEC_OFF_UNIT_ACTION) : 0;
    *buried = 0;
    if (!a || u32(a) != CEC_VT_AU_CAMUFLARSE) return -1;
    int ph = (int)u32(a + 0x28);
    *buried = ph == 5 && u32(unit + CEC_OFF_UNIT_BURIED) == 1;
    return ph;
}

int cec_move_shovel_perform(const cec_snapshot *s, uint32_t *shovel_action, char *why, unsigned n)
{
    *shovel_action = 0;
    ((oncmd_fn)(uintptr_t)CEC_VA_ONCOMMAND)(s->ctl, 0, 5, CEC_ITEM_SHOVEL, 0);
    uint32_t a = u32(s->unit + CEC_OFF_UNIT_ACTION), st = u32(s->subif + CEC_OFF_SUB_STATE);
    uint32_t vt = a ? u32(a) : 0, ph = a ? u32(a + 0x28) : 0;
    if (vt == CEC_VT_AU_CAMUFLARSE) *shovel_action = a;
    if (vt != CEC_VT_AU_CAMUFLARSE || ph != 1) { /* 1 = accepted by the activate (own sector SNOW, not seen) */
        _snprintf(why, n, "the game did not start digging (order %08x vtable %08x phase %u, panel state %u%s)",
                  (unsigned)a, (unsigned)vt, (unsigned)ph, (unsigned)st,
                  vt == CEC_VT_AU_CAMUFLARSE && ph == 0 ? ": refused by the game's own check" : "");
        why[n - 1] = 0;
        return 0;
    }
    _snprintf(why, n, "digging started (shovel order %08x phase 1; panel state %u)", (unsigned)a, (unsigned)st);
    why[n - 1] = 0;
    return 1;
}

int cec_move_shovel_result(uint32_t unit, uint32_t shovel_action, char *why, unsigned n)
{
    uint32_t a = u32(unit + CEC_OFF_UNIT_ACTION);
    int ph = a == shovel_action && a ? (int)u32(a + 0x28) : -1;
    if (ph == 5 && u32(unit + CEC_OFF_UNIT_BURIED) == 1) {
        _snprintf(why, n, "dug in: shovel order phase 5, unit+0x21C = 1, element lists %#x", (unsigned)u32(unit + 0x38));
        why[n - 1] = 0;
        return 1;
    }
    if (ph < 0 || ph == 0 || ph == 6) {
        _snprintf(why, n, "the shovel order ended without digging in (order %08x, phase %d: refused, interrupted or "
                  "aborted because the commando was seen)", (unsigned)a, ph);
        why[n - 1] = 0;
        return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------- Stage 6.1: deploy */
static const cec_deploy_def k_deploy[] = {
    {CEC_ITEM_TRAP, "ARTIFIC", "trap", "Trap", 0x34, CEC_VT_AU_CEPO, 0x28, 2, 5, 6, "SUELTA", 0},
    {CEC_ITEM_TIMEBOMB, "ARTIFIC", "time bomb", "Time bomb", 0x31, CEC_VT_AU_BOMBA, 0x38, 4, 4, 5, "SUELTA", 0},
    {CEC_ITEM_REMOTEBOMB, "ARTIFIC", "remote bomb", "Remote bomb", 0x31, CEC_VT_AU_BOMBA, 0x38, 4, 4, 5, "SUELTA", 0},
    /* 6.4: activate 0x42E5C0 places the boat in the same call when the facing direction fits (phase 7), else phase 6
     * tries the other directions over the next steps; refusal = phase 1 with the boat still held (G.21.2) */
    {CEC_ITEM_ZODIAC, "LANCHERO", "Zodiac", "Zodiac", 0x32, CEC_VT_AU_MANEJAITEM, 0x24, 7, 6, 7, "IT_BALSA", 1},
};
static int g_dep_verified[3]; /* 0 unknown, 1 ok, -1 mismatch: [0] trap action, [1] bomb action, [2] Zodiac */
static uint32_t g_zod_boat;   /* the boat held when the Zodiac deploy was called */

const cec_deploy_def *cec_deploy_def_for(int item)
{
    for (unsigned i = 0; i < sizeof k_deploy / sizeof k_deploy[0]; i++)
        if (k_deploy[i].item == item) return &k_deploy[i];
    return NULL;
}

int cec_deploy_verified(int item)
{
    const cec_deploy_def *d = cec_deploy_def_for(item);
    if (!d) return 0;
    int k = d->vt == CEC_VT_AU_CEPO ? 0 : d->zodiac ? 2 : 1;
    if (k == 2) {
        if (!g_dep_verified[2]) {
            /* verified by SHA-256 below (16 bytes: 0x42E5C0) */
            int ok = cec_int_available() && cec_sector_lookup_verified() &&
                     slot_to(CEC_VT_AU_MANEJAITEM, 0x30, 0x00407CEDu, 0x0042E5C0u) && cec_code_ok(0x0042E5C0u, 16, "532245d7a400106d2ec9a3aed1ab8d650e33b76e049a6eb8532da169cff416f2");
            g_dep_verified[2] = ok ? 1 : -1;
            cec_log("Zodiac action (ClassAUManejaItem activate 0x42E5C0) and sector lookup 0x612B50: %s",
                    ok ? "code verified" : "CODE MISMATCH: not offered");
        }
        return g_dep_verified[2] > 0;
    }
    if (!g_dep_verified[k]) {
        int ok;
        if (k == 0) {
            /* verified by SHA-256 below (9 bytes: 0x42FFC0) */
            /* verified by SHA-256 below (9 bytes: 0x42FF50) */
            /* verified by SHA-256 below (7 bytes: 0x430830) */
            ok = cec_int_available() && slot_to(CEC_VT_AU_CEPO, 0x0C, 0x00403724u, 0x00430830u) &&
                 slot_to(CEC_VT_AU_CEPO, 0x2C, 0x00404048u, 0x0042FFC0u) &&
                 slot_to(CEC_VT_AU_CEPO, 0x30, 0x00407617u, 0x0042FF50u) && cec_code_ok(0x0042FFC0u, 9, "2d41a418581f46b561434491035fb0d626cdee4a488336702bd6bae19607331b") &&
                 cec_code_ok(0x0042FF50u, 9, "b68e12656848c4b14fdf4acfdc8efdb2a25116a61b46fdb6fec3491d66008c59") && cec_code_ok(0x00430830u, 7, "bd2bbcdba3cc21e12bed44f8355744c20a1111960deefac37b92ba284e415561");
        } else {
            /* verified by SHA-256 below (9 bytes: 0x42E670) */
            /* verified by SHA-256 below (8 bytes: 0x42FED0) */
            ok = cec_int_available() && slot_to(CEC_VT_AU_BOMBA, 0x0C, 0x0040CD3Du, 0x0042EBE0u) &&
                 slot_to(CEC_VT_AU_BOMBA, 0x2C, 0x0040AC2Cu, 0x0042E670u) &&
                 slot_to(CEC_VT_AU_BOMBA, 0x30, 0x0040DB8Eu, 0x0042FED0u) && cec_code_ok(0x0042E670u, 9, "e31f88c34e560bd7074e9cd9517a73e774586cd12a6dde20af95e53acd3a038a") &&
                 cec_code_ok(0x0042FED0u, 8, "973a19fdea9a86d3ccb9855b96b5d7427598dd08da4306216de40bb4fe523c9c");
        }
        g_dep_verified[k] = ok ? 1 : -1;
        cec_log("%s (%s activate 0x%06X, step 0x%06X, finished 0x%06X): %s", k == 0 ? "trap action" : "bomb action",
                k == 0 ? "ClassAUManejaCepo" : "ClassAUManejaBomba", k == 0 ? 0x42FF50 : 0x42FED0,
                k == 0 ? 0x430830 : 0x42EBE0, k == 0 ? 0x42FFC0 : 0x42E670,
                ok ? "code verified" : "CODE MISMATCH: not offered");
    }
    return g_dep_verified[k] > 0;
}

int cec_deploy_check(const cec_snapshot *s, int item, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    const cec_deploy_def *d = cec_deploy_def_for(item);
    slot_info si;
    if (!d) NO("not a ground-deployed item (0x%x)", item);
    if (!cec_deploy_verified(item)) NO("%s code not verified", d->name);
    if (strcmp(s->token, d->token) != 0) NO("not the commando who deploys the %s (%s)", d->name, s->token);
    slot_find(s->subif, item, &si);
    if (!si.found) NO("no %s slot", d->name);
    if (!si.disp) NO("%s not available (slot 0x%02x DISPONIBLE 0)", d->name, item);
    if (si.accion != d->accion || si.bemp != 1 || strcmp(si.param, d->param) != 0)
        NO("%s slot differs (ACCION 0x%x, BEMPIEZAACTIVA %d, PARAM '%s')", d->name, si.accion, si.bemp, si.param);
    if (cec_int_item_enabled(item) != 1) NO("the knapsack's %s button is disabled", d->name);
    if (d->zodiac) {
        if (u32(s->unit + 0x134)) NO("the Marine is inside something (+0x134)");
        if (!cec_zodiac_held(s->unit)) NO("the Zodiac is not in his knapsack (deployed: boarding and folding stay native)");
    }
    return 1;
#undef NO
}

int cec_deploy_perform(const cec_snapshot *s, int item, uint32_t *action, char *why, unsigned n)
{
    const cec_deploy_def *d = cec_deploy_def_for(item);
    *action = 0;
    if (!d) return 0;
    if (d->zodiac) g_zod_boat = cec_zodiac_held(s->unit);
    ((oncmd_fn)(uintptr_t)CEC_VA_ONCOMMAND)(s->ctl, 0, 5, (uint32_t)item, 0);
    uint32_t a = u32(s->unit + CEC_OFF_UNIT_ACTION), st = u32(s->subif + CEC_OFF_SUB_STATE);
    uint32_t vt = a ? u32(a) : 0, ph = a ? u32(a + d->ph_off) : 0;
    if (vt == d->vt) *action = a;
    if (d->zodiac && vt == d->vt && (ph == 7 || ph == 6)) {
        _snprintf(why, n, "Zodiac deploy started (order %08x phase %u: %s; panel state %u)", (unsigned)a, (unsigned)ph,
                  ph == 7 ? "placed in the facing direction" : "trying the other directions", (unsigned)st);
        why[n - 1] = 0;
        return 1;
    }
    if (vt != d->vt || (int)ph != d->start_ph) {
        _snprintf(why, n, "the game did not start the %s drop (order %08x vtable %08x phase %u, panel state %u)",
                  d->name, (unsigned)a, (unsigned)vt, (unsigned)ph, (unsigned)st);
        why[n - 1] = 0;
        return 0;
    }
    _snprintf(why, n, "%s drop started (order %08x phase %d; panel state %u)", d->name, (unsigned)a, d->start_ph,
              (unsigned)st);
    why[n - 1] = 0;
    return 1;
}

int cec_deploy_result(uint32_t unit, int item, uint32_t action, int *seen, char *why, unsigned n)
{
    const cec_deploy_def *d = cec_deploy_def_for(item);
    if (!d || !action) { _snprintf(why, n, "no action"); why[n - 1] = 0; return -1; }
    if (d->zodiac) {
        uint32_t a = u32(unit + CEC_OFF_UNIT_ACTION), ph = a == action ? u32(action + 0x24) : 0;
        if (g_zod_boat && !u32(g_zod_boat + 0x134)) {
            *seen = 1;
            _snprintf(why, n, "Zodiac placed (the boat %08x left his knapsack: +0x134 = 0)", (unsigned)g_zod_boat);
            why[n - 1] = 0;
            return 1;
        }
        if (a == action && ph != 1 && ph != 0) return 0;
        _snprintf(why, n, "the game refused the Zodiac here (order phase %u, the boat still held): its own checks "
                  "(height, clear line, boat shape) found no place", (unsigned)ph);
        why[n - 1] = 0;
        return -1;
    }
    uint32_t a = u32(unit + CEC_OFF_UNIT_ACTION), ph = a == action ? u32(action + d->ph_off) : 0;
    if (a == action && (int)ph >= d->place_lo && (int)ph <= d->place_hi) *seen = 1;
    if (a == action && ph != 0) return 0;
    if (*seen) {
        _snprintf(why, n, "%s placed (put-down phases %d-%d seen, the action finished)", d->name, d->place_lo, d->place_hi);
        why[n - 1] = 0;
        return 1;
    }
    _snprintf(why, n, "the %s action ended without putting it down (order %08x)", d->name, (unsigned)a);
    why[n - 1] = 0;
    return -1;
}

/* ------------------------------------------------------------------------------------------- Stage 6.4: Zodiac */
#define CEC_VA_SECTOR_AT 0x00612B50u
#define CEC_VA_SECTOR_POLY 0x00610870u
typedef uint32_t(__fastcall *sector_at_fn)(uint32_t ecx_map, uint32_t edx_unused, float x, float y);
static int g_sector_verified; /* 0 unknown, 1 ok, -1 mismatch */

int cec_sector_lookup_verified(void)
{
    if (!g_sector_verified) {
        /* verified by SHA-256 below (16 bytes) */
        /* verified by SHA-256 below (16 bytes) */
        g_sector_verified = cec_code_ok(CEC_VA_SECTOR_AT, 16, "b63058d26ff7bbaf7ea9d37cbd582222eb72741b059d937976204620231be4f2") && cec_code_ok(CEC_VA_SECTOR_POLY, 16, "2f82ba1776aaceb3111181bc9678d5e0a642688153c5e98717b48e68ea5c3e4f") ? 1 : -1;
        cec_log("terrain sector lookup 0x%06X (read-only, G.21.1): %s", CEC_VA_SECTOR_AT,
                g_sector_verified > 0 ? "code verified" : "CODE MISMATCH: not used");
    }
    return g_sector_verified > 0;
}

static float f32(uint32_t a)
{
    float v = 0;
    return cec_read(a, &v, 4) ? v : 0.0f;
}

/* the game's own lookup; 0 if not verified, no map or no sector */
static uint32_t sector_at(float x, float y)
{
    if (!cec_sector_lookup_verified()) return 0;
    uint32_t em = u32(0x007B72F0u), map = em ? u32(em + 0x150) : 0;
    if (!map || !u32(map)) return 0;
    return ((sector_at_fn)(uintptr_t)CEC_VA_SECTOR_AT)(map, 0, x, y);
}

static float plane_z(uint32_t sec, float x, float y)
{
    return f32(sec + 0x20) * x + f32(sec + 0x24) * y + f32(sec + 0x28);
}

uint32_t cec_zodiac_held(uint32_t unit)
{
    uint32_t cont = u32(unit + 0x130), em = u32(0x007B72F0u);
    if (!cont || !em) return 0;
    uint32_t n = u32(em + 0x1DC), arr = u32(em + 0x1E0);
    for (uint32_t i = 0; arr && i < n && i < 4000; i++) {
        uint32_t e = u32(arr + 4 * i);
        if (e && e != 0xFFFFFFFFu && u32(e + 0x238) == 2 && u32(e + 0x134) == cont) return e;
    }
    return 0;
}

int cec_zodiac_here(uint32_t unit, uint32_t boat, float px, float py, int at_unit, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    if (!unit || !boat) NO("no Marine or no boat held");
    uint32_t s0 = sector_at(px, py);
    if (!s0) NO("no terrain sector at %.0f,%.0f", px, py);
    uint32_t t0 = u32(s0), f0 = u32(s0 + 0x50);
    if (f0 & 4) NO("blocked sector at the point (flags %#x)", (unsigned)f0);
    if (t0 == 3) NO("deep water at the point");
    float z = at_unit ? f32(unit + 0x10) : plane_z(s0, px, py);
    float d = f32(unit + 0x54) + f32(boat + 0x54) + 1.0f;
    if (!(d > 1.0f && d < 200.0f)) NO("radii unreadable (%.1f)", d);
    float br = f32(boat + 0x54);
    int okc = 0, water = 0, height = 0, line = 0;
    for (int k = 0; k < 32; k++) {
        float a = (float)k * 3.14159265f / 16.0f;
        float cx = px + d * cosf(a), cy = py + d * sinf(a);
        uint32_t s = sector_at(cx, cy);
        if (!s) continue;
        uint32_t t = u32(s), f = u32(s + 0x50);
        if ((t != 1 && t != 3) || (f & 4)) continue;
        water++;
        float dz = plane_z(s, cx, cy) - z;
        if (!(dz < 20.0f && dz > -20.0f)) continue;
        height++;
        /* conservative stand-ins for the game's clear line (0x6122C0: no blocked sector, flag 4, between him and the
         * boat) and its boat-shape and height-spread tests (0x440270, 0x610BA0): samples every 5 units on the line and
         * 8 points on the boat's outline must lie in unblocked sectors within 20 of his height */
        int ok = 1;
        for (float u = 5.0f; ok && u < d; u += 5.0f) {
            uint32_t q = sector_at(px + u * cosf(a), py + u * sinf(a));
            ok = q && !(u32(q + 0x50) & 4);
        }
        for (int j = 0; ok && j < 8; j++) {
            float ox = cx + br * cosf((float)j * 0.785398f), oy = cy + br * sinf((float)j * 0.785398f);
            uint32_t q = sector_at(ox, oy);
            float qz = q ? plane_z(q, ox, oy) - z : 99.0f;
            ok = q && !(u32(q + 0x50) & 4) && qz < 20.0f && qz > -20.0f;
        }
        if (!ok) continue;
        line++;
        okc++;
    }
    if (!okc && height) NO("water at %.0f units in %d of 32 directions, but blocked terrain lies between him and it or "
                           "under the boat's outline", d, height);
    if (!okc && water) NO("water at %.0f units in %d of 32 directions, but its height differs by 20 or more", d, water);
    if (!okc) NO("no water %.0f units beside the point (where the game puts the boat down)", d);
    (void)line;
    _snprintf(why, n, "water at %.0f units in %d of 32 directions (point: %s, height %.0f)", d, okc,
              cec_sector_type_name(t0), z);
    why[n - 1] = 0;
    return 1;
#undef NO
}
