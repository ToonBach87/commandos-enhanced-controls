/* Stage 4.2 experiments: controlled calls of verified original game functions. ALL DISABLED BY DEFAULT.
 *
 * Exe SHA-256 349fab97...0dd7 only (the DLL's hash gate). Evidence: docs/stage4_2_architecture.md and
 * research/reverse_engineering/F_runtime_validation.md F.11. Function names are analyst-assigned.
 *
 *   E1  CEC_EXPERIMENT_PICK=1 (needs CEC_TARGET_DIAG=1). Calls ClassEngineJuego vtable slot +0x28 (thunk 0x402E46
 *       -> FUN_005985f0, analyst: PickUnfiltered) on the game thread, between frames (from the DLL's WM_TIMER,
 *       which the game dispatches in its own PeekMessage loop FUN_0062b880 before each frame step).
 *       Static: __thiscall(engine, int map_x, int map_y), `ret 8`, returns an index into the element manager's
 *       all-list (+0x1E0) or -1. It only reads: the pick list (+0x240), each element's map-pixel rectangle (+0xE8)
 *       and world y (+0xC), then FUN_00618f00 (index lookup, reads only). No global or object is written.
 *       Called twice per tick: at the game's stored map point (equivalence with the stored pick and the DLL's own
 *       re-evaluation) and at a fresh point computed from the latest WM_MOUSEMOVE and the current camera.
 *
 *   E2  CEC_TEST_HOOKS=1 only, triggered only by the registered test message "CEC_TEST_INTERNAL_DESELECT" (never
 *       automatically). In panel state 5 (item selected over an armed item) ONLY, calls FUN_005dfde0 (analyst:
 *       Deselect, thiscall(panel), no stack arguments) - the function the original right-click handler (panel
 *       vtable slot +0x60, FUN_005dff80) calls in state 5. Static: in state 5 it clears the selected slot (+0xDC0),
 *       restores the ARMED slot's cursor set (FUN_0055ee70) and sets state 4. It does not call the action's
 *       Cancel (vtbl +0x34); that happens only in FUN_005dff80's state-4 branch, which this experiment never uses.
 *
 *   E3  CEC_TEST_HOOKS=1 only, triggered only by the registered test message "CEC_TEST_INTERNAL_SELECT" (wParam =
 *       item type; never automatic). Calls FUN_005eb370 (analyst: InterfaceCtl::OnCommand, thiscall(controller,
 *       short code, uint id, int flag), `ret 0xC`) with (5, item type, 0): exactly what the knapsack menu
 *       (ClassVentanaMenuUsar slot 0, FUN_00608180) does when an item button or its hot key sends MSGW_COMMAND
 *       0x50000|type. From there the original path runs: single-player -> panel slot 4 FUN_005e0520 -> slot 23
 *       FUN_005e16e0 (OnItemPressed) -> SelectItemSlot (2->3, 3->3 other item, 4->5, 5->5; never cancels). It is
 *       executed synchronously during the message drain instead of going through the input queue, so the next frame
 *       resolves the cursor (and its target mask) from the new selection BEFORE any later click is applied.
 *       Guards: Knife/Pistol only, Green Beret panel, item slot available (DISPONIBLE), not the selected or armed
 *       item (that branch would be the toggle/cancel path), no blocking unit flags, input queue empty.
 *
 * Before any call: engine/panel vtables, the vtable slot contents, the thunk bytes and the first 16 code bytes of
 * the target function are compared with the values from the original executable, and the input queue must be empty
 * (E2). Any mismatch disables the experiment for the rest of the session. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "cec_game.h"
#include "cec_target.h"
#include "cec_experiment.h"
#include "cec_log.h"
#include "cec_logic.h"

/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (5 bytes: 0x402E46: jmp 0x5985F0) */
/* verified by SHA-256 below (16 bytes) */
/* verified by SHA-256 below (5 bytes: 0x405DF3: jmp 0x5DFDE0) */
/* verified by SHA-256 below (5 bytes: 0x40A36C: jmp 0x5DFF80) */

