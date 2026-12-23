/* Read-only game-state access. Every dereference goes through cec_read(), which checks with
 * VirtualQuery that the full range is committed and readable before copying. No game memory is
 * ever written. Must be called on the game's window thread (it is, from the subclassed WndProc). */
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include "cec_game.h"
#include "sha256.h"

static unsigned long g_vq_calls; /* Stage 4.4 measurement: VirtualQuery calls made by cec_read */

unsigned long cec_read_vq_calls(void) { return g_vq_calls; }

static int range_ok(uintptr_t a, unsigned n)
{
    while (n) {
        MEMORY_BASIC_INFORMATION mi;
        g_vq_calls++;
        if (a < 0x10000 || VirtualQuery((LPCVOID)a, &mi, sizeof mi) != sizeof mi) return 0;
        if (mi.State != MEM_COMMIT) return 0;
        DWORD p = mi.Protect & 0xFF;
        if ((mi.Protect & PAGE_GUARD) || p == PAGE_NOACCESS || p == PAGE_EXECUTE) return 0;
        uintptr_t end = (uintptr_t)mi.BaseAddress + mi.RegionSize;
        uintptr_t chunk = end - a;
        if (chunk >= n) return 1;
        a += chunk;
        n -= (unsigned)chunk;
    }
    return 1;
}

int cec_read(uint32_t addr, void *out, unsigned n)
{
    if (!range_ok(addr, n)) return 0;
    memcpy(out, (const void *)(uintptr_t)addr, n);
    return 1;
}

static uint32_t u32(uint32_t addr)
{
    uint32_t v = 0;
    return cec_read(addr, &v, 4) ? v : 0;
}

/* MSVC RTTI: vptr[-1] -> CompleteObjectLocator; COL+0xC -> TypeDescriptor; TD+8 = ".?AVName@@" */
static void rtti_name(uint32_t obj, char *out, unsigned n)
{
    char raw[64] = "";
    uint32_t vt = u32(obj), col = vt ? u32(vt - 4) : 0, td = col ? u32(col + 12) : 0;
    out[0] = 0;
    if (!td || !cec_read(td + 8, raw, sizeof raw - 1)) {
        if (vt) _snprintf(out, n, "vt=%08x", (unsigned)vt);
        return;
    }
    raw[sizeof raw - 1] = 0;
    if (strncmp(raw, ".?AV", 4) == 0) {
        char *at = strchr(raw + 4, '@');
        if (at) *at = 0;
        _snprintf(out, n, "%s", raw + 4);
    } else {
        _snprintf(out, n, "vt=%08x", (unsigned)vt);
    }
    out[n - 1] = 0;
}

const char *cec_phase_name(int phase)
{
    switch (phase) {
    case CEC_PH_NO_ENGINE: return "no-engine";
    case CEC_PH_NO_MISSION: return "no-mission";
    case CEC_PH_NO_ALLY_PANEL: return "mission/no-ally-panel";
    case CEC_PH_ALLY: return "mission/ally";
    }
    return "?";
}

void cec_snapshot_take(cec_snapshot *s)
{
    memset(s, 0, sizeof *s);
    s->engine = u32(CEC_VA_ENGINE_PTR);
    if (!s->engine || u32(s->engine) != CEC_VT_ENGINE) { s->phase = CEC_PH_NO_ENGINE; return; }
    s->mode = (int)u32(s->engine + CEC_OFF_ENGINE_MODE);
    s->flag110 = (int)u32(s->engine + CEC_OFF_ENGINE_FLAG110);
    /* same test the game uses before handling in-game mouse input (FUN_00594590) */
    s->gameplay = s->flag110 != 1 && (s->mode == 0 || s->mode == 0xE || s->mode == 0x11);
    s->net_session = u32(s->engine + CEC_OFF_ENGINE_NET);
    s->engine_sel_id = u32(s->engine + CEC_OFF_ENGINE_SELID);
    s->ctl = u32(s->engine + CEC_OFF_ENGINE_CTL);
    if (!s->ctl) { s->phase = CEC_PH_NO_MISSION; return; }
    s->subif = u32(s->ctl + CEC_OFF_CTL_SUBIF);
    if (s->subif) rtti_name(s->subif, s->subif_class, sizeof s->subif_class);
    if (!s->subif || u32(s->subif) != CEC_VT_SUBIF_ALIADO) {
        s->phase = CEC_PH_NO_ALLY_PANEL;
        s->group = s->subif && u32(s->subif) == CEC_VT_SUBIF_MULTIPLE;
        return;
    }
    cec_snapshot_panel(s, s->subif);
}

