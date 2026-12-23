/* Stage 4.1: read-only target detection diagnostics. Every access goes through cec_read() (VirtualQuery-checked
 * copies); nothing is written, no game function is called, no input is generated. Runs on the game thread.
 *
 * Sources (F.10 in research/reverse_engineering/F_runtime_validation.md):
 *   - FUN_0061c610 runs for every world mouse event (and while the camera scrolls). It asks the engine for two
 *     picks at the map-pixel point: ClassEngineJuego slot +0x24 (FUN_00598430, filtered by the current cursor's
 *     mask -> depends on the selected action) and slot +0x28 (FUN_005985f0, unfiltered). FUN_00645d00 stores
 *     the indices at mouse object +0x12C / +0x130. Both test the element's map-pixel rectangle (+0xE8) and keep
 *     the element with the largest world y (+0xC), over the element manager's pick list (+0x240).
 *   - The stored picks are NOT refreshed when a unit moves under a still mouse; `live` re-evaluates the
 *     unfiltered rule now, for comparison only.
 *   - Dead soldiers leave the pick list, so the game's picks never return them; `body` reports a dead element
 *     whose rectangle contains the point (all-elements list), for classification only. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "cec_game.h"
#include "cec_target.h"

static uint32_t rd32(uint32_t a)
{
    uint32_t v = 0;
    return cec_read(a, &v, 4) ? v : 0;
}

static int read_elem(uint32_t addr, cec_elem *e)
{
    unsigned char b[CEC_EL_BLOCK];
    memset(e, 0, sizeof *e);
    if (!addr || !cec_read(addr, b, sizeof b)) return 0;
    uint32_t vt;
    memcpy(&vt, b, 4);
    e->addr = addr;
    e->kind = vt == CEC_VT_BICHO ? 1 : vt == CEC_VT_BICHO_ALIADO ? 2 : 0;
    memcpy(&e->id, b + CEC_EL_ID, 4);
    memcpy(&e->x, b + CEC_EL_X, 4);
    memcpy(&e->y, b + CEC_EL_Y, 4);
    memcpy(&e->member, b + CEC_EL_MEMBER, 4);
    memcpy(&e->compart, b + CEC_EL_COMPART, 4);
    memcpy(&e->carrier, b + CEC_EL_CARRIER, 4);
    memcpy(e->rect, b + CEC_EL_RECT, 16);
    memcpy(&e->flags, b + CEC_EL_FLAGS, 4);
    memcpy(&e->mask, b + CEC_EL_MASK, 4);
    memcpy(&e->imask, b + CEC_EL_IMASK, 4);
    memcpy(&e->hand_bits, b + CEC_EL_HANDBITS, 4);
    memcpy(&e->hp, b + CEC_EL_HP, 4);
    memcpy(&e->hp_max, b + CEC_EL_HP_MAX, 4);
    memcpy(e->name, b + CEC_EL_NAME, sizeof e->name - 1);
    e->name[sizeof e->name - 1] = 0;
    for (unsigned i = 0; i < sizeof e->name; i++)
        if (e->name[i] && (e->name[i] < 32 || e->name[i] > 126)) { e->name[i] = 0; break; }
    return 1;
}

static int contains(const int32_t r[4], int x, int y)
{
    return r[2] > 1 && r[3] > 1 && x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3];
}

/* list = {count at cnt_off, array at arr_off}; -1 terminates early (as in the game's loops) */
static int read_list(uint32_t em, uint32_t cnt_off, uint32_t arr_off, uint32_t *out, int max)
{
    uint32_t n = rd32(em + cnt_off), arr = rd32(em + arr_off);
    if (!arr || n == 0) return 0;
    if (n > (uint32_t)max) n = (uint32_t)max;
    if (!cec_read(arr, out, n * 4)) return 0;
    for (uint32_t i = 0; i < n; i++)
        if (out[i] == 0xFFFFFFFFu) return (int)i;
    return (int)n;
}

