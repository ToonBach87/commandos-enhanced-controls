/* Read-only view of Commandos BEL (GOG, SHA-256 349fab97...0dd7) game state.
 * All offsets come from Stage 1 static analysis and are validated at runtime in Stage 2.3
 * (research/reverse_engineering/F_runtime_validation.md). Names are analyst-assigned. */
#ifndef CEC_GAME_H
#define CEC_GAME_H
#include <stdint.h>

#define CEC_EXE_SHA256 "349fab97a81f0e1403adaac410d38a08b0bb92f8399405715e6e0c640a2d0dd7"

/* static addresses (VA; the exe has no relocations) */
#define CEC_VA_ENGINE_PTR 0x007812B8u      /* DAT_007812b8 = new ClassEngineJuego */
#define CEC_VT_ENGINE 0x006F3828u          /* ClassEngineJuego::vftable */
#define CEC_VT_SUBIF_ALIADO 0x006F8AE4u    /* ClassSubInterfaceAliado::vftable */
#define CEC_VT_SUBIF_MULTIPLE 0x006F9054u  /* ClassSubInterfaceMultiple::vftable (group selection, G.22) */
#define CEC_VA_GAME_WNDPROC 0x0063D890u    /* window procedure registered by FUN_0063f110 */
#define CEC_VA_ITEM_PISTOLA 0x00771DE0u    /* knapsack item table record {hotkey 'G', ..., type 1} */
#define CEC_VA_ITEM_CUCHILLO 0x00771E08u   /* knapsack item table record {hotkey 'X', ..., type 7} */
#define CEC_VA_INPUT_QUEUE_PTR 0x007B72DCu /* DAT_007b72dc: game input queue (filled by FUN_0062c140 from the
                                              window procedure, applied once per frame); +4 = index of the
                                              last entry, -1 when empty (FUN_0062c090; runtime F.8) */

/* object offsets */
#define CEC_OFF_ENGINE_CTL 0x1428  /* engine -> interface controller (exists already at the main menu) */
#define CEC_OFF_ENGINE_MODE 0x108  /* engine mode: 0 playing, 1 menu open, 0xe/0x11 other in-game modes */
#define CEC_OFF_ENGINE_FLAG110 0x110 /* FUN_00594590 blocks gameplay input when this is 1 */
#define CEC_OFF_ENGINE_FRAME 0x34  /* frame counter, +1 per game frame (20 fps); also +0x60 (F.8) */
#define CEC_OFF_ENGINE_NET 0xF4    /* network session object; 0 in single player (FUN_00593ce0, FUN_005e6d40; G.8) */
#define CEC_OFF_ENGINE_SELID 0x64  /* id (+0x4) of the commando the engine has selected */
#define CEC_OFF_UNIT_ID 0x4
#define CEC_OFF_QUEUE_LAST 0x4     /* input queue: index of the last entry, -1 = empty */
#define CEC_OFF_CTL_SUBIF 0x380    /* controller -> current sub-interface (selected commando panel) */
#define CEC_OFF_SUB_TOKEN 0x8      /* inline char[] token, e.g. "COMANDO" */
#define CEC_OFF_SUB_SLOTS 0xD80    /* -> slot array, 0x94 bytes each, terminated by type 0 */
#define CEC_OFF_SUB_STATE 0xDB4
#define CEC_OFF_SUB_UNIT 0xDB8
#define CEC_OFF_SUB_ARMED 0xDBC    /* -> armed slot */
#define CEC_OFF_SUB_SEL 0xDC0      /* -> selected slot */
#define CEC_OFF_SUB_TOGGLE 0xF84   /* highlighted item: type whose slot +0x34 is set (FUN_005dea50 / FUN_005deab0), 0 = none */
#define CEC_SLOT_SIZE 0x94
#define CEC_OFF_SLOT_TYPE 0x20
#define CEC_OFF_SLOT_DISPONIBLE 0x2C
#define CEC_OFF_SLOT_ACCION 0x48   /* action type; 0x23 in the built-in movement slot (panel +0xDC4) */
#define CEC_OFF_UNIT_FLAGS 0x338
#define CEC_OFF_UNIT_ACTION 0x33C

#define CEC_ITEM_PISTOLA 0x01
#define CEC_ITEM_CUCHILLO 0x07
#define CEC_TOKEN_GREEN_BERET "COMANDO"

enum cec_phase { CEC_PH_NO_ENGINE = 0, CEC_PH_NO_MISSION, CEC_PH_NO_ALLY_PANEL, CEC_PH_ALLY };

#define CEC_MAX_SLOTS 32
typedef struct {
    int phase;
    int mode, flag110, gameplay; /* gameplay = FUN_00594590 predicate */
    uint32_t engine, ctl, subif, unit, action;
    char subif_class[48];
    char token[16];
    int state;
    uint32_t uflags;
    int sel_type, armed_type;
    int armed_accion;            /* armed slot +0x48 (0x23 = built-in Goto slot), 0 if nothing armed */
    int toggle;                  /* panel +0xF84 */
    uint32_t net_session;        /* engine +0xF4 */
    uint32_t engine_sel_id, unit_id;
    int group;                   /* Stage 6.4: the current panel is the group panel (ClassSubInterfaceMultiple) */
    char action_class[48];
    int slot_count;
    struct { int type, disponible; } slots[CEC_MAX_SLOTS];
} cec_snapshot;

#ifdef _WIN32
int cec_read(uint32_t addr, void *out, unsigned n);  /* 1 if the whole range is committed & readable */
/* Stage 8.1 (D164): 1 if the n bytes of the game's code at va (n <= 256) are readable and their SHA-256 equals
 * sha_hex (64 lower-case hex digits). Replaces the embedded copies of the game's code (same ranges, same fail-closed
 * use: any read failure or difference = 0). */
int cec_code_ok(uint32_t va, unsigned n, const char *sha_hex);
extern volatile int cec_code_test_fail; /* test hook (CEC_TEST_CODE_MISMATCH=1 with CEC_TEST_HOOKS=1): every check fails */
void cec_snapshot_take(cec_snapshot *s);
int cec_gameplay_now(void);                           /* FUN_00594590 predicate only (4 reads) */
/* frame counter (0 if unavailable) and whether the game's input queue is empty (1 if unavailable) */
void cec_sync_read(uint32_t *frame, int *queue_empty);
/* Stage 6.4: the panel fields of any commando panel (ClassSubInterfaceAliado), e.g. a group member's; phase ALLY if
 * the vtable matches. Engine fields are not filled. */
void cec_snapshot_panel(cec_snapshot *s, uint32_t subif);
unsigned long cec_read_vq_calls(void);                 /* Stage 4.4 measurement: VirtualQuery calls so far */
int cec_static_check(char *why, unsigned n);           /* verifies vtables + item table in memory */
const char *cec_phase_name(int phase);
#endif
#endif