/* verified by SHA-256 below (16 bytes) */

static int g_pick_state;   /* 0 unchecked, 1 verified, -1 disabled */
static int g_desel_state;
static int g_select_state;

static uint32_t rd32(uint32_t a)
{
    uint32_t v = 0;
    return cec_read(a, &v, 4) ? v : 0;
}

/* ---------------------------------------------------------------- E1 */

typedef int(__fastcall *pick_fn)(uint32_t ecx_engine, uint32_t edx_unused, int map_x, int map_y);

static int pick_verified(uint32_t engine)
{
    if (g_pick_state) return g_pick_state > 0;
    int ok = engine && rd32(engine) == CEC_VT_ENGINE && rd32(CEC_VT_ENGINE + 0x28) == CEC_VA_PICK_UNF_THUNK &&
             cec_code_ok(CEC_VA_PICK_UNF_THUNK, 5, "1743a038e29f429261bcb2b9f2b457ec96d15de01955fee72a31c5b7817d119f") && cec_code_ok(CEC_VA_PICK_UNF, 16, "96ef4c2dd5a84473f432776ddc91278d9ba40792b989073f67b3edf7fec6c6a4");
    g_pick_state = ok ? 1 : -1;
    cec_log("experiment E1 (game pick call): %s", ok ? "code and vtable verified, enabled"
                                                      : "VERIFICATION FAILED, disabled for this session");
    return ok;
}

int cec_exp_pick(int map_x, int map_y, int *index_out)
{
    uint32_t engine = rd32(CEC_VA_ENGINE_PTR);
    if (!pick_verified(engine)) return 0;
    uint32_t em = rd32(CEC_VA_ELEMS_PTR);
    uint32_t n = em ? rd32(em + CEC_EM_PICK_COUNT) : 0;
    if (!em || !rd32(em + CEC_EM_PICK) || n > 1000) return 0; /* list missing (loading) or implausible */
    pick_fn f = (pick_fn)(uintptr_t)CEC_VA_PICK_UNF;
    *index_out = f(engine, 0, map_x, map_y);
    return 1;
}

/* element address for an all-list index (0 = none) */
uint32_t cec_exp_index_elem(int index)
{
    uint32_t em = rd32(CEC_VA_ELEMS_PTR);
    if (!em || index < 0 || (uint32_t)index >= rd32(em + CEC_EM_ALL_COUNT)) return 0;
    uint32_t arr = rd32(em + CEC_EM_ALL);
    return arr ? rd32(arr + (uint32_t)index * 4) : 0;
}

/* ---------------------------------------------------------------- E2 */

typedef void(__fastcall *desel_fn)(uint32_t ecx_panel);