static void elem_facts(const cec_elem *e, cec_elem_facts *f)
{
    f->present = e->addr != 0;
    f->kind = e->kind;
    f->flags = e->flags;
    f->id = e->id;
}

#define CEC_MAX_ELEMS 1000 /* the game allocates 0xFA4 bytes per list = 1000 pointers (FUN_0061ab60) */

void cec_target_read(cec_target *t, int gameplay, int mouse_known, int mouse_x, int mouse_y)
{
    static uint32_t all[CEC_MAX_ELEMS], pick[CEC_MAX_ELEMS];
    memset(t, 0, sizeof *t);
    t->mouse_known = mouse_known;
    t->mouse_x = mouse_x;
    t->mouse_y = mouse_y;
    unsigned char mo[0x60];
    uint32_t em = rd32(CEC_VA_ELEMS_PTR), eng = rd32(CEC_VA_ENGINE_PTR);
    if (!em || !cec_read(CEC_VA_MOUSE_OBJ + CEC_MO_VIEWPORT, mo, sizeof mo)) {
        t->cls = t->cls_live = cec_classify_target(0, 0, NULL, NULL, 0);
        return;
    }
#define MO(off, var) memcpy(&(var), mo + ((off) - CEC_MO_VIEWPORT), 4)
    uint32_t ifilt, iunf, itip, sector;
    MO(CEC_MO_VIEWPORT, t->vp_x);
    MO(CEC_MO_VIEWPORT + 4, t->vp_y);
    MO(CEC_MO_CLIENT, t->game_x);
    MO(CEC_MO_CLIENT + 4, t->game_y);
    MO(CEC_MO_PICK_FILT, ifilt);
    MO(CEC_MO_PICK_UNF, iunf);
    MO(CEC_MO_WORLD, t->wx);
    MO(CEC_MO_WORLD + 4, t->wy);
    MO(CEC_MO_WORLD + 8, t->wz);
    MO(CEC_MO_MAP, t->map_x);
    MO(CEC_MO_MAP + 4, t->map_y);
    MO(CEC_MO_PICK_TIP, itip);
    MO(CEC_MO_SECTOR, sector);
#undef MO
    t->ok = 1;
    t->cam_x = t->map_x - t->vp_x;
    t->cam_y = t->map_y - t->vp_y;
    t->over_world = cec_over_world(mouse_known, mouse_x, mouse_y, t->game_x, t->game_y);
    uint32_t cur = rd32(CEC_VA_CURSOR_REC_PTR);
    if (cur) {
        t->cursor_id = rd32(cur);
        t->cursor_mask = rd32(cur + 0xCC);
        uint32_t np = rd32(cur + 8);
        if (np && cec_read(np, t->cursor_name, sizeof t->cursor_name - 1)) t->cursor_name[sizeof t->cursor_name - 1] = 0;
    }
    if (eng) t->selected_id = rd32(eng + CEC_OFF_ENGINE_SELECTED_ID);
    t->all_count = read_list(em, CEC_EM_ALL_COUNT, CEC_EM_ALL, all, CEC_MAX_ELEMS);
    t->pick_count = read_list(em, CEC_EM_PICK_COUNT, CEC_EM_PICK, pick, CEC_MAX_ELEMS);
    if (iunf < (uint32_t)t->all_count) read_elem(all[iunf], &t->unf);
    if (ifilt < (uint32_t)t->all_count) read_elem(all[ifilt], &t->filt);
    if (itip < (uint32_t)t->all_count) read_elem(all[itip], &t->tip);
    if (sector) {
        uint32_t flags = 0;
        t->sector_known = cec_read(sector, &t->sector_type, 4) && cec_read(sector + 0x50, &flags, 4);
        t->sector_flags = flags;
    }
    t->walk = cec_walk_class(t->sector_known, t->sector_type, t->sector_flags);
    t->unf_stale = t->unf.addr && !contains(t->unf.rect, t->map_x, t->map_y);
    /* live re-evaluation of FUN_005985f0's rule: rectangle contains the point, largest world y wins */
    for (int i = 0; i < t->pick_count; i++) {
        cec_elem e;
        if (!pick[i] || !read_elem(pick[i], &e) || !contains(e.rect, t->map_x, t->map_y)) continue;
        if (!t->live.addr || e.y > t->live.y) t->live = e;
    }
    /* dead bodies (FL_MUERTO): not in the pick list, so only visible to this scan. Stage 4.2: only bodies the
     * game itself keeps in "5 VISIBLES" and outside any building/vehicle count (cec_body_eligible); others are
     * recorded as rejected for the log, never classified. */
    for (int i = 0; i < t->all_count; i++) {
        cec_elem e;
        if (!all[i] || !read_elem(all[i], &e) || !(e.flags & CEC_FL_MUERTO) || !contains(e.rect, t->map_x, t->map_y))
            continue;
        cec_elem *dst = cec_body_eligible(e.kind, e.flags, e.member, e.compart) ? &t->body : &t->body_rejected;
        if (!dst->addr || e.y > dst->y) *dst = e;
    }
    /* 5.6: the Hand's body finder FUN_00598360 (thiscall on the engine): the engine's body list, the map point inside
     * the element's rectangle, the largest world y wins (the game replaces only on a strictly larger y) */
    if (eng) {
        static uint32_t bodies[CEC_MAX_ELEMS];
        uint32_t n = rd32(eng + CEC_ENG_BODIES_COUNT), arr = rd32(eng + CEC_ENG_BODIES);
        if (n > CEC_MAX_ELEMS) n = CEC_MAX_ELEMS;
        if (arr && n && cec_read(arr, bodies, n * 4)) {
            for (uint32_t i = 0; i < n && bodies[i] != 0xFFFFFFFFu; i++) {
                cec_elem e;
                t->body_list_count++;
                if (!bodies[i] || !read_elem(bodies[i], &e)) continue;
                if (!(t->map_x >= e.rect[0] && t->map_x < e.rect[0] + e.rect[2] && t->map_y >= e.rect[1] &&
                      t->map_y < e.rect[1] + e.rect[3]))
                    continue;
                if (!t->hand.addr || e.y > t->hand.y) t->hand = e;
            }
        }
    }
    cec_elem_facts fu, fl, fb;
    elem_facts(&t->unf, &fu);
    elem_facts(&t->live, &fl);
    elem_facts(&t->body, &fb);
    t->cls = cec_classify_target(gameplay, t->over_world, &fu, &fb, t->selected_id);
    t->cls_live = cec_classify_target(gameplay, t->over_world, &fl, &fb, t->selected_id);
}

