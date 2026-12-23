/* Commandos Enhanced Controls: proxy winmm.dll (Stage 3: wheel action cycling; Stage 4.1: read-only target
 * detection diagnostics, off by default; Stage 4.3: the wheel and automatic contextual selection use the game's own
 * selection functions OnCommand/Deselect, option E, D48: cec_internal.c, cec_context.c).
 *
 * Load-time behaviour
 *   DllMain: records the module handle, disables thread notifications, starts one worker thread.
 *            Nothing else (no LoadLibrary, no hashing, no window work) runs under the loader lock.
 *   worker : opens the log, SHA-256-checks the host exe, verifies static data, then waits for the
 *            game window (class WNDPROC == 0x63D890) and subclasses it. Unsupported exe -> the
 *            worker exits and the DLL only forwards winmm calls.
 *
 * Game-thread behaviour (inside the subclassed WndProc, i.e. on the thread that owns the window)
 *   WM_TIMER (id CEC_TIMER, 100 ms): read-only state snapshot; logs only when something changes.
 *   WM_MOUSEWHEEL: one physical detent = one step through the selected commando's action list (Green
 *            Beret: knife X, pistol G), both directions with wrap-around, by delivering the original hot
 *            key to the game's window procedure. The game's own panel state is the only source of truth
 *            (cec_logic.c); nothing is ever executed, nothing is written.
 *   Synchronisation (no fixed delays): the game empties its input queue right after each message pass.
 *            Our own key is "pending" until the queue is seen empty at the start of a later message
 *            (treated as the current selection, then confirmed or reported as rejected). After player
 *            input that can change the selection, a wheel step waits only until the game has applied that
 *            input (the next pass) and is applied before any newer input.
 *
 *   Stage 4.1 (CEC_TARGET_DIAG=1 only): a 50 ms timer reads what the game has picked under the mouse and logs a
 *            classification when it changes (cec_target.c). WM_MOUSEMOVE positions are only recorded. Nothing
 *            is selected, executed, intercepted or written; the cursor is never changed.
 *
 *   Stage 4.3: wheel steps call FUN_005eb370 (OnCommand, as the knapsack does) or FUN_005dfde0 (Deselect, back to the
 *            armed item from state 5) directly on the game thread instead of delivering hot keys. A 15 ms timer
 *            (WM_TIMER = end of the game's message pass) applies the automatic contextual selection (context_tick).
 *            Clicks are never delayed, intercepted or changed; their consistency with the drawn cursor is checked.
 *
 *   Stage 4.4: automatic decisions no longer wait for the pointer to rest: with only pointer moves waiting in the
 *            game's input queue they are made for the position the game has applied (the one this frame's cursor
 *            is resolved for), one frame after the pointer crosses a silhouette edge. A wheel choice made on a
 *            living soldier is remembered for that soldier only (cec_context.h; lifetime: mem_lifetime). The click
 *            diagnostics flag clicks made before a new cursor shape can have been on screen (two frames, F.13).
 *
 * Environment switches: CEC_DISABLE=1 (forwarding only), CEC_WHEEL=0 (monitor only), CEC_DEBUG=1 (detailed
 *   wheel diagnostics in cec_mod.log), CEC_TEST_HOOKS=1 (automated tests only, see cec_wndproc),
 *   CEC_TARGET_DIAG=1 (Stage 4.1 target-detection diagnostics), CEC_INTERNAL=0 (Stage 3 hot keys, no context),
 *   CEC_CONTEXT=0 (wheel only, no automatic contextual selection), CEC_CTX_MOTION=0 (Stage 4.3 timing rule: wait
 *   until the pointer rests), CEC_CTX_MEMORY=0 (no target-specific wheel memory), CEC_GRACE_MS=n (experiment:
 *   keep a soldier's selection n ms after leaving him; default 0), CEC_TIMING_DIAG=1 (read-only timing lines),
 *   CEC_IDLE_DISARM=0 (Stage 4.6: K1 is the default; =0 restores K0, the original knife behaviour),
 *   CEC_HOVER_REFRESH=0 (Stage 4.6: no pointer re-evaluation after the DLL's own selection changes),
 *   CEC_CURSOR_H1=0 (disables H-1; on by default since Stage 5.1 on the supported exe: runtime patch of one call,
 *   cec_h1.c, code-verified before installation and restored at window destruction),
 *   CEC_HAND_CONTEXT=0 (Stage 5.6: no contextual Hand over bodies; 5.7: nor over deployed decoys).
 *   CEC_PICKUP_CONTEXT=0 (Stage 6.2: no contextual Hand over placed traps, bombs, the Zodiac, barrels, ammunition).
 *   CEC_UNVERIFIED_COMMANDOS=1 (Stage 5.7: also the weapon lists of commandos not verified at runtime: Sniper, Sapper, Spy).
 *
 * Stage 4.5: (1) K1 experiment (off by default): a completed armed knife order is cleared through the panel's own
 *            handler FUN_005dff80 when the pointer is over open terrain (k1_* below; decision cec_k1_decide).
 *            (2) Read-only presented-cursor tracking: the image the game pushed to its display layer (render manager
 *            *(0x7B7304)+0x1C = record + 0x70, G.11.1); each click is rated against the cursor that was on the
 *            display when the click was made, not against elapsed time.
 *
 * Stage 4.6: (1) K1 on by default (CEC_IDLE_DISARM=0 = K0). (2) Pointer re-evaluation after the DLL's own selection
 *            changes (hover_refresh): the game decides the item cursor's "target" variant (e.g. the animated
 *            CUR_CUCHILLO_ACT vs the still CUR_CUCHILLO) only when it evaluates a pointer event with that item active
 *            (G.12); after a change made while the pointer rests, one WM_MOUSEMOVE at the unchanged position is
 *            delivered to the original window procedure, as if the player had moved the mouse by 0 px.
 *            (3) H-1 experiment (cec_h1.c). (4) Clicks made while a menu was displayed are not rated.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "proxy.h"
#include "cec_log.h"
#include "cec_game.h"
#include "cec_logic.h"
#include "cec_target.h"
#include "cec_experiment.h"
#include "cec_cfg.h"
#include "cec_internal.h"
#include "cec_context.h"
#include "cec_h1.h"
#include "cec_seq.h"
#include "cec_move.h"
#include "cec_art.h"
#include "cec_h2.h"
#include "cec_pan.h"
#include "sha256.h"

#define CEC_VERSION "0.9.0-beta.1"
#define CEC_TIMER 0xCEC2
#define CEC_TIMER_DEFER 0xCEC3
#define CEC_TIMER_TARGET 0xCEC4 /* CEC_TARGET_DIAG=1 only */
#define CEC_TIMER_CONTEXT 0xCEC5 /* Stage 4.3 automatic contextual selection */
#define CEC_PENDING_TIMEOUT_MS 1000 /* safety net only: normally resolved within one game frame */
#define CEC_DEFER_MAX_MS 300        /* ~6 frames: a wheel step older than this is stale and dropped */

static volatile LONG g_shutdown;
static HWND g_hwnd;
static WNDPROC g_orig;
static int g_timer_on;
static int g_wheel_enabled = 1;
static UINT g_test_msg;          /* CEC_TEST_HOOKS=1 only */
static cec_snapshot g_last;
static int g_have_last;
static cec_wheel_norm g_wn;      /* wheel messages -> detent steps */
static int g_pending;            /* item type whose key was handed to the game and is not applied yet */
static DWORD g_pending_tick;
static uint32_t g_pending_frame; /* game clock (engine+0x34, 20 Hz) when it was handed over: diagnostics only */
static uint32_t g_pending_subif; /* panel the pending key was meant for */
static int g_user_seen;          /* selection-relevant player input not yet applied by the game */
static int g_deferred;           /* net wheel steps waiting for that input to be applied */
static DWORD g_defer_tick, g_defer_input_time;
static int g_last_skip = -1;     /* last logged skip decision (log de-duplication) */
static uint32_t g_last_slots_subif; /* subif whose slots were last logged */
static int g_target_diag;        /* CEC_TARGET_DIAG=1: Stage 4.1 read-only target diagnostics */
static int g_mouse_known, g_mouse_x, g_mouse_y; /* last WM_MOUSEMOVE (client coordinates), recorded only */
static int g_exp_pick;           /* CEC_EXPERIMENT_PICK=1 (with CEC_TARGET_DIAG=1): Stage 4.2 experiment E1 */
static UINT g_test_desel_msg;    /* CEC_TEST_HOOKS=1 only: Stage 4.2 experiment E2 trigger */
static UINT g_test_select_msg;   /* CEC_TEST_HOOKS=1 only: Stage 4.2 experiment E3 trigger (wParam = item type) */
static UINT g_test_stats_msg;    /* CEC_TEST_HOOKS=1 only: Stage 4.3 context statistics to the log now */
static UINT g_test_mem_msg;      /* CEC_TEST_HOOKS=1 only: Stage 4.4 - remember a choice for a non-existent element
                                    (wParam = address), to test that the lifetime sweep forgets it */
static int g_selchange_queued;   /* CEC_TARGET_DIAG=1: a selection-changing input entered the game's queue and the
                                    queue has not been seen empty since (read-only click diagnostic, Stage 4.2) */
static int g_internal = 1;       /* Stage 4.3.1: wheel uses the verified OnCommand/Deselect (CEC_INTERNAL=0: hot keys) */
static int g_context = 1;        /* Stage 4.3.3: automatic contextual selection (CEC_CONTEXT=0: off; needs g_internal) */
static int g_ctx_motion = 1;     /* Stage 4.4: automatic decisions also while only pointer moves wait in the game's
                                    input queue (CEC_CTX_MOTION=0: the 4.3 rule, which waited until the pointer rested) */
static int g_qnonmove;           /* input other than pointer moves handed to the game since its input queue was last
                                    seen empty (keys, buttons, wheel) */
static int g_timing_diag;        /* CEC_TIMING_DIAG=1: cursor-transition timing diagnostics (Stage 4.4, read-only) */
static int g_applied_known, g_applied_x, g_applied_y; /* pointer position the game has applied: the DLL's position
                                    when the game's input queue was last seen empty. The game resolves the next
                                    frame's cursor for this position, so contextual decisions use it (4.4) */
