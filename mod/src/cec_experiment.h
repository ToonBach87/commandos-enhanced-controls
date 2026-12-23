/* Stage 4.2 experiments (disabled by default): controlled calls of verified original functions.
 * See cec_experiment.c for the evidence and the guards. Names are analyst-assigned. */
#ifndef CEC_EXPERIMENT_H
#define CEC_EXPERIMENT_H
#include <stdint.h>
#include "cec_internal.h" /* CEC_VA_ONCOMMAND, CEC_VA_DESELECT(_THUNK) */

#define CEC_VA_PICK_UNF 0x005985F0u       /* FUN_005985f0 (analyst: PickUnfiltered), ClassEngineJuego slot +0x28 */
#define CEC_VA_PICK_UNF_THUNK 0x00402E46u /* the slot's value: jmp 0x5985F0 */
#define CEC_VA_RCLICK_THUNK 0x0040A36Cu   /* ClassSubInterfaceAliado slot +0x60: jmp 0x5DFF80 (analyst: OnRightClick) */

#ifdef _WIN32
/* E1: the game's own unfiltered pick at a map-pixel point. Returns 0 if the experiment is disabled/unverified or
 * the element lists are not available; otherwise 1 and *index_out = all-list index or -1. Game thread only. */
int cec_exp_pick(int map_x, int map_y, int *index_out);
uint32_t cec_exp_index_elem(int index);
/* E2: test-triggered only. Calls Deselect in panel state 5 only; returns 1 if called, else 0 with the reason. */
int cec_exp_deselect_state5(char *why, unsigned n);
/* E3: test-triggered only. OnCommand(5, item_type, 0) = what the knapsack menu does for an item button, executed
 * immediately on the game thread. Knife/pistol of the Green Beret only; never for the selected or armed item. */
int cec_exp_select_item(int item_type, char *why, unsigned n);
#endif
#endif