int cec_elem_read(uint32_t addr, cec_elem *e) { return read_elem(addr, e); }

int cec_elem_present(uint32_t addr, uint32_t id, int kind, int *alive)
{
    static uint32_t all[CEC_MAX_ELEMS];
    *alive = 0;
    uint32_t em = rd32(CEC_VA_ELEMS_PTR);
    if (!em || !addr) return 0;
    int n = read_list(em, CEC_EM_ALL_COUNT, CEC_EM_ALL, all, CEC_MAX_ELEMS);
    for (int i = 0; i < n; i++) {
        if (all[i] != addr) continue;
        cec_elem e;
        if (!read_elem(addr, &e) || e.id != id || e.kind != kind) return 0;
        *alive = !(e.flags & CEC_FL_MUERTO);
        return 1;
    }
    return 0;
}

void cec_elem_str(const cec_elem *e, char *out, unsigned n)
{
    if (!e->addr) { _snprintf(out, n, "-"); out[n - 1] = 0; return; }
    _snprintf(out, n, "%s[k%d id=%#x fl=%#x m=%#x in=%#x%s]", e->name[0] ? e->name : "?", e->kind, (unsigned)e->id,
              (unsigned)e->flags, (unsigned)e->mask, (unsigned)e->member, e->compart ? " inside" : "");
    out[n - 1] = 0;
}
