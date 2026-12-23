/* Stage 8.1 (D163): configuration helpers. Pure code; see cec_cfg.h. The key classification uses the game's own key
 * handling (G.22.4: item hot keys A B D E F G H I J K L M O Q R T U W X, C/S crouch/stand, P pause, Tab interface
 * left/right, F1-F12 translated, digits select commandos; N V Y Z free; Space, Caps Lock and the side mouse buttons
 * unused in the world view) and the mod's own rules (Ctrl is the game's own Ctrl+click - vehicle and machine-gun fire, SMG volleys, portrait grouping -
 * so it is never the Combat Mode key and only on request the pan key, D170; while Shift or Alt is held the
 * game's own camera/eye mode takes the world clicks, G.21, and panning never starts). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cec_cfg.h"

void cec_cfg_clean(char *s)
{
    if (!s) return;
    char *c = strpbrk(s, ";#");
    if (c) *c = 0;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    size_t i = 0;
    while (s[i] && isspace((unsigned char)s[i])) i++;
    if (i) memmove(s, s + i, strlen(s + i) + 1);
}

static int eqi(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return *a == *b;
}

int cec_cfg_bool(const char *s, int *v)
{
    char b[16];
    if (!s || strlen(s) >= sizeof b) return 0;
    strcpy(b, s);
    cec_cfg_clean(b);
    static const char *t[] = {"1", "on", "true", "yes"}, *f[] = {"0", "off", "false", "no"};
    for (int i = 0; i < 4; i++) {
        if (eqi(b, t[i])) { *v = 1; return 1; }
        if (eqi(b, f[i])) { *v = 0; return 1; }
    }
    return 0;
}

static const struct {
    const char *name;
    int vk;
    const char *label;
} k_names[] = {
    {"LCTRL", CEC_VK_LCONTROL, "Left Ctrl"},   {"RCTRL", CEC_VK_RCONTROL, "Right Ctrl"},
    {"CTRL", CEC_VK_CONTROL, "Ctrl"},          {"LSHIFT", CEC_VK_LSHIFT, "Left Shift"},
    {"RSHIFT", CEC_VK_RSHIFT, "Right Shift"},  {"SHIFT", CEC_VK_SHIFT, "Shift"},
    {"LALT", CEC_VK_LMENU, "Left Alt"},        {"RALT", CEC_VK_RMENU, "Right Alt"},
    {"ALT", CEC_VK_MENU, "Alt"},               {"SPACE", CEC_VK_SPACE, "Space"},
    {"TAB", CEC_VK_TAB, "Tab"},                {"CAPSLOCK", CEC_VK_CAPITAL, "Caps Lock"},
    {"MOUSE4", CEC_VK_XBUTTON1, "mouse button 4"}, {"MOUSE5", CEC_VK_XBUTTON2, "mouse button 5"},
    {"XBUTTON1", CEC_VK_XBUTTON1, "mouse button 4"}, {"XBUTTON2", CEC_VK_XBUTTON2, "mouse button 5"},
};

static void label_of(int vk, char *out, size_t n)
{
    for (unsigned i = 0; i < sizeof k_names / sizeof k_names[0]; i++)
        if (k_names[i].vk == vk) { snprintf(out, n, "%s", k_names[i].label); return; }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) snprintf(out, n, "%c", vk);
    else if (vk >= CEC_VK_F1 && vk <= CEC_VK_F12) snprintf(out, n, "F%d", vk - CEC_VK_F1 + 1);
    else snprintf(out, n, "key 0x%02X", vk);
}

int cec_cfg_key(const char *s, cec_key *k)
{
    char b[24];
    if (!s || strlen(s) >= sizeof b) return 0;
    strcpy(b, s);
    cec_cfg_clean(b);
    if (!b[0]) return 0;
    int vk = 0;
    for (unsigned i = 0; i < sizeof k_names / sizeof k_names[0] && !vk; i++)
        if (eqi(b, k_names[i].name)) vk = k_names[i].vk;
    if (!vk && strlen(b) == 1 && isalnum((unsigned char)b[0])) vk = toupper((unsigned char)b[0]);
    if (!vk && (b[0] == 'F' || b[0] == 'f') && isdigit((unsigned char)b[1])) {
        char *e = NULL;
        long f = strtol(b + 1, &e, 10);
        if (e && !*e && f >= 1 && f <= 12) vk = CEC_VK_F1 + (int)f - 1;
    }
    if (!vk && isdigit((unsigned char)b[0])) {
        char *e = NULL;
        long v = strtol(b, &e, 0);
        if (e && !*e && v > 0 && v < 256 && !(v >= '0' && v <= '9' && strlen(b) == 1)) vk = (int)v;
    }
    if (!vk) return 0;
    k->vk = vk;
    label_of(vk, k->label, sizeof k->label);
    return 1;
}

const char *cec_cfg_key_refusal(int vk, int for_what, const char **warn)
{
    if (warn) *warn = NULL;
    switch (vk) {
    case CEC_VK_CONTROL: case CEC_VK_LCONTROL: case CEC_VK_RCONTROL:
        if (for_what == CEC_KEYFOR_COMBAT) return "Ctrl is the game's own Ctrl+click (vehicle and machine-gun fire, SMG volleys, grouping) and Ctrl+S/L";
        if (warn) *warn = "while Ctrl pans, the game's own Ctrl+click over the world view (vehicle and machine-gun fire, SMG "
                          "volleys) is held back like every click; Ctrl+click on the portraits still groups";
        return NULL;
    case CEC_VK_SHIFT: case CEC_VK_LSHIFT: case CEC_VK_RSHIFT:
        return "while Shift is held the game's own 'eye' mode takes the world clicks and the cursor";
    case CEC_VK_MENU: case CEC_VK_LMENU: case CEC_VK_RMENU:
        if (for_what == CEC_KEYFOR_PAN) return "panning never starts while Alt or Shift is held";
        if (warn) *warn = "while Alt is held the game's own camera-tracking mode takes the world clicks and the cursor";
        return NULL;
    case CEC_VK_TAB: return "Tab is the game's own hot key (interface left/right)";
    case CEC_VK_SPACE: case CEC_VK_CAPITAL: case CEC_VK_XBUTTON1: case CEC_VK_XBUTTON2: return NULL;
    }
    if (vk >= 'A' && vk <= 'Z') {
        if (strchr("NVYZ", vk)) return NULL;
        return vk == 'P' ? "P is the game's pause key"
               : vk == 'C' || vk == 'S' ? "C and S are the game's crouch/stand keys"
                                        : "the letter is one of the game's item hot keys";
    }
    if (vk >= '1' && vk <= '6') return "1-6 are the game's commando selection keys";
    if (vk == '0' || (vk >= '7' && vk <= '9')) {
        if (warn) *warn = "the game's use of this digit is not verified (1-6 select commandos)";
        return NULL;
    }
    if (vk >= CEC_VK_F1 && vk <= CEC_VK_F12) {
        if (warn) *warn = "the game reads F1-F12; whether it uses this one is not verified";
        return NULL;
    }
    if (vk == 0x01 || vk == 0x02 || vk == 0x04) return "the left, right and middle mouse buttons cannot be used";
    if (warn) *warn = "a key not classified by the mod: the game may use it";
    return NULL;
}

int cec_cfg_pan_key(int requested, int combat)
{
    if (requested && requested != combat) return requested;
    return combat == CEC_VK_Z ? CEC_VK_V : CEC_VK_Z;
}

/* player settings in [Settings]; diagnostics in [Diagnostics]; everything else (test hooks, experiments, developer
 * tools: CEC_TEST_*, CEC_GRACE_MS, CEC_EXPERIMENT_PICK, CEC_SEQ_DECOY, CEC_UNVERIFIED_COMMANDOS) only from the
 * environment */