static int g_tm_qe = 1;          /* timing diag: game input queue state at the previous message */
static uint32_t g_tm_cur;        /* timing diag: cursor record last seen */
static int g_tm_cls = -1;
static uint32_t g_tm_elem;
/* Unix time (s.ms; Wine: the Linux realtime clock), to align log lines with external captures of the display */
static const char *wall_str(char *buf, unsigned n)
{
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    unsigned long long t = ((((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime) - 116444736000000000ULL) / 10000ULL;
    _snprintf(buf, n, "%lu.%03u", (unsigned long)(t / 1000ULL), (unsigned)(t % 1000ULL));
    buf[n - 1] = 0;
    return buf;
}
#define WALL() wall_str((char[24]){0}, 24)

static int g_grace_ms;           /* Stage 4.4 experiment CEC_GRACE_MS (default 0 = off): after the pointer leaves a
                                    living enemy, an automatic change away from that enemy's selection waits this long
                                    (returning in time changes nothing) */
static DWORD g_leave_tick;       /* when the hovered target last changed from a living enemy to something else */
static int g_prev_cls = -1;
/* Stage 5.5: the contextual shovel (default on; CEC_SHOVEL_CONTEXT=0 disables only the shovel) */
static int g_sctx_req = 1;       /* CEC_SHOVEL_CONTEXT */
static int g_dec_on, g_shv_on;   /* the decoy / the shovel can be offered (cursor installed, code verified) */
static volatile LONG g_art_shovel_ok;
static cec_art_cursor g_shovel_art;
static uint16_t g_cursor_lut2[256];
static unsigned long g_shv_offered, g_shv_left, g_buried_wheel, g_buried_auto;
static int g_buried_logged = -1; /* last logged shovel-order phase (-1 none) */
/* Stage 6.1: the Sapper's ground-deployed equipment (trap, time bomb, remote bomb; CEC_DEPLOY_CONTEXT=0: off). Same
 * terrain cycle, pending action, sequencer and H-2 as the decoy; the game's own action drops the item at his feet */
static int g_depctx_req = 1;     /* CEC_DEPLOY_CONTEXT */
#define N_DEP 4
static const int k_dep_items[N_DEP] = {CEC_ITEM_TRAP, CEC_ITEM_TIMEBOMB, CEC_ITEM_REMOTEBOMB, CEC_ITEM_ZODIAC};
_Static_assert(2 + N_DEP <= CEC_H2_MAX_ITEMS, "H-2 holds the decoy, the shovel and every deployed item");
static int g_zodctx_req = 1;     /* Stage 6.4: CEC_ZODIAC_CONTEXT=0: the Marine's contextual Zodiac off (T stays) */
static int g_dep_on[N_DEP];      /* offered: code verified and cursor installed */
static volatile LONG g_art_dep_ok[N_DEP];
static cec_art_cursor g_dep_art[N_DEP];
static uint16_t g_cursor_lut_dep[N_DEP][256];
static unsigned long g_dep_offered, g_dep_left;
static int g_dep_seen;           /* the deploy result: the put-down phases were seen */
static int dep_index(int item)
{
    for (int i = 0; i < N_DEP; i++)
        if (k_dep_items[i] == item) return i;
    return -1;
}
/* Stage 5.6: contextual Hand on bodies (CEC_HAND_CONTEXT=0: off) and the carrying guard (always on, D114) */
static int g_hand_on = 1;
static int g_hand_obj = 1;
static int g_aid_on = 1;      /* Stage 6.2 (D134): first aid by the wheel over a wounded friendly commando (CEC_AID_CONTEXT=0: off) */
static int g_aid_self = 1;    /* D138: also over himself when wounded (the game's target test 0x4216C0 has no self exclusion;
                                 CEC_AID_SELF=0: the wheel does nothing over himself) */
static unsigned long g_aid_offered, g_aid_single;
static int g_gren_on = 1;     /* Stage 6.2 (D135): the grenade on the Sapper's ground cycle (CEC_GRENADE_GROUND=0: off) */
static unsigned long g_gren_offered; /* Stage 6.2 (D133): the Hand on traps, bombs, the Zodiac, barrels, ammunition (CEC_PICKUP_CONTEXT=0: off) */
static uint32_t g_carry_body;    /* body seen carried by the panel's commando (0 = not carrying) */
static uint32_t g_carry_unit;
static int g_carry_phase = -1;   /* last logged carry-order phase */
static uint32_t g_hand_logkey;   /* last body whose Hand eligibility was logged */
static int g_hand_logwhy = -1;
static unsigned long g_hand_auto, g_carry_pickups, g_carry_ends, g_carry_suppressed;
static unsigned long g_carry_wheel, g_carry_wheel_now; /* wheel steps ignored while carrying: total / this carry (D116) */
static float dist_f(float ax, float ay, float bx, float by);
static unsigned long g_grace_holds, g_mem_restores;
static DWORD g_mem_sweep_tick;   /* last lifetime sweep of the target-specific wheel memory */
static uint32_t g_mem_unit, g_mem_selid; /* commando the memory belongs to */
static cec_ctx g_ctx;            /* ownership of the current selection (cec_context.h) */
/* Stage 6.4 Combat Modifier (D144): hold a configurable key (CEC_COMBAT_KEY, provisionally Left Alt) for the
 * commando's combat weapons; CEC_COMBAT=0 off */
static int g_cm_on = 1;
static char g_cm_keyname_buf[24], g_pan_keyname_buf[24];
static int g_cm_vk = VK_SPACE;   /* default Space (D150: the world view never uses it, G.22) */
static const char *g_cm_keyname = "Space";
static struct {
    int active;        /* Combat Mode on: the key is held (game window in front, single-player gameplay) */
    int need_up;       /* after focus loss or leaving gameplay: a fresh press is needed */
    int prepared;      /* the press has been handled (a weapon prepared, or nothing to prepare) */
    int mine;          /* the item the modifier selected (0 = none): handed back to the context on release */
    uint32_t subif;    /* the panel Combat Mode belongs to */
    char blocked[160]; /* last logged restriction */
    int group;         /* Group Combat Mode (several commandos selected: the group panel) */
    int nmem;
    uint32_t mem[8];   /* the selected members when Combat Mode started */
    int mem_item[8];   /* the firearm it selected for each member (0 = none) */
    int group_set;     /* it switched the game's group pistol mode on */
    int cleanup;       /* Stage 6.5: the group release could not call the game (menu, pause, background): finished when
                          the same group panel is in front in gameplay again; dropped after a load */
    uint32_t cleanup_step;
} g_cm;
static int g_grp_on = 1;         /* Group Combat Mode (D151); CEC_GROUP_COMBAT=0 off */
static unsigned long g_cm_presses, g_cm_prepared, g_cm_wheel, g_cm_restricted;
/* Stage 7 camera panning (G.23): hold CEC_PAN_KEY (default Z, D170) with the pointer over the world view; relative
 * mouse motion moves the camera through the game's own setter (cec_internal.c). CEC_PAN=0 off. */
static int g_pan_on = 1;
static int g_pan_vk = 'Z'; /* D170: Z (Ctrl stays the game's own Ctrl+click) */
static const char *g_pan_keyname = "Z";
static cec_pan_cfg g_pan_cfg = {1.0f, 0, 0};
static int g_pan_raw_req = 1;    /* CEC_PAN_INPUT=pointer: no raw input and no held pointer (pointer re-centring only) */
static int g_pan_raw_ok;         /* relative raw mouse input has been seen in this session (one-time probe) */
static int g_pan_raw_reg;        /* raw mouse input registered for the game window */
static struct {
    int active;        /* panning: the key is held, the press was over the world view */
    int pending;       /* the key is down and the press decision waits for the game to apply the pointer */
    int native;        /* this hold stays the game's own key (portraits, interface, button held, ...) */
    int need_up;       /* ended by focus loss or leaving gameplay: a fresh press is needed */
    int waiting;       /* the pointer was not over the world view as the game applied it: waiting (logged once) */
    DWORD press_tick;
    POINT anchor;      /* the held pointer (screen coordinates) */
    int clipped, old_full;
    RECT old_clip;
    int raw_seen;      /* relative raw input arrived during this hold (else the pointer delta is used) */
    long rdx, rdy;     /* raw motion not yet applied */
    int moved;         /* the camera moved during this hold */
    float x0, y0;      /* camera at the press */
    uint32_t step;     /* logic step last seen while panning (a load sets it back) */
    unsigned long sup0, cur0, rd0, rde0; /* held-back presses and move-camera cursor draws at the press */
    unsigned long steps, recentred, refused, raw_msgs;
    char refusal[96];
} g_pan;
static unsigned long g_pan_holds, g_pan_natives, g_pan_wheel;
/* Stage 7 refinements (approved 2026-12-22): clicks held back while panning; the move-camera cursor (H-2) */
static int g_pan_clicks_req = 1;   /* CEC_PAN_CLICKS=1 passes clicks while panning (the first test build's behaviour) */
static unsigned g_pan_btn_held;    /* 1 left, 2 right: the press was held back, so its release is held back too */
static unsigned long g_pan_sup_down, g_pan_sup_up;
static int g_pan_cur_req = 1;      /* CEC_PAN_CURSOR=0: the game's own cursor stays while panning */
static int g_pan_cur_state;        /* 0 not checked, 1 usable, -1 not usable (logged once) */
static int g_k1 = 1;             /* K1 idle knife disarm: default since Stage 4.6 (D74); CEC_IDLE_DISARM=0 = K0 */
static int g_hover_refresh = 1;  /* Stage 4.6 (D75): pointer re-evaluation after the DLL's own changes; =0 off */
static unsigned long g_hr_sent, g_hr_skipped_pending, g_hr_skipped_outside;
static int g_h1_req = 1;         /* H-1 cursor presentation (default on since Stage 5.1; CEC_CURSOR_H1=0 disables) */
static int g_seen_nongameplay;   /* the DLL's last observation before this message: menu/pause/loading (D76) */
static unsigned long g_clicks_menu;
static int g_rclick_seen;        /* a right button went down and the context has not yet seen the panel change it
                                    caused (the game applies it a pass or more later; expires after 600 ms) */
static DWORD g_rclick_tick;
static int g_mark_x, g_mark_y;  /* pointer at the last right-click or wheel choice (client coordinates) */

static const char *item_name(int t)
{
    switch (t) {
    case 0: return "-";
    case CEC_ITEM_PISTOLA: return "PISTOLA";
    case CEC_ITEM_CUCHILLO: return "CUCHILLO";
    case CEC_ITEM_HAND: return "HAND"; /* analyst label for item 0xF (the game's Hand, H) */
    }
    static char buf[16];
    _snprintf(buf, sizeof buf, "0x%x", t);
    return buf;
}

/* ---------------------------------------------------------------- configuration (Stage 8.1, D163)
 * A setting CEC_<NAME> comes from the environment first, then from cec.ini beside the DLL ([Settings] for player
 * settings, [Diagnostics] for diagnostics; test hooks and experiments only from the environment), else the built-in
 * default. Read on the worker thread at startup. Values are cleaned (whitespace, inline ; or # comments). */
static char g_ini_path[MAX_PATH];
static int g_ini_found;
static char g_cfg_logged[64][24];
static int g_cfg_nlogged;

static void cfg_init(void)
{
    DWORD n = GetModuleFileNameA(cec_self, g_ini_path, MAX_PATH);
    char *slash = n && n < MAX_PATH ? strrchr(g_ini_path, '\\') : NULL;
    if (!slash || (size_t)(slash - g_ini_path) > MAX_PATH - 16) { g_ini_path[0] = 0; return; }
    lstrcpyA(slash + 1, "cec.ini");
    DWORD a = GetFileAttributesA(g_ini_path);
    g_ini_found = a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int cfg_once(const char *name)
{
    for (int i = 0; i < g_cfg_nlogged; i++)
        if (!strcmp(g_cfg_logged[i], name)) return 0;
    if (g_cfg_nlogged < 64) lstrcpynA(g_cfg_logged[g_cfg_nlogged++], name, 24);
    return 1;
}

/* CEC_<NAME> from one source only (1 environment, 2 cec.ini), unlogged; 0 if not set there */
static int cfg_raw(const char *name, int from, char *b, unsigned n)
{
    if (n) b[0] = 0;
    if (from == 1) {
        DWORD k = GetEnvironmentVariableA(name, b, n);
        if (!(k > 0 && k < n)) { if (n) b[0] = 0; return 0; }
    } else {
        int sec = cec_cfg_section(name + 4);
        if (!sec || !g_ini_found) return 0;
        GetPrivateProfileStringA(cec_cfg_section_name(sec), name + 4, "", b, n, g_ini_path);
    }
    cec_cfg_clean(b);
    return b[0] != 0;
}

/* the value of CEC_<NAME> (name given with the prefix); 0 if not set anywhere */
static int cfg_get(const char *name, char *b, unsigned n, const char **src)
{
    const char *where = cfg_raw(name, 1, b, n) ? "environment" : cfg_raw(name, 2, b, n) ? "cec.ini" : NULL;
    if (!where) return 0;
    if (src) *src = where;
    if (cfg_once(name)) cec_log("setting %s = %s (from %s)", name + 4, b, where);
    return 1;
}

/* Stage 8.3 (D172): a setting with an old alias. The environment beats cec.ini whichever name is used; within one
 * source the new name wins (cec_cfg_alias_pick). *used = the name that was taken. */
static int cfg_get_alias(const char *name, const char *alias, char *b, unsigned n, const char **src, const char **used)
{
    char v[4][64];
    int set[4] = {cfg_raw(name, 1, v[0], sizeof v[0]), cfg_raw(alias, 1, v[1], sizeof v[1]),
                  cfg_raw(name, 2, v[2], sizeof v[2]), cfg_raw(alias, 2, v[3], sizeof v[3])};
    int k = cec_cfg_alias_pick(set[0], set[1], set[2], set[3]);
    if (!k) { if (n) b[0] = 0; return 0; }
    lstrcpynA(b, v[k - 1], (int)n);
    *src = k <= 2 ? "environment" : "cec.ini";
    *used = (k == 1 || k == 3) ? name : alias;
    if (cfg_once(*used)) cec_log("setting %s = %s (from %s)", *used + 4, b, *src);
    for (int i = 0; i < 4; i++)
        if (set[i] && i != k - 1) {
            const char *nm = (i == 0 || i == 2) ? name : alias;
            char key[32];
            _snprintf(key, sizeof key, "~%s%d", nm + 4, i);
            key[sizeof key - 1] = 0;
            if (cfg_once(key))
                cec_log("setting %s = %s (from %s) not used: %s = %s (from %s) takes precedence", nm + 4, v[i],
                        i <= 1 ? "environment" : "cec.ini", *used + 4, b, *src);
        }
    return 1;
}

static void cfg_bad(const char *name, const char *val, const char *src, const char *hint)
{
    char key[32];
    _snprintf(key, sizeof key, "!%s", name);
    key[sizeof key - 1] = 0;
    if (cfg_once(key)) cec_log("setting %s = %s (from %s) NOT understood: %s; the default is kept", name + 4, val, src, hint);
}

/* 1 if the setting is given and equals val; val "0"/"1" compare as booleans (1/0, on/off, true/false, yes/no) */
static int env_is(const char *name, const char *val)
{
    char b[64];
    const char *src = "";
    if (!cfg_get(name, b, sizeof b, &src)) return 0;
    if (!strcmp(val, "0") || !strcmp(val, "1")) {
        int v;
        if (!cec_cfg_bool(b, &v)) { cfg_bad(name, b, src, "use 1 or 0 (on/off, true/false, yes/no)"); return 0; }
        return v == (val[0] == '1');
    }
    return lstrcmpiA(b, val) == 0;
}

/* cec.ini lines the mod does not know (typos) are reported once */
static void cfg_check_ini(void)
{
    if (!g_ini_found) {
        cec_log("configuration: no cec.ini beside the DLL (%s): built-in defaults and environment variables",
                g_ini_path[0] ? g_ini_path : "path unknown");
        return;
    }
    cec_log("configuration: cec.ini read from %s (environment variables take precedence over it)", g_ini_path);
    char names[2048];
    DWORD n = GetPrivateProfileSectionNamesA(names, sizeof names, g_ini_path);
    for (char *p = names; n && *p; p += strlen(p) + 1)
        if (lstrcmpiA(p, "Settings") && lstrcmpiA(p, "Diagnostics"))
            cec_log("cec.ini: section [%s] is not used (only [Settings] and [Diagnostics])", p);
    for (int sec = 1; sec <= 2; sec++) {
        char keys[4096];
        DWORD k = GetPrivateProfileStringA(cec_cfg_section_name(sec), NULL, "", keys, sizeof keys, g_ini_path);
        for (char *p = keys; k && *p; p += strlen(p) + 1) {
            char nm[64];
            lstrcpynA(nm, p, sizeof nm);
            cec_cfg_clean(nm);
            if (cec_cfg_section(nm) != sec)
                cec_log("cec.ini: [%s] %s is not a known setting%s and is ignored", cec_cfg_section_name(sec), nm,
                        cec_cfg_section(nm) ? " for this section" : "");
        }
    }
}

/* ---------------------------------------------------------------- monitor (game thread) */

static void log_snapshot(const char *why, const cec_snapshot *s)
{
    if (s->phase != CEC_PH_ALLY) {
        cec_log("%s phase=%s mode=0x%x engine=%08x ctl=%08x subif=%08x %s", why, cec_phase_name(s->phase),
                (unsigned)s->mode, (unsigned)s->engine, (unsigned)s->ctl, (unsigned)s->subif, s->subif_class);
        return;
    }
    cec_log("%s phase=%s mode=0x%x%s token=%s state=%d sel=%s armed=%s action=%s uflags=0x%x ctl=%08x subif=%08x unit=%08x",
            why, cec_phase_name(s->phase), (unsigned)s->mode, s->gameplay ? "" : "(no-gameplay)", s->token, s->state, item_name(s->sel_type), item_name(s->armed_type),
            s->action_class[0] ? s->action_class : "-", (unsigned)s->uflags, (unsigned)s->ctl,
            (unsigned)s->subif, (unsigned)s->unit);
}

static int snapshot_differs(const cec_snapshot *a, const cec_snapshot *b)
{
    return a->phase != b->phase || a->mode != b->mode || a->flag110 != b->flag110 || a->ctl != b->ctl || a->subif != b->subif || a->state != b->state ||
           a->sel_type != b->sel_type || a->armed_type != b->armed_type || a->uflags != b->uflags ||
           a->action != b->action || strcmp(a->token, b->token) != 0;
}

static int g_debug; /* CEC_DEBUG=1: per-message wheel diagnostics (off in normal play) */
#define DBG(...) do { if (g_debug) cec_log(__VA_ARGS__); } while (0)

/* Our hot key in flight: resolved as soon as the game has applied its input queue (one pass at most;
 * `queue_empty` must be read at the start of a message, before the game's window procedure sees it).
 * Confirmed if the item shows up as selected/armed, otherwise "rejected": either way the next wheel step
 * starts from the game's real state, so a refused selection can never block later wheel input. */
static void resolve_pending(const cec_snapshot *s, uint32_t frame, int queue_empty)
{
    if (!g_pending) return;
    DWORD age = GetTickCount() - g_pending_tick;
    int r = cec_pending_check(g_pending, queue_empty,
                              s->phase == CEC_PH_ALLY && s->subif == g_pending_subif, s->sel_type, s->armed_type, age,
                              CEC_PENDING_TIMEOUT_MS);
    switch (r) {
    case CEC_PENDING_IN_FLIGHT:
        return;
    case CEC_PENDING_CONFIRMED:
        DBG("wheel: %s applied by the game (game clock %+d, noticed %lu ms after sending)", item_name(g_pending),
            (int)(frame - g_pending_frame), (unsigned long)age);
        break;
    case CEC_PENDING_REJECTED:
        cec_log("wheel: %s was not selected by the game (state=%d sel=%s armed=%s); continuing from the game state",
                item_name(g_pending), s->state, item_name(s->sel_type), item_name(s->armed_type));
        break;
    case CEC_PENDING_PANEL_CHANGED:
        cec_log("wheel: pending %s dropped (panel changed)", item_name(g_pending));
        break;
    default:
        cec_log("wheel: WARNING %s not applied within %d ms (game loop not advancing); dropped", item_name(g_pending),
                CEC_PENDING_TIMEOUT_MS);
        break;
    }
    g_pending = 0;
}

static void monitor_tick(void)
{
    cec_snapshot s;
    cec_snapshot_take(&s);
    if (!g_have_last || snapshot_differs(&s, &g_last)) {
        log_snapshot("state", &s);
        if (s.phase == CEC_PH_ALLY && s.subif != g_last_slots_subif) {
            char line[512];
            int n = 0;
            for (int i = 0; i < s.slot_count && n < (int)sizeof line - 24; i++)
                n += _snprintf(line + n, sizeof line - n, " %s/%d", item_name(s.slots[i].type), s.slots[i].disponible);
            line[sizeof line - 1] = 0;
            cec_log("slots[%d] (type/DISPONIBLE):%s", s.slot_count, n ? line : " none");
            g_last_slots_subif = s.subif;
        }
        g_last = s;
        g_have_last = 1;
    }
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    resolve_pending(&s, frame, qe);
}

/* ---------------------------------------------------------------- wheel cycling (game thread) */

/* Delivers the original hot key to the game's own window procedure right now, while the wheel
 * message is being handled (game thread). The game translates it into its internal input queue
 * (FUN_0063e8f0), exactly like a key the player pressed at this moment. Unlike PostMessage this keeps
 * the order of input: a posted key would be queued behind input that is already waiting in the
 * message queue (e.g. a key the player pressed after the wheel notch), and would override it. */
static void send_hotkey(HWND h, char key)
{
    UINT vk = (UINT)(unsigned char)key;
    LPARAM scan = (LPARAM)MapVirtualKeyA(vk, 0) << 16;
    WNDPROC orig = g_orig;
    CallWindowProcA(orig, h, WM_KEYDOWN, vk, 1 | scan);
    CallWindowProcA(orig, h, WM_KEYUP, vk, 1 | scan | (1u << 30) | (1u << 31));
    g_selchange_queued = 1;
}

/* Stage 4.6 (D75): the game evaluates what is under the pointer for the ACTIVE item only when it applies a pointer
 * event (MSG_MOUSEMOVEVIRTUAL -> panel slot 17 0x5E0F10 -> item action +0x3C; G.12). The result decides the cursor
 * variant (knife: CUR_CUCHILLO_ACT animated with a target, CUR_CUCHILLO still without; pistol: CUR_PISTOLA vs
 * CUR_NPISTOLA; Move: arrow vs climb/use) and is kept, stale, until the next pointer event. After a selection change
 * the DLL made while the game had no pointer move left to apply (the pointer rests), the change would otherwise show
 * the previous item's verdict until the player moves the mouse (measured: about 2 s). One WM_MOUSEMOVE at the position
 * the game last received is handed to the original window procedure (the Stage 3 key-delivery path), i.e. a 0 px
 * move: the game re-evaluates with the new item. Pointer moves only; never a click, key or button. */
static struct { int pending, x, y, norec; uint32_t rec0; DWORD tick; const char *why; } g_hr;
static unsigned long g_hr_moved, g_hr_expired;

/* called right after the DLL changed the selection (qe: the game's input queue was empty, i.e. no pointer move left
 * to apply). The re-evaluation must wait until the game has resolved the new selection's cursor record: the pointer
 * event re-picks with the cursor mask of that record (F.10), and a re-pick with the previous item's mask finds no
 * target for the new item (runtime, F.16). */
static void hover_refresh_request(int qe, const char *why)
{
    if (!g_hover_refresh) return;
    if (!qe) { g_hr_skipped_pending++; g_hr.pending = 0; return; } /* queued moves re-evaluate by themselves */
    g_hr.pending = 1;
    g_hr.x = g_mouse_x;
    g_hr.y = g_mouse_y;
    g_hr.tick = GetTickCount();
    g_hr.why = why;
    g_hr.rec0 = 0;
    g_hr.norec = 0;
    cec_read(CEC_VA_CURSOR_REC_PTR, &g_hr.rec0, 4);
}

/* Stage 6.4 group: the group's cursor pair is recomputed only by its own hover (0x5E2F90), so the re-evaluation is
 * delivered without waiting for a record change, once the game's input queue is empty (e.g. after the key-up event) */
static void hover_refresh_group(const char *why)
{
    if (!g_hover_refresh) return;
    g_hr.pending = 1;
    g_hr.norec = 1;
    g_hr.x = g_mouse_x;
    g_hr.y = g_mouse_y;
    g_hr.tick = GetTickCount();
    g_hr.why = why;
    g_hr.rec0 = 0;
}

/* end of a message pass (context timer): deliver the pending re-evaluation once the cursor record has changed */
static void hover_refresh_tick(HWND h)
{
    if (!g_hr.pending) return;
    if (GetTickCount() - g_hr.tick > 300) { g_hr.pending = 0; g_hr_expired++; return; }
    uint32_t rec = 0;
    cec_read(CEC_VA_CURSOR_REC_PTR, &rec, 4);
    if (rec == g_hr.rec0 && !g_hr.norec) return; /* the game has not resolved the new selection's cursor yet */
    g_hr.pending = 0;
    uint32_t f;
    int q;
    cec_sync_read(&f, &q);
    if (g_hr.norec && (!q || g_qnonmove) && g_mouse_x == g_hr.x && g_mouse_y == g_hr.y) {
        g_hr.pending = 1; /* group: wait (until the timeout) for the queued key event to be applied */
        return;
    }
    if (!g_mouse_known || g_mouse_x != g_hr.x || g_mouse_y != g_hr.y || !q || g_qnonmove) {
        g_hr_moved++; /* the player's own newer input re-evaluates by itself */
        return;
    }
    int gx = 0, gy = 0;
    if (!cec_read(0x007B7328u + 0x124, &gx, 4) || !cec_read(0x007B7328u + 0x128, &gy, 4) ||
        !cec_over_world(1, g_mouse_x, g_mouse_y, gx, gy)) {
        g_hr_skipped_outside++;
        return;
    }
    WPARAM mk = (GetKeyState(VK_SHIFT) < 0 ? MK_SHIFT : 0) | (GetKeyState(VK_CONTROL) < 0 ? MK_CONTROL : 0);
    CallWindowProcA(g_orig, h, WM_MOUSEMOVE, mk, MAKELPARAM(g_mouse_x, g_mouse_y));
    g_hr_sent++;
    if (g_debug || g_timing_diag)
        cec_log("pointer re-evaluation at %d,%d after %s (%lu ms later, once the new cursor record was resolved)",
                g_mouse_x, g_mouse_y, g_hr.why, (unsigned long)(GetTickCount() - g_hr.tick));
}

/* 1 if the game has applied all selection-relevant player input handed to it so far (no fixed delay:
 * the game empties its input queue right after the message pass in which the input arrived). Called
 * at the start of messages only, so an empty queue means that input has been applied (F.8). */
static int state_ready(int queue_empty)
{
    if (g_user_seen && queue_empty) g_user_seen = 0;
    return !g_user_seen;
}

/* Player input that can change the selection. Called before the game sees it. */
static void note_user_input(const char *what, unsigned code)
{
    if (g_pending) {
        DBG("wheel: pending %s superseded by player input (%s 0x%x)", item_name(g_pending), what, code);
        g_pending = 0;
    }
    if (g_deferred) {
        /* still waiting for earlier player input in this same game frame (otherwise it would have been
         * flushed before this message): applying it after this newer input would reverse the order */
        cec_log("wheel: %d step(s) dropped: newer player input (%s 0x%x) in the same game frame", g_deferred, what, code);
        g_deferred = 0;
    }
    g_user_seen = 1;
}

static int is_selection_key(UINT vk, LPARAM l)
{
    if (l & (1 << 30)) return 0; /* auto-repeat of a held key */
    switch (vk) {
    case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_LSHIFT: case VK_RSHIFT: case VK_LCONTROL:
    case VK_RCONTROL: case VK_LMENU: case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_CAPITAL:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT: case VK_HOME:
    case VK_END:
        return 0; /* modifiers and map scrolling never change the selection */
    }
    return 1;
}

static void list_str(const cec_plan *p, char *out, size_t n)
{
    size_t k = 0;
    out[0] = 0;
    for (int i = 0; p->list && i < p->list->count && k + 24 < n; i++)
        k += (size_t)_snprintf(out + k, n - k, "%s%s:%d", i ? " " : "", p->list->actions[i].name, p->eligible[i]);
}

/* context observation with the right-click flag kept until the panel change it caused has been seen */
static void ctx_observe(const cec_view *v, uint32_t subif)
{
    if (g_rclick_seen && GetTickCount() - g_rclick_tick > 600) g_rclick_seen = 0;
    int before = cec_ctx_memory_count(&g_ctx);
    if (cec_ctx_observe(&g_ctx, v, subif, g_rclick_seen)) g_rclick_seen = 0;
    if (before && cec_ctx_memory_count(&g_ctx) < before)
        cec_log("context: target memory: %s (%d entries left)", g_ctx.lock == CEC_LOCK_TARGET ?
                "the player's right-click cleared the choice for this soldier" : "cleared (new panel: load, restart or "
                "other commando)", cec_ctx_memory_count(&g_ctx));
}

static int terrain_wheel(HWND h, const cec_snapshot *s, int steps, DWORD input_time, const char *how);
static int hand_target(const cec_snapshot *s, const cec_target *t, int cls);
static void decoy_hover(const cec_snapshot *s, const cec_target *t, int gameplay);

/* Applies `steps` detent steps to the current game state. Game thread only. */
/* Stage 6.2: an item the game would let the commando use now: in his knapsack, available (+0x2C) and its knapsack
 * button enabled (+0x3C, D119) */
static int item_usable_now(const cec_snapshot *s, int item)
{
    cec_view v;
    cec_int_view(s, &v);
    for (int i = 0; i < v.slot_count && i < CEC_MAX_VIEW_SLOTS; i++)
        if (v.slots[i].type == item) return v.slots[i].disponible != 0 && cec_int_item_enabled(item) == 1;
    return 0;
}

/* Stage 6.2: one wheel selection change through the guarded original functions (OnCommand / Deselect, 4.3), with the
 * same ownership bookkeeping as the ordinary wheel. item 0 = Deselect. Returns 1 if the game applied it. */
static int wheel_set(HWND h, const cec_snapshot *s, int item, int steps, DWORD input_time, const char *how,
                     const char *what)
{
    char why[112] = "";
    unsigned long lag = (unsigned long)(GetTickCount() - input_time);
    if (!cec_int_guard(s, h, 0, why, sizeof why)) {
        cec_log("wheel %+d%s: %s not applied: %s", steps, how, what, why);
        return 0;
    }
    int called = item ? cec_int_select(s, item, why, sizeof why) : cec_int_deselect(s, why, sizeof why);
    cec_snapshot b;
    cec_snapshot_take(&b);
    int ok = called && (item ? b.sel_type == item : b.sel_type == 0);
    cec_log("wheel %+d%s: %s (%s, %lu ms after the wheel input; state=%d->%d sel=%s->%s armed=%s order=%s)%s%s", steps,
            how, what, item ? "OnCommand" : "Deselect", lag, s->state, b.state, item_name(s->sel_type),
            item_name(b.sel_type), item_name(b.armed_type), b.action ? b.action_class : "none",
            ok ? "" : called ? " - NOT applied by the game: " : " - not called: ", ok ? "" : (called ? "state unchanged" : why));
    if (ok) { /* D75: the item cursor's target variant (e.g. CUR_BOTIQUIN vs CUR_NBOTIQUIN) needs a pointer evaluation */
        uint32_t f;
        int q;
        cec_sync_read(&f, &q);
        hover_refresh_request(q, "a wheel step");
    }
    if (g_context) {
        cec_view va;
        cec_int_view(&b, &va);
        cec_ctx_after_call(&g_ctx, &va, ok, 1);
        g_mark_x = g_mouse_x;
        g_mark_y = g_mouse_y;
    }
    g_last_skip = -1;
    return ok;
}

/* Stage 6.2 (D134): over a friendly commando the only contextual action is first aid, and only by the wheel: hovering
 * never selects it (the ordinary click still selects him). A step selects first aid when the patient is wounded and
 * the commando can use his kit, the next step takes it away again. No first aid here: the wheel does nothing (one
 * action, selecting him: no weapon cycling over a friend, D117). */
static int friend_wheel(HWND h, const cec_snapshot *s, int steps, DWORD input_time, const char *how)
{
    if (!g_aid_on || s->phase != CEC_PH_ALLY || !s->gameplay || !cec_mode_allows_internal(s->mode, s->net_session, s->flag110))
        return 0;
    cec_target t;
    cec_target_read(&t, 1, g_applied_known, g_applied_x, g_applied_y);
    int self = t.cls_live == CEC_TGT_SELECTED_COMMANDO;
    if ((t.cls_live != CEC_TGT_FRIENDLY_COMMANDO && !self) || !t.live.addr) return 0;
    const char *no = self && !g_aid_self ? "self-treatment is not used (CEC_AID_SELF=0)"
                     : !item_usable_now(s, CEC_ITEM_FIRSTAID) ? "the commando has no usable first aid kit"
                     : !cec_aid_target_ok(t.live.kind, t.live.flags, t.live.compart, t.live.hp, t.live.hp_max)
                         ? (t.live.hp >= t.live.hp_max ? "he is not wounded" : "not a valid patient (inside, or not alive)")
                         : NULL;
    int op = cec_friend_wheel(no == NULL, s->sel_type);
    char eb[112];
    cec_elem_str(&t.live, eb, sizeof eb);
    if (op < 0) {
        g_aid_single++;
        cec_log("wheel %+d%s: ignored - over %s %s (health %d/%d) %s (%s); selection kept: state=%d sel=%s armed=%s",
                steps, how, self ? "the selected commando himself" : "a friendly commando", eb, (int)t.live.hp,
                (int)t.live.hp_max, self ? "no wheel action" : "the only action is selecting him", no, s->state,
                item_name(s->sel_type), item_name(s->armed_type));
        return 1;
    }
    char what[200];
    _snprintf(what, sizeof what, op ? (self ? "first aid for himself %s (health %d/%d; the click is the original treatment)"
                                            : "first aid for %s (health %d/%d; the click is the original treatment: he walks "
                                              "to the patient)")
                                    : "first aid -> back (patient %s, health %d/%d)",
              eb, (int)t.live.hp, (int)t.live.hp_max);
    what[sizeof what - 1] = 0;
    if (wheel_set(h, s, op ? CEC_ITEM_FIRSTAID : 0, steps, input_time, how, what) && op) g_aid_offered++;
    return 1;
}

static int hand_object_why(const cec_snapshot *s, const cec_target *t, const char **what, int *native_use);

/* Stage 6.3 (D140): over a placed object where the game's own hover offers "use" (e.g. boarding a deployed Zodiac) and
 * the Hand would also pick it up (fold), the original stays the default; the wheel selects the Hand, the next step
 * takes it away again. Other objects: unchanged (the Hand is automatic there, D133). */
static int object_wheel(HWND h, const cec_snapshot *s, int steps, DWORD input_time, const char *how)
{
    if (!g_hand_on || !g_hand_obj || s->phase != CEC_PH_ALLY || !s->gameplay ||
        !cec_mode_allows_internal(s->mode, s->net_session, s->flag110))
        return 0;
    cec_target t;
    cec_target_read(&t, 1, g_applied_known, g_applied_x, g_applied_y);
    int cls = t.cls_live;
    if (!t.live.addr || (cls != CEC_TGT_OBJECT && cls != CEC_TGT_UNKNOWN && cls != CEC_TGT_BUILDING)) return 0;
    const char *what = 0;
    int nuse = 0, why = hand_object_why(s, &t, &what, &nuse);
    if (!nuse) return 0;
    char eb[112], w[200];
    cec_elem_str(&t.live, eb, sizeof eb);
    if (why || !t.live.hand_bits) {
        /* the game's own "use" is the only action here (boarding, ...): no weapon cycling (D140, as D117/D138) */
        cec_log("wheel %+d%s: ignored - over %s the only action is the game's own 'use' (+0x23C & +0x304); selection "
                "kept: state=%d sel=%s armed=%s", steps, how, eb, s->state, item_name(s->sel_type), item_name(s->armed_type));
        return 1;
    }
    int on = s->sel_type != CEC_ITEM_HAND;
    _snprintf(w, sizeof w, on ? "Hand for the %s %s (the game's own 'use' is the default here; the click is the original "
                                "pickup)" : "Hand -> back to the original 'use' (%s %s)", what, eb);
    w[sizeof w - 1] = 0;
    wheel_set(h, s, on ? CEC_ITEM_HAND : 0, steps, input_time, how, w);
    return 1;
}

static int combat_wheel(HWND h, const cec_snapshot *s, int steps, DWORD input_time, const char *how);
static int combat_key_msg(UINT vk, LPARAM l);
static int pan_key_msg(UINT vk, LPARAM l);
static void group_prepare(HWND h, const cec_snapshot *s);

static void wheel_apply(HWND h, int steps, DWORD input_time, const char *how)
{
    cec_snapshot s;
    cec_snapshot_take(&s);
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    resolve_pending(&s, frame, qe);
    /* Stage 5.5: while the commando uses the shovel (digging in or dug in) the wheel does nothing. The original
     * disables his knapsack buttons except the shovel then (X, G, Q, H do nothing), and OnCommand would bypass that
     * (G.15); a wheel step must never make him come out either. Right-click (original) makes him come out. */
    if (s.phase == CEC_PH_ALLY && s.unit) {
        int dug = 0, ph = cec_move_shovel_phase(s.unit, &dug);
        if (ph >= 0) {
            g_buried_wheel++;
            cec_log("wheel %+d%s: ignored - the commando is %s (shovel order phase %d; the original disables his "
                    "knapsack except the shovel; right-click makes him come out)", steps, how,
                    dug ? "dug in" : "using the shovel", ph);
            return;
        }
    }
    /* Stage 5.6 (D116): while the commando carries a body the wheel selects nothing, for any commando and on every path
     * below (terrain cycle, OnCommand/Deselect, hot keys): any item followed by a click would make him drop the body
     * (G.16.3). His original keys and knapsack clicks stay as they are, with their original consequences; a refused
     * drop leaves the carry order, so the guard stays on until the game ends it (G.16.4). */
    if (s.phase == CEC_PH_ALLY && cec_int_carrying(s.unit)) {
        g_carry_wheel++;
        if (g_carry_wheel_now++ == 0)
            cec_log("wheel %+d%s: ignored - carrying a body (no equipment is selected by the wheel while carrying: an item "
                    "and a click would make him drop it; state=%d sel=%s armed=%s; the original keys, knapsack and "
                    "right-click drop are unchanged)", steps, how, s.state, item_name(s.sel_type), item_name(s.armed_type));
        else
            cec_log("wheel %+d%s: ignored - carrying a body (%lu steps in this carry; state=%d sel=%s)", steps, how,
                    g_carry_wheel_now, s.state, item_name(s.sel_type));
        return;
    }
    /* Stage 6.4: while the Combat Modifier is held the wheel cycles his combat weapons, whatever the pointer is over */
    if (combat_wheel(h, &s, steps, input_time, how)) return;
    /* Stage 5.3: over open ground with the commando idle in Move, the wheel cycles Move <-> Decoy (pending action) */
    if (terrain_wheel(h, &s, steps, input_time, how)) return;
    /* Stage 6.2: over a friendly commando: first aid or nothing */
    if (friend_wheel(h, &s, steps, input_time, how)) return;
    /* Stage 6.3 (D140): over an object with the game's own "use": the original stays, the wheel offers the Hand */
    if (object_wheel(h, &s, steps, input_time, how)) return;
    cec_view v;
    cec_int_view(&s, &v);
    /* Stage 5.6 (D117): over an eligible body the only contextual action is the Hand (the same rule as the automatic
     * Hand): the wheel keeps the selection instead of cycling Knife/Pistol. Stage 5.7: also over a deployed decoy the
     * Hand retrieves (its on/off stays the original I key: selecting it would switch the decoy at once, G.17) */
    const char *single_what = "";
    {
        cec_target t;
        cec_target_read(&t, 1, g_applied_known, g_applied_x, g_applied_y);
        if (hand_target(&s, &t, t.cls_live)) {
            v.single_action = CEC_ITEM_HAND;
            single_what = t.cls_live == CEC_TGT_DECOY ? "deployed decoy" : t.cls_live == CEC_TGT_ENEMY_DEAD ? "eligible body"
                                                                                                    : "object the Hand picks up";
        }
    }
    /* outside single-player gameplay (network game, mode 0x11) the Stage 3 hot keys are used: the original input
     * path, which the game itself serialises in network games; the internal functions are never called there */
    v.internal = g_internal && cec_int_available() && cec_mode_allows_internal(s.mode, s.net_session, s.flag110);
    cec_plan p = cec_plan_wheel(&v, steps, g_pending);
    char el[128];
    list_str(&p, el, sizeof el);
    const char *cur = p.current >= 0 ? p.list->actions[p.current].name : "none";
    unsigned long lag = (unsigned long)(GetTickCount() - input_time);
    if (p.decision == CEC_SEND && v.internal) {
        /* Stage 4.3.1: the original selection functions, called now (the player's earlier selection-relevant
         * input has been applied: on_wheel/try_flush defer until then, so the order of input is kept) */
        const cec_action_def *a = &p.list->actions[p.target];
        char why[112] = "";
        if (g_context) ctx_observe(&v, s.subif);
        if (!cec_int_guard(&s, h, 0, why, sizeof why)) {
            cec_log("wheel %+d%s: %s -> %s not applied: %s", steps, how, cur, a->name, why);
            g_last_skip = -1;
            return;
        }
        int called = p.op == 2 ? cec_int_deselect(&s, why, sizeof why) : cec_int_select(&s, a->type, why, sizeof why);
        cec_snapshot b;
        cec_snapshot_take(&b);
        int effective = b.sel_type ? b.sel_type : b.armed_type;
        int ok = called && effective == a->type && (p.op != 2 || (b.state == 4 && !b.sel_type));
        cec_log("wheel %+d%s: %s -> %s (%s, %lu ms after the wheel input; state=%d->%d sel=%s->%s armed=%s order=%s%s)%s%s",
                steps, how, cur, a->name, p.op == 2 ? "Deselect" : "OnCommand", lag, s.state, b.state, item_name(s.sel_type),
                item_name(b.sel_type), item_name(b.armed_type), b.action ? b.action_class : "none",
                (b.action && b.action == s.action) ? ", same order object" : "", ok ? "" : " - NOT applied by the game: ",
                ok ? "" : (called ? "state unchanged" : why));
        if (ok) hover_refresh_request(qe, "a wheel step");
        if (g_context) {
            cec_view va;
            cec_int_view(&b, &va);
            int before = cec_ctx_memory_count(&g_ctx), had = cec_ctx_remembered(&g_ctx);
            cec_ctx_after_call(&g_ctx, &va, ok, 1);
            int now_rem = cec_ctx_remembered(&g_ctx);
            if (had != now_rem || before != cec_ctx_memory_count(&g_ctx))
                cec_log("context: target memory: %s for %08x (id %#x): %d entries", now_rem ? "wheel choice remembered" :
                        "wheel back on the default, nothing remembered", (unsigned)g_ctx.key_elem, (unsigned)g_ctx.key_id,
                        cec_ctx_memory_count(&g_ctx));
            g_mark_x = g_mouse_x; /* the wheel choice holds until the player moves the pointer away from here */
            g_mark_y = g_mouse_y;
        }
        g_last_skip = -1;
        return;
    }
    if (p.decision == CEC_SEND) {
        const cec_action_def *a = &p.list->actions[p.target];
        send_hotkey(h, a->key);
        cec_log("wheel %+d%s: %s -> %s (key %c, %lu ms after the wheel input; state=%d sel=%s armed=%s pending=%s)", steps,
                how, cur, a->name, a->key, lag, s.state, item_name(s.sel_type), item_name(s.armed_type), item_name(g_pending));
        g_pending = a->type;
        g_pending_tick = GetTickCount();
        g_pending_frame = frame;
        g_pending_subif = s.subif;
        g_last_skip = -1;
        return;
    }
    if (p.decision == CEC_SKIP_SINGLE_ACTION) {
        cec_log("wheel %+d%s: ignored - the only action here is %s (single-action context: %s); selection "
                "kept: state=%d sel=%s armed=%s", steps, how, item_name(v.single_action), single_what, s.state, item_name(s.sel_type),
                item_name(s.armed_type));
        g_last_skip = -1;
        return;
    }
    /* skips are logged once per distinct reason (or always with CEC_DEBUG=1) to keep the log small */
    if (g_debug || p.decision != g_last_skip)
        cec_log("wheel %+d%s: %s, %s (state=%d sel=%s armed=%s pending=%s eligible=[%s])%s", steps, how, cur,
                cec_decision_name(p.decision), s.state, item_name(s.sel_type), item_name(s.armed_type),
                item_name(g_pending), el,
                p.decision == CEC_SKIP_ARMED_NOT_SELECTABLE
                    ? "; hot-key mode (internal functions not in use): its hot key does nothing here, right-click returns to it"
                    : "");
    g_last_skip = p.decision;
}

/* Applies deferred steps once the game has applied the earlier player input. Runs at the start of
 * every message handled by the subclass (so before any newer input) and on the defer timer. */
static void try_flush(HWND h)
{
    if (!g_deferred) return;
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    if (!state_ready(qe)) {
        if (GetTickCount() - g_defer_tick > CEC_DEFER_MAX_MS) {
            cec_log("wheel: %d step(s) dropped: game did not apply earlier input within %d ms", g_deferred,
                    CEC_DEFER_MAX_MS);
            g_deferred = 0;
            KillTimer(h, CEC_TIMER_DEFER);
        }
        return;
    }
    int steps = g_deferred;
    g_deferred = 0;
    KillTimer(h, CEC_TIMER_DEFER);
    if (g_pan.active) {
        cec_log("wheel: %d deferred step(s) dropped, camera panning started", steps);
        return;
    }
    if (GetForegroundWindow() != h) {
        cec_log("wheel: %d deferred step(s) dropped, game window no longer in foreground", steps);
        return;
    }
    wheel_apply(h, steps, g_defer_input_time, " (after player input)");
}

/* returns 1 if the message was consumed */
static int on_wheel(HWND h, WPARAM w)
{
    int delta = (short)HIWORD(w);
    UINT mk = LOWORD(w);
    DWORD t = (DWORD)GetMessageTime();
    cec_snapshot s;
    cec_snapshot_take(&s);
    if (s.phase != CEC_PH_ALLY || !s.gameplay || !cec_list_for_token(s.token)) {
        g_wn.acc = 0;
        g_deferred = 0;
        return 0; /* not ours: original behaviour (the game ignores the wheel) */
    }
    int why;
    int step = cec_wheel_step(&g_wn, delta, t, &why);
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    DBG("wheel msg: delta=%d time=%lu lag=%lu frame=%lu queue=%s -> %s", delta, (unsigned long)t,
        (unsigned long)(GetTickCount() - t), (unsigned long)frame, qe ? "empty" : "busy",
        step ? (step > 0 ? "step +1" : "step -1") : why == CEC_WN_SAME_DETENT ? "same detent" : "partial");
    if (!step) return 1;
    if (GetForegroundWindow() != h) {
        DBG("wheel: ignored, game window not in foreground");
        return 1;
    }
    if (g_pan.active) {
        g_pan_wheel++;
        cec_log("wheel %+d: ignored - camera panning", step);
        return 1;
    }
    if ((mk & (MK_CONTROL | MK_SHIFT | MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) || (GetKeyState(VK_MENU) < 0 && !g_cm.active)) {
        DBG("wheel: ignored, modifier or mouse button held (mk=0x%x)", mk);
        return 1;
    }
    if (!state_ready(qe)) {
        if (!g_deferred) {
            g_defer_tick = GetTickCount();
            g_defer_input_time = t;
        }
        g_deferred += step;
        SetTimer(h, CEC_TIMER_DEFER, USER_TIMER_MINIMUM, NULL);
        DBG("wheel: step deferred until the game has applied the player's input (net %+d)", g_deferred);
        return 1;
    }
    wheel_apply(h, step, t, "");
    return 1;
}

/* ---------------------------------------------------------------- Stage 4.1 target diagnostics */

static struct {
    int cls, cls_live, over_world, unf_stale, state, sel, armed;
    uint32_t unf, filt, live, body, cursor, action, body_rej, tip, hand;
    int walk;
} g_tkey;
static int g_tkey_valid;
static unsigned long g_t_evals, g_t_skipped;
static double g_t_sum_us, g_t_max_us;

/* ---------------------------------------------------------------- Stage 4.2 experiment E1 (CEC_EXPERIMENT_PICK=1)
 * Calls the game's own PickUnfiltered (cec_experiment.c) at the game's stored map point and at a fresh point from the
 * latest WM_MOUSEMOVE + the current camera. Runs every diagnostic tick, also while input is pending (the fresh point
 * does not depend on the game's world-mouse object being up to date). Logs on change; statistics every 600 calls. */

static struct { uint32_t call_s, stored, live, call_f; int pend; } g_pkey;
static int g_pkey_valid;
static unsigned long g_p_calls, g_p_dis_stored, g_p_dis_live, g_p_pending;
static double g_p_sum_us, g_p_max_us;

static const char *elem_name(uint32_t addr, char *buf, unsigned n)
{
    cec_elem e;
    if (!addr) return "-";
    if (!cec_elem_read(addr, &e) || !e.name[0]) _snprintf(buf, n, "?%08x", (unsigned)addr);
    else _snprintf(buf, n, "%s", e.name);
    buf[n - 1] = 0;
    return buf;
}

static void pick_tick(const cec_target *t, int qe)
{
    if (!cec_gameplay_now()) return;
    int32_t mo[2], vp[2];
    uint32_t iunf;
    if (!cec_read(CEC_VA_MOUSE_OBJ + CEC_MO_MAP, mo, 8) || !cec_read(CEC_VA_MOUSE_OBJ + CEC_MO_VIEWPORT, vp, 8) ||
        !cec_read(CEC_VA_MOUSE_OBJ + CEC_MO_PICK_UNF, &iunf, 4))
        return;
    static LARGE_INTEGER freq;
    LARGE_INTEGER a, b;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    int is = -1, ifr = -1, have_f = 0, fx = 0, fy = 0;
    QueryPerformanceCounter(&a);
    if (!cec_exp_pick(mo[0], mo[1], &is)) return;
    /* fresh point: window client -> game client (-2) -> viewport (y - 45) -> map (+ camera) (F.10) */
    if (g_mouse_known && g_mouse_y - 2 >= 45) {
        fx = g_mouse_x - 2 + (mo[0] - vp[0]);
        fy = g_mouse_y - 2 - 45 + (mo[1] - vp[1]);
        have_f = cec_exp_pick(fx, fy, &ifr);
    }
    QueryPerformanceCounter(&b);
    double us = (double)(b.QuadPart - a.QuadPart) * 1e6 / (double)freq.QuadPart;
    uint32_t e_call = cec_exp_index_elem(is), e_stored = cec_exp_index_elem((int)iunf), e_fresh = have_f ? cec_exp_index_elem(ifr) : 0;
    uint32_t e_live = t ? t->live.addr : 0;
    g_p_calls++;
    g_p_sum_us += us;
    if (us > g_p_max_us) g_p_max_us = us;
    if (!qe) g_p_pending++;
    if (e_call != e_stored) g_p_dis_stored++;
    if (t && e_call != e_live) g_p_dis_live++;
    if (g_p_calls % 600 == 0) {
        cec_log("pick experiment: %lu calls, %lu differ from the game's stored pick (stale included), %lu from the DLL "
                "re-evaluation; mean %.1f us, max %.1f us for both calls; %lu calls while input was pending",
                g_p_calls, g_p_dis_stored, g_p_dis_live, g_p_sum_us / (double)g_p_calls, g_p_max_us, g_p_pending);
        g_p_max_us = 0;
    }
    if (g_pkey_valid && g_pkey.call_s == e_call && g_pkey.stored == e_stored && g_pkey.call_f == e_fresh &&
        (!t || g_pkey.live == e_live) && g_pkey.pend == !qe)
        return;
    g_pkey_valid = 1;
    g_pkey.call_s = e_call; g_pkey.stored = e_stored; g_pkey.call_f = e_fresh; g_pkey.pend = !qe;
    if (t) g_pkey.live = e_live;
    char n1[32], n2[32], n3[32], n4[32];
    cec_log("pick: call@stored=%s stored=%s live=%s call@fresh=%s | stored point (%d,%d)%s fresh point %s(%d,%d) | "
            "input %s | %.1f us", elem_name(e_call, n1, sizeof n1), elem_name(e_stored, n2, sizeof n2),
            t ? elem_name(e_live, n3, sizeof n3) : "n/a", have_f ? elem_name(e_fresh, n4, sizeof n4) : "n/a", mo[0], mo[1],
            t && t->unf_stale ? " stored pick STALE" : "", have_f ? "" : "unavailable ", fx, fy, qe ? "applied" : "pending", us);
}

/* ---------------------------------------------------------------- Stage 4.2 click diagnostic (read-only)
 * Each frame the game resolves the cursor (and its target mask engine+0x78) BEFORE it applies the queued input
 * (FUN_0059bad0: InterfaceCtl update 0x5ebf00 -> ... -> PumpInput 0x593ce0 at the end). A click queued behind a
 * selection change therefore executes the NEW selection with a target picked by the PREVIOUS cursor's mask. */
static void click_diag(UINT m, LPARAM l)
{
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    cec_snapshot s;
    cec_snapshot_take(&s);
    uint32_t cur = 0, cid = 0, cmask = 0, np = 0;
    char cname[24] = "?";
    if (cec_read(CEC_VA_CURSOR_REC_PTR, &cur, 4) && cur) {
        cec_read(cur, &cid, 4);
        cec_read(cur + 0xCC, &cmask, 4);
        if (cec_read(cur + 8, &np, 4) && np && cec_read(np, cname, sizeof cname - 1)) cname[sizeof cname - 1] = 0;
    }
    const char *what = m == WM_LBUTTONDOWN ? "left" : m == WM_LBUTTONDBLCLK ? "left-double" : m == WM_RBUTTONDOWN ? "right"
                     : m == WM_RBUTTONDBLCLK ? "right-double" : "other";
    int ahead = !qe && g_selchange_queued;
    cec_log("click: %s at (%d,%d) | input queue %s%s | panel=%d sel=%s armed=%s order=%s | cursor=%#x %s mask=%#x | "
            "frame %u", what, (int)(short)LOWORD(l), (int)(short)HIWORD(l), qe ? "empty" : "pending",
            ahead ? " - selection change queued ahead: the game applies it first and picks this click's target with "
                    "the previous cursor's mask" : "",
            s.phase == CEC_PH_ALLY ? s.state : -1, item_name(s.sel_type), item_name(s.armed_type),
            s.action ? s.action_class : "none", (unsigned)cid, cname, (unsigned)cmask, (unsigned)frame);
}

static void target_tick(void)
{
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    if (!qe) { /* pointer input not applied yet: the game's mouse object may lag */
        g_t_skipped++;
        if (g_exp_pick) pick_tick(NULL, 0);
        return;
    }
    cec_snapshot s;
    cec_snapshot_take(&s);
    int gameplay = s.phase == CEC_PH_ALLY && s.gameplay;
    static LARGE_INTEGER freq;
    LARGE_INTEGER a, b;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&a);
    cec_target t;
    cec_target_read(&t, gameplay, g_mouse_known, g_mouse_x, g_mouse_y);
    QueryPerformanceCounter(&b);
    double us = (double)(b.QuadPart - a.QuadPart) * 1e6 / (double)freq.QuadPart;
    if (g_exp_pick) pick_tick(&t, 1);
    g_t_evals++;
    g_t_sum_us += us;
    if (us > g_t_max_us) g_t_max_us = us;
    if (g_t_evals % 600 == 0) {
        cec_log("target diag: %lu evaluations (%lu skipped while input pending), mean %.0f us, max %.0f us; "
                "elements: %d all, %d pickable", g_t_evals, g_t_skipped, g_t_sum_us / (double)g_t_evals, g_t_max_us,
                t.all_count, t.pick_count);
        g_t_max_us = 0;
    }
    int cs = gameplay ? s.state : -1;
    if (g_tkey_valid && g_tkey.cls == t.cls && g_tkey.cls_live == t.cls_live && g_tkey.over_world == t.over_world &&
        g_tkey.unf_stale == t.unf_stale && g_tkey.unf == t.unf.addr && g_tkey.filt == t.filt.addr &&
        g_tkey.live == t.live.addr && g_tkey.body == t.body.addr && g_tkey.cursor == t.cursor_id &&
        g_tkey.state == cs && g_tkey.sel == s.sel_type && g_tkey.armed == s.armed_type && g_tkey.action == s.action &&
        g_tkey.body_rej == t.body_rejected.addr && g_tkey.tip == t.tip.addr && g_tkey.walk == t.walk &&
        g_tkey.hand == t.hand.addr)
        return;
    g_tkey_valid = 1;
    g_tkey.cls = t.cls; g_tkey.cls_live = t.cls_live; g_tkey.over_world = t.over_world;
    g_tkey.unf_stale = t.unf_stale; g_tkey.unf = t.unf.addr; g_tkey.filt = t.filt.addr; g_tkey.live = t.live.addr;
    g_tkey.body = t.body.addr; g_tkey.cursor = t.cursor_id; g_tkey.state = cs; g_tkey.sel = s.sel_type;
    g_tkey.armed = s.armed_type; g_tkey.action = s.action;
    g_tkey.body_rej = t.body_rejected.addr; g_tkey.tip = t.tip.addr; g_tkey.walk = t.walk; g_tkey.hand = t.hand.addr;
    char eu[112], ef[112], el[112], eb[112], er[112], et[112], eh[112];
    cec_elem_str(&t.hand, eh, sizeof eh);
    cec_elem_str(&t.unf, eu, sizeof eu);
    cec_elem_str(&t.filt, ef, sizeof ef);
    cec_elem_str(&t.live, el, sizeof el);
    cec_elem_str(&t.body, eb, sizeof eb);
    cec_elem_str(&t.body_rejected, er, sizeof er);
    cec_elem_str(&t.tip, et, sizeof et);
    cec_log("target: %s (live %s) | game pick unfiltered=%s%s filtered=%s | live=%s | body=%s | mouse=(%d,%d)%s "
            "game=(%d,%d) map=(%d,%d) world=(%.0f,%.0f,%.0f) cam=(%d,%d) | cursor=%#x %s mask=%#x | panel=%d sel=%s "
            "armed=%s order=%s | sector=%s fl=%#x walk=%s | tip=%s | body rejected (4.2 rule)=%s | hand finder=%s%s (%d in "
            "the body list) | %.0f us",
            cec_target_class_name(t.cls), cec_target_class_name(t.cls_live), eu, t.unf_stale ? " (STALE)" : "", ef,
            el, eb, t.mouse_x, t.mouse_y, t.over_world ? "" : " (not over world)", t.game_x, t.game_y, t.map_x,
            t.map_y, t.wx, t.wy, t.wz, t.cam_x, t.cam_y, (unsigned)t.cursor_id,
            t.cursor_name[0] ? t.cursor_name : "?", (unsigned)t.cursor_mask, cs, item_name(s.sel_type),
            item_name(s.armed_type), s.action ? s.action_class : "none",
            t.sector_known ? cec_sector_type_name(t.sector_type) : "-", (unsigned)t.sector_flags, cec_walk_class_name(t.walk),
            et, er, eh, t.hand.addr && t.hand.carrier ? " (carried)" : "", t.body_list_count, us);
}

/* ---------------------------------------------------------------- Stage 4.3 automatic contextual selection
 * Runs only from WM_TIMER (CEC_TIMER_CONTEXT): Windows delivers WM_TIMER only when no posted or input message is
 * waiting, i.e. at the end of the game's message pass, right before the frame that resolves and draws the cursor.
 * Hover target = the 4.1 live re-evaluation (unfiltered rule, frontmost, conservative body rule). The decision is
 * cec_context.c; the calls are the guarded original functions (cec_internal.c), never with player input pending. */

static uint32_t g_ctx_frame = 0xFFFFFFFFu; /* frame of the last evaluation (once per frame unless the mouse moved) */
static int g_ctx_mouse_dirty;
static DWORD g_ctx_move_tick;              /* GetTickCount at the last pointer move seen by the DLL */
static uint32_t g_auto_frame;              /* frame counter when the last automatic change was made */
static int g_auto_undisplayed;             /* that change has not been through a frame (cursor not drawn yet) */
static DWORD g_auto_tick, g_auto_drawn_tick; /* when it was made / first message once its shape is on screen */
static int g_auto_click_checked;           /* the first click after the change has been classified */
static int g_ctx_logkey_cls = -1, g_ctx_logkey_why = -1, g_ctx_logkey_op = -1;
static uint32_t g_ctx_logkey_elem;
static unsigned long g_ctx_evals, g_ctx_calls, g_ctx_refused, g_ctx_guarded, g_clicks, g_clicks_undisplayed,
    g_clicks_mismatch, g_clicks_early;
static double g_ctx_sum_us, g_ctx_max_us;
static double g_tread_sum_us, g_tread_max_us; /* 4.4 measurement: cec_target_read alone */
static unsigned long g_tread_n, g_tread_vq, g_tread_elems;

static int cursor_item(const char *name)
{
    if (strstr(name, "CUCHILLO")) return CEC_ITEM_CUCHILLO;
    if (strstr(name, "PISTOLA")) return CEC_ITEM_PISTOLA;
    return 0;
}

static void cursor_now(uint32_t *id, uint32_t *mask, char *name, unsigned n)
{
    uint32_t cur = 0, np = 0;
    *id = *mask = 0;
    _snprintf(name, n, "?");
    if (cec_read(CEC_VA_CURSOR_REC_PTR, &cur, 4) && cur) {
        cec_read(cur, id, 4);
        cec_read(cur + 0xCC, mask, 4);
        if (cec_read(cur + 8, &np, 4) && np && cec_read(np, name, n - 1)) name[n - 1] = 0;
    }
}

static void ctx_stats_log(void);

/* ---------------------------------------------------------------- Stage 4.4 target-specific wheel memory: lifetime
 * Remembered entries are only element address + id + kind (cec_context.h). They are applied only to the live target
 * under the pointer (the game's own pick: never a hidden object), and dropped here when the enemy is dead or no
 * longer in the game's element list, when the commando changes, and when gameplay ends (menu, loading, videos,
 * another panel). Stored addresses are only compared, never dereferenced unless the game's list still holds them. */
static void mem_clear(const char *why)
{
    if (cec_ctx_memory_count(&g_ctx)) cec_log("context: target memory cleared (%s)", why);
    cec_ctx_forget_all(&g_ctx);
}

static void mem_sweep(void)
{
    for (int i = 0; i < CEC_CTX_MEMORY; i++) {
        const cec_ctx_mem *m = cec_ctx_memory_at(&g_ctx, i);
        if (!m) continue;
        int alive = 0;
        int present = cec_elem_present(m->elem, m->id, m->kind, &alive);
        if (present && alive) continue;
        uint32_t e = m->elem, id = m->id;
        cec_log("context: target memory: %08x (id %#x) forgotten: %s", (unsigned)e, (unsigned)id,
                present ? "dead" : "no longer in the game's element list (removed or replaced)");
        cec_ctx_forget(&g_ctx, e, id);
    }
}

static void mem_lifetime(const cec_snapshot *s)
{
    if (s->phase != CEC_PH_ALLY || (s->mode != 0 && s->mode != 4)) {
        mem_clear(s->phase != CEC_PH_ALLY ? "no Green Beret panel" : "gameplay ended (menu, loading or videos)");
        g_mem_unit = 0;
        return;
    }
    if (g_mem_unit && (s->unit != g_mem_unit || s->engine_sel_id != g_mem_selid)) mem_clear("selected commando changed");
    g_mem_unit = s->unit;
    g_mem_selid = s->engine_sel_id;
    DWORD now = GetTickCount();
    if (now - g_mem_sweep_tick >= 1000) {
        g_mem_sweep_tick = now;
        mem_sweep();
    }
}

/* ---------------------------------------------------------------- Stage 4.5: presented cursor (read-only, G.11.1)
 * The game's interface update pushes the CURRENT cursor record's image to its display layer before it resolves the
 * new record (FUN_005ebf00: 0x5ec3a0, then 0x5ebdd0), and the display layer draws it at once (FUN_00637230 ->
 * FUN_00636fc0). The render manager *(0x7B7304) keeps the pushed sprite at +0x1C; the sprite is embedded in its
 * cursor record at +0x70. The DLL sees a change at the first message of the next drain; the push happened after the
 * last message of the previous drain. History: when each record went on the display. */
#define CEC_VA_RENDER_MGR_PTR 0x007B7304u
#define CEC_CURSOR_TABLE 0x007B3640u
#define CEC_CURSOR_STRIDE 0xD4u
#define CEC_PRES_HIST 8
#define CEC_PRES_BOUNDARY_MS 15 /* a click this soon after the push's earliest time is rated "boundary" (F.15) */
static struct { uint32_t rec; DWORD after; uint32_t frame; } g_pres[CEC_PRES_HIST]; /* [0] = newest */
static int g_pres_n;
static DWORD g_msg_tick_last, g_pass_end_prev;
static uint32_t g_msg_frame_last = 0xFFFFFFFFu;
static unsigned long g_clicks_seen_mismatch, g_clicks_boundary;

static uint32_t presented_record(void)
{
    uint32_t mgr = 0, spr = 0;
    if (!cec_read(CEC_VA_RENDER_MGR_PTR, &mgr, 4) || !mgr || !cec_read(mgr + 0x1C, &spr, 4) || spr < 0x70) return 0;
    uint32_t rec = spr - 0x70;
    if (rec < CEC_CURSOR_TABLE || rec >= CEC_CURSOR_TABLE + 0x100u * CEC_CURSOR_STRIDE ||
        (rec - CEC_CURSOR_TABLE) % CEC_CURSOR_STRIDE) return 0;
    return rec;
}

static void record_name(uint32_t rec, char *name, unsigned n)
{
    uint32_t np = 0;
    _snprintf(name, n, "?");
    name[n - 1] = 0;
    if (rec && cec_read(rec + 8, &np, 4) && np && cec_read(np, name, n - 1)) name[n - 1] = 0;
}

static void pres_track(void)
{
    DWORD now = GetTickCount();
    uint32_t f;
    int q;
    cec_sync_read(&f, &q);
    if (f != g_msg_frame_last) { g_pass_end_prev = g_msg_tick_last; g_msg_frame_last = f; }
    uint32_t rec = presented_record();
    if (rec && (!g_pres_n || g_pres[0].rec != rec)) {
        memmove(&g_pres[1], &g_pres[0], sizeof g_pres[0] * (CEC_PRES_HIST - 1));
        g_pres[0].rec = rec;
        g_pres[0].after = g_pres_n ? g_pass_end_prev : 0;
        g_pres[0].frame = f;
        if (g_pres_n < CEC_PRES_HIST) g_pres_n++;
        if (g_timing_diag) {
            char nm[24];
            record_name(rec, nm, sizeof nm);
            cec_log("tm: presented %s t=%lu w=%s (pushed after t=%lu) frame %u", nm, (unsigned long)now, WALL(),
                    (unsigned long)g_pres[0].after, (unsigned)f);
        }
    }
    g_msg_tick_last = now;
}

/* the record on the display when an input with time t was made; *boundary: within CEC_PRES_BOUNDARY_MS after the
 * earliest moment the newer image could have been pushed (cannot be told apart from the DLL) */
static uint32_t presented_at(DWORD t, int *boundary)
{
    *boundary = 0;
    for (int i = 0; i < g_pres_n; i++) {
        if (!g_pres[i].after || (LONG)(t - g_pres[i].after) > 0) {
            *boundary = g_pres[i].after && (LONG)(t - g_pres[i].after) < CEC_PRES_BOUNDARY_MS;
            return g_pres[i].rec;
        }
    }
    return g_pres_n ? g_pres[g_pres_n - 1].rec : 0;
}

/* ---------------------------------------------------------------- Stage 4.5 K1 (experiment, CEC_IDLE_DISARM=1)
 * Tracks the knife order (origin, stab seen) and clears it through the panel's own handler only when cec_k1_decide
 * says it is idle and the context calls for Move. Every refusal reason is logged once per order and reason. */
static struct {
    uint32_t order;          /* knife order object being tracked */
    int origin, saw_stab, last_phase, last_arrived;
    int click_pending, click_origin;
    uint32_t idle_frame;     /* frame of the first observation of the current idle state */
    int idle_key;            /* phase*2+arrived of that observation, -1 none */
    int log_why;             /* last logged verdict for this order */
    int verify;              /* 1: disarm called, waiting for the game's 4 -> 2 */
    DWORD verify_tick;
    unsigned long disarms, refused, verified;
} g_k1s = {0, 0, 0, -1, 0, 0, 0, 0, -1, -1, 0, 0, 0, 0, 0};

static const char *k1_origin_name(int o)
{
    return o == CEC_K1_ORIGIN_AUTO ? "automatic knife" : o == CEC_K1_ORIGIN_EXPLICIT ? "player's knife (key, knapsack or wheel)" : "unknown";
}

static void k1_on_click(void)
{
    if (!g_k1) return;
    cec_snapshot s;
    cec_snapshot_take(&s);
    if (s.phase != CEC_PH_ALLY) return;
    int o;
    if ((s.state == 3 || s.state == 5) && s.sel_type == CEC_ITEM_CUCHILLO)
        o = g_ctx.owner == CEC_OWN_AUTO ? CEC_K1_ORIGIN_AUTO : CEC_K1_ORIGIN_EXPLICIT;
    else if (s.state == 4 && s.armed_type == CEC_ITEM_CUCHILLO)
        o = g_k1s.order ? g_k1s.origin : CEC_K1_ORIGIN_UNKNOWN; /* re-click with the armed knife: same choice */
    else
        o = CEC_K1_ORIGIN_EXPLICIT;
    g_k1s.click_pending = 1;
    g_k1s.click_origin = o;
}

static void k1_track(const cec_snapshot *s, int qe, cec_knife_order *o, int *have)
{
    *have = g_k1 && s->phase == CEC_PH_ALLY && cec_int_knife_order(s, o);
    if (g_k1s.verify) {
        if (s->state != 4 || s->armed_type != CEC_ITEM_CUCHILLO) {
            g_k1s.verify = 0; g_k1s.verified++;
            cec_log("K1: the game disarmed the knife: state 4->%d, armed CUCHILLO->%s, selected %s, order %s",
                    s->state, item_name(s->armed_type), item_name(s->sel_type), s->action ? s->action_class : "none");
        } else if (GetTickCount() - g_k1s.verify_tick > 1000) {
            g_k1s.verify = 0;
            cec_log("K1: WARNING the panel did not disarm within 1 s (state %d, armed %s)", s->state, item_name(s->armed_type));
        }
    }
    if (!*have) {
        if (g_k1s.order) { g_k1s.order = 0; g_k1s.saw_stab = 0; g_k1s.idle_key = -1; g_k1s.log_why = -1; g_k1s.last_phase = -1; }
        if (qe) g_k1s.click_pending = 0; /* the click was applied and did not leave a knife order */
        return;
    }
    int fresh = o->addr != g_k1s.order ||
                ((o->phase == 2 || o->phase == 3) && !(g_k1s.last_phase == 2 || g_k1s.last_phase == 3 || g_k1s.last_phase == 5)) ||
                (o->phase == 2 && !o->arrived && g_k1s.last_phase == 2 && g_k1s.last_arrived);
    if (g_k1s.click_pending && qe) {
        /* the click has been applied: it started or re-targeted this order */
        g_k1s.click_pending = 0;
        if (o->phase == 2 || o->phase == 3 || o->phase == 5 || fresh) {
            g_k1s.origin = g_k1s.click_origin;
            g_k1s.saw_stab = o->phase == 5;
            g_k1s.log_why = -1;
            g_k1s.idle_key = -1;
        }
    } else if (fresh) {
        g_k1s.origin = CEC_K1_ORIGIN_UNKNOWN; /* an order the DLL saw no click for: treated as explicit */
        g_k1s.saw_stab = o->phase == 5;
        g_k1s.log_why = -1;
        g_k1s.idle_key = -1;
    }
    if (o->phase == 5) g_k1s.saw_stab = 1;
    g_k1s.order = o->addr;
    g_k1s.last_phase = o->phase;
    g_k1s.last_arrived = o->arrived;
}

static void k1_eval(HWND h, const cec_snapshot *s, const cec_knife_order *o, int cls, int gameplay, uint32_t frame)
{
    cec_k1_in k;
    memset(&k, 0, sizeof k);
    k.enabled = g_k1;
    k.state = s->state;
    k.armed_type = s->armed_type;
    k.knife_order = 1;
    k.phase = o->phase; k.arrived = o->arrived; k.path = o->path; k.target = o->target;
    k.saw_stab = g_k1s.saw_stab;
    k.origin = g_k1s.origin;
    k.over_terrain = gameplay && cls == CEC_TGT_GROUND;
    k.player_lock = g_ctx.lock != CEC_LOCK_NONE;
    int key = o->phase * 2 + (o->arrived ? 1 : 0);
    if (g_k1s.idle_key != key) { g_k1s.idle_key = key; g_k1s.idle_frame = frame; }
    k.stable = frame != g_k1s.idle_frame;
    int w = cec_k1_decide(&k);
    char why[112] = "";
    if (CEC_K1_DISARMS(w) && g_k1s.click_pending) { w = -1; _snprintf(why, sizeof why, "a newer click is not applied yet"); }
    if (CEC_K1_DISARMS(w) && !cec_int_guard(s, h, 1, why, sizeof why)) w = -2;
    if (w >= 0 && !CEC_K1_DISARMS(w)) {
        if (w != g_k1s.log_why && w != CEC_K1_UNSTABLE && w != CEC_K1_NOT_ARMED_KNIFE) {
            g_k1s.log_why = w;
            g_k1s.refused++;
            cec_log("K1: not disarming: %s | order phase %d arrived %d path %s target %s stab seen %d | %s | pointer %s",
                    cec_k1_why_name(w), o->phase, o->arrived, o->path ? "active" : "none", o->target ? "set" : "none",
                    g_k1s.saw_stab, k1_origin_name(g_k1s.origin), cec_target_class_name(cls));
        }
        return;
    }
    if (w < 0) {
        if (g_k1s.log_why != w) { g_k1s.log_why = w; g_k1s.refused++; cec_log("K1: waiting: %s", why); }
        return;
    }
    int reason = w;
    int called = cec_int_disarm_knife(s, why, sizeof why);
    cec_knife_order after;
    cec_snapshot b;
    cec_snapshot_take(&b);
    int have_after = cec_int_knife_order(&b, &after);
    g_k1s.disarms++;
    g_k1s.log_why = reason;
    if (called) { g_k1s.verify = 1; g_k1s.verify_tick = GetTickCount(); hover_refresh_request(1, "K1 (the game disarms next frame)"); }
    cec_log("K1: knife order idle: %s | %s | pointer on open terrain -> %s | order phase %d -> %s, state %d -> %d, "
            "armed %s -> %s, selected %s -> %s",
            cec_k1_why_name(reason), k1_origin_name(g_k1s.origin),
            called ? "FUN_005dff80 called (CanInterrupt + Cancel of the knife order)" : why,
            o->phase, have_after ? (after.phase == 0 ? "0 (cancelled; the game disarms the panel next frame)" : "NOT 0") : "gone",
            s->state, b.state, item_name(s->armed_type), item_name(b.armed_type), item_name(s->sel_type), item_name(b.sel_type));
}

/* ---------------------------------------------------------------- Stage 5.6: Hand and carrying (G.16)
 * Carrying = the commando's order is ClassAUGarfio (phase 2 lifting, 3 carrying; body at +0x170, which then holds the
 * carrier's +0x130 at its +0x134). Read-only tracking for the log and the tests. The guard itself (cec_int_carrying,
 * the same condition) is in cec_ctx_decide (no automatic selection, D114) and wheel_apply (no wheel selection, D116). */
static void carry_track(const cec_snapshot *s)
{
    int ph = -1;
    uint32_t body = 0;
    int carrying = 0;
    if (s->phase == CEC_PH_ALLY && s->unit) {
        int order = cec_int_carry_order(s->unit, &ph, &body);
        carrying = cec_carry_active(order, ph);
    }
    if (carrying && ph != g_carry_phase) {
        cec_elem e;
        char en[32] = "?";
        uint32_t cont = 0;
        if (body && cec_elem_read(body, &e) && e.name[0]) _snprintf(en, sizeof en, "%s", e.name);
        cec_read(s->unit + CEC_OFF_UNIT_CONTAINER, &cont, 4);
        if (ph == 3 && body && cec_elem_read(body, &e) && e.carrier && e.carrier == cont) {
            g_carry_pickups++;
            cec_log("carry: PICKED UP %s (ClassAUGarfio phase 3, body +0x134 = the commando's +0x130 %08x): carrying; "
                    "no automatic selection while carrying (a new order would make him drop it); the original "
                    "right-click drops it", en, (unsigned)cont);
        } else {
            cec_log("carry: carry order phase %d, body %s (+0x134 %08x, commando +0x130 %08x)", ph, en,
                    (unsigned)(body && cec_elem_read(body, &e) ? e.carrier : 0), (unsigned)cont);
        }
        g_carry_phase = ph;
        if (ph == 3) { g_carry_body = body; g_carry_unit = s->unit; }
    } else if (!carrying && g_carry_phase >= 0) {
        cec_elem e;
        char where[96] = "";
        if (g_carry_body && cec_elem_read(g_carry_body, &e)) {
            float ux = 0, uy = 0;
            cec_read(g_carry_unit + 8, &ux, 4); cec_read(g_carry_unit + 0xC, &uy, 4);
            _snprintf(where, sizeof where, "%s at %.1f,%.1f, %.1f from the commando, +0x134 %08x, in VISIBLES %d",
                      e.name, e.x, e.y, dist_f(e.x, e.y, ux, uy),
                      (unsigned)e.carrier, (e.member & CEC_MEMBER_VISIBLES) != 0);
        }
        g_carry_ends++;
        cec_log("carry: the carry order ended (%s); order now %s; body %s; %lu wheel steps ignored while carrying; "
                "contextual selection and the wheel resume", s->unit ? "the commando's order changed" : "no unit",
                s->action ? s->action_class : "none", where[0] ? where : "-", g_carry_wheel_now);
        g_carry_phase = -1; g_carry_body = 0; g_carry_unit = 0; g_carry_wheel_now = 0;
    }
}

/* the hovered point holds a body the original Hand picks up and the conservative rule allows (cec_hand_body_ok) */
static int hand_decoy(const cec_snapshot *s, const cec_target *t)
{
    uint32_t bits = 0;
    int why = 0;
    if (!s->unit || !cec_read(s->unit + CEC_UNIT_HAND_BITS, &bits, 4)) why = 1;
    else if (!(bits & t->live.hand_bits)) why = 2;
    else if (!cec_hand_decoy_ok(bits, t->live.kind, t->live.flags, t->live.member, t->live.compart, t->live.carrier,
                                t->live.hand_bits)) why = 3;
    else if (cec_int_item_enabled(CEC_ITEM_HAND) != 1) why = 4;
    if (t->live.addr != g_hand_logkey || why != g_hand_logwhy) {
        static const char *w[] = {"the original Hand retrieves it: Hand offered (on/off stays the original I key)",
                                  "unit unreadable", "this commando's Hand does not take decoys (unit +0x308)",
                                  "not visible, inside, or held", "the knapsack's Hand button is disabled"};
        g_hand_logkey = t->live.addr; g_hand_logwhy = why;
        char eb[112];
        cec_elem_str(&t->live, eb, sizeof eb);
        cec_log("hand: decoy %s (+0x238=0x%x, unit +0x308=0x%x): %s", eb, (unsigned)t->live.hand_bits, (unsigned)bits, w[why]);
    }
    return why == 0;
}

/* Stage 6.2 (D133): a placed trap, a bomb, the Zodiac, a barrel or ammunition the original Hand picks up */
/* D133 eligibility of a placed object for the Hand; 0 = eligible. Stage 6.3 (D140): *native_use = the game's own hover
 * already offers "use" on it (elem +0x23C & unit +0x304, 0x5DE3F0: CUR_USAR, e.g. boarding a deployed Zodiac) */
static int hand_object_why(const cec_snapshot *s, const cec_target *t, const char **what, int *native_use)
{
    uint32_t bits = 0, inside = 0, caps = 0;
    *what = 0;
    *native_use = 0;
    if (!s->unit || !cec_read(s->unit + CEC_UNIT_HAND_BITS, &bits, 4) || !cec_read(s->unit + CEC_EL_COMPART, &inside, 4) ||
        !cec_read(s->unit + CEC_OFF_UNIT_CAPS, &caps, 4))
        return 1;
    *native_use = (t->live.imask & caps) != 0;
    if (!(*what = cec_hand_case(bits & t->live.hand_bits))) return 2;
    if (!cec_hand_object_ok(bits, inside, t->live.flags, t->live.member, t->live.compart, t->live.carrier, t->live.hand_bits)) return 3;
    if (cec_int_item_enabled(CEC_ITEM_HAND) != 1) return 4;
    return 0;
}

static int hand_object(const cec_snapshot *s, const cec_target *t)
{
    uint32_t bits = 0, inside = 0;
    const char *what = 0;
    int nuse = 0, why = hand_object_why(s, t, &what, &nuse);
    if (!why && nuse) why = 5;
    cec_read(s->unit + CEC_UNIT_HAND_BITS, &bits, 4);
    cec_read(s->unit + CEC_EL_COMPART, &inside, 4);
    if (t->live.addr != g_hand_logkey || why != g_hand_logwhy) {
        static const char *w[] = {"the original Hand picks it up: Hand offered", "unit unreadable",
                                  "the Hand does nothing with it for this commando (+0x238 & +0x308 is not one native case)",
                                  "inside, held, destroyed, or the commando is inside",
                                  "the knapsack's Hand button is disabled",
                                  "the game's own hover offers 'use' here (+0x23C & +0x304, e.g. boarding): kept; the wheel "
                                  "offers the Hand"};
        g_hand_logkey = t->live.addr; g_hand_logwhy = why;
        char eb[112];
        cec_elem_str(&t->live, eb, sizeof eb);
        cec_log("hand: %s %s (+0x238=0x%x, unit +0x308=0x%x, +0x138=%x): %s", what ? what : "object", eb,
                (unsigned)t->live.hand_bits, (unsigned)bits, (unsigned)inside, w[why]);
    }
    return why == 0;
}

static int hand_target(const cec_snapshot *s, const cec_target *t, int cls)
{
    if (g_hand_on && cls == CEC_TGT_DECOY && t->live.addr) return hand_decoy(s, t);
    if (g_hand_on && g_hand_obj && t->live.addr && t->live.hand_bits &&
        (cls == CEC_TGT_OBJECT || cls == CEC_TGT_UNKNOWN || cls == CEC_TGT_BUILDING))
        return hand_object(s, t);
    if (!g_hand_on || cls != CEC_TGT_ENEMY_DEAD || t->live.addr || !t->body.addr) {
        g_hand_logkey = 0; g_hand_logwhy = -1; /* one eligibility line per visit to a body */
        return 0;
    }
    uint32_t caps = 0;
    int why = 0;
    if (!s->unit || !cec_read(s->unit + CEC_OFF_UNIT_CAPS, &caps, 4)) why = 1;
    else if (!cec_hand_body_ok(caps & CEC_UNIT_CAN_CARRY, t->hand.addr, t->body.addr, t->body.kind, t->body.carrier))
        why = !(caps & CEC_UNIT_CAN_CARRY) ? 2 : t->hand.addr != t->body.addr ? 3 : t->body.kind != 1 ? 4 : 5;
    else if (cec_int_item_enabled(CEC_ITEM_HAND) != 1) why = 6;
    if (t->body.addr != g_hand_logkey || why != g_hand_logwhy) {
        static const char *w[] = {"the original Hand picks it up: Hand offered", "unit unreadable",
                                  "this commando cannot carry bodies (unit +0x304 bit 0x20)",
                                  "the Hand's body finder returns another element or none here",
                                  "not an enemy soldier's body", "carried", "the knapsack's Hand button is disabled"};
        g_hand_logkey = t->body.addr; g_hand_logwhy = why;
        char eb[112], eh[112];
        cec_elem_str(&t->body, eb, sizeof eb);
        cec_elem_str(&t->hand, eh, sizeof eh);
        cec_log("hand: body %s (finder %s): %s", eb, eh, w[why]);
    }
    return why == 0;
}

/* the armed knife's order is positively finished: the K1 verdict as if the pointer were on open terrain */
static int knife_done(const cec_snapshot *s, const cec_knife_order *o)
{
    if (!g_k1) return 0;
    cec_k1_in k;
    memset(&k, 0, sizeof k);
    k.enabled = 1;
    k.state = 4;
    k.armed_type = s->armed_type;
    k.knife_order = 1;
    k.phase = o->phase; k.arrived = o->arrived; k.path = o->path; k.target = o->target;
    k.saw_stab = g_k1s.saw_stab;
    k.origin = g_k1s.origin;
    k.over_terrain = 1;
    k.stable = 1;
    return CEC_K1_DISARMS(cec_k1_decide(&k));
}

static void context_tick(HWND h)
{
    cec_snapshot s;
    cec_snapshot_take(&s);
    g_seen_nongameplay = !s.gameplay;
    hover_refresh_tick(h);
    if (g_ctx.memory_on) mem_lifetime(&s);
    if (s.phase != CEC_PH_ALLY) return;
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    cec_knife_order k1o;
    int k1have = 0;
    k1_track(&s, qe, &k1o, &k1have);
    carry_track(&s);
    if (g_pan.active) {
        /* Stage 7: camera panning suspends every automatic contextual change (incl. K1 and the pending equipment's
         * ground check); decided again after the release */
        g_ctx_mouse_dirty = 1;
        return;
    }
    if (frame == g_ctx_frame && !g_ctx_mouse_dirty) return;
    /* pointer moves alone never wait (4.4): the decision uses the DLL's newest pointer position; any other input
     * the game has not applied yet (keys, buttons, wheel, the DLL's own hot keys) still makes it wait */
    int moves_only = g_ctx_motion && !qe && !g_qnonmove;
    if ((!qe && !moves_only) || g_deferred || g_pending || !state_ready(qe)) return;
    if (qe) {
        g_applied_known = g_mouse_known;
        g_applied_x = g_mouse_x;
        g_applied_y = g_mouse_y;
    }
    g_ctx_frame = frame;
    g_ctx_mouse_dirty = 0;
    if (g_ctx_evals && g_ctx_evals % 6000 == 0) ctx_stats_log(); /* about every 5 minutes of play */
    static LARGE_INTEGER freq;
    LARGE_INTEGER t0, t1;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    int gameplay = s.gameplay && cec_mode_allows_internal(s.mode, s.net_session, s.flag110);
    cec_target t;
    /* the position the game has applied (with only moves pending, the newer ones are applied after this frame's
     * cursor resolution: deciding for them would make this frame's cursor disagree with the selection) */
    unsigned long vq0 = cec_read_vq_calls();
    LARGE_INTEGER r0, r1;
    QueryPerformanceCounter(&r0);
    cec_target_read(&t, gameplay, g_applied_known, g_applied_x, g_applied_y);
    QueryPerformanceCounter(&r1);
    {
        double rus = (double)(r1.QuadPart - r0.QuadPart) * 1e6 / (double)freq.QuadPart;
        g_tread_sum_us += rus; if (rus > g_tread_max_us) g_tread_max_us = rus;
        g_tread_n++; g_tread_vq += cec_read_vq_calls() - vq0; g_tread_elems += (unsigned long)t.all_count;
    }
    int cls = t.cls_live;
    uint32_t elem = (cls == CEC_TGT_ENEMY_DEAD || cls == CEC_TGT_COMMANDO_DEAD) && !t.live.addr ? t.body.addr : t.live.addr;
    cec_view v;
    cec_int_view(&s, &v);
    v.internal = 1;
    /* v.carrying: set by cec_int_view (cec_int_carrying, D114/D116) */
    v.hand_target = hand_target(&s, &t, cls);
    v.armed_done = k1have && s.armed_type == CEC_ITEM_CUCHILLO && knife_done(&s, &k1o);
    ctx_observe(&v, s.subif);
    /* a right-click lock or a wheel choice ends only after the player moved the pointer away (more than 4 px) */
    if (!g_ctx.moved_since_mark && g_mouse_known &&
        (abs(g_mouse_x - g_mark_x) > 4 || abs(g_mouse_y - g_mark_y) > 4))
        cec_ctx_pointer_moved(&g_ctx);
    const cec_elem *te = (cls == CEC_TGT_ENEMY_DEAD || cls == CEC_TGT_COMMANDO_DEAD) && !t.live.addr ? &t.body : &t.live;
    cec_ctx_target(&g_ctx, cls, elem, elem ? te->id : 0, elem ? te->kind : 0);
    decoy_hover(&s, &t, gameplay); /* Stage 5.3: a pending decoy exists only over open ground (before any automatic change) */
    if (g_cm.active) {
        /* Stage 6.4: Combat Mode suspends every automatic contextual change (and K1); the weapon stays as chosen */
        g_prev_cls = cls;
        return;
    }
    {
        /* Stage 5.5: no automatic selection while the commando uses the shovel (see wheel_apply) */
        int dug = 0, ph = s.unit ? cec_move_shovel_phase(s.unit, &dug) : -1;
        int key = ph < 0 ? -1 : dug ? 100 : ph;
        if (key != g_buried_logged) {
            if (ph >= 0)
                cec_log("shovel: the commando is %s (shovel order phase %d, unit+0x21C %d): no automatic selection and "
                        "no wheel selection until the order ends (the original right-click makes him come out)",
                        dug ? "DUG IN" : "digging in", ph, dug);
            else if (g_buried_logged >= 0)
                cec_log("shovel: the shovel order ended (the commando is out); contextual selection resumes");
            g_buried_logged = key;
        }
        if (ph >= 0) {
            cec_step st0 = cec_ctx_decide(&g_ctx, &v);
            if (st0.op != CEC_OP_NONE) g_buried_auto++;
            g_prev_cls = cls;
            return;
        }
    }
    cec_step st = cec_ctx_decide(&g_ctx, &v);
    if (v.carrying) {
        /* 5.6: nothing automatic while carrying; count what the context would otherwise have done */
        cec_view v2 = v;
        v2.carrying = 0;
        if (cec_ctx_decide(&g_ctx, &v2).op != CEC_OP_NONE) g_carry_suppressed++;
    }
    if (cls != g_prev_cls) {
        if (g_prev_cls == CEC_TGT_ENEMY_ALIVE) g_leave_tick = GetTickCount();
        g_prev_cls = cls;
    }
    if (g_grace_ms && st.op != CEC_OP_NONE && cls != CEC_TGT_ENEMY_ALIVE && g_leave_tick &&
        GetTickCount() - g_leave_tick < (DWORD)g_grace_ms) {
        /* experiment: keep the enemy's selection for a moment after leaving him (re-evaluated every frame) */
        g_ctx_mouse_dirty = 1;
        g_grace_holds++;
        return;
    }
    char why[112] = "";
    if (g_timing_diag && (cls != g_tm_cls || elem != g_tm_elem)) {
        g_tm_cls = cls; g_tm_elem = elem;
        cec_log("tm: target %s %08x at %d,%d t=%lu w=%s (%s)", cec_target_class_name(cls), (unsigned)elem, g_applied_x,
                g_applied_y, (unsigned long)GetTickCount(), WALL(), qe ? "input queue empty" : "pointer moves pending");
    }
    int guarded = st.op != CEC_OP_NONE && !cec_int_guard(&s, h, moves_only ? 2 : 1, why, sizeof why);
    char en[32] = "-";
    if (elem) {
        cec_elem e;
        if (cec_elem_read(elem, &e) && e.name[0]) _snprintf(en, sizeof en, "%s", e.name);
    }
    if (st.op == CEC_OP_NONE && k1have && qe) k1_eval(h, &s, &k1o, cls, gameplay, frame);
    if (st.op == CEC_OP_NONE || guarded) {
        QueryPerformanceCounter(&t1);
        double us = (double)(t1.QuadPart - t0.QuadPart) * 1e6 / (double)freq.QuadPart;
        g_ctx_evals++; g_ctx_sum_us += us; if (us > g_ctx_max_us) g_ctx_max_us = us;
        if (guarded) g_ctx_guarded++;
        /* log only when the reason for doing nothing changes for this target */
        int lwhy = guarded ? 1000 : st.why;
        if (g_ctx_logkey_cls != cls || g_ctx_logkey_elem != elem || g_ctx_logkey_why != lwhy || g_ctx_logkey_op != st.op) {
            g_ctx_logkey_cls = cls; g_ctx_logkey_elem = elem; g_ctx_logkey_why = lwhy; g_ctx_logkey_op = st.op;
            if (g_debug || g_target_diag || guarded || st.why == CEC_WHY_MOVE_OVER_ARMED || st.why == CEC_WHY_PLAYER_LOCK ||
                st.why == CEC_WHY_NOT_OURS || st.why == CEC_WHY_TRIED || st.why == CEC_WHY_ARMED_CHOICE ||
                st.why == CEC_WHY_ARMED_BUSY || st.why == CEC_WHY_CARRYING)
                cec_log("context: %s %s | %s%s%s | state=%d sel=%s armed=%s owner=%s", cec_target_class_name(cls), en,
                        guarded ? "waiting: " : "nothing to do: ", guarded ? why : cec_why_name(st.why),
                        guarded ? "" : "", s.state, item_name(s.sel_type), item_name(s.armed_type),
                        cec_owner_name(g_ctx.owner));
        }
        return;
    }
    int called = st.op == CEC_OP_DESELECT ? cec_int_deselect(&s, why, sizeof why) : cec_int_select(&s, st.type, why, sizeof why);
    cec_snapshot b;
    cec_snapshot_take(&b);
    cec_view vb;
    cec_int_view(&b, &vb);
    int ok = called && (st.op == CEC_OP_SELECT ? b.sel_type == st.type : (!b.sel_type && b.state == (s.state == 3 ? 2 : 4)));
    cec_ctx_after_call(&g_ctx, &vb, ok, 0);
    if (g_ctx.mem_restored) g_mem_restores++;
    if (ok && st.op == CEC_OP_SELECT && st.type == CEC_ITEM_HAND) g_hand_auto++;
    QueryPerformanceCounter(&t1);
    double us = (double)(t1.QuadPart - t0.QuadPart) * 1e6 / (double)freq.QuadPart;
    g_ctx_evals++; g_ctx_sum_us += us; if (us > g_ctx_max_us) g_ctx_max_us = us;
    g_ctx_calls++;
    if (!ok) g_ctx_refused++;
    if (g_timing_diag)
        cec_log("tm: decision %s t=%lu w=%s frame %u", st.op == CEC_OP_DESELECT ? "Deselect" : "OnCommand",
                (unsigned long)GetTickCount(), WALL(), (unsigned)frame);
    g_auto_frame = frame;
    g_auto_undisplayed = ok;
    g_auto_tick = GetTickCount();
    g_auto_drawn_tick = 0;
    g_auto_click_checked = !ok;
    g_ctx_logkey_cls = cls; g_ctx_logkey_elem = elem; g_ctx_logkey_why = -1; g_ctx_logkey_op = -1;
    cec_log("context: %s %s -> %s%s%s (%s) state=%d->%d sel=%s->%s armed=%s order=%s%s | %.0f us, %lu ms after the last pointer move%s%s",
            cec_target_class_name(cls), en, st.op == CEC_OP_DESELECT ? "deselect" : "select ",
            st.op == CEC_OP_SELECT ? item_name(st.type) : "", "", st.op == CEC_OP_DESELECT ? "Deselect" : "OnCommand",
            s.state, b.state, item_name(s.sel_type), item_name(b.sel_type), item_name(b.armed_type),
            b.action ? b.action_class : "none", (b.action && b.action == s.action) ? ", same order object" : "", us,
            (unsigned long)(GetTickCount() - g_ctx_move_tick), ok ? "" : " - NOT applied by the game: ",
            ok ? "" : (called ? "state unchanged" : why));
    if (g_ctx.mem_restored) cec_log("context: %s: the wheel choice remembered for this soldier was restored", en);
    if (ok) hover_refresh_request(qe, "an automatic change");
}

static void ctx_stats_log(void)
{
    if (!g_context || !g_ctx_evals) return;
    char h1[112] = "off";
    if (g_h1_req) {
        unsigned long fr, fo, sk;
        cec_h1_stats(&fr, &fo, &sk);
        _snprintf(h1, sizeof h1, "%s, %lu frames, %lu forced presentations, %lu frames outside play",
                  cec_h1_installed() ? "installed" : cec_h1_was_installed() ? "removed" : "not installed", fr, fo, sk);
        h1[sizeof h1 - 1] = 0;
    }
    cec_log("context stats: %lu evaluations (mean %.0f us, max %.0f us), %lu automatic calls (%lu refused), %lu "
            "evaluations waited for the guards, %lu clicks (%lu in the pass of an automatic change, %lu made before "
            "the new cursor shape was on screen, %lu with the drawn cursor different from the executed item), %lu "
            "remembered wheel choices restored, %lu grace holds; target read mean %.0f us (max %.0f us), %.0f "
            "VirtualQuery calls and %.0f elements per read; presented cursor: %lu clicks executed an action other than "
            "the cursor on the display, %lu at a boundary, %lu made on a menu screen (not rated); K1: %lu disarms (%lu confirmed "
            "by the game), %lu refusals; pointer re-evaluations: %lu (%lu not needed: moves pending, %lu pointer not over "
            "the world, %lu not needed: the player moved, %lu expired); H-1: %s",
            g_ctx_evals, g_ctx_sum_us / (double)g_ctx_evals, g_ctx_max_us, g_ctx_calls, g_ctx_refused, g_ctx_guarded,
            g_clicks, g_clicks_undisplayed, g_clicks_early, g_clicks_mismatch, g_mem_restores, g_grace_holds,
            g_tread_n ? g_tread_sum_us / (double)g_tread_n : 0.0, g_tread_max_us,
            g_tread_n ? (double)g_tread_vq / (double)g_tread_n : 0.0, g_tread_n ? (double)g_tread_elems / (double)g_tread_n : 0.0,
            g_clicks_seen_mismatch, g_clicks_boundary, g_clicks_menu, g_k1s.disarms, g_k1s.verified, g_k1s.refused,
            g_hr_sent, g_hr_skipped_pending, g_hr_skipped_outside, g_hr_moved, g_hr_expired, h1);
}

/* Click consistency (Stage 4.3, read-only): at the moment a click message arrives, compares the cursor the game drew
 * last (the record resolved at the start of the last frame) with the item the click will execute (the panel's
 * selection, else the armed weapon). Flags a click that arrives before an automatic change has been drawn. Logged
 * always on a mismatch, every click with CEC_TARGET_DIAG=1 or CEC_DEBUG=1. */
#define CEC_WORLD_TOP_Y 45

static void click_consistency(UINT m, LPARAM l)
{
    if (m != WM_LBUTTONDOWN && m != WM_LBUTTONDBLCLK) return;
    cec_snapshot s;
    cec_snapshot_take(&s);
    if (s.phase != CEC_PH_ALLY || !s.gameplay) return;
    /* 4.5: the top bar (portraits) is interface, not world: the world view starts at client y 45 (camera
     * calibration, F.8). Such a click executes no item, so it is not rated. Other interface areas: not established. */
    if ((int)(short)HIWORD(l) < CEC_WORLD_TOP_Y) {
        if (g_target_diag || g_debug)
            cec_log("click: %s at (%d,%d) | top bar (interface): not rated", m == WM_LBUTTONDOWN ? "left" : "left-double",
                    (int)(short)LOWORD(l), (int)(short)HIWORD(l));
        return;
    }
    if (g_seen_nongameplay) {
        /* 4.6 (D76): the DLL's last look before this message saw a menu, pause or loading screen: the click was made
         * on that screen (e.g. the ESC menu's exit button), and the game left it only as the click arrived */
        g_clicks_menu++;
        if (g_target_diag || g_debug)
            cec_log("click: %s at (%d,%d) | made while a menu/pause screen was displayed: not rated",
                    m == WM_LBUTTONDOWN ? "left" : "left-double", (int)(short)LOWORD(l), (int)(short)HIWORD(l));
        return;
    }
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    uint32_t cid, cmask;
    char cname[24];
    cursor_now(&cid, &cmask, cname, sizeof cname);
    int shown = cursor_item(cname);
    int exec = s.sel_type ? s.sel_type : (s.state == 4 ? s.armed_type : 0);
    if (exec != CEC_ITEM_CUCHILLO && exec != CEC_ITEM_PISTOLA) exec = 0;
    int undisplayed = g_auto_undisplayed && frame == g_auto_frame;
    /* input time of this click against the automatic change: made before the new cursor shape can have been on
     * screen (Stage 4.4, F.13: the shape is drawn by the second frame after the change; upper bound: the DLL sees a
     * frame only at its next message) */
    LONG made = (LONG)GetMessageTime();
    int early = 0;
    long early_ms = 0;
    if (!g_auto_click_checked && g_auto_tick) { /* 4.5: only after an automatic change (no change yet: not early) */
        g_auto_click_checked = 1;
        if (undisplayed || !g_auto_drawn_tick || made - (LONG)g_auto_drawn_tick < 0) {
            early = 1;
            early_ms = (long)(made - (LONG)g_auto_tick);
        }
    }
    int queued_sel = !qe && g_selchange_queued;
    /* 4.5: the cursor that was on the display when the click was made (presented-cursor history) */
    int boundary = 0;
    uint32_t seen_rec = presented_at((DWORD)made, &boundary);
    char sname[24];
    record_name(seen_rec, sname, sizeof sname);
    int seen = cursor_item(sname);
    int seen_ok = seen_rec && seen == exec;
    if (seen_rec && !seen_ok) g_clicks_seen_mismatch++;
    if (boundary) g_clicks_boundary++;
    int consistent = shown == exec && !undisplayed && !early && (seen_ok || !seen_rec) && !boundary;
    const char *verdict = shown != exec || undisplayed ? "MISMATCH" : early ? "EARLY" : "consistent";
    g_clicks++;
    if (undisplayed) g_clicks_undisplayed++;
    if (early) g_clicks_early++;
    if (shown != exec) g_clicks_mismatch++;
    if (!consistent || g_target_diag || g_debug)
        cec_log("click: %s at (%d,%d) | cursor drawn=%s (%#x, mask %#x) | will execute=%s (state=%d sel=%s armed=%s) | %s%s%s | seen=%s%s: %s | frame %u",
                m == WM_LBUTTONDOWN ? "left" : "left-double", (int)(short)LOWORD(l), (int)(short)HIWORD(l), cname,
                (unsigned)cid, (unsigned)cmask, item_name(exec), s.state, item_name(s.sel_type), item_name(s.armed_type),
                verdict,
                undisplayed ? " - automatic change made in this pass, not drawn yet"
                            : early ? " - the click was made before the new cursor shape was on screen (old shape "
                                      "visible; the click executes the new selection)" : "",
                queued_sel ? " - player selection input queued ahead of this click (original game order)" : "",
                seen_rec ? sname : "unknown", boundary ? " (boundary: pushed within 15 ms before the click?)" : "",
                !seen_rec ? "presented cursor unknown" : seen_ok ? "SEEN-CONSISTENT" : "SEEN-MISMATCH (the action executed differs from the cursor on the display)",
                (unsigned)frame);
    if (early) cec_log("click: made %ld ms after an automatic change, before its cursor shape was on screen", early_ms);
}

/* ---------------------------------------------------------------- subclass */

/* CEC_TIMING_DIAG=1 (read-only): frame markers and cursor-record changes, on the GetTickCount clock that
 * GetMessageTime also uses. "input applied": the game's input queue was found empty at the start of this message
 * after being non-empty at the previous one, i.e. the game ran a frame (logic, cursor resolution, render, input). */
static void timing_marks(UINT m, int qe)
{
    DWORD now = GetTickCount();
    if (qe && !g_tm_qe)
        cec_log("tm: input applied t=%lu w=%s (first message after: 0x%x)", (unsigned long)now, WALL(), m);
    g_tm_qe = qe;
    uint32_t cur = 0;
    if (cec_read(CEC_VA_CURSOR_REC_PTR, &cur, 4) && cur != g_tm_cur) {
        uint32_t id, mask;
        char name[24];
        cursor_now(&id, &mask, name, sizeof name);
        cec_log("tm: cursor %s (0x%x) t=%lu w=%s", name, (unsigned)id, (unsigned long)now, WALL());
        g_tm_cur = cur;
    }
}

/* ------------------------------------------------------------------------------------------------------------------
 * Stage 5.1: movement-order observation (read-only, always on when its code check passes; CEC_MOVE_DIAG=1 logs every
 * order). Stage 5.2: move-and-perform sequencer, experiment CEC_SEQ_DECOY=1 (off by default): a pending decoy is
 * armed only by the registered window message CEC_SEQ_ARM_DECOY (tests / developer tool; no player-facing key or
 * button), the player's next left click is passed on unchanged and is the original Move, and the decoy is dropped
 * with the game's own OnCommand(5, 0x25) only after the game's arrival flag for that very order was seen and the
 * order was seen finished at the next logic step. cec_seq.c / cec_move.c; D83-D87.
 * ------------------------------------------------------------------------------------------------------------------ */
static int g_mv_on = 1;          /* observer (read-only); off if its code check fails */
static int g_move_diag;          /* CEC_MOVE_DIAG=1 */
static int g_seq_on;             /* CEC_SEQ_DECOY=1 (experiment) */
static UINT g_seq_arm_msg;
static cec_mv_tracker g_mv;
static cec_seq g_seq;
static cec_mv_obs g_obs;         /* the last full observation */
static uint32_t g_obs_step;
static int g_obs_play = -1;
/* player input passed on to the game (counted here), and how much of it the game has applied (an empty game input
 * queue at the start of a message means everything handed over earlier has been applied, F.8) */
static uint32_t g_in_l, g_in_r, g_in_o, g_ap_l, g_ap_r, g_ap_o;
static struct { uint32_t count; int known; float x, y; int cx, cy; } g_last_req;
static uint32_t g_seq_decoy_action;
static UINT g_test_blind_msg;     /* CEC_TEST_HOOKS=1: skip observing the next w logic steps (missed-arrival tests) */
static uint32_t g_test_blind_until;
static char g_seq_why[192];
static char g_seq_guard_why[128];
/* Stage 5.3-5.4: player-facing contextual decoy (default on; CEC_DECOY_CONTEXT=0 or CEC_CURSOR_H2=0 disables it) */
static int g_dctx_req = 1;       /* CEC_DECOY_CONTEXT */
static int g_h2_req = 1;         /* CEC_CURSOR_H2 */
static int g_dctx;               /* contextual terrain actions active: H-2 installed with at least one item cursor */
static int g_test_hooks;         /* CEC_TEST_HOOKS=1 */
static volatile LONG g_art_ok;   /* the worker thread composed the decoy cursor */
static cec_art_cursor g_decoy_art;
static uint16_t g_cursor_lut[256];
enum { ORIGIN_NONE = 0, ORIGIN_WHEEL, ORIGIN_MESSAGE };
static int g_seq_origin;         /* how the pending decoy was armed: the player's wheel, or the test message */
static int g_dec_eligible;       /* the last hover evaluation: the decoy can be offered where the game applied the pointer */
static unsigned long g_cam_keys, g_dec_offered, g_dec_refused_click, g_dec_left;
static const char *pend_name(int item)
{
    const cec_deploy_def *d = cec_deploy_def_for(item);
    return d ? d->name : item == CEC_ITEM_SHOVEL ? "shovel" : item == CEC_ITEM_GRENADE ? "grenade" : "decoy";
}
static const char *pend_Name(int item)
{
    const cec_deploy_def *d = cec_deploy_def_for(item);
    return d ? d->Name : item == CEC_ITEM_SHOVEL ? "Shovel" : item == CEC_ITEM_GRENADE ? "Grenade" : "Decoy";
}
#define CEC_CUR_ARROW_ID 0x14    /* CUR_ARROW record id: the game's Move cursor (G.11, G.14) */

static float dist_f(float ax, float ay, float bx, float by)
{
    float dx = ax - bx, dy = ay - by, d2 = dx * dx + dy * dy;
    /* small square root without libm: Newton iterations (distances < 1e5) */
    float r = d2 > 1.0f ? d2 / 2.0f : 1.0f;
    for (int i = 0; i < 24 && d2 > 0; i++) r = 0.5f * (r + d2 / r);
    return d2 > 0 ? r : 0.0f;
}

static void move_diag_log(const cec_mv_event *ev, const cec_mv_obs *o)
{
    if (ev->ended) {
        const cec_mv_inst *c = &ev->done;
        char arr[192] = "never seen";
        if (c->arrival_seen)
            _snprintf(arr, sizeof arr, "seen at step %lu (unit at %.1f,%.1f, %.2f from the destination; path goal %.1f,%.1f; "
                      "unit radius %.1f)", (unsigned long)c->arrival_step, c->arr_x, c->arr_y,
                      dist_f(c->arr_x, c->arr_y, c->dest_x, c->dest_y), c->arr_goal_x, c->arr_goal_y, c->arr_radius);
        arr[sizeof arr - 1] = 0;
        cec_log("move #%lu: %s at step %lu | started step %lu, %lu step(s) not observed, destination %.1f,%.1f%s, "
                "arrival flag %s, unit now %.1f,%.1f (%.1f from the destination)", (unsigned long)c->id,
                cec_mv_outcome_name(c->outcome), (unsigned long)c->end_step, (unsigned long)c->start_step,
                (unsigned long)c->gaps, c->dest_x, c->dest_y, c->run ? " (run)" : "", arr, o->pos_x, o->pos_y,
                dist_f(o->pos_x, o->pos_y, c->dest_x, c->dest_y));
    }
    if (ev->started) {
        const cec_mv_inst *c = &g_mv.cur;
        char req[128] = "requested point unknown";
        if (g_last_req.count == c->lclick && g_last_req.known)
            _snprintf(req, sizeof req, "clicked point %.1f,%.1f (%.1f from the destination%s)", g_last_req.x, g_last_req.y,
                      dist_f(g_last_req.x, g_last_req.y, c->dest_x, c->dest_y),
                      dist_f(g_last_req.x, g_last_req.y, c->dest_x, c->dest_y) > CEC_SEQ_REQ_TOL ? ": ADJUSTED or not a ground point" : "");
        else if (g_last_req.count != c->lclick)
            _snprintf(req, sizeof req, "not started by a left click the game applied last");
        req[sizeof req - 1] = 0;
        cec_log("move #%lu: Move order %08x started at step %lu: destination %.1f,%.1f%s, %s; unit at %.1f,%.1f",
                (unsigned long)c->id, (unsigned)c->order, (unsigned long)c->start_step, c->dest_x, c->dest_y,
                c->run ? " (run)" : "", req, o->pos_x, o->pos_y);
    }
}

static void decoy_sync(void)
{
    if (g_seq.state != CEC_SEQ_PENDING) {
        if (g_seq.state == CEC_SEQ_IDLE) g_seq_origin = ORIGIN_NONE;
        if (cec_h2_showing()) cec_h2_show(0);
    }
}

static void seq_log_end(int prev)
{
    int ok = prev == CEC_SEQ_VERIFY && g_seq.n_succeeded && g_seq.why &&
             (strncmp(g_seq.why, "decoy placed", 12) == 0 || strncmp(g_seq.why, "dug in", 6) == 0 ||
              strstr(g_seq.why, " placed (put-down") != NULL || strncmp(g_seq.why, "Zodiac placed", 13) == 0);
    /* in VERIFY the one call has been made: the result is unconfirmed, not "not used" */
    char tail[96] = "";
    if (!ok && prev == CEC_SEQ_VERIFY)
        _snprintf(tail, sizeof tail, " - %s called once, %s NOT confirmed (no retry)", pend_name(g_seq.item),
                  g_seq.item == CEC_ITEM_SHOVEL ? "digging in" : "placement");
    else if (!ok)
        _snprintf(tail, sizeof tail, " - %s NOT %s by the sequencer", pend_name(g_seq.item),
                  g_seq.item == CEC_ITEM_SHOVEL ? "used" : "deployed");
    tail[sizeof tail - 1] = 0;
    cec_log("sequencer: ended in state %s: %s%s", cec_seq_state_name(prev), g_seq.why ? g_seq.why : "?", tail);
}

static void seq_log_change(int prev, uint32_t prev_inst, const cec_mv_obs *o)
{
    int now = g_seq.state;
    if (now == prev && g_seq.inst == prev_inst) return;
    if (now == CEC_SEQ_IDLE) { seq_log_end(prev); return; }
    if (now == CEC_SEQ_MOVING && prev == CEC_SEQ_CLICKED)
        cec_log("sequencer: bound to move #%lu (order %08x, unit %08x, accepted destination %.1f,%.1f, %.2f from the "
                "requested point%s)", (unsigned long)g_seq.inst, (unsigned)g_mv.cur.order, (unsigned)g_seq.unit,
                g_seq.acc_x, g_seq.acc_y, dist_f(g_seq.acc_x, g_seq.acc_y, g_seq.req_x, g_seq.req_y),
                g_mv.cur.run ? ", run" : "");
    else if (now == CEC_SEQ_MOVING)
        cec_log("sequencer: rebound to move #%lu (the double-click's run order for the same destination)",
                (unsigned long)g_seq.inst);
    else if (now == CEC_SEQ_CONFIRMED)
        cec_log("sequencer: successful arrival CONFIRMED for move #%lu at step %lu (arrival flag seen at the previous "
                "step, order finished at this step; unit %.1f,%.1f, %.2f from the accepted destination%s)",
                (unsigned long)g_seq.inst, (unsigned long)o->step, g_seq.arr_x, g_seq.arr_y,
                dist_f(g_seq.arr_x, g_seq.arr_y, g_seq.acc_x, g_seq.acc_y),
                g_seq.native_arrival ? "; beyond 8 units but inside the game's own completion radius (10, or 1.2 x the "
                                       "unit radius) of its path goal, which is the accepted destination (D132)" : "");
}

static void seq_verify(const cec_mv_obs *o)
{
    float ex, ey;
    int prev = g_seq.state;
    if (g_seq.item == CEC_ITEM_SHOVEL || cec_deploy_def_for(g_seq.item)) {
        int r = g_seq.item == CEC_ITEM_SHOVEL
                    ? cec_move_shovel_result(g_seq.unit, g_seq_decoy_action, g_seq_why, sizeof g_seq_why)
                    : cec_deploy_result(g_seq.unit, g_seq.item, g_seq_decoy_action, &g_dep_seen, g_seq_why, sizeof g_seq_why);
        if (r == 0) return;
        size_t n = strlen(g_seq_why);
        _snprintf(g_seq_why + n, sizeof g_seq_why - n, " at step %lu", (unsigned long)o->step);
        g_seq_why[sizeof g_seq_why - 1] = 0;
        cec_seq_verified(&g_seq, r > 0, g_seq_why);
        seq_log_change(prev, g_seq.inst, o);
        return;
    }
    int r = cec_move_decoy_result(g_seq.subif, g_seq.unit, g_seq_decoy_action, &ex, &ey, g_seq_why, sizeof g_seq_why);
    if (r == 0) return;
    if (r > 0) {
        size_t n = strlen(g_seq_why);
        if (ex || ey)
            _snprintf(g_seq_why + n, sizeof g_seq_why - n, "; decoy at %.1f,%.1f (%.1f from the accepted destination, "
                      "%.1f from the commando) at step %lu", ex, ey, dist_f(ex, ey, g_seq.acc_x, g_seq.acc_y),
                      dist_f(ex, ey, o->pos_x, o->pos_y), (unsigned long)o->step);
        g_seq_why[sizeof g_seq_why - 1] = 0;
    }
    cec_seq_verified(&g_seq, r > 0, g_seq_why);
    seq_log_change(prev, g_seq.inst, o);
}

/* start of every message on the game thread, before the game's window procedure sees it */
static void move_tick(void)
{
    if (!g_mv_on) return;
    uint32_t f, step;
    int q, play;
    cec_sync_read(&f, &q);
    if (q) {
        g_ap_l = g_in_l;
        g_ap_r = g_in_r;
        g_ap_o = g_in_o;
    }
    if (!cec_move_step(&step, &play)) return;
    if (step == g_obs_step && play == g_obs_play) return; /* this logic step has been processed */
    if (g_test_blind_until && (int32_t)(step - g_test_blind_until) < 0) return; /* test: steps not observed */
    g_test_blind_until = 0;
    g_obs_step = step;
    g_obs_play = play;
    cec_mv_obs o;
    o.lclick = g_ap_l;
    o.rclick = g_ap_r;
    o.other = g_ap_o;
    cec_move_observe(&o);
    cec_mv_event ev;
    cec_mv_update(&g_mv, &o, &ev);
    g_obs = o;
    if (g_move_diag) move_diag_log(&ev, &o);
    if (g_seq.state != CEC_SEQ_IDLE) {
        int prev = g_seq.state;
        uint32_t pi = g_seq.inst;
        cec_seq_observe(&g_seq, &g_mv, &ev, &o);
        seq_log_change(prev, pi, &o);
        if (g_seq.state == CEC_SEQ_VERIFY && prev == CEC_SEQ_VERIFY) seq_verify(&o);
    }
}

/* player input as it is passed on (never changed, delayed or suppressed) */
static void move_input(UINT m, WPARAM w, LPARAM l)
{
    int kind = 0, x = (short)LOWORD(l), y = (short)HIWORD(l);
    int known = 0;
    float wx = 0, wy = 0;
    switch (m) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        g_in_l++;
        known = g_mv_on && cec_move_click_point(x, y, &wx, &wy);
        g_last_req.count = g_in_l;
        g_last_req.known = known;
        g_last_req.x = wx;
        g_last_req.y = wy;
        g_last_req.cx = x;
        g_last_req.cy = y;
        kind = m == WM_LBUTTONDOWN ? CEC_IN_LDOWN : CEC_IN_LDBL;
        break;
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK: g_in_r++; kind = CEC_IN_RDOWN; break;
    case WM_MBUTTONDOWN: g_in_o++; kind = CEC_IN_MDOWN; break;
    case WM_KEYDOWN:
        /* Stage 5.4: the arrow keys only scroll the camera in play (the game polls them with GetKeyState; their key
         * events match no hot-key row and are not letters, G.14.6): neutral for a pending or running sequence and
         * not counted as player input. With a modifier held they are treated like any other key. */
        if (((UINT)w == VK_LEFT || (UINT)w == VK_RIGHT || (UINT)w == VK_UP || (UINT)w == VK_DOWN) &&
            GetKeyState(VK_SHIFT) >= 0 && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0) {
            if (g_seq.state != CEC_SEQ_IDLE) g_cam_keys++;
            return;
        }
        if (combat_key_msg((UINT)w, l)) return; /* Stage 6.4: the Combat Modifier key is neutral */
        if (pan_key_msg((UINT)w, l)) return;    /* Stage 7: the pan key is neutral (a camera key) */
        g_in_o++;
        kind = CEC_IN_KEY;
        break;
    case WM_SYSKEYDOWN:
        if (combat_key_msg((UINT)w, l) || pan_key_msg((UINT)w, l)) return; /* neutral (like the camera keys) */
        g_in_o++; kind = CEC_IN_KEY; break;
    case WM_MOUSEWHEEL:
        g_in_o++;
        kind = CEC_IN_WHEEL;
        /* the player's own pending decoy: the wheel is the terrain cycle (Move <-> Decoy), handled by on_wheel */
        if (g_seq.state == CEC_SEQ_PENDING && g_seq_origin == ORIGIN_WHEEL) return;
        break;
    default: return;
    }
    if (g_seq.state == CEC_SEQ_IDLE) return;
    int prev = g_seq.state;
    if (g_seq.state == CEC_SEQ_PENDING && g_seq_origin == ORIGIN_WHEEL && (kind == CEC_IN_LDOWN || kind == CEC_IN_LDBL)) {
        /* the click becomes a move-and-deploy only if the player saw the decoy cursor for exactly this point */
        static char badbuf[96];
        const char *bad = NULL;
        if (cec_h2_on_screen() != g_seq.item)
            _snprintf(badbuf, sizeof badbuf, "the %s cursor was not on screen at the click", pend_name(g_seq.item)), bad = badbuf;
        else if (!g_dec_eligible)
            _snprintf(badbuf, sizeof badbuf, g_seq.item == CEC_ITEM_SHOVEL ? "the point under the pointer was not snow the shovel can be used on"
                                             : "the point under the pointer was not open ground for the %s", pend_name(g_seq.item)), bad = badbuf;
        else if (!known)
            bad = "the game had not applied the pointer at the click position";
        badbuf[sizeof badbuf - 1] = 0;
        if (bad) {
            g_dec_refused_click++;
            cec_seq_cancel(&g_seq, bad);
            cec_log("sequencer: click at %d,%d passed on unchanged as an ordinary Move; pending %s ended: %s", x, y,
                    pend_name(g_seq.item), bad);
            seq_log_end(prev);
            decoy_sync();
            return;
        }
    }
    if (cec_seq_input(&g_seq, kind, x, y, GetTickCount(), known, wx, wy, g_in_l)) {
        cec_log("sequencer: ending input: message 0x%x wParam 0x%lx at %d,%d", m, (unsigned long)w, x, y);
        seq_log_end(prev);
    } else if (g_seq.state == CEC_SEQ_CLICKED && prev == CEC_SEQ_PENDING) {
        cec_log("sequencer: destination click at %d,%d passed on unchanged (the original Move); requested point "
                "%.1f,%.1f (the game's point under its cursor)%s%s%s", x, y, g_seq.req_x, g_seq.req_y,
                g_seq_origin == ORIGIN_WHEEL ? "; the " : "", g_seq_origin == ORIGIN_WHEEL ? pend_name(g_seq.item) : "",
                g_seq_origin == ORIGIN_WHEEL ? " cursor was on screen" : "");
    } else if (kind == CEC_IN_LDBL && g_seq.dbl) {
        cec_log("sequencer: double-click at the destination passed on unchanged (the game's run order)");
    }
    decoy_sync();
}

/* Stage 6.4: the Zodiac's terrain rule from where the Marine stands now (his own height): the arrival revalidation */
static int zodiac_at_unit(const cec_snapshot *s, char *ok_why, unsigned okn, char *why, unsigned n)
{
    float ux = 0, uy = 0;
    cec_read(s->unit + 0x8, &ux, 4);
    cec_read(s->unit + 0xC, &uy, 4);
    char w[160];
    if (!cec_zodiac_here(s->unit, cec_zodiac_held(s->unit), ux, uy, 1, w, sizeof w)) {
        _snprintf(why, n, "Zodiac: from where he stands (%.0f,%.0f): %s", ux, uy, w);
        why[n - 1] = 0;
        return 0;
    }
    _snprintf(ok_why, okn, "Zodiac terrain rule from his position: %s", w);
    ok_why[okn - 1] = 0;
    return 1;
}

/* end of a message pass (CEC_TIMER_CONTEXT): perform the pending action after a confirmed arrival */
static void seq_perform(HWND h)
{
    cec_mv_obs o;
    o.lclick = g_ap_l;
    o.rclick = g_ap_r;
    o.other = g_ap_o;
    cec_move_observe(&o);
    int prev = g_seq.state;
    int r = cec_seq_ready(&g_seq, &o);
    if (r < 0) { seq_log_end(prev); return; }
    if (r == 0) return;
    cec_snapshot s;
    cec_snapshot_take(&s);
    char why[128];
    if (!cec_int_guard(&s, h, 1, why, sizeof why) || s.state != 2 || s.action) {
        if (strcmp(why, g_seq_guard_why) != 0) {
            cec_log("sequencer: confirmed, waiting for a safe point: %s", s.state != 2 || s.action ? "panel not idle" : why);
            _snprintf(g_seq_guard_why, sizeof g_seq_guard_why, "%s", why);
        }
        return;
    }
    g_seq_guard_why[0] = 0;
    if (cec_deploy_def_for(g_seq.item)) {
        int item = g_seq.item;
        char zw[160] = "";
        if (!cec_deploy_check(&s, item, g_seq_why, sizeof g_seq_why) ||
            (item == CEC_ITEM_ZODIAC && !zodiac_at_unit(&s, zw, sizeof zw, g_seq_why, sizeof g_seq_why))) {
            cec_seq_performed(&g_seq, &o, 0, g_seq_why); /* revalidation failed: no call, no retry */
            seq_log_end(prev);
            return;
        }
        g_dep_seen = 0;
        int ok = cec_deploy_perform(&s, item, &g_seq_decoy_action, g_seq_why, sizeof g_seq_why);
        cec_log("sequencer: revalidated (%s, panel 2, no order, %s slot available with its PARAM, at the destination%s%s)"
                " -> OnCommand(5, 0x%02x) called once: %s", s.token, pend_name(item), zw[0] ? "; " : "", zw, item, g_seq_why);
        cec_seq_performed(&g_seq, &o, ok, g_seq_why);
        if (g_seq.state == CEC_SEQ_IDLE) seq_log_end(CEC_SEQ_CONFIRMED);
        return;
    }
    if (g_seq.item == CEC_ITEM_SHOVEL) {
        int st = -1, seen = 0;
        cec_move_unit_terrain(s.unit, &st, &seen);
        if (!cec_move_shovel_check(&s, g_seq_why, sizeof g_seq_why) ||
            (st != CEC_SECTOR_SNOW && _snprintf(g_seq_why, sizeof g_seq_why, "the commando does not stand on snow (his "
                                                "terrain sector type %d): the shovel would be refused", st)) ||
            (seen && _snprintf(g_seq_why, sizeof g_seq_why, "the commando is in an enemy's view (the game's own "
                                                             "check would refuse the shovel)"))) {
            g_seq_why[sizeof g_seq_why - 1] = 0;
            cec_seq_performed(&g_seq, &o, 0, g_seq_why); /* revalidation failed: no call, no retry */
            seq_log_end(prev);
            return;
        }
        int ok = cec_move_shovel_perform(&s, &g_seq_decoy_action, g_seq_why, sizeof g_seq_why);
        cec_log("sequencer: revalidated (Green Beret, panel 2, no order, shovel slot available, standing on snow, not "
                "in an enemy's view, at the destination) -> OnCommand(5, 0x21) called once: %s", g_seq_why);
        cec_seq_performed(&g_seq, &o, ok, g_seq_why);
        if (g_seq.state == CEC_SEQ_IDLE) seq_log_end(CEC_SEQ_CONFIRMED);
        return;
    }
    if (!cec_move_decoy_check(&s, g_seq_why, sizeof g_seq_why)) {
        cec_seq_performed(&g_seq, &o, 0, g_seq_why); /* revalidation failed: no call, no retry */
        seq_log_end(prev);
        return;
    }
    int ok = cec_move_decoy_perform(&s, &g_seq_decoy_action, g_seq_why, sizeof g_seq_why);
    cec_log("sequencer: revalidated (Green Beret, panel 2, no order, decoy slot available, no decoy out, at the "
            "destination) -> OnCommand(5, 0x25) called once: %s", g_seq_why);
    cec_seq_performed(&g_seq, &o, ok, g_seq_why);
    if (g_seq.state == CEC_SEQ_IDLE) seq_log_end(CEC_SEQ_CONFIRMED);
}

static void seq_arm_message(WPARAM w)
{
    cec_snapshot s;
    char why[128] = "";
    cec_snapshot_take(&s);
    if (!w) {
        int prev = g_seq.state;
        cec_seq_cancel(&g_seq, "cancelled by the arming message (w = 0)");
        if (prev != CEC_SEQ_IDLE) seq_log_end(prev);
        return;
    }
    cec_mv_obs o;
    o.lclick = g_ap_l;
    o.rclick = g_ap_r;
    o.other = g_ap_o;
    cec_move_observe(&o);
    if (s.phase != CEC_PH_ALLY || !cec_move_decoy_check(&s, why, sizeof why)) {
        cec_log("sequencer: pending decoy NOT armed: %s", s.phase != CEC_PH_ALLY ? "no commando panel" : why);
        return;
    }
    if (!cec_seq_arm(&g_seq, &o, CEC_ITEM_DECOY)) {
        cec_log("sequencer: pending decoy NOT armed: needs gameplay, panel state 2 and no order (state %d, order %08x, "
                "sequencer %s)", o.state, (unsigned)o.order, cec_seq_state_name(g_seq.state));
        return;
    }
    g_seq_origin = ORIGIN_MESSAGE;
    cec_log("sequencer (test message): pending decoy ARMED for the Green Beret - DLL state only (panel state %d, decoy "
            "slot unchanged, nothing called); the next left click is passed on unchanged as the original Move",
            s.state);
}

/* ------------------------------------------------------------------------------------------------------------------
 * Stage 5.3-5.4: the player-facing contextual decoy. Over open ground, with the Green Beret idle in Move (panel state
 * 2, no order), the wheel cycles Move <-> Decoy. Decoy is a pending action held only by the DLL (the sequencer's
 * PENDING state): the panel stays in Move, nothing is called, and the cursor shows the original Move arrow with the
 * decoy's knapsack art (H-2). The player's left click is passed on unchanged and is the original Move; the decoy is
 * dropped by the sequencer only after the confirmed arrival of that Move (Stage 5.2 rules). The pending decoy ends
 * at once when the pointer leaves open ground (enemy, object, interface, climbable wall, ground the game would
 * redirect), on any key (except the camera arrows), button or wheel step, and when the commando or mission changes.
 * ------------------------------------------------------------------------------------------------------------------ */
/* Stage 5.5: the same for the shovel over snow. Terrain cycle (wheel, both directions, wrapping; actions that are not
 * offered are skipped): ordinary open ground Move -> Decoy -> Move; snow the shovel can be used on Move -> Shovel ->
 * Decoy -> Move. The shovel is offered only where the game's own shovel check will pass at the destination: the
 * terrain sector under the pointer has type 2 (SNOW, the activate 0x4231D0 tests the unit's own sector), and it is
 * revalidated on the commando's own sector after the confirmed arrival (and the "seen" latch). */
static int ground_offer(char *why, unsigned n)
{
    const char *w2 = "";
    if (!g_dctx) { _snprintf(why, n, "contextual terrain actions off"); why[n - 1] = 0; return 0; }
    if (!cec_h2_usable(&w2)) { _snprintf(why, n, "contextual cursor unavailable: %s", w2); why[n - 1] = 0; return 0; }
    return 1;
}

static int ground_here(const cec_snapshot *s, const cec_target *t, char *why, unsigned n)
{
    const char *no = s->state != 2 || s->action ? "the commando is busy (an order or a selected item)"
                     : t->cls_live != CEC_TGT_GROUND ? "not open ground"
                     : t->walk != CEC_WALK_DIRECT ? "the game would move the destination here (not walkable)"
                     : t->cursor_id != CEC_CUR_ARROW_ID ? "the game shows another cursor here (e.g. climbing)" : NULL;
    if (no) { _snprintf(why, n, "%s", no); why[n - 1] = 0; return 0; }
    return 1;
}

static int decoy_offer(const cec_snapshot *s, const cec_target *t, char *why, unsigned n)
{
    if (!ground_offer(why, n)) return 0;
    if (!g_dec_on || !cec_h2_has(CEC_ITEM_DECOY)) { _snprintf(why, n, "no decoy cursor (contextual decoy off)"); why[n - 1] = 0; return 0; }
    if (!cec_move_decoy_check(s, why, n)) return 0;
    return ground_here(s, t, why, n);
}

static int shovel_offer(const cec_snapshot *s, const cec_target *t, char *why, unsigned n)
{
    if (!ground_offer(why, n)) return 0;
    if (!g_shv_on || !cec_h2_has(CEC_ITEM_SHOVEL)) { _snprintf(why, n, "no shovel cursor (contextual shovel off)"); why[n - 1] = 0; return 0; }
    if (!cec_move_shovel_check(s, why, n)) return 0;
    if (!ground_here(s, t, why, n)) return 0;
    if (!t->sector_known || t->sector_type != CEC_SECTOR_SNOW) {
        _snprintf(why, n, "not snow (terrain sector %s): the game's shovel check would refuse",
                  t->sector_known ? cec_sector_type_name(t->sector_type) : "unknown");
        why[n - 1] = 0;
        return 0;
    }
    return 1;
}

/* Stage 6.1: the Sapper's trap and bombs: open ground like the decoy; the game's own slot rules (cec_deploy_check) */
static int deploy_offer(int item, const cec_snapshot *s, const cec_target *t, char *why, unsigned n)
{
    int k = dep_index(item);
    if (!ground_offer(why, n)) return 0;
    if (k < 0 || !g_dep_on[k] || !cec_h2_has(item)) {
        _snprintf(why, n, "no %s cursor (contextual %s off)", pend_name(item), pend_name(item));
        why[n - 1] = 0;
        return 0;
    }
    if (!cec_deploy_check(s, item, why, n)) return 0;
    if (!ground_here(s, t, why, n)) return 0;
    if (item == CEC_ITEM_ZODIAC) {
        /* 6.4 (D148): the game's deploy rule from the clicked point (read-only sector lookup, G.21) */
        char w[160];
        if (!cec_zodiac_here(s->unit, cec_zodiac_held(s->unit), t->wx, t->wy, 0, w, sizeof w)) {
            _snprintf(why, n, "Zodiac: %s", w);
            why[n - 1] = 0;
            return 0;
        }
    }
    return 1;
}

/* Stage 6.2 (D135): the grenade over open ground (ClassAUDisparar: any ground point within the game's 300-unit range;
 * out of range the game shows CUR_NGRANADA and refuses the click itself, G.19.4). A real selection, not pending */
static int grenade_offer(const cec_snapshot *s, const cec_target *t, char *why, unsigned n)
{
    const char *no = !g_gren_on ? "grenade on the ground cycle off"
                     : !g_dctx ? "contextual terrain actions off"
                     : t->cls_live != CEC_TGT_GROUND ? "not open ground"
                     : !item_usable_now(s, CEC_ITEM_GRENADE) ? "no usable grenade (none held, none left or button disabled)"
                     : NULL;
    if (no) { _snprintf(why, n, "%s", no); why[n - 1] = 0; return 0; }
    return 1;
}

static int item_offer(int item, const cec_snapshot *s, const cec_target *t, char *why, unsigned n)
{
    if (item == CEC_ITEM_GRENADE) return grenade_offer(s, t, why, n);
    return item == CEC_ITEM_SHOVEL ? shovel_offer(s, t, why, n)
           : item == CEC_ITEM_DECOY ? decoy_offer(s, t, why, n) : deploy_offer(item, s, t, why, n);
}

/* the terrain cycle of a commando: [0] = Move, then his ground items in wheel order; returns the count (1 = Move only) */
static int terrain_items(const char *token, int items[5])
{
    items[0] = 0;
    if (strcmp(token, CEC_TOKEN_GREEN_BERET) == 0) { items[1] = CEC_ITEM_SHOVEL; items[2] = CEC_ITEM_DECOY; return 3; }
    if (strcmp(token, "ARTIFIC") == 0 && (g_dep_on[0] || g_dep_on[1] || g_dep_on[2] || g_gren_on)) { /* off: his ordinary wheel */
        int n = 1;
        if (g_dep_on[0] || g_dep_on[1] || g_dep_on[2]) {
            items[n++] = CEC_ITEM_TRAP; items[n++] = CEC_ITEM_TIMEBOMB; items[n++] = CEC_ITEM_REMOTEBOMB;
        }
        if (g_gren_on) items[n++] = CEC_ITEM_GRENADE; /* 6.2: last, a deliberate choice (Move stays the default) */
        return n;
    }
    if (strcmp(token, "LANCHERO") == 0 && g_dep_on[3]) { items[1] = CEC_ITEM_ZODIAC; return 2; } /* 6.4: Move <-> Zodiac */
    return 1;
}

/* the pending item is re-evaluated for every pointer evaluation: kept while it is still offered here (e.g. a pending
 * decoy moved from ordinary ground onto snow), else ended (back to Move; never restored when the pointer returns) */
static void decoy_hover(const cec_snapshot *s, const cec_target *t, int gameplay)
{
    if (g_seq.state != CEC_SEQ_PENDING) {
        g_dec_eligible = 0;
        decoy_sync();
        return;
    }
    char why[128] = "";
    int item = g_seq.item;
    g_dec_eligible = gameplay && item_offer(item, s, t, why, sizeof why);
    if (g_dec_eligible) {
        cec_h2_show(item);
        return;
    }
    cec_h2_show(0);
    if (g_seq_origin == ORIGIN_WHEEL) {
        int prev = g_seq.state;
        if (item == CEC_ITEM_SHOVEL) g_shv_left++;
        else if (dep_index(item) >= 0) g_dep_left++;
        else g_dec_left++;
        cec_seq_cancel(&g_seq, item == CEC_ITEM_SHOVEL ? "the pointer left snow the shovel can be used on"
                                                       : "the pointer left open ground");
        cec_log("%s: pending %s ended, back to Move: %s (pointer %d,%d, target %s)", pend_name(item), pend_name(item),
                why, g_applied_x, g_applied_y, cec_target_class_name(t->cls_live));
        seq_log_end(prev);
        decoy_sync();
    }
}

/* returns 1 if the wheel step was the terrain cycle's (consumed), 0 for the ordinary wheel cycle */
static int terrain_wheel(HWND h, const cec_snapshot *s, int steps, DWORD input_time, const char *how)
{
    (void)h;
    int pend = g_seq.state == CEC_SEQ_PENDING && g_seq_origin == ORIGIN_WHEEL;
    int items[5], ni = s->phase == CEC_PH_ALLY ? terrain_items(s->token, items) : 1;
    if (!g_dctx || s->phase != CEC_PH_ALLY || !s->gameplay || ni < 2 ||
        !cec_mode_allows_internal(s->mode, s->net_session, s->flag110))
        return 0;
    /* 6.2: the grenade selected (state 3, no order) counts as the cycle's grenade position */
    int gsel = g_gren_on && s->state == 3 && s->sel_type == CEC_ITEM_GRENADE && !s->action && g_seq.state == CEC_SEQ_IDLE;
    if (!pend && !gsel && (s->state != 2 || s->action || g_seq.state != CEC_SEQ_IDLE)) return 0; /* an item or an order: ordinary wheel */
    cec_target t;
    cec_target_read(&t, 1, g_applied_known, g_applied_x, g_applied_y);
    if (gsel) {
        if (t.cls_live != CEC_TGT_GROUND) return 0; /* the selected grenade over a soldier etc.: the ordinary wheel */
        /* from the grenade every step returns to Move first (its selection undone by the original Deselect, 3 -> 2) */
        wheel_set(h, s, 0, steps, input_time, how, "terrain wheel: Grenade -> Move");
        return 1;
    }
    if (t.cls_live != CEC_TGT_GROUND) {
        if (!pend) return 0; /* not terrain: the ordinary wheel (knife/pistol over a soldier, ...) */
        int prev = g_seq.state, item = g_seq.item;
        cec_seq_cancel(&g_seq, "wheel step off open ground");
        seq_log_end(prev);
        decoy_sync();
        cec_log("terrain wheel %+d%s: pending %s ended (the pointer is not over open ground)", steps, how, pend_name(item));
        return 1;
    }
    /* the cycle: [0] Move, then the commando's ground items (Green Beret: Shovel, Decoy; Sapper: Trap, Time bomb,
     * Remote bomb); items not offered here are skipped */
    char whys[5][128];
    int off[5], eligible[5], cur = 0;
    int pitem = pend ? g_seq.item : 0;
    off[0] = eligible[0] = 1;
    whys[0][0] = 0;
    for (int i = 1; i < ni; i++) {
        whys[i][0] = 0;
        off[i] = item_offer(items[i], s, &t, whys[i], sizeof whys[i]);
        eligible[i] = off[i] || pitem == items[i];
        if (pitem == items[i]) cur = i;
    }
    int next = cec_cycle(ni, eligible, cur, steps);
    unsigned long lag = (unsigned long)(GetTickCount() - input_time);
    if (next < 0 || next == cur) {
        if (!pend) {
            char all[400];
            int at = 0;
            for (int i = 1; i < ni && at < (int)sizeof all - 1; i++) {
                int w = _snprintf(all + at, sizeof all - (size_t)at, "%s%s not offered: %s", i > 1 ? "; " : "",
                                  pend_name(items[i]), whys[i]);
                at = w < 0 ? (int)sizeof all - 1 : at + w;
            }
            all[sizeof all - 1] = 0;
            cec_log("terrain wheel %+d%s: Move only - %s", steps, how, all);
        }
        return 1;
    }
    if (next == 0) {
        int prev = g_seq.state;
        cec_seq_cancel(&g_seq, "the wheel returned to Move");
        cec_log("terrain wheel %+d%s: %s -> Move (%lu ms after the wheel input; pending %s cleared, nothing called)",
                steps, how, pend_Name(pitem), lag, pend_name(pitem));
        seq_log_end(prev);
        decoy_sync();
        return 1;
    }
    int item = items[next];
    if (!off[next]) {
        cec_log("terrain wheel %+d%s: %s not offered: %s", steps, how, pend_name(item), whys[next]);
        return 1;
    }
    if (item == CEC_ITEM_GRENADE) {
        /* 6.2 (D135): a real selection by the original OnCommand; the game's own grenade cursor shows the range and
         * the click is the original throw. A pending item is cleared first (nothing was called for it) */
        if (pend) {
            int prev = g_seq.state;
            cec_seq_cancel(&g_seq, "the wheel moved on to the grenade");
            seq_log_end(prev);
            cec_h2_show(0);
            decoy_sync();
        }
        cec_snapshot s2;
        cec_snapshot_take(&s2);
        char what[96];
        _snprintf(what, sizeof what, "terrain wheel: %s -> Grenade (over open ground; the click is the original throw)",
                  pitem ? pend_Name(pitem) : "Move");
        what[sizeof what - 1] = 0;
        if (wheel_set(h, &s2, CEC_ITEM_GRENADE, steps, input_time, how, what)) g_gren_offered++;
        return 1;
    }
    if (pend) {
        cec_seq_switch(&g_seq, item); /* Shovel <-> Decoy: still DLL state only */
    } else {
        cec_mv_obs o;
        o.lclick = g_ap_l;
        o.rclick = g_ap_r;
        o.other = g_ap_o;
        cec_move_observe(&o);
        if (!cec_seq_arm(&g_seq, &o, item)) {
            cec_log("terrain wheel %+d%s: %s not offered: the sequencer cannot arm (state %d, order %08x, sequencer %s)",
                    steps, how, pend_name(item), o.state, (unsigned)o.order, cec_seq_state_name(g_seq.state));
            return 1;
        }
    }
    g_seq_origin = ORIGIN_WHEEL;
    g_dec_eligible = 1;
    if (item == CEC_ITEM_SHOVEL) g_shv_offered++;
    else if (dep_index(item) >= 0) g_dep_offered++;
    else g_dec_offered++;
    cec_h2_show(item);
    cec_log("terrain wheel %+d%s: %s -> %s (%lu ms after the wheel input): pending %s - DLL state only, panel state %d "
            "unchanged, nothing called; %s cursor shown; the next left click is the original Move and the %s only "
            "after its confirmed arrival", steps, how, pitem ? pend_Name(pitem) : "Move", pend_Name(item), lag,
            pend_name(item), s->state, pend_name(item), item == CEC_ITEM_SHOVEL ? "shovel is used" : item == CEC_ITEM_DECOY ? "decoy is dropped" : "item is put down");
    return 1;
}

static void hand_stats_log(void)
{
    if (g_hand_on || g_carry_pickups || g_carry_suppressed || g_carry_wheel)
        cec_log("hand stats: %lu automatic Hand selections; carrying: %lu pickups seen, %lu carry orders ended, %lu "
                "automatic selections not made while carrying, %lu wheel steps ignored while carrying", g_hand_auto,
                g_carry_pickups, g_carry_ends, g_carry_suppressed, g_carry_wheel);
}

static void move_stats_log(void)
{
    if (!g_mv_on) return;
    const unsigned long *n = g_mv.n_out;
    cec_log("movement stats: %lu Move orders observed (arrived %lu, finish seen late %lu, failed %lu, cancelled %lu, "
            "replaced %lu, missed %lu, lost %lu); logic steps observed %lu, not observed %lu; sequencer: %lu armed, "
            "%lu arrivals confirmed, %lu actions performed, %lu succeeded, %lu ended without action or failed",
            g_mv.n_started, n[CEC_MV_ARRIVED], n[CEC_MV_ARRIVED_LATE], n[CEC_MV_FAILED], n[CEC_MV_CANCELLED],
            n[CEC_MV_REPLACED], n[CEC_MV_MISSED], n[CEC_MV_LOST], g_mv.steps_seen, g_mv.steps_gap, g_seq.n_armed,
            g_seq.n_confirmed, g_seq.n_performed, g_seq.n_succeeded, g_seq.n_cancelled);
    if (g_dctx || cec_h2_was_installed()) {
        unsigned long d, sub, ref;
        cec_h2_stats(&d, &sub, &ref);
        cec_log("decoy stats: %lu offered by the wheel, %lu ended by leaving open ground, %lu clicks refused (decoy "
                "cursor not on screen), %lu camera keys during sequences; H-2: %lu cursor draws, %lu with the decoy "
                "cursor, %lu refused", g_dec_offered, g_dec_left, g_dec_refused_click, g_cam_keys, d,
                cec_h2_item_draws(CEC_ITEM_DECOY), ref);
        if (g_dep_offered || g_dep_left)
            cec_log("ground equipment stats (Sapper): %lu offered by the wheel, %lu ended by leaving open ground; cursor "
                    "draws: trap %lu, time bomb %lu, remote bomb %lu", g_dep_offered, g_dep_left,
                    cec_h2_item_draws(CEC_ITEM_TRAP), cec_h2_item_draws(CEC_ITEM_TIMEBOMB),
                    cec_h2_item_draws(CEC_ITEM_REMOTEBOMB));
        if (g_shv_on || g_shv_offered)
            cec_log("shovel stats: %lu offered by the wheel, %lu ended by leaving snow; %lu cursor draws with the shovel "
                    "cursor (H-2 total %lu); while dug in or digging: %lu wheel steps ignored, %lu automatic selections "
                    "not made", g_shv_offered, g_shv_left, cec_h2_item_draws(CEC_ITEM_SHOVEL), sub, g_buried_wheel,
                    g_buried_auto);
    }
}

/* ------------------------------------------------------------------ Stage 6.4: Combat Modifier (D144)
 * Holding the configured key (CEC_COMBAT_KEY) enters Combat Mode for the selected commando:
 *   press    the default combat weapon (cec_combat_list: first usable entry) is selected through the guarded original
 *            OnCommand (4.3); it never cancels: 2->3, 3->3, and 4->5 over the built-in Goto slot, so an ordinary move
 *            keeps going (runtime F.25);
 *   held     no automatic contextual change (context_tick, K1); the wheel cycles only his usable combat weapons,
 *            whatever the pointer is over; the choice stays while the pointer moves;
 *   release  the weapon the modifier selected (if still selected) goes back to the context as an automatic choice,
 *            so the contextual default returns where the game allows it; anything the player did meanwhile (a click
 *            that armed it, a right-click) keeps its ordinary ownership.
 * Restricted (no weapon is prepared, the original state is kept): carrying, the shovel, an accepted deployment
 * (sequencer clicked/moving/confirmed/performing), an armed non-combat order (conversation, treatment, pickup, ...),
 * an active melee order (knife not positively finished, syringe). Nothing is ever executed, thrown or cancelled.
 * The key itself is neutral for the sequencer (like the camera keys). Names are analyst-assigned. */
static int combat_key_msg(UINT vk, LPARAM l)
{
    if (!g_cm_on) return 0;
    switch (g_cm_vk) {
    case VK_LMENU: return vk == VK_MENU && !(l & (1 << 24));
    case VK_RMENU: return vk == VK_MENU && (l & (1 << 24));
    case VK_LCONTROL: case VK_RCONTROL: return 0;
    default: return vk == (UINT)g_cm_vk;
    }
}

static int is_combat_item(const char *token, int item)
{
    int n = 0;
    const int *l = cec_combat_list(token, &n);
    for (int i = 0; l && i < n; i++)
        if (l[i] == item) return 1;
    return 0;
}

/* NULL = the commando may prepare a combat weapon now; otherwise why not */
static const char *combat_restriction(const cec_snapshot *s, char *buf, unsigned n)
{
    if (s->phase != CEC_PH_ALLY || !s->gameplay || !cec_mode_allows_internal(s->mode, s->net_session, s->flag110))
        return "not single-player gameplay with a commando panel";
    if (cec_int_carrying(s->unit)) return "he carries a body (any item and a click would make him drop it)";
    int dug = 0;
    if (s->unit && cec_move_shovel_phase(s->unit, &dug) >= 0) return dug ? "he is dug in (shovel)" : "he is digging in (shovel)";
    if (g_seq.state != CEC_SEQ_IDLE && g_seq.state != CEC_SEQ_PENDING) {
        _snprintf(buf, n, "an accepted %s deployment is under way (sequencer %s): it is not replaced; the original "
                  "right-click still cancels it", pend_name(g_seq.item), cec_seq_state_name(g_seq.state));
        buf[n - 1] = 0;
        return buf;
    }
    if ((s->state == 4 || s->state == 5) && s->armed_type && s->armed_accion != CEC_ACCION_GOTO) {
        if (!is_combat_item(s->token, s->armed_type)) {
            _snprintf(buf, n, "an armed %s order is active (e.g. conversation, treatment, pickup): kept", item_name(s->armed_type));
            buf[n - 1] = 0;
            return buf;
        }
        if (s->armed_type == CEC_ITEM_CUCHILLO) {
            cec_knife_order o;
            if (cec_int_knife_order(s, &o) && !knife_done(s, &o)) return "an active knife attack (its order is not finished)";
        } else if (s->armed_type == 0x23) {
            return "an active syringe order (no finished verdict is known for it)";
        }
    }
    return NULL;
}

static void combat_usable(const cec_snapshot *s, const int *l, int n, int *usable)
{
    for (int i = 0; i < n && i < CEC_MAX_LIST; i++) usable[i] = item_usable_now(s, l[i]);
}

static int combat_current(const cec_snapshot *s)
{
    return s->sel_type ? s->sel_type : (s->state == 4 || s->state == 5) && s->armed_accion != CEC_ACCION_GOTO ? s->armed_type : 0;
}

/* one selection through the guarded original OnCommand; recorded as an automatic change (never a wheel choice: no
 * target memory, no wheel ownership), so the release can hand it back to the context */
static int combat_select(HWND h, const cec_snapshot *s, int item, const char *what, int qe)
{
    char why[112] = "";
    if (!cec_int_guard(s, h, 0, why, sizeof why)) {
        cec_log("combat: %s -> %s not applied: %s", what, item_name(item), why);
        return 0;
    }
    int called = cec_int_select(s, item, why, sizeof why);
    cec_snapshot b;
    cec_snapshot_take(&b);
    int ok = called && b.sel_type == item;
    cec_view vb;
    cec_int_view(&b, &vb);
    if (g_context) cec_ctx_after_call(&g_ctx, &vb, ok, 0);
    cec_log("combat: %s -> %s (OnCommand; state=%d->%d sel=%s->%s armed=%s order=%s%s)%s%s", what, item_name(item),
            s->state, b.state, item_name(s->sel_type), item_name(b.sel_type), item_name(b.armed_type),
            b.action ? b.action_class : "none", (b.action && b.action == s->action) ? ", same order object, not interrupted" : "",
            ok ? "" : called ? " - NOT applied by the game: state unchanged" : " - not called: ", ok || called ? "" : why);
    if (ok) {
        g_cm.mine = item;
        hover_refresh_request(qe, "the Combat Modifier");
    }
    g_last_skip = -1;
    return ok;
}

static void combat_prepare(HWND h, const cec_snapshot *s)
{
    if (g_cm.prepared) return;
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    if (!state_ready(qe) || g_deferred || g_pending) return; /* after the player's earlier input, in order */
    char buf[160];
    const char *r = combat_restriction(s, buf, sizeof buf);
    if (r) {
        if (strcmp(r, g_cm.blocked) != 0) {
            g_cm_restricted++;
            cec_log("combat: no weapon prepared: %s (state=%d sel=%s armed=%s); retried while the key is held", r,
                    s->state, item_name(s->sel_type), item_name(s->armed_type));
            _snprintf(g_cm.blocked, sizeof g_cm.blocked, "%s", r);
        }
        return;
    }
    char gw[112] = "";
    if (!cec_int_guard(s, h, 0, gw, sizeof gw)) {
        /* e.g. just after a commando switch the panel belongs to him a frame before the engine selects him: retried */
        if (strcmp(gw, g_cm.blocked) != 0) {
            cec_log("combat: waiting: %s", gw);
            _snprintf(g_cm.blocked, sizeof g_cm.blocked, "%s", gw);
        }
        return;
    }
    g_cm.blocked[0] = 0;
    int n = 0, usable[CEC_MAX_LIST];
    const int *l = cec_combat_list(s->token, &n);
    combat_usable(s, l, n, usable);
    int cur = combat_current(s), item = cec_combat_pick(l, n, usable, cur, 0);
    g_cm.prepared = 1;
    if (!item) {
        cec_log("combat: nothing to prepare: %s", cur && is_combat_item(s->token, cur) ? "his default combat weapon is already the current one"
                                                    : "no usable combat weapon (missing, no ammunition or button disabled)");
        return;
    }
    if (combat_select(h, s, item, "the press prepares", qe)) g_cm_prepared++;
}

static void combat_enter(HWND h, const cec_snapshot *s)
{
    memset(&g_cm, 0, sizeof g_cm);
    g_cm.active = 1;
    g_cm.subif = s->subif;
    g_cm_presses++;
    if (s->group) {
        g_cm.group = 1;
        cec_log("combat: %s held: Group Combat Mode ON (several commandos selected); no weapon cycling while grouped",
                g_cm_keyname);
        if (g_seq.state == CEC_SEQ_PENDING) {
            int prev = g_seq.state;
            cec_seq_cancel(&g_seq, "the Combat Modifier was pressed before the destination click");
            seq_log_end(prev);
            decoy_sync();
        }
        group_prepare(h, s);
        return;
    }
    cec_log("combat: %s held: Combat Mode ON for %s (state=%d sel=%s armed=%s order=%s); automatic contextual "
            "selection suspended", g_cm_keyname, s->token, s->state, item_name(s->sel_type), item_name(s->armed_type),
            s->action ? s->action_class : "none");
    if (g_seq.state == CEC_SEQ_PENDING) {
        /* a pending (not yet clicked) equipment action is only a choice: the modifier replaces it */
        int prev = g_seq.state;
        cec_seq_cancel(&g_seq, "the Combat Modifier was pressed before the destination click");
        seq_log_end(prev);
        decoy_sync();
    }
    combat_prepare(h, s);
}

static void combat_exit(HWND h, const cec_snapshot *s, const char *why)
{
    (void)h;
    int mine = g_cm.mine && s->subif == g_cm.subif && s->sel_type == g_cm.mine;
    if (g_context && s->subif == g_cm.subif) cec_ctx_combat_release(&g_ctx, mine);
    cec_log("combat: Combat Mode OFF (%s): %s (state=%d sel=%s armed=%s order=%s)", why,
            mine ? "the weapon it selected goes back to the contextual controls"
                 : g_cm.mine ? "its weapon was used or changed by the player meanwhile: kept with its ordinary ownership"
                             : "it selected nothing", s->state, item_name(s->sel_type), item_name(s->armed_type),
            s->action ? s->action_class : "none");
    g_cm.active = 0;
    g_cm.mine = 0;
    g_ctx_mouse_dirty = 1; /* the context decides again at once */
    if (s->phase == CEC_PH_ALLY && s->gameplay) {
        uint32_t f;
        int q;
        cec_sync_read(&f, &q);
        hover_refresh_request(q, "the Combat Modifier release"); /* the panel's hover verdicts may be stale */
    }
}

/* ---- Stage 6.4 Group Combat Mode (D151, G.22): several commandos selected (the game's group panel). The press uses
 * the game's own group pistol command (OnCommand(5, pistol) on the group panel: every selected member selects his
 * pistol, no cancel, and the game's group pistol mode passes the player's next click on an enemy to every member).
 * The Driver then gets his SMG (the same original command on his panel). No weapon cycling while grouped. All or
 * nothing: if any member cannot prepare a firearm, nothing is prepared (the game passes a group click to every member;
 * an unarmed member would walk to the target). Release: each member's firearm it selected is deselected (3->2, 5->4:
 * an ordinary move goes on) and the group mode is reset with the game's own reset (as on every group reselection). */
static int group_member_ok(const cec_snapshot *g, uint32_t m, cec_snapshot *ms, char *why, unsigned n)
{
#define NO(...) do { _snprintf(why, n, __VA_ARGS__); why[n - 1] = 0; return 0; } while (0)
    *ms = *g;
    cec_snapshot_panel(ms, m);
    if (ms->phase != CEC_PH_ALLY || !ms->unit) NO("a member panel is not a commando panel");
    int cn = 0;
    if (!cec_combat_list(ms->token, &cn)) NO("%s: commando not supported", ms->token);
    cec_view v;
    memset(&v, 0, sizeof v);
    v.gameplay = ms->gameplay; v.ally_panel = 1; v.token = ms->token; v.state = ms->state; v.uflags = ms->uflags;
    v.sel_type = ms->sel_type; v.armed_type = ms->armed_type; v.armed_accion = ms->armed_accion; v.toggle = ms->toggle;
    if (cec_view_guard(&v) != CEC_WHY_OK)
        NO("%s: panel state %d / unit flags 0x%x / highlighted item 0x%x", ms->token, ms->state, (unsigned)ms->uflags,
           (unsigned)ms->toggle);
    if (cec_int_carrying(ms->unit)) NO("%s carries a body", ms->token);
    int dug = 0;
    if (cec_move_shovel_phase(ms->unit, &dug) >= 0) NO("%s is %s (shovel)", ms->token, dug ? "dug in" : "digging in");
    if (g_seq.state != CEC_SEQ_IDLE && g_seq.unit == ms->unit)
        NO("%s: an accepted %s deployment is under way", ms->token, pend_name(g_seq.item));
    if ((ms->state == 4 || ms->state == 5) && ms->armed_type && ms->armed_accion != CEC_ACCION_GOTO)
        NO("%s: an armed %s order is active", ms->token, item_name(ms->armed_type));
    if (ms->sel_type && ms->sel_type != CEC_ITEM_PISTOLA) NO("%s has %s selected", ms->token, item_name(ms->sel_type));
    int disp = 0, ammo = 0;
    for (int i = 0; i < ms->slot_count; i++)
        if (ms->slots[i].type == CEC_ITEM_PISTOLA) disp = ms->slots[i].disponible;
    if (!disp || !cec_int_firearm(ms->unit, CEC_ITEM_PISTOLA, &ammo)) NO("%s has no usable pistol", ms->token);
    return 1;
#undef NO
}

static void group_prepare(HWND h, const cec_snapshot *s)
{
    if (g_cm.prepared) return;
    uint32_t frame;
    int qe;
    cec_sync_read(&frame, &qe);
    if (!state_ready(qe) || g_deferred || g_pending) return;
    char why[160] = "";
    uint32_t m[8];
    int n = cec_int_group_members(s->subif, m, 8);
    if (!cec_int_group_guard(s, h, why, sizeof why) || n < 1) {
        if (n < 1) _snprintf(why, sizeof why, "group member list not readable");
        if (strcmp(why, g_cm.blocked) != 0) {
            cec_log("combat (group): waiting: %s", why);
            _snprintf(g_cm.blocked, sizeof g_cm.blocked, "%s", why);
        }
        return;
    }
    cec_snapshot ms[8];
    for (int i = 0; i < n; i++) {
        if (!group_member_ok(s, m[i], &ms[i], why, sizeof why)) {
            if (strcmp(why, g_cm.blocked) != 0) {
                g_cm_restricted++;
                cec_log("combat (group): no firearms prepared for the group: %s (all or nothing: the game passes a group "
                        "click to every member); retried while the key is held", why);
                _snprintf(g_cm.blocked, sizeof g_cm.blocked, "%s", why);
            }
            return;
        }
    }
    g_cm.blocked[0] = 0;
    g_cm.prepared = 1;
    g_cm.nmem = n;
    memcpy(g_cm.mem, m, sizeof m);
    memset(g_cm.mem_item, 0, sizeof g_cm.mem_item);
    int mode0 = cec_int_group_mode(s->subif), all_pistol = 1;
    for (int i = 0; i < n; i++) all_pistol &= ms[i].sel_type == CEC_ITEM_PISTOLA;
    if (mode0 == 2 && all_pistol) {
        cec_log("combat (group): the group is already in the game's group pistol mode: nothing to prepare");
    } else {
        cec_int_group_pistol(s);
        g_cm.group_set = cec_int_group_mode(s->subif) == 2 && mode0 != 2;
    }
    char list[400] = "";
    size_t len = 0;
    for (int i = 0; i < n; i++) {
        cec_snapshot b = *s;
        cec_snapshot_panel(&b, m[i]);
        int item = b.sel_type;
        if (item == CEC_ITEM_PISTOLA && ms[i].sel_type != CEC_ITEM_PISTOLA) g_cm.mem_item[i] = CEC_ITEM_PISTOLA;
        /* the Driver's group default is his SMG (D151) where he holds a loaded one */
        int disp = 0, ammo = 0;
        for (int k = 0; k < b.slot_count; k++)
            if (b.slots[k].type == 0x20) disp = b.slots[k].disponible;
        if (!strcmp(b.token, "CONDUC") && item == CEC_ITEM_PISTOLA && ms[i].sel_type != CEC_ITEM_PISTOLA && disp &&
            cec_int_firearm(b.unit, 0x20, &ammo)) { /* Stage 6.5: a pistol the player had selected stays */
            cec_int_member_select(s, m[i], 0x20);
            cec_snapshot_panel(&b, m[i]);
            if (b.sel_type == 0x20) g_cm.mem_item[i] = 0x20;
        }
        len += (size_t)_snprintf(list + len, len < sizeof list ? sizeof list - len : 0, "%s%s %d->%d %s", i ? ", " : "",
                                 b.token, ms[i].state, b.state, item_name(b.sel_type));
        if (len >= sizeof list) len = sizeof list - 1;
    }
    list[sizeof list - 1] = 0;
    g_cm_prepared++;
    cec_log("combat (group): the press prepares the group's firearms (the game's group pistol command%s): group mode "
            "%d->%d; %s; the player's click on an enemy is the game's own group attack", g_cm.group_set ? "" : ", already on",
            mode0, cec_int_group_mode(s->subif), list);
    hover_refresh_group("Group Combat Mode");
}

static void group_exit(HWND h, const cec_snapshot *s, const char *why)
{
    char list[400] = "";
    size_t len = 0;
    /* Stage 6.5: like every internal call, only in the foreground (cec_int_guard) */
    int callable = cec_int_group_available() && s->gameplay && cec_mode_allows_internal(s->mode, s->net_session, s->flag110) &&
                   GetForegroundWindow() == h;   /* members' panels; the group reset below also needs its panel current */
    int deferred = 0;
    int armed = 0; /* members whose firearm the player's group click armed: the game's group pistol mode stays */
    for (int i = 0; i < g_cm.nmem; i++) {
        cec_snapshot b = *s;
        cec_snapshot_panel(&b, g_cm.mem[i]);
        if (b.phase == CEC_PH_ALLY && (b.state == 4 || b.state == 5) && b.armed_accion != CEC_ACCION_GOTO &&
            (b.armed_type == CEC_ITEM_PISTOLA || b.armed_type == 0x20))
            armed++;
        const char *what = "kept";
        if (b.phase != CEC_PH_ALLY) what = "panel gone";
        else if (!g_cm.mem_item[i]) what = "nothing of ours";
        else if (b.sel_type != g_cm.mem_item[i] || (b.state != 3 && b.state != 5)) what = "used or changed meanwhile: kept";
        else if (!callable) { what = "the game cannot be called now (menu, pause, background): deselected later"; deferred = 1; }
        else {
            int st = b.state;
            cec_int_member_deselect(g_cm.mem[i]);
            cec_snapshot_panel(&b, g_cm.mem[i]);
            what = st == 5 && b.state == 4 ? "deselected (5->4, his order goes on)" : b.state == 2 ? "deselected (3->2)"
                                                                                             : "Deselect NOT applied";
        }
        len += (size_t)_snprintf(list + len, len < sizeof list ? sizeof list - len : 0, "%s%s %s", i ? ", " : "", b.token, what);
        if (len >= sizeof list) len = sizeof list - 1;
    }
    list[sizeof list - 1] = 0;
    const char *gm = "group mode untouched";
    if (g_cm.group_set && armed) {
        gm = "group pistol mode kept: the group attack armed members' firearms (as after the game's own group attack; "
             "the original right-click ends it)";
    } else if (g_cm.group_set && callable && s->group && s->subif == g_cm.subif) {
        if (cec_int_group_mode(s->subif) == 2) { cec_int_group_reset(s->subif); gm = "group mode reset (the game's own reset)"; }
        else gm = "group mode already off (e.g. the player's right-click)";
    } else if (g_cm.group_set && !callable && s->group && s->subif == g_cm.subif) {
        gm = "group mode reset later (the game cannot be called now)";
        deferred = 1;
    } else if (g_cm.group_set) {
        gm = "group panel no longer current: the game resets its mode when it is selected again";
    }
    cec_log("combat (group): Combat Mode OFF (%s): %s; %s", why, list[0] ? list : "no members", gm);
    g_cm.active = 0;
    g_cm.group = 0;
    if (deferred) {
        uint32_t st = 0;
        int pl;
        cec_move_step(&st, &pl);
        g_cm.cleanup = 1;
        g_cm.cleanup_step = st;
        return; /* members, items and group_set kept for the deferred cleanup */
    }
    g_cm.cleanup = 0;
    g_cm.nmem = 0;
    g_cm.group_set = 0;
    if (s->gameplay) {
        uint32_t f;
        int q;
        cec_sync_read(&f, &q);
        (void)q;
        hover_refresh_group("the Group Combat Mode release");
    }
}

static int group_changed(const cec_snapshot *s)
{
    uint32_t m[8];
    int n = cec_int_group_members(s->subif, m, 8);
    if (!g_cm.prepared) return 0;
    return n != g_cm.nmem || memcmp(m, g_cm.mem, (size_t)(n > 0 ? n : 0) * 4) != 0;
}

/* end of a message pass (CEC_TIMER_CONTEXT), before the context: key state, focus, panel */
static int combat_play(const cec_snapshot *s)
{
    int allow = s->gameplay && cec_mode_allows_internal(s->mode, s->net_session, s->flag110);
    return (s->phase == CEC_PH_ALLY && allow && cec_list_for_token(s->token) != NULL) ||
           (g_grp_on && s->group && allow && cec_int_group_available());
}

/* Stage 6.5: finish a group release the game could not take (menu, pause, background) once the same live group panel
 * with the same members is in front in gameplay again; dropped after a load (loading seen, logic steps went back) or
 * when the selection changed (the game resets its group mode on reselection itself). The calls only ever reach the
 * panels of the current live member list. */
static void group_cleanup_tick(HWND h, const cec_snapshot *s)
{
    if (!g_cm.cleanup || g_cm.active) return;
    uint32_t st = 0, m[8];
    int pl;
    cec_move_step(&st, &pl);
    const char *drop = s->mode == 0x12 /* loading */ ? "a load started" : st < g_cm.cleanup_step ? "the logic steps went back (a load)" : NULL;
    if (!drop && s->gameplay) {
        int n = cec_int_group_members(s->subif, m, 8);
        if (!s->group || s->subif != g_cm.subif || n != g_cm.nmem || memcmp(m, g_cm.mem, (size_t)(n > 0 ? n : 0) * 4) != 0)
            drop = "the selection changed (the game resets its group mode when a group is selected again)";
    }
    if (drop) {
        cec_log("combat (group): deferred release dropped: %s", drop);
        g_cm.cleanup = 0;
        g_cm.nmem = 0;
        g_cm.group_set = 0;
        return;
    }
    if (!s->gameplay || !cec_mode_allows_internal(s->mode, s->net_session, s->flag110) || GetForegroundWindow() != h) return;
    group_exit(h, s, "deferred release: gameplay resumed in front");
}

static void combat_tick(HWND h)
{
    if (!g_cm_on) return;
    cec_snapshot s;
    cec_snapshot_take(&s);
    group_cleanup_tick(h, &s);
    int play = combat_play(&s);
    int fg = GetForegroundWindow() == h, down = GetKeyState(g_cm_vk) < 0;
    if (!down) g_cm.need_up = 0;
    if (g_cm.active) {
        const char *end = !down ? "key released" : !fg ? "game window lost the focus" : !play ? "gameplay left (menu, pause, "
                          "loading, restart or end)" : s.subif != g_cm.subif ? "other selection, or the panel was rebuilt"
                          : g_cm.group && group_changed(&s) ? "the group changed" : NULL;
        if (!end) { if (g_cm.group) group_prepare(h, &s); else combat_prepare(h, &s); return; }
        int switched = down && fg && play;
        if (g_cm.group) group_exit(h, &s, end);
        else combat_exit(h, &s, end);
        if (down && !switched) g_cm.need_up = 1;
        if (!switched) return;
        /* Stage 6.5: the exit may have changed the panels (a member's Deselect): decide on a fresh snapshot */
        cec_snapshot_take(&s);
        play = combat_play(&s);
    }
    if (down && !g_cm.need_up && fg && play) combat_enter(h, &s);
}

/* the wheel while Combat Mode is on (called by wheel_apply after the carrying and shovel guards). 1 = handled */
static int combat_wheel(HWND h, const cec_snapshot *s, int steps, DWORD input_time, const char *how)
{
    if (!g_cm.active) return 0;
    char buf[160];
    const char *r = combat_restriction(s, buf, sizeof buf);
    if (r) {
        g_cm_restricted++;
        cec_log("wheel %+d%s: ignored - Combat Mode: %s", steps, how, r);
        return 1;
    }
    int n = 0, usable[CEC_MAX_LIST];
    const int *l = cec_combat_list(s->token, &n);
    combat_usable(s, l, n, usable);
    int cur = combat_current(s), item = cec_combat_pick(l, n, usable, cur, steps);
    if (!item) {
        cec_log("wheel %+d%s: ignored - Combat Mode: no other usable combat weapon (current %s)", steps, how, item_name(cur));
        return 1;
    }
    char what[96];
    _snprintf(what, sizeof what, "wheel %+d%s (Combat Mode, %lu ms after the wheel input): %s", steps, how,
              (unsigned long)(GetTickCount() - input_time), item_name(cur));
    what[sizeof what - 1] = 0;
    uint32_t f;
    int q;
    cec_sync_read(&f, &q);
    if (combat_select(h, s, item, what, q)) g_cm_wheel++;
    g_cm.prepared = 1;
    return 1;
}

/* ---- Stage 7 camera panning (G.23). Hold the pan key (CEC_PAN_KEY, default Z since D170) with the pointer over the
 * world view: relative mouse motion moves the camera through the game's own camera setter FUN_0061d4d0 (map clamp,
 * pick refresh), at most once per message pass, no inertia: the camera stops when the mouse stops.
 *   press    decided once (cec_pan_decide): over the portraits or the interface, with a mouse button, Alt or Shift held,
 *            or outside single-player gameplay the key stays the game's own for the whole hold (Ctrl+click grouping,
 *            Ctrl+S/L); otherwise the pointer is held where it is (ClipCursor to that point, moved inward out of the
 *            game's edge-scroll band if needed) and its motion is read as raw input (RegisterRawInputDevices while
 *            panning; if the pointer moves anyway, it is re-centred and its motion used instead);
 *   held     no automatic contextual change, no wheel selection, no Combat Mode change; orders go on; the selected or
 *            pending action is kept; clicks and keys still reach the game unchanged (the game's own Ctrl meaning);
 *   release  the clip and the raw input registration are undone; if the camera moved, the context treats it as the
 *            player having moved on (explicit choices stay, automatic ones are decided again for the new target, a
 *            pending equipment action ends only if the ground under the pointer no longer allows it, D99).
 * Focus loss, menus, pause, loading or the end of the mission end panning; a fresh press is needed then. */
static int pan_key_msg(UINT vk, LPARAM l)
{
    if (!g_pan_on) return 0;
    switch (g_pan_vk) {
    case VK_LCONTROL: return vk == VK_CONTROL && !(l & (1 << 24));
    case VK_RCONTROL: return vk == VK_CONTROL && (l & (1 << 24));
    case VK_CONTROL: return vk == VK_CONTROL;
    default: return vk == (UINT)g_pan_vk;
    }
}

static int pan_raw_register(HWND h, int on)
{
    RAWINPUTDEVICE d;
    d.usUsagePage = 1; /* generic desktop */
    d.usUsage = 2;     /* mouse */
    d.dwFlags = on ? 0 : RIDEV_REMOVE;
    d.hwndTarget = on ? h : NULL;
    if (!RegisterRawInputDevices(&d, 1, sizeof d)) {
        cec_log("camera panning: raw mouse input %s FAILED (error %lu)", on ? "registration" : "removal",
                (unsigned long)GetLastError());
        if (!on) g_pan_raw_reg = 0;
        return 0;
    }
    g_pan_raw_reg = on;
    return 1;
}

/* WM_INPUT (only while registered: the one-time probe, then while panning); the message is passed on unchanged */
static void pan_raw_input(HWND h, LPARAM l)
{
    RAWINPUT ri;
    UINT sz = sizeof ri;
    if (GetRawInputData((HRAWINPUT)l, RID_INPUT, &ri, &sz, sizeof(RAWINPUTHEADER)) == (UINT)-1 ||
        ri.header.dwType != RIM_TYPEMOUSE || (ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
        return; /* absolute devices (tablets, remote desktops): the pointer fallback is used */
    long dx = ri.data.mouse.lLastX, dy = ri.data.mouse.lLastY;
    if (!dx && !dy) return;
    if (!g_pan_raw_ok) {
        g_pan_raw_ok = 1;
        cec_log("camera panning: relative raw mouse input available (the pointer is held while panning)");
        if (!g_pan.active) pan_raw_register(h, 0); /* probe done: registered again only while panning */
    }
    if (g_pan.active) {
        g_pan.rdx += dx;
        g_pan.rdy += dy;
        g_pan.raw_msgs++;
        g_pan.raw_seen = 1;
    }
}

static void pan_screen(int *w, int *h)
{
    uint32_t p = 0;
    int32_t v[2] = {0, 0};
    *w = 640;
    *h = 480;
    if (cec_read(0x007B72E4u, &p, 4) && p && cec_read(p + 0x2C, v, 8) && v[0] >= 320 && v[0] <= 4096 && v[1] >= 200 &&
        v[1] <= 4096) {
        *w = v[0];
        *h = v[1];
    }
}

static int pan_play(const cec_snapshot *s)
{
    return s->gameplay && cec_mode_allows_internal(s->mode, s->net_session, s->flag110);
}

/* the move-camera cursor (H-2 extension): only while the pointer is held (raw input + ClipCursor), since a moving
 * pointer is redrawn by the game's mouse-move path, which keeps its own cursor (no flicker between the two) */
static void pan_cursor(int on)
{
    if (!on) {
        if (cec_h2_pan_on_screen() || g_pan_cur_state > 0) cec_h2_pan_show(0, NULL);
        return;
    }
    if (!g_pan_cur_req || !g_pan.clipped) return;
    if (!g_pan_cur_state) {
        char why[160];
        g_pan_cur_state = cec_h2_pan_prepare(why, sizeof why) ? 1 : -1;
        cec_log("camera panning cursor: %s (%s)", g_pan_cur_state > 0 ? "the game's own move-camera cursor while panning"
                                                                       : "NOT available, the current cursor stays", why);
    }
    if (g_pan_cur_state < 0) return;
    static const int32_t clip[4] = {2, 47, 610, 433}; /* the world view below the top band (G.23) */
    cec_h2_pan_show(1, clip);
}

/* Left/right clicks while panning are held back from the game (approved narrow exception, 2026-12-22): the press
 * and its own release, also when the release comes after the end of panning. The game takes mouse buttons only as
 * messages 0x201-0x206 (FUN_00640530) and polls no button with GetKeyState (G.23.4), so a held-back pair leaves no
 * trace. Nothing is replayed. A press the game saw keeps its release. Returns 1 if the message is held back. */
static int pan_click_filter(UINT m, LPARAM l)
{
    unsigned bit;
    int down;
    switch (m) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: bit = 1; down = 1; break;
    case WM_LBUTTONUP: bit = 1; down = 0; break;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: bit = 2; down = 1; break;
    case WM_RBUTTONUP: bit = 2; down = 0; break;
    default: return 0;
    }
    const char *b = bit == 1 ? "left" : "right";
    if (down) {
        if (g_pan.active && g_pan_clicks_req) {
            g_pan_btn_held |= bit;
            g_pan_sup_down++;
            cec_log("camera panning: %s %s at (%d,%d) held back from the game (no command while panning)", b,
                    m == WM_LBUTTONDBLCLK || m == WM_RBUTTONDBLCLK ? "double-click" : "press", (int)(short)LOWORD(l),
                    (int)(short)HIWORD(l));
            return 1;
        }
        if (g_pan_btn_held & bit) {
            g_pan_btn_held &= ~bit; /* its release went elsewhere (focus loss): this fresh press is the game's own */
            cec_log("camera panning: the held-back %s press had no release here; this new press goes to the game", b);
        }
        return 0;
    }
    if (g_pan_btn_held & bit) {
        g_pan_btn_held &= ~bit;
        g_pan_sup_up++;
        cec_log("camera panning: %s release held back (its press was held back%s)", b, g_pan.active ? "" : ", panning has ended");
        return 1;
    }
    return 0;
}

/* after the DLL moved the pointer (SetCursorPos) the game is told where it is now: one WM_MOUSEMOVE at that point
 * through the original window procedure (the delivery path of the hot keys, Stage 3). Wine does not report the DLL's
 * own warp as a mouse move, so without it the game would keep the old pointer: at the screen edge its own edge
 * scroll would run for the whole hold (runtime, Stage 7 tests). A pointer position only: no click, no key */
static void pan_tell_game(HWND h, POINT screen)
{
    POINT c = screen;
    ScreenToClient(h, &c);
    WPARAM w = 0;
    if (GetKeyState(VK_CONTROL) < 0) w |= MK_CONTROL;
    if (GetKeyState(VK_SHIFT) < 0) w |= MK_SHIFT;
    if (GetKeyState(VK_LBUTTON) < 0) w |= MK_LBUTTON;
    if (GetKeyState(VK_RBUTTON) < 0) w |= MK_RBUTTON;
    if (GetKeyState(VK_MBUTTON) < 0) w |= MK_MBUTTON;
    CallWindowProcA(g_orig, h, WM_MOUSEMOVE, w, MAKELPARAM((short)c.x, (short)c.y));
}

static void pan_begin(HWND h, int cx, int cy, const cec_camera *c)
{
    int w, hh, ax, ay;
    pan_screen(&w, &hh);
    int inward = cec_pan_anchor(cx, cy, w, hh, &ax, &ay);
    POINT a = {ax, ay};
    ClientToScreen(h, &a);
    memset(&g_pan, 0, sizeof g_pan);
    g_pan.active = 1;
    g_pan.anchor = a;
    g_pan.x0 = c->x;
    g_pan.y0 = c->y;
    g_pan_holds++;
    if (inward) {
        SetCursorPos(a.x, a.y);
        pan_tell_game(h, a);
    }
    const char *how = "pointer re-centring (CEC_PAN_INPUT=pointer)";
    if (g_pan_raw_req) {
        if (g_pan_raw_ok && (g_pan_raw_reg || pan_raw_register(h, 1))) {
            RECT old, vs, r = {a.x, a.y, a.x + 1, a.y + 1};
            vs.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
            vs.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
            vs.right = vs.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
            vs.bottom = vs.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
            g_pan.old_full = !GetClipCursor(&old) || EqualRect(&old, &vs);
            g_pan.old_clip = old;
            g_pan.clipped = ClipCursor(&r) != 0;
            how = g_pan.clipped ? "raw mouse input, pointer held (ClipCursor)" : "raw mouse input, pointer re-centring (ClipCursor refused)";
        } else {
            how = g_pan_raw_ok ? "pointer re-centring (raw input registration failed)"
                               : "pointer re-centring (no relative raw mouse input seen yet)";
        }
    }
    cec_log("camera panning ON (%s held over the world view at %d,%d%s): %s; camera %.0f,%.0f (viewport %dx%d, scale "
            "%.2f); automatic contextual selection, the wheel and Combat Mode changes suspended", g_pan_keyname, cx, cy,
            inward ? ", pointer moved inward out of the edge-scroll band" : "", how, c->x, c->y, c->vw, c->vh, c->zoom);
    g_pan.sup0 = g_pan_sup_down;
    g_pan.cur0 = cec_h2_pan_draws();
    g_pan.rd0 = cec_h2_pan_redraws(&g_pan.rde0, NULL);
    pan_cursor(1);
}

static void pan_end(HWND h, const char *why)
{
    if (!g_pan.active) return;
    pan_cursor(0);
    if (g_pan.clipped) ClipCursor(g_pan.old_full ? NULL : &g_pan.old_clip);
    if (g_pan_raw_reg) pan_raw_register(h, 0);
    cec_camera c;
    char now[48];
    if (cec_int_camera_read(&c) && c.cur) _snprintf(now, sizeof now, "%.0f,%.0f", c.x, c.y);
    else _snprintf(now, sizeof now, "(the view is gone)");
    now[sizeof now - 1] = 0;
    unsigned long rd_empty = 0, rd = cec_h2_pan_redraws(&rd_empty, NULL);
    cec_log("camera panning OFF (%s): %lu camera step(s), camera %.0f,%.0f -> %s; raw messages %lu, pointer "
            "re-centred %lu time(s), steps refused %lu%s%s%s; presses held back %lu, move-camera cursor draws %lu "
            "(mouse-move redraws %lu, none drawn %lu)", why,
            g_pan.steps, g_pan.x0, g_pan.y0, now, g_pan.raw_msgs, g_pan.recentred, g_pan.refused,
            g_pan.refused ? " (last: " : "", g_pan.refused ? g_pan.refusal : "", g_pan.refused ? ")" : "",
            g_pan_sup_down - g_pan.sup0, cec_h2_pan_draws() - g_pan.cur0, rd - g_pan.rd0, rd_empty - g_pan.rde0);
    static int s_rd_logged;
    if (rd && !s_rd_logged) {
        int32_t sm[8];
        cec_h2_pan_redraws(NULL, sm);
        s_rd_logged = 1;
        cec_log("camera panning cursor: first mouse-move redraw while panning: game rectangle %d,%d %dx%d in the "
                "temporary buffer (width %d), box on screen %d,%d; move-camera image drawn %d px wide inside it",
                (int)sm[0], (int)sm[1], (int)sm[2], (int)sm[3], (int)sm[6], (int)sm[4], (int)sm[5], (int)sm[7]);
    }
    g_pan.active = 0;
    g_pan.clipped = 0;
    if (g_pan.moved) cec_ctx_pointer_moved(&g_ctx); /* the world under the pointer changed by the player's own action */
    g_ctx_mouse_dirty = 1;
    cec_snapshot s;
    cec_snapshot_take(&s);
    if (s.phase == CEC_PH_ALLY && pan_play(&s) && g_context) {
        uint32_t f;
        int q;
        cec_sync_read(&f, &q);
        hover_refresh_request(q, "the end of camera panning"); /* the panel's hover verdicts may be stale */
    }
}

static void pan_apply(HWND h)
{
    POINT p;
    long pdx = 0, pdy = 0;
    if (GetCursorPos(&p) && (p.x != g_pan.anchor.x || p.y != g_pan.anchor.y)) {
        pdx = p.x - g_pan.anchor.x;
        pdy = p.y - g_pan.anchor.y;
        SetCursorPos(g_pan.anchor.x, g_pan.anchor.y); /* keeps it out of the edge-scroll band */
        pan_tell_game(h, g_pan.anchor);
        g_pan.recentred++;
    }
    long dx = g_pan.raw_seen ? g_pan.rdx : pdx, dy = g_pan.raw_seen ? g_pan.rdy : pdy;
    g_pan.rdx = g_pan.rdy = 0;
    if (!dx && !dy) return;
    cec_camera c;
    cec_snapshot s;
    char why[96] = "the camera could not be read";
    float mx, my;
    cec_snapshot_take(&s);
    int ok = cec_int_camera_read(&c);
    if (ok) {
        cec_pan_delta(&g_pan_cfg, dx, dy, c.zoom, &mx, &my);
        ok = cec_int_camera_set(&s, h, &c, c.x + mx, c.y + my, why, sizeof why);
    }
    if (!ok) {
        g_pan.refused++;
        if (strcmp(why, g_pan.refusal)) {
            cec_log("camera panning: step refused: %s", why);
            memcpy(g_pan.refusal, why, sizeof g_pan.refusal);
            g_pan.refusal[sizeof g_pan.refusal - 1] = 0;
        }
        return;
    }
    if (!g_pan.steps)
        cec_log("camera panning: first step %+ld,%+ld (%s) -> camera %+.1f,%+.1f", dx, dy, g_pan.raw_seen ? "raw" : "pointer",
                mx, my);
    g_pan.steps++;
    g_pan.moved = 1;
}

static void pan_tick(HWND h)
{
    if (!g_pan_on) return;
    int down = GetKeyState(g_pan_vk) < 0, fg = GetForegroundWindow() == h;
    if (!down) {
        if (g_pan.active) pan_end(h, "key released");
        g_pan.need_up = g_pan.native = g_pan.pending = g_pan.waiting = 0;
        return;
    }
    cec_snapshot s;
    cec_snapshot_take(&s);
    int play = pan_play(&s);
    cec_camera c;
    int cam = cec_int_camera_read(&c) && c.cur;
    uint32_t st = 0;
    int stp = 0;
    cec_move_step(&st, &stp);
    if (g_pan.active) {
        const char *end = !fg ? "the game window lost the focus" : !play ? "gameplay left (menu, pause, loading, restart or end)"
                          : !cam ? "the world view changed (load or restart)"
                          : st < g_pan.step ? "the logic steps went back (a saved game was loaded)" : NULL;
        g_pan.step = st;
        if (end) {
            pan_end(h, end);
            g_pan.need_up = 1;
            return;
        }
        pan_apply(h);
        return;
    }
    if (g_pan.need_up || g_pan.native) return;
    if (!g_pan.pending) {
        g_pan.pending = 1;
        g_pan.press_tick = GetTickCount();
    }
    POINT p = {0, 0};
    GetCursorPos(&p);
    ScreenToClient(h, &p);
    int32_t wm[2] = {0, 0};
    cec_pan_press pr;
    memset(&pr, 0, sizeof pr);
    pr.play = play;
    pr.foreground = fg;
    pr.button_held = GetKeyState(VK_LBUTTON) < 0 || GetKeyState(VK_RBUTTON) < 0 || GetKeyState(VK_MBUTTON) < 0;
    int ctrl_is_key = g_pan_vk == VK_LCONTROL || g_pan_vk == VK_RCONTROL || g_pan_vk == VK_CONTROL;
    pr.other_modifier = GetKeyState(VK_MENU) < 0 || GetKeyState(VK_SHIFT) < 0 || (!ctrl_is_key && GetKeyState(VK_CONTROL) < 0);
    pr.cx = p.x;
    pr.cy = p.y;
    pan_screen(&pr.w, &pr.h);
    pr.world_known = cec_read(CEC_VA_MOUSE_OBJ + CEC_MO_CLIENT, wm, 8);
    pr.world_x = wm[0] + 2;
    pr.world_y = wm[1] + 2;
    pr.applied_known = g_applied_known;
    pr.applied_x = g_applied_x;
    pr.applied_y = g_applied_y;
    pr.moved_ms = GetTickCount() - g_ctx_move_tick;
    pr.waited_ms = GetTickCount() - g_pan.press_tick;
    int d = cec_pan_decide(&pr);
    /* the render manager's current view follows the pointer (over the interface it is not the world view): checked
     * only once the pointer is known to be over the world view */
    if (d == CEC_PAN_ENGAGE && !cam) d = pr.waited_ms < CEC_PAN_WAIT_MS ? CEC_PAN_WAIT : CEC_PAN_NO_VIEW;
    if (d == CEC_PAN_WAIT) return;
    if (d == CEC_PAN_NOT_APPLIED || d == CEC_PAN_NO_VIEW) {
        /* no definite answer: the game has not applied a pointer over the world view (an open knapsack, the side
         * panel, or a pointer the game has not seen move since the focus came back). The hold keeps waiting:
         * panning starts as soon as the game applies the pointer over the world view; until then nothing changes */
        if (!g_pan.waiting)
            cec_log("camera panning: %s pressed at %d,%d: waiting - %s; panning starts once the game applies the pointer "
                    "over the world view", g_pan_keyname, (int)p.x, (int)p.y, cec_pan_why(d));
        g_pan.waiting = 1;
        return;
    }
    g_pan.pending = 0;
    if (d != CEC_PAN_ENGAGE) {
        g_pan.native = 1;
        g_pan_natives++;
        cec_log("camera panning: %s pressed at %d,%d: not panning, the key stays the game's own for this hold: %s",
                g_pan_keyname, (int)p.x, (int)p.y, cec_pan_why(d));
        return;
    }
    if (g_seq.state == CEC_SEQ_PENDING)
        cec_log("camera panning: the pending %s is kept while panning (decided again at the release)", pend_name(g_seq.item));
    if (abs(pr.world_x - pr.cx) > 2 || abs(pr.world_y - pr.cy) > 2)
        cec_log("camera panning: %s pressed during mouse motion: the game had applied the pointer at %d,%d (now at %d,%d, "
                "%lu ms after the press, last pointer move %lu ms ago)", g_pan_keyname, pr.applied_x, pr.applied_y,
                (int)p.x, (int)p.y, (unsigned long)pr.waited_ms, (unsigned long)pr.moved_ms);
    pan_begin(h, (int)p.x, (int)p.y, &c);
    g_pan.step = st;
}

static LRESULT CALLBACK cec_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_INPUT) {
        /* Stage 7: raw mouse motion (registered only for the one-time probe and while panning); passed on unchanged */
        pan_raw_input(h, l);
        return CallWindowProcA(g_orig, h, m, w, l);
    }
    if (m >= WM_LBUTTONDOWN && m <= WM_RBUTTONDBLCLK && pan_click_filter(m, l)) return 0;
    if (g_auto_undisplayed || !g_auto_drawn_tick) {
        /* Stage 4.4 measurement (F.13): the frame after the change resolves the new cursor record, but the game draws
         * the cursor shape one frame later; the new shape is on screen once the frame after that has started */
        uint32_t f;
        int q;
        cec_sync_read(&f, &q);
        if (f != g_auto_frame) g_auto_undisplayed = 0;
        if (g_auto_tick && !g_auto_drawn_tick && f - g_auto_frame >= 2u && f - g_auto_frame < 0x80000000u)
            g_auto_drawn_tick = GetTickCount();
    }
    if (g_context || g_target_diag || g_timing_diag || g_pan_on) {
        /* before the game's window procedure sees this message: an empty input queue means every earlier input
         * has been applied, including the pointer position (F.8). Stage 8.2: camera panning uses the applied
         * position too (a press during continuous mouse motion), also with the contextual selection off */
        uint32_t f;
        int q;
        cec_sync_read(&f, &q);
        if (q) {
            g_qnonmove = 0;
            g_applied_known = g_mouse_known;
            g_applied_x = g_mouse_x;
            g_applied_y = g_mouse_y;
        }
        if (g_timing_diag) timing_marks(m, q);
        if (g_context || g_target_diag || g_timing_diag) pres_track();
    }
    if ((m >= WM_KEYFIRST && m <= WM_KEYLAST) || (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST && m != WM_MOUSEMOVE))
        g_qnonmove = 1;
    WNDPROC orig = g_orig;
    if (!g_timer_on) {
        g_timer_on = SetTimer(h, CEC_TIMER, 100, NULL) != 0;
        cec_log("game thread: first message on subclassed window (tid=%lu), monitor timer %s",
                (unsigned long)GetCurrentThreadId(), g_timer_on ? "on" : "FAILED");
        if (g_target_diag)
            cec_log("target diagnostics timer %s", SetTimer(h, CEC_TIMER_TARGET, 50, NULL) ? "on (50 ms)" : "FAILED");
        cec_int_set_thread(GetCurrentThreadId());
        if (g_internal && !cec_int_available()) g_internal = 0;
        if (!g_internal && g_context) {
            g_context = 0;
            cec_log("automatic contextual selection off (needs the internal selection functions)");
        }
        if (g_k1 && (!g_context || !cec_int_k1_available())) {
            g_k1 = 0;
            cec_log("K1 off (needs automatic contextual selection and the verified K1 functions)");
        }
        if (g_h1_req) cec_h1_install(); /* game thread: the patched call runs only on this thread */
        /* Stage 8.1: camera panning does not need the automatic contextual selection; it runs on the same timer */
        if (g_pan_on && !cec_int_camera_available()) g_pan_on = 0;
        if (g_pan_on && g_pan_raw_req && pan_raw_register(h, 1))
            cec_log("camera panning: probing for relative raw mouse input (registered until the first mouse motion)");
        if (g_context || g_pan_on)
            cec_log("%s timer %s", g_context ? "automatic contextual selection" : "camera panning (contextual selection off)",
                    SetTimer(h, CEC_TIMER_CONTEXT, 15, NULL) ? "on (15 ms, end of each message pass)" : "FAILED");
        cec_mv_init(&g_mv);
        cec_seq_init(&g_seq, GetDoubleClickTime());
        if (!cec_move_observer_verified()) g_mv_on = 0;
        int seq_ok = g_mv_on && g_context && cec_move_decoy_verified();
        int shv_code = g_mv_on && g_context && g_sctx_req && cec_move_shovel_verified();
        if (g_seq_on && !seq_ok) {
            g_seq_on = 0;
            cec_log("CEC_SEQ_DECOY: sequencer test arming off (needs the movement observer, automatic contextual "
                    "selection and the verified decoy code)");
        }
        if (g_seq_on || (g_test_hooks && seq_ok)) g_seq_arm_msg = RegisterWindowMessageA("CEC_SEQ_ARM_DECOY");
        /* Stage 5.3-5.4: the contextual decoy needs its cursor; without H-2 and the artwork it is not offered */
        /* Stage 5.5: the same for the shovel; each item needs its own cursor and verified code */
        g_dctx = g_dec_on = g_shv_on = 0;
        /* Stage 8.1: the move-camera cursor needs H-2 only, not the contextual terrain actions or their artwork */
        int pan_cur = g_pan_on && g_pan_cur_req && g_pan_raw_req && g_h2_req;
        if (pan_cur && !g_dctx_req) cec_h2_install(NULL, 0, NULL, 1);
        if (g_dctx_req && g_h2_req) {
            const char *no = !seq_ok ? "needs the movement observer, automatic contextual selection and the verified decoy code"
                             : !g_art_ok ? "the decoy cursor artwork could not be composed (see above)" : NULL;
            const char *no_s = !g_sctx_req ? "CEC_SHOVEL_CONTEXT=0"
                               : !seq_ok ? "needs the movement observer, automatic contextual selection and the verified decoy code"
                               : !shv_code ? "the shovel code could not be verified"
                               : !g_art_shovel_ok ? "the shovel cursor artwork could not be composed (see above)" : NULL;
            if (no) cec_log("contextual decoy OFF: %s", no);
            if (no_s) cec_log("contextual shovel OFF: %s", no_s);
            cec_h2_item it[2 + N_DEP] = {{CEC_ITEM_DECOY, no ? NULL : &g_decoy_art}, {CEC_ITEM_SHOVEL, no_s ? NULL : &g_shovel_art}};
            /* Stage 6.1: the Sapper's trap and bombs, each with its own verified code and cursor */
            const uint16_t *dlut = NULL;
            for (int k = 0; k < N_DEP; k++) {
                const char *no_d = !g_depctx_req ? "CEC_DEPLOY_CONTEXT=0"
                                   : k_dep_items[k] == CEC_ITEM_ZODIAC && !g_zodctx_req ? "CEC_ZODIAC_CONTEXT=0"
                                   : !seq_ok ? "needs the movement observer, automatic contextual selection and the verified decoy code"
                                   : !cec_deploy_verified(k_dep_items[k]) ? "its code could not be verified"
                                   : !g_art_dep_ok[k] ? "its cursor artwork could not be composed (see above)" : NULL;
                if (no_d) cec_log("contextual %s OFF: %s", pend_name(k_dep_items[k]), no_d);
                it[2 + k].item = k_dep_items[k];
                it[2 + k].cur = no_d ? NULL : &g_dep_art[k];
                if (!no_d && !dlut) dlut = g_cursor_lut_dep[k];
            }
            const uint16_t *lut = !no ? g_cursor_lut : !no_s ? g_cursor_lut2 : dlut;
            if ((lut || pan_cur) && cec_h2_install(it, 2 + N_DEP, lut, pan_cur) && lut) {
                g_dctx = 1;
                g_dec_on = !no && cec_h2_has(CEC_ITEM_DECOY);
                g_shv_on = !no_s && cec_h2_has(CEC_ITEM_SHOVEL);
                for (int k = 0; k < N_DEP; k++) g_dep_on[k] = it[2 + k].cur && cec_h2_has(k_dep_items[k]);
            }
            if (g_dec_on)
                cec_log("contextual decoy ON (Green Beret): over open ground the wheel cycles Move <-> Decoy; "
                        "CEC_DECOY_CONTEXT=0 disables it");
            if (g_shv_on)
                cec_log("contextual shovel ON (Green Beret): over snow the shovel can be used on, the wheel cycles Move -> "
                        "Shovel -> Decoy -> Move; CEC_SHOVEL_CONTEXT=0 disables only the shovel");
            if (g_dep_on[0] || g_dep_on[1] || g_dep_on[2])
                cec_log("contextual ground equipment ON (Sapper): over open ground the wheel cycles Move -> %s%s%s-> Move "
                        "(items he holds and can use); placed by the game's own action after the confirmed arrival; "
                        "remote detonation stays the original A; CEC_DEPLOY_CONTEXT=0 disables it",
                        g_dep_on[0] ? "Trap " : "", g_dep_on[1] ? "Time bomb " : "", g_dep_on[2] ? "Remote bomb " : "");
        }
        /* Stage 5.6: the contextual Hand needs the automatic contextual selection (verified internal functions) */
        if (g_hand_on && !(g_context && g_internal && cec_int_available())) {
            g_hand_on = 0;
            cec_log("contextual Hand OFF: needs automatic contextual selection (the verified internal functions)");
        } else if (g_hand_on) {
            cec_log("contextual Hand ON (Green Beret): over a body the original Hand picks up (the game's own body finder "
                    "FUN_00598360 rule, visible bodies outside buildings, not carried) the Hand is selected; the click is "
                    "the original pickup; over his deployed decoy (the Hand's own element test) the Hand retrieves it; while "
                    "carrying, no automatic or wheel selection; CEC_HAND_CONTEXT=0 disables the Hand");
        }
    }
    move_tick(); /* Stage 5.1: one observation per logic step, between two logic steps */
    decoy_sync();
    if (g_pending || g_user_seen) {
        /* start of a message, before the game's window procedure sees it: an empty input queue means
         * everything handed to the game earlier has been applied (F.8) */
        uint32_t frame;
        int qe;
        cec_sync_read(&frame, &qe);
        state_ready(qe);
        if (g_pending) {
            cec_snapshot s;
            cec_snapshot_take(&s);
            resolve_pending(&s, frame, qe);
        }
    }
    if (g_deferred) try_flush(h); /* before this message: keeps wheel steps ahead of newer input */
    if (g_target_diag && g_selchange_queued) {
        uint32_t frame;
        int qe;
        cec_sync_read(&frame, &qe);
        if (qe) g_selchange_queued = 0; /* everything queued earlier has been applied */
    }
    if (g_test_stats_msg && m == g_test_stats_msg) {
        ctx_stats_log();
        move_stats_log();
        hand_stats_log();
        return 0;
    }
    if (g_test_blind_msg && m == g_test_blind_msg) {
        uint32_t st;
        int pl;
        cec_move_step(&st, &pl);
        g_test_blind_until = st + (uint32_t)w;
        cec_log("test: movement observer blind for %u logic steps (from step %lu)", (unsigned)w, (unsigned long)st);
        return 0;
    }
    if (g_seq_arm_msg && m == g_seq_arm_msg) {
        seq_arm_message(w);
        return 0;
    }
    move_input(m, w, l); /* counts the player's input and tells the sequencer; the message is passed on unchanged */
    if (g_test_mem_msg && m == g_test_mem_msg) {
        cec_ctx_remember(&g_ctx, (uint32_t)w, 0x7E57u, 1, CEC_ITEM_PISTOLA);
        cec_log("test: target memory entry for %08x (id 0x7e57) inserted (%d entries)", (unsigned)w,
                cec_ctx_memory_count(&g_ctx));
        return 0;
    }
    if (g_test_select_msg && m == g_test_select_msg) {
        /* CEC_TEST_HOOKS=1 only, Stage 4.2 experiment E3: one immediate internal item selection */
        cec_snapshot a, b;
        char why[96];
        cec_snapshot_take(&a);
        int called = cec_exp_select_item((int)w, why, sizeof why);
        cec_snapshot_take(&b);
        cec_log("test hook E3: internal select %s %s (%s): before state=%d sel=%s armed=%s order=%s(%08x) -> after "
                "state=%d sel=%s armed=%s order=%s(%08x)", item_name((int)w), called ? "CALLED" : "refused", why,
                a.state, item_name(a.sel_type), item_name(a.armed_type), a.action ? a.action_class : "none",
                (unsigned)a.action, b.state, item_name(b.sel_type), item_name(b.armed_type),
                b.action ? b.action_class : "none", (unsigned)b.action);
        return 0;
    }
    if (g_test_desel_msg && m == g_test_desel_msg) {
        /* CEC_TEST_HOOKS=1 only, Stage 4.2 experiment E2: one internal Deselect, panel state 5 only */
        cec_snapshot a, b;
        char why[96];
        cec_snapshot_take(&a);
        int called = cec_exp_deselect_state5(why, sizeof why);
        cec_snapshot_take(&b);
        cec_log("test hook E2: internal Deselect %s (%s): before state=%d sel=%s armed=%s order=%s(%08x) -> after "
                "state=%d sel=%s armed=%s order=%s(%08x)", called ? "CALLED" : "refused", why, a.state,
                item_name(a.sel_type), item_name(a.armed_type), a.action ? a.action_class : "none", (unsigned)a.action,
                b.state, item_name(b.sel_type), item_name(b.armed_type), b.action ? b.action_class : "none",
                (unsigned)b.action);
        return 0;
    }
    if (g_test_msg && m == g_test_msg) {
        /* CEC_TEST_HOOKS=1 only: deliver item type l's hot key w as if the wheel had chosen it, so tests
         * can provoke a selection the game refuses and check that wheel input recovers */
        uint32_t frame;
        int qe;
        cec_snapshot s;
        cec_snapshot_take(&s);
        cec_sync_read(&frame, &qe);
        send_hotkey(h, (char)w);
        cec_log("test hook: forced key %c for %s (state=%d sel=%s armed=%s)", (char)w, item_name((int)l), s.state,
                item_name(s.sel_type), item_name(s.armed_type));
        g_pending = (int)l;
        g_pending_tick = GetTickCount();
        g_pending_frame = frame;
        g_pending_subif = s.subif;
        return 0;
    }
    switch (m) {
    case WM_TIMER:
        if (w == CEC_TIMER) {
            if (!g_context) hover_refresh_tick(h); /* wheel-only mode: no context timer */
            monitor_tick();
            return 0;
        }
        if (w == CEC_TIMER_TARGET) {
            if (g_target_diag) target_tick();
            return 0;
        }
        if (w == CEC_TIMER_CONTEXT) {
            if (g_seq.state == CEC_SEQ_CONFIRMED) seq_perform(h);
            pan_tick(h);                                  /* Stage 7: before Combat Mode (panning has priority) */
            if (g_context && !g_pan.active) combat_tick(h); /* held Combat Mode is frozen while panning, not ended */
            if (g_context) context_tick(h);
            return 0;
        }
        if (w == CEC_TIMER_DEFER) {
            if (!g_deferred) KillTimer(h, CEC_TIMER_DEFER);
            return 0; /* try_flush already ran above */
        }
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        /* our own hot keys go straight to the original procedure and never arrive here */
        UINT vk = (UINT)w & 0xff;
        if (is_selection_key(vk, l) && !combat_key_msg(vk, l) && !pan_key_msg(vk, l)) { /* the Combat Modifier and pan keys never select */
            note_user_input("key", vk);
            g_selchange_queued = 1;
        }
        break;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
        if (g_timing_diag)
            cec_log("tm: button 0x%x at %d,%d t=%lu w=%s (message time %lu)", m, (int)(short)LOWORD(l),
                    (int)(short)HIWORD(l), (unsigned long)GetTickCount(), WALL(), (unsigned long)GetMessageTime());
        if (g_context) click_consistency(m, l);
        if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) k1_on_click();
        if (m == WM_RBUTTONDOWN || m == WM_RBUTTONDBLCLK) {
            /* on the current target: where the game has applied the pointer, which is what the last evaluation
             * classified (4.4: only then does it clear that soldier's remembered wheel choice) */
            int on_key = g_applied_known && abs((short)LOWORD(l) - g_applied_x) <= 4 && abs((short)HIWORD(l) - g_applied_y) <= 4;
            g_rclick_seen = 1 | (on_key ? CEC_RCLICK_ON_TARGET : 0);
            g_rclick_tick = GetTickCount();
            g_mark_x = (short)LOWORD(l);
            g_mark_y = (short)HIWORD(l);
        }
        note_user_input("mouse", m);
        if (g_target_diag) {
            click_diag(m, l);
            if (m == WM_RBUTTONDOWN || m == WM_RBUTTONDBLCLK) g_selchange_queued = 1; /* deselects in states 3/5 */
        }
        break;
    case WM_MOUSEMOVE:
        /* recorded only (Stage 4.1 diagnostics); always forwarded unchanged. Moves delivered while a menu is
         * open never reach the game's world mouse, so they are not recorded either (F.10). */
        if (g_target_diag || g_context || g_pan_on) {
            g_ctx_mouse_dirty = 1;
            g_ctx_move_tick = GetTickCount();
            if (cec_gameplay_now()) {
                g_mouse_known = 1;
                g_mouse_x = (int)(short)LOWORD(l);
                g_mouse_y = (int)(short)HIWORD(l);
                if (g_timing_diag)
                    cec_log("tm: move %d,%d t=%lu w=%s (message time %lu)", g_mouse_x, g_mouse_y,
                            (unsigned long)GetTickCount(), WALL(), (unsigned long)GetMessageTime());
            } else {
                g_mouse_known = 0;
            }
        }
        break;
    case WM_MOUSEWHEEL:
        if (g_wheel_enabled && on_wheel(h, w)) return 0;
        break;
    case WM_ACTIVATEAPP:
    case WM_KILLFOCUS:
        /* Stage 7: the held pointer and the raw input registration are undone at once when the game loses the focus */
        if (g_pan.active && (m == WM_KILLFOCUS || !w)) {
            pan_end(h, "the game window lost the focus");
            g_pan.need_up = 1;
        }
        break;
    case WM_NCDESTROY:
        if (g_pan.active) pan_end(h, "game window destroyed");
        if (g_pan_raw_reg) pan_raw_register(h, 0);
        if (g_seq.state != CEC_SEQ_IDLE) {
            int prev = g_seq.state;
            cec_seq_cancel(&g_seq, "game window destroyed");
            seq_log_end(prev);
        }
        move_stats_log();
        hand_stats_log();
        cec_h2_restore("game window destroyed");
        g_dctx = g_dec_on = g_shv_on = 0;
        memset(g_dep_on, 0, sizeof g_dep_on);
        cec_h1_restore("game window destroyed");
        KillTimer(h, CEC_TIMER);
        KillTimer(h, CEC_TIMER_DEFER);
        KillTimer(h, CEC_TIMER_TARGET);
        KillTimer(h, CEC_TIMER_CONTEXT);
        ctx_stats_log();
        SetWindowLongPtrA(h, GWLP_WNDPROC, (LONG_PTR)orig);
        cec_log("game window destroyed; subclass removed");
        g_timer_on = 0;
        g_hwnd = NULL;
        break;
    }
    return CallWindowProcA(orig, h, m, w, l);
}