void cec_snapshot_panel(cec_snapshot *s, uint32_t subif)
{
    s->subif = subif;
    s->token[0] = 0;
    s->state = 0;
    s->unit = s->action = 0;
    s->sel_type = s->armed_type = s->armed_accion = s->toggle = 0;
    s->unit_id = s->uflags = 0;
    s->action_class[0] = 0;
    s->slot_count = 0;
    if (!subif || u32(subif) != CEC_VT_SUBIF_ALIADO) { s->phase = CEC_PH_NO_ALLY_PANEL; return; }
    s->phase = CEC_PH_ALLY;
    if (cec_read(s->subif + CEC_OFF_SUB_TOKEN, s->token, sizeof s->token - 1)) s->token[sizeof s->token - 1] = 0;
    else s->token[0] = 0;
    s->state = (int)u32(s->subif + CEC_OFF_SUB_STATE);
    s->unit = u32(s->subif + CEC_OFF_SUB_UNIT);
    uint32_t p = u32(s->subif + CEC_OFF_SUB_SEL);
    s->sel_type = p ? (int)u32(p + CEC_OFF_SLOT_TYPE) : 0;
    p = u32(s->subif + CEC_OFF_SUB_ARMED);
    s->armed_type = p ? (int)u32(p + CEC_OFF_SLOT_TYPE) : 0;
    s->armed_accion = p ? (int)u32(p + CEC_OFF_SLOT_ACCION) : 0;
    s->toggle = (int)u32(s->subif + CEC_OFF_SUB_TOGGLE);
    if (s->unit) {
        s->unit_id = u32(s->unit + CEC_OFF_UNIT_ID);
        s->uflags = u32(s->unit + CEC_OFF_UNIT_FLAGS);
        s->action = u32(s->unit + CEC_OFF_UNIT_ACTION);
        if (s->action) rtti_name(s->action, s->action_class, sizeof s->action_class);
    }
    uint32_t base = u32(s->subif + CEC_OFF_SUB_SLOTS);
    for (int i = 0; base && i < CEC_MAX_SLOTS; i++) {
        uint32_t slot = base + (uint32_t)i * CEC_SLOT_SIZE;
        uint32_t t;
        if (!cec_read(slot + CEC_OFF_SLOT_TYPE, &t, 4) || t == 0) break;
        s->slots[i].type = (int)t;
        s->slots[i].disponible = (int)u32(slot + CEC_OFF_SLOT_DISPONIBLE);
        s->slot_count = i + 1;
    }
}

int cec_gameplay_now(void)
{
    uint32_t eng = u32(CEC_VA_ENGINE_PTR);
    if (!eng || u32(eng) != CEC_VT_ENGINE) return 0;
    int mode = (int)u32(eng + CEC_OFF_ENGINE_MODE), f110 = (int)u32(eng + CEC_OFF_ENGINE_FLAG110);
    return f110 != 1 && (mode == 0 || mode == 0xE || mode == 0x11);
}

void cec_sync_read(uint32_t *frame, int *queue_empty)
{
    uint32_t eng = u32(CEC_VA_ENGINE_PTR), q = u32(CEC_VA_INPUT_QUEUE_PTR), last = 0xFFFFFFFFu;
    *frame = (eng && u32(eng) == CEC_VT_ENGINE) ? u32(eng + CEC_OFF_ENGINE_FRAME) : 0;
    /* no queue object: FUN_0062c410 drops input, so nothing can be waiting */
    *queue_empty = !q || !cec_read(q + CEC_OFF_QUEUE_LAST, &last, 4) || last == 0xFFFFFFFFu;
}

int cec_static_check(char *why, unsigned n)
{
    struct { uint32_t va; char key; uint32_t type; } items[] = {
        {CEC_VA_ITEM_PISTOLA, 'G', CEC_ITEM_PISTOLA}, {CEC_VA_ITEM_CUCHILLO, 'X', CEC_ITEM_CUCHILLO}};
    for (unsigned i = 0; i < sizeof items / sizeof items[0]; i++) {
        uint32_t rec[4];
        if (!cec_read(items[i].va, rec, sizeof rec) || rec[0] != (uint32_t)items[i].key || rec[3] != items[i].type) {
            _snprintf(why, n, "item table record %08x unexpected", (unsigned)items[i].va);
            return 0;
        }
    }
    char name[48];
    uint32_t vt_obj[2] = {CEC_VT_ENGINE, CEC_VT_SUBIF_ALIADO};
    const char *expect[2] = {"ClassEngineJuego", "ClassSubInterfaceAliado"};
    for (int i = 0; i < 2; i++) {
        /* rtti_name expects an object; build a fake one-word object on the stack pointing at the vtable */
        uint32_t fake = vt_obj[i];
        rtti_name((uint32_t)(uintptr_t)&fake, name, sizeof name);
        if (strcmp(name, expect[i]) != 0) {
            _snprintf(why, n, "RTTI at %08x is '%s', expected %s", (unsigned)vt_obj[i], name, expect[i]);
            return 0;
        }
    }
    _snprintf(why, n, "item table and RTTI vtables match");
    return 1;
}

volatile int cec_code_test_fail;

int cec_code_ok(uint32_t va, unsigned n, const char *sha_hex)
{
    if (cec_code_test_fail) return 0;
    uint8_t got[256], dig[32];
    char hex[65];
    if (!n || n > sizeof got || !sha_hex || !cec_read(va, got, n)) return 0;
    cec_sha256 s;
    cec_sha256_init(&s);
    cec_sha256_update(&s, got, n);
    cec_sha256_final(&s, dig);
    cec_sha256_hex(dig, hex);
    return memcmp(hex, sha_hex, 64) == 0 && sha_hex[64] == 0;
}