static const char *const k_player[] = {
    "DISABLE", "CONTEXT", "WHEEL", "INTERNAL", "CTX_MOTION", "CTX_MEMORY", "HOVER_REFRESH", "IDLE_DISARM",
    "CURSOR_H1", "CURSOR_H2", "GROUND_EQUIPMENT", "DECOY_CONTEXT", "SHOVEL_CONTEXT", "DEPLOY_CONTEXT",
    "ZODIAC_CONTEXT", "HAND_CONTEXT", "PICKUP_CONTEXT", "AID_CONTEXT", "AID_SELF", "GRENADE_GROUND", "COMBAT",
    "COMBAT_KEY", "GROUP_COMBAT", "PAN", "PAN_KEY", "PAN_SENS", "PAN_INVERT", "PAN_INPUT", "PAN_CLICKS",
    "PAN_CURSOR", NULL};
static const char *const k_diag[] = {"DEBUG", "TARGET_DIAG", "MOVE_DIAG", "TIMING_DIAG", NULL};

int cec_cfg_section(const char *name)
{
    for (int i = 0; k_player[i]; i++)
        if (eqi(name, k_player[i])) return 1;
    for (int i = 0; k_diag[i]; i++)
        if (eqi(name, k_diag[i])) return 2;
    return 0;
}

const char *cec_cfg_section_name(int section) { return section == 1 ? "Settings" : section == 2 ? "Diagnostics" : NULL; }

const char *cec_cfg_known(int section, int n)
{
    const char *const *l = section == 1 ? k_player : section == 2 ? k_diag : NULL;
    if (!l || n < 0) return NULL;
    for (int i = 0; i <= n; i++)
        if (!l[i]) return NULL;
    return l[n];
}

int cec_cfg_alias_pick(int env_new, int env_old, int ini_new, int ini_old)
{
    return env_new ? 1 : env_old ? 2 : ini_new ? 3 : ini_old ? 4 : 0;
}
