/* Stage 8.1 (D163): configuration helpers - value cleaning, booleans, key names and their classification, and the
 * settings that cec.ini may hold. Pure code (no Windows calls), tested by test_native. Names are analyst-assigned. */
#ifndef CEC_CFG_H
#define CEC_CFG_H

/* virtual-key codes used here (the Windows values) */
#define CEC_VK_XBUTTON1 0x05
#define CEC_VK_XBUTTON2 0x06
#define CEC_VK_TAB 0x09
#define CEC_VK_SHIFT 0x10
#define CEC_VK_CONTROL 0x11
#define CEC_VK_MENU 0x12
#define CEC_VK_CAPITAL 0x14
#define CEC_VK_SPACE 0x20
#define CEC_VK_V 0x56
#define CEC_VK_Z 0x5A
#define CEC_VK_F1 0x70
#define CEC_VK_F12 0x7B
#define CEC_VK_LSHIFT 0xA0
#define CEC_VK_RSHIFT 0xA1
#define CEC_VK_LCONTROL 0xA2
#define CEC_VK_RCONTROL 0xA3
#define CEC_VK_LMENU 0xA4
#define CEC_VK_RMENU 0xA5

/* trims surrounding whitespace and an inline comment (from ';' or '#'); in place */
void cec_cfg_clean(char *s);

/* 1 = understood: 1/0, on/off, true/false, yes/no (any case) -> *v */
int cec_cfg_bool(const char *s, int *v);

/* key binding: name (any case, surrounding whitespace ignored) or a virtual-key number 1..255 */
typedef struct {
    int vk;
    char label[24];
} cec_key;
int cec_cfg_key(const char *s, cec_key *k); /* 1 = a supported key name or number */

/* what a key is used for; for = CEC_KEYFOR_COMBAT or CEC_KEYFOR_PAN. Returns NULL if the key may be used; otherwise
 * the reason it is refused. *warn (may be NULL) receives a caution for allowed keys whose use is unverified or has
 * a side effect (NULL if none). */
enum { CEC_KEYFOR_COMBAT = 1, CEC_KEYFOR_PAN = 2 };
const char *cec_cfg_key_refusal(int vk, int for_what, const char **warn);

/* Stage 8.2 (D170): the camera panning key actually used. requested = the accepted PAN_KEY (0: not set or refused),
 * combat = the Combat Mode key in use (0: Combat Mode off). The requested key unless it is the Combat Mode key;
 * otherwise the default Z, or V when Z is the Combat Mode key. The fallback is never the Combat Mode key and never Ctrl
 * (which would take the game's own Ctrl+click: vehicle and machine-gun fire, SMG volleys). */
int cec_cfg_pan_key(int requested, int combat);

/* which cec.ini section may hold a setting (name without the CEC_ prefix): 1 [Settings] (player), 2 [Diagnostics],
 * 0 = environment only (test hooks, experiments, developer tools) */
/* Stage 8.3 (D172): which of a setting's two names is used. Arguments: set in the environment under the new name,
 * under the old alias, in cec.ini under the new name, under the old alias. Returns 1..4 (that argument) or 0 (none).
 * The environment beats cec.ini whichever name is used; within one source the new name wins. */
int cec_cfg_alias_pick(int env_new, int env_old, int ini_new, int ini_old);
int cec_cfg_section(const char *name);
const char *cec_cfg_section_name(int section);
/* the n-th known name of a section (NULL past the end) */
const char *cec_cfg_known(int section, int n);
#endif