struct find_ctx { DWORD pid; HWND found; };

static BOOL CALLBACK find_cb(HWND h, LPARAM lp)
{
    struct find_ctx *c = (struct find_ctx *)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == c->pid && (uintptr_t)GetClassLongPtrA(h, GCLP_WNDPROC) == CEC_VA_GAME_WNDPROC) {
        c->found = h;
        return FALSE;
    }
    return TRUE;
}

/* ---------------------------------------------------------------- worker thread */

static int exe_hash_ok(char *hex_out)
{
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, MAX_PATH);
    hex_out[0] = 0;
    if (n == 0 || n >= MAX_PATH) return 0;
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    cec_sha256 s;
    cec_sha256_init(&s);
    static unsigned char buf[65536];
    DWORD got;
    while (ReadFile(f, buf, sizeof buf, &got, NULL) && got) cec_sha256_update(&s, buf, got);
    CloseHandle(f);
    unsigned char d[32];
    cec_sha256_final(&s, d);
    cec_sha256_hex(d, hex_out);
    return strcmp(hex_out, CEC_EXE_SHA256) == 0;
}

static DWORD WINAPI worker(LPVOID arg)
{
    (void)arg;
    cec_log_open();
    cfg_init();
    char exe[MAX_PATH] = "";
    GetModuleFileNameA(NULL, exe, sizeof exe);
    cec_log("Commandos Enhanced Controls %s (proxy winmm.dll) pid=%lu exe=%s", CEC_VERSION,
            (unsigned long)GetCurrentProcessId(), exe);
    cfg_check_ini();
    if (env_is("CEC_DISABLE", "1")) {
        cec_log("CEC_DISABLE=1: mod disabled, forwarding only");
        return 0;
    }
    char hex[65];
    DWORD t0 = GetTickCount();
    int ok = exe_hash_ok(hex);
    cec_log("exe sha256=%s (%lu ms) -> %s", hex[0] ? hex : "(unreadable)", (unsigned long)(GetTickCount() - t0),
            ok ? "SUPPORTED" : "UNSUPPORTED: mod disabled, forwarding only");
    if (!ok) return 0;
    char why[128];
    if (!cec_static_check(why, sizeof why)) {
        cec_log("static check FAILED (%s): mod disabled, forwarding only", why);
        return 0;
    }
    cec_log("static check ok: %s", why);
    if (env_is("CEC_WHEEL", "0")) {
        g_wheel_enabled = 0;
        cec_log("CEC_WHEEL=0: wheel cycling off, monitor only");
    }
    if (env_is("CEC_DEBUG", "1")) {
        g_debug = 1;
        cec_log("CEC_DEBUG=1: detailed wheel diagnostics on");
    }
    if (env_is("CEC_TARGET_DIAG", "1")) {
        g_target_diag = 1;
        cec_log("CEC_TARGET_DIAG=1: read-only target detection diagnostics on (Stage 4.1)");
    }
    if (env_is("CEC_EXPERIMENT_PICK", "1")) {
        g_exp_pick = g_target_diag;
        cec_log("CEC_EXPERIMENT_PICK=1: Stage 4.2 experiment E1 (calls of the game's PickUnfiltered) %s",
                g_target_diag ? "on" : "ignored: needs CEC_TARGET_DIAG=1");
    }
    if (env_is("CEC_INTERNAL", "0")) {
        g_internal = 0;
        g_context = 0;
        cec_log("CEC_INTERNAL=0: wheel uses the original hot keys (Stage 3 behaviour); no automatic contextual selection");
    }
    if (env_is("CEC_CONTEXT", "0")) {
        g_context = 0;
        cec_log("CEC_CONTEXT=0: automatic contextual selection off (wheel only)");
    }
    if (env_is("CEC_CTX_MOTION", "0")) {
        g_ctx_motion = 0;
        cec_log("CEC_CTX_MOTION=0: automatic selection waits until the pointer rests (Stage 4.3 rule)");
    }
    g_ctx.memory_on = 1;
    if (env_is("CEC_CTX_MEMORY", "0")) {
        g_ctx.memory_on = 0;
        cec_log("CEC_CTX_MEMORY=0: no target-specific wheel memory (Stage 4.3 behaviour)");
    }
    {
        char gv[16];
        if (cfg_get("CEC_GRACE_MS", gv, sizeof gv, NULL)) {
            int ms = atoi(gv);
            g_grace_ms = ms < 0 ? 0 : ms > 1000 ? 1000 : ms;
            cec_log("CEC_GRACE_MS=%d: experiment - selection kept for %d ms after leaving a soldier", g_grace_ms, g_grace_ms);
        }
    }
    if (env_is("CEC_IDLE_DISARM", "0")) {
        g_k1 = 0;
        cec_log("CEC_IDLE_DISARM=0: K0 - an armed knife stays armed until the player clears it (original behaviour)");
    } else {
        cec_log("K1 idle knife disarm on (default): a completed armed knife order is cleared over open terrain; "
                "CEC_IDLE_DISARM=0 restores K0");
    }
    if (env_is("CEC_HOVER_REFRESH", "0")) {
        g_hover_refresh = 0;
        cec_log("CEC_HOVER_REFRESH=0: no pointer re-evaluation after the mod's own selection changes (Stage 4.5 behaviour)");
    }
    if (env_is("CEC_CURSOR_H1", "0")) {
        g_h1_req = 0;
        cec_log("CEC_CURSOR_H1=0: H-1 off - the original cursor presentation (a new cursor appears one or two frames "
                "after it is resolved); no runtime code patch");
    } else {
        cec_log("H-1 cursor presentation on (default): runtime patch of the call at 0x5EC062 so that a newly resolved "
                "cursor is presented in its own frame (installed on the game thread after code verification); "
                "CEC_CURSOR_H1=0 disables it");
    }
    if (env_is("CEC_MOVE_DIAG", "1")) {
        g_move_diag = 1;
        cec_log("CEC_MOVE_DIAG=1: one log line per Move order start and end (read-only)");
    }
    if (env_is("CEC_SEQ_DECOY", "1")) {
        g_seq_on = 1;
        cec_log("CEC_SEQ_DECOY=1: the sequencer can also be armed by the registered message CEC_SEQ_ARM_DECOY (Stage 5.2 "
                "test arming; developer tool)");
    }
    g_test_hooks = env_is("CEC_TEST_HOOKS", "1");
    if (g_test_hooks && env_is("CEC_TEST_CODE_MISMATCH", "1")) {
        cec_code_test_fail = 1;
        cec_log("test: CEC_TEST_CODE_MISMATCH=1 - every code verification fails (fail-closed test)");
    }
    if (env_is("CEC_CURSOR_H2", "0")) {
        g_h2_req = 0;
        cec_log("CEC_CURSOR_H2=0: H-2 off - no contextual cursor, so no contextual decoy (original cursor drawing)");
    }
    /* Stage 8.1 (D165): GROUND_EQUIPMENT is the descriptive name; the old DECOY_CONTEXT stays as an alias.
     * Stage 8.3 (D172): the environment beats cec.ini whichever name is used; within one source the new name wins */
    {
        char b[64];
        const char *src = "", *used = "";
        int v;
        if (cfg_get_alias("CEC_GROUND_EQUIPMENT", "CEC_DECOY_CONTEXT", b, sizeof b, &src, &used)) {
            if (!cec_cfg_bool(b, &v)) cfg_bad(used, b, src, "use 1 or 0 (on/off, true/false, yes/no)");
            else if (!v) {
                g_dctx_req = 0;
                cec_log("%s=0: contextual ground equipment off (decoy, shovel, the Sapper's trap and bombs, the Zodiac; "
                        "Stage 5.2 behaviour)", strcmp(used, "CEC_GROUND_EQUIPMENT") ? "DECOY_CONTEXT (alias of GROUND_EQUIPMENT)"
                                                                                       : "GROUND_EQUIPMENT");
            }
        }
    }
    if (env_is("CEC_UNVERIFIED_COMMANDOS", "1")) {
        cec_lists_allow_unverified(1);
        cec_log("CEC_UNVERIFIED_COMMANDOS=1: weapon lists of commandos not verified at runtime in use (Sniper, Sapper, Spy)");
    }
    {
        char b[400]; int n = 0;
        for (int i = 0; cec_list_at(i) && n < (int)sizeof b - 60; i++) {
            const cec_action_list *l = cec_list_at(i);
            n += _snprintf(b + n, sizeof b - n, "%s%s[", i ? " " : "", l->token);
            for (int k = 0; k < l->count; k++) n += _snprintf(b + n, sizeof b - n, "%s%s", k ? "," : "", l->actions[k].name);
            n += _snprintf(b + n, sizeof b - n, "]%s", l->verified ? "" : "(unverified)");
        }
        cec_log("targeted-weapon lists (5.7): %s", b);
    }
    if (env_is("CEC_AID_CONTEXT", "0")) {
        g_aid_on = 0;
        cec_log("CEC_AID_CONTEXT=0: first aid by the wheel over friendly commandos off (the ordinary wheel there)");
    }
    if (env_is("CEC_AID_SELF", "0")) {
        g_aid_self = 0;
        cec_log("CEC_AID_SELF=0: over the selected commando himself the wheel does nothing, even when he is wounded");
    }
    if (env_is("CEC_GRENADE_GROUND", "0")) {
        g_gren_on = 0;
        cec_log("CEC_GRENADE_GROUND=0: the grenade is not on the Sapper's ground cycle");
    }
    if (env_is("CEC_PICKUP_CONTEXT", "0")) {
        g_hand_obj = 0;
        cec_log("CEC_PICKUP_CONTEXT=0: contextual Hand over placed traps, bombs, the Zodiac and other objects off");
    }
    if (env_is("CEC_HAND_CONTEXT", "0")) {
        g_hand_on = 0;
        cec_log("CEC_HAND_CONTEXT=0: contextual Hand off (Stage 5.5 behaviour over bodies; the carrying guard stays)");
    }
    {
        /* Stage 6.4 Combat Modifier (D144): CEC_COMBAT=0 off; CEC_COMBAT_KEY = LALT (provisional default) | RALT |
         * CAPSLOCK | MOUSE4 | MOUSE5 | SPACE (default, D150) | V | a virtual-key number. Ctrl is reserved (camera panning, D111) and refused. */
        char k[32] = "";
        const char *src = "";
        if (cfg_get("CEC_COMBAT_KEY", k, sizeof k, &src)) {
            cec_key key;
            const char *warn = NULL, *no = NULL;
            if (!cec_cfg_key(k, &key)) cfg_bad("CEC_COMBAT_KEY", k, src, "not a supported key name (see cec.ini)");
            else if ((no = cec_cfg_key_refusal(key.vk, CEC_KEYFOR_COMBAT, &warn)) != NULL)
                cec_log("setting COMBAT_KEY = %s (from %s) refused: %s; Space is used", key.label, src, no);
            else {
                g_cm_vk = key.vk;
                lstrcpynA(g_cm_keyname_buf, key.label, sizeof g_cm_keyname_buf);
                g_cm_keyname = g_cm_keyname_buf;
                if (warn) cec_log("setting COMBAT_KEY = %s: note: %s", key.label, warn);
            }
        }
        if (env_is("CEC_COMBAT", "0")) g_cm_on = 0;
        if (env_is("CEC_GROUP_COMBAT", "0")) g_grp_on = 0;
        if (!g_context || !g_internal) g_cm_on = 0;
        cec_log("Combat Modifier (D144): %s%s%s%s", g_cm_on ? "on, key " : "OFF",
                g_cm_on ? g_cm_keyname : (env_is("CEC_COMBAT", "0") ? " (CEC_COMBAT=0)" : " (needs the internal functions and the context)"),
                g_cm_on && (g_cm_vk == VK_LMENU || g_cm_vk == VK_RMENU || g_cm_vk == VK_MENU)
                    ? " (note: while Alt is held the game's own camera-tracking mode takes the world clicks and the cursor, G.21)" : "",
                g_cm_on ? (g_grp_on ? "; Group Combat Mode on (D151)" : "; Group Combat Mode OFF (CEC_GROUP_COMBAT=0)") : "");
    }
    {
        /* Stage 7 camera panning (G.23): CEC_PAN=0 off; CEC_PAN_KEY = Z (default, D170) | another free key (cec.ini:
         * N, V, Y, CAPSLOCK, MOUSE4, MOUSE5, LCTRL/RCTRL/CTRL - Ctrl takes the game's own Ctrl+click) | a virtual-key number; CEC_PAN_SENS = camera pixels per mouse count (default 1.0, 0.05..20);
         * CEC_PAN_INVERT = 0 (default) | 1 | x | y; CEC_PAN_INPUT = raw (default: raw mouse input with the pointer
         * held, falling back to pointer re-centring) | pointer (re-centring only) */
        char k[32] = "";
        const char *src = "";
        int pan_req = 0; /* the accepted PAN_KEY (0: not set or refused: the default) */
        if (cfg_get("CEC_PAN_KEY", k, sizeof k, &src)) {
            cec_key key;
            const char *warn = NULL, *no = NULL;
            if (!cec_cfg_key(k, &key)) cfg_bad("CEC_PAN_KEY", k, src, "not a supported key name (see cec.ini)");
            else if ((no = cec_cfg_key_refusal(key.vk, CEC_KEYFOR_PAN, &warn)) != NULL)
                cec_log("setting PAN_KEY = %s (from %s) refused: %s; the default is used", key.label, src, no);
            else {
                pan_req = key.vk;
                lstrcpynA(g_pan_keyname_buf, key.label, sizeof g_pan_keyname_buf);
                if (warn) cec_log("setting PAN_KEY = %s: note: %s", key.label, warn);
            }
        }
        if (cfg_get("CEC_PAN_SENS", k, sizeof k, &src) && !cec_pan_parse_sens(k, &g_pan_cfg))
            cfg_bad("CEC_PAN_SENS", k, src, "a number from 0.05 to 20");
        if (cfg_get("CEC_PAN_INVERT", k, sizeof k, &src) && !cec_pan_parse_invert(k, &g_pan_cfg))
            cfg_bad("CEC_PAN_INVERT", k, src, "0, 1, x, y or xy");
        if (cfg_get("CEC_PAN_INPUT", k, sizeof k, &src) && lstrcmpiA(k, "pointer") && lstrcmpiA(k, "raw"))
            cfg_bad("CEC_PAN_INPUT", k, src, "raw or pointer");
        if (env_is("CEC_PAN_INPUT", "pointer")) g_pan_raw_req = 0;
        if (env_is("CEC_PAN", "0")) g_pan_on = 0;
        if (env_is("CEC_PAN_CLICKS", "1")) g_pan_clicks_req = 0;
        if (env_is("CEC_PAN_CURSOR", "0")) g_pan_cur_req = 0;
        /* D170: never the Combat Modifier key; the fallback is Z, or V when Z is the Combat Modifier key (never Ctrl) */
        int cm_key = g_cm_on ? g_cm_vk : 0;
        g_pan_vk = cec_cfg_pan_key(pan_req, cm_key);
        g_pan_keyname = g_pan_vk == pan_req ? g_pan_keyname_buf : g_pan_vk == 'Z' ? "Z" : "V";
        if (g_pan_on && pan_req && g_pan_vk != pan_req)
            cec_log("setting PAN_KEY = %s is also the Combat Modifier key: %s is used for panning", g_pan_keyname_buf,
                    g_pan_keyname);
        else if (g_pan_on && !pan_req && g_pan_vk != 'Z')
            cec_log("camera panning: the default key Z is the Combat Modifier key: %s is used for panning", g_pan_keyname);
        cec_log("camera panning (Stage 7): %s%s, sensitivity %.2f, inversion %s, input %s", g_pan_on ? "on, key " : "OFF",
                g_pan_on ? g_pan_keyname : (env_is("CEC_PAN", "0") ? " (CEC_PAN=0)" : ""), g_pan_cfg.sens,
                g_pan_cfg.inv_x && g_pan_cfg.inv_y ? "both axes" : g_pan_cfg.inv_x ? "x" : g_pan_cfg.inv_y ? "y" : "none",
                g_pan_raw_req ? "raw (pointer held; pointer re-centring as the fallback)" : "pointer re-centring");
        if (g_pan_on)
            cec_log("camera panning: left/right clicks while panning %s; move-camera cursor %s",
                    g_pan_clicks_req ? "held back from the game (CEC_PAN_CLICKS=1 passes them)" : "passed to the game (CEC_PAN_CLICKS=1)",
                    g_pan_cur_req ? "on (H-2, with the pointer held; CEC_PAN_CURSOR=0 disables it)" : "off (CEC_PAN_CURSOR=0)");
    }
    if (env_is("CEC_ZODIAC_CONTEXT", "0")) {
        g_zodctx_req = 0;
        cec_log("CEC_ZODIAC_CONTEXT=0: the Marine's contextual Zodiac off (the original T is unchanged)");
    }
    if (env_is("CEC_DEPLOY_CONTEXT", "0")) {
        g_depctx_req = 0;
        cec_log("CEC_DEPLOY_CONTEXT=0: the Sapper's contextual trap and bombs off");
    }
    if (env_is("CEC_SHOVEL_CONTEXT", "0")) {
        g_sctx_req = 0;
        cec_log("CEC_SHOVEL_CONTEXT=0: contextual shovel off (Stage 5.4 behaviour: the terrain wheel offers Move <-> Decoy)");
    }
    if (g_dctx_req && g_h2_req) {
        /* read-only, on this worker thread, before the game window is subclassed (the game thread only uses it) */
        char path[MAX_PATH] = "", awhy[192] = "";
        DWORD pn = g_test_hooks && cfg_get("CEC_TEST_ART_FILE", path, sizeof path, NULL) ? (DWORD)strlen(path) : 0;
        DWORD t1 = GetTickCount();
        int aok = cec_art_load_install(pn > 0 && pn < sizeof path ? path : NULL, CEC_ITEM_DECOY, &g_decoy_art,
                                       g_cursor_lut, awhy, sizeof awhy);
        cec_log("decoy cursor artwork %s%s: %s (%lu ms; read from the install's WARGAME.DIR at runtime, nothing written)",
                aok ? "composed" : "NOT available", pn > 0 && pn < sizeof path ? " (test file)" : "", awhy,
                (unsigned long)(GetTickCount() - t1));
        if (aok) InterlockedExchange(&g_art_ok, 1);
        if (g_sctx_req) {
            /* Stage 5.5: the shovel cursor (CAMUFLAR.WAD PALA.RLE), the same loader and composition rule */
            t1 = GetTickCount();
            int sok;
            if (g_test_hooks && env_is("CEC_TEST_SHOVEL_ART_FAIL", "1")) {
                sok = 0;
                _snprintf(awhy, sizeof awhy, "test: CEC_TEST_SHOVEL_ART_FAIL=1 - treated as missing");
            } else {
                sok = cec_art_load_install(pn > 0 && pn < sizeof path ? path : NULL, CEC_ITEM_SHOVEL, &g_shovel_art,
                                           g_cursor_lut2, awhy, sizeof awhy);
            }
            awhy[sizeof awhy - 1] = 0;
            cec_log("shovel cursor artwork %s%s: %s (%lu ms; read from the install's WARGAME.DIR at runtime, nothing "
                    "written)", sok ? "composed" : "NOT available", pn > 0 && pn < sizeof path ? " (test file)" : "",
                    awhy, (unsigned long)(GetTickCount() - t1));
            if (sok && aok && memcmp(g_cursor_lut, g_cursor_lut2, sizeof g_cursor_lut) != 0) {
                sok = 0;
                cec_log("shovel cursor: the cursor archive palette differs between the two loads: shovel not offered");
            }
            if (sok && g_test_hooks && env_is("CEC_TEST_H2_BADLUT", "1")) g_cursor_lut2[1] ^= 0x0841;
            if (sok) InterlockedExchange(&g_art_shovel_ok, 1);
        }
        /* Stage 6.1: the Sapper's trap and bombs (OPCIONES CEPO.WAD, CARTUCHO.WAD, CARTUCH2.WAD), the same rule */
        for (int k = 0; g_depctx_req && k < N_DEP; k++) {
            t1 = GetTickCount();
            int dok = cec_art_load_install(pn > 0 && pn < sizeof path ? path : NULL, k_dep_items[k], &g_dep_art[k],
                                           g_cursor_lut_dep[k], awhy, sizeof awhy);
            awhy[sizeof awhy - 1] = 0;
            cec_log("%s cursor artwork %s: %s (%lu ms; read from the install's WARGAME.DIR at runtime, nothing written)",
                    pend_name(k_dep_items[k]), dok ? "composed" : "NOT available", awhy,
                    (unsigned long)(GetTickCount() - t1));
            const uint16_t *base = aok ? g_cursor_lut : g_art_shovel_ok ? g_cursor_lut2 : NULL;
            if (dok && base && memcmp(base, g_cursor_lut_dep[k], sizeof g_cursor_lut) != 0) {
                dok = 0;
                cec_log("%s cursor: the cursor archive palette differs between the loads: not offered", pend_name(k_dep_items[k]));
            }
            if (dok) InterlockedExchange(&g_art_dep_ok[k], 1);
        }
        if (aok && g_test_hooks && env_is("CEC_TEST_H2_BADLUT", "1")) {
            g_cursor_lut[1] ^= 0x0841; /* test: the game's palette will not match: H-2 must refuse and the decoy go */
            cec_log("test: CEC_TEST_H2_BADLUT=1 - expected cursor palette altered (H-2 palette check must refuse)");
        }
    }
    if (env_is("CEC_TIMING_DIAG", "1")) {
        g_timing_diag = 1;
        cec_log("CEC_TIMING_DIAG=1: cursor-transition timing diagnostics on (read-only)");
    }
    if (env_is("CEC_TEST_HOOKS", "1")) {
        g_test_desel_msg = RegisterWindowMessageA("CEC_TEST_INTERNAL_DESELECT");
        g_test_select_msg = RegisterWindowMessageA("CEC_TEST_INTERNAL_SELECT");
        g_test_stats_msg = RegisterWindowMessageA("CEC_TEST_CONTEXT_STATS");
        g_test_mem_msg = RegisterWindowMessageA("CEC_TEST_MEMORY_BOGUS");
        g_test_msg = RegisterWindowMessageA("CEC_TEST_FORCE_KEY");
        g_test_blind_msg = RegisterWindowMessageA("CEC_TEST_MOVE_BLIND");
        cec_log("CEC_TEST_HOOKS=1: test message registered (automated tests only)");
    }
    while (!g_shutdown) {
        HWND h = g_hwnd;
        if (h && IsWindow(h) && (uintptr_t)GetWindowLongPtrA(h, GWLP_WNDPROC) == CEC_VA_GAME_WNDPROC) {
            /* Someone (e.g. Wine's ddraw releasing its own subclass) restored the game's original window
             * procedure, which unlinked us. Only in this exact case are we certainly out of the chain,
             * so re-attaching cannot create a double subclass. */
            cec_log("subclass lost (window procedure reset to game original); re-attaching");
            g_hwnd = NULL;
            g_timer_on = 0;
        }
        if (!g_hwnd) {
            struct find_ctx c = {GetCurrentProcessId(), NULL};
            EnumWindows(find_cb, (LPARAM)&c);
            if (c.found) {
                g_orig = (WNDPROC)GetWindowLongPtrA(c.found, GWLP_WNDPROC);
                g_hwnd = c.found;
                SetWindowLongPtrA(c.found, GWLP_WNDPROC, (LONG_PTR)cec_wndproc);
                cec_log("game window %p found (orig wndproc %p); subclassed, wheel cycling %s (%s), automatic "
                        "contextual selection %s", (void *)c.found, (void *)g_orig, g_wheel_enabled ? "ON" : "off",
                        g_internal ? "original selection functions" : "original hot keys", g_context ? "ON" : "off");
            }
        }
        Sleep(250);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        cec_self = inst;
        DisableThreadLibraryCalls(inst);
        HMODULE pin;
        /* pin: the subclass WndProc and worker must never outlive the module */
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           (LPCSTR)DllMain, &pin);
        HANDLE t = CreateThread(NULL, 0, worker, NULL, 0, NULL);
        if (t) CloseHandle(t);
    } else if (reason == DLL_PROCESS_DETACH) {
        g_shutdown = 1;
        cec_h2_restore("DLL detach"); /* normally already restored at WM_NCDESTROY */
        cec_h1_restore("DLL detach");
    }
    return TRUE;
}