int cec_exp_deselect_state5(char *why, unsigned n)
{
    uint32_t engine = rd32(CEC_VA_ENGINE_PTR);
    uint32_t ctl = engine && rd32(engine) == CEC_VT_ENGINE ? rd32(engine + CEC_OFF_ENGINE_CTL) : 0;
    uint32_t panel = ctl ? rd32(ctl + CEC_OFF_CTL_SUBIF) : 0;
    uint32_t q = rd32(CEC_VA_INPUT_QUEUE_PTR);
    if (!g_desel_state) {
        int ok = cec_code_ok(CEC_VA_DESELECT, 16, "3b77183877331cfa9fbb8f19cd4262c6da24f0b08e5e165e4b7577df558b3562") && cec_code_ok(CEC_VA_DESELECT_THUNK, 5, "b67b1d0dc10ebda184dfc1f3a2f6197d5e6f99b5494e824efc7023652c0150be") &&
                 rd32(CEC_VT_SUBIF_ALIADO + 0x60) == CEC_VA_RCLICK_THUNK && cec_code_ok(CEC_VA_RCLICK_THUNK, 5, "5a39070f9d106414a68f384bdef3eb7b4d1c880af8b3c6edfb4da0edafc3523d");
        g_desel_state = ok ? 1 : -1;
        cec_log("experiment E2 (internal deselect): %s", ok ? "code and vtable verified"
                                                            : "VERIFICATION FAILED, disabled for this session");
    }
    if (g_desel_state < 0) { _snprintf(why, n, "verification failed"); return 0; }
    if (!cec_gameplay_now()) { _snprintf(why, n, "not in gameplay"); return 0; }
    if (!panel || rd32(panel) != CEC_VT_SUBIF_ALIADO) { _snprintf(why, n, "no commando panel"); return 0; }
    if (!q || rd32(q + CEC_OFF_QUEUE_LAST) != 0xFFFFFFFFu) { _snprintf(why, n, "input pending"); return 0; }
    int state = (int)rd32(panel + CEC_OFF_SUB_STATE);
    if (state != 5) { _snprintf(why, n, "panel state %d (only 5 is allowed)", state); return 0; }
    if (!rd32(panel + CEC_OFF_SUB_SEL) || !rd32(panel + CEC_OFF_SUB_ARMED)) { _snprintf(why, n, "no selected/armed slot"); return 0; }
    desel_fn f = (desel_fn)(uintptr_t)CEC_VA_DESELECT;
    f(panel);
    _snprintf(why, n, "called in state 5");
    return 1;
}

/* ---------------------------------------------------------------- E3 */

typedef void(__fastcall *oncmd_fn)(uint32_t ecx_ctl, uint32_t edx_unused, int code, uint32_t id, int flag);

int cec_exp_select_item(int item_type, char *why, unsigned n)
{
    if (!g_select_state) {
        int ok = cec_code_ok(CEC_VA_ONCOMMAND, 16, "f698f4f0d747e9de6277e4c53bbbe9c97eab2e8ef79babf20d3448ad8f5d6b25");
        g_select_state = ok ? 1 : -1;
        cec_log("experiment E3 (internal item selection): %s", ok ? "code verified"
                                                                   : "VERIFICATION FAILED, disabled for this session");
    }
    if (g_select_state < 0) { _snprintf(why, n, "verification failed"); return 0; }
    if (item_type != CEC_ITEM_CUCHILLO && item_type != CEC_ITEM_PISTOLA) { _snprintf(why, n, "item %#x not allowed", item_type); return 0; }
    cec_snapshot s;
    cec_snapshot_take(&s);
    if (s.phase != CEC_PH_ALLY || !s.gameplay) { _snprintf(why, n, "not in gameplay with a commando panel"); return 0; }
    if (strcmp(s.token, CEC_TOKEN_GREEN_BERET) != 0) { _snprintf(why, n, "not the Green Beret"); return 0; }
    if (s.uflags & CEC_UFLAGS_BLOCKING) { _snprintf(why, n, "unit flags %#x block selection", (unsigned)s.uflags); return 0; }
    if (s.state < 2 || s.state > 5) { _snprintf(why, n, "panel state %d", s.state); return 0; }
    if (s.sel_type == item_type || s.armed_type == item_type) { _snprintf(why, n, "already selected or armed"); return 0; }
    int avail = 0;
    for (int i = 0; i < s.slot_count; i++)
        if (s.slots[i].type == item_type) avail = s.slots[i].disponible != 0;
    if (!avail) { _snprintf(why, n, "item not available"); return 0; }
    uint32_t q = rd32(CEC_VA_INPUT_QUEUE_PTR);
    if (!q || rd32(q + CEC_OFF_QUEUE_LAST) != 0xFFFFFFFFu) { _snprintf(why, n, "input pending"); return 0; }
    oncmd_fn f = (oncmd_fn)(uintptr_t)CEC_VA_ONCOMMAND;
    f(s.ctl, 0, 5, (uint32_t)item_type, 0);
    _snprintf(why, n, "OnCommand(5, %#x, 0) called", item_type);
    return 1;
}
