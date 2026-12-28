/**
 * Implementation of the Debug Monitor Communication (Hardware Control).
 *
 * This provides the link between the Debug Controller (DC App) running here
 * and the Debug Monitor (DM) running on the Z80.
 *
 * This should run on Core-0 (primarily).
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 *
*/
#ifndef DMCOMM_H_
#define DMCOMM_H_

#include "dmcomm_t.h"

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Indicates that the DM has sent its initialized status.
 * @ingroup debugcontrol
 * 
 * 
 * @return bool True=DM has sent Initialized Status
 */
extern bool dm_available();

/**
 * @brief Get the current command op (pending or in-process)
 * @ingroup debugcontrol
 *
 * This returns the current (pending or in-process) command op. If no
 * command/op is pending or in-process this returns `CMD_NONE` (which is never
 * sent to the DM)
 * 
 * @return dmc_cmd_op_t Current command
 */
extern volatile const dmc_cmd_op_t* dmc_op_current();

/**
 * @brief Get the last command op sent to the DM
 * @ingroup debugcontrol
 * 
 * @return dmc_cmd_op_t Last command
 */
extern volatile const dmc_cmd_op_t* dmc_op_last();

/**
 * @brief Cancel any inprocess/pending DM operation
 * @ingroup debugcontrol
 *
 * This will cancel and reset any data bus operation (DMA, PIO, etc.) and
 * clear the command and read/write expected status flags.
 */
extern void dmc_op_cancel();

/**
 * @brief Operation in process state
 * @ingroup debugcontrol
 * 
 * Returns true is an operation is pending or in-process
 * 
 * @return bool True if operation pending or in-process 
 */
extern bool dmc_op_inprocess();

/**
 * @brief Request the DM perform an operation
 * @ingroup debugcontrol
 * 
 * Sets up an operation and set ATTN to awake the DM.
 * 
 * @param cmdop The command and buffer information
 * @return 0 if operation requested or the CMD that is currently in process.
 */
extern uint8_t dmc_op_request(dmc_cmd_op_t* cmdop);

/**
 * @brief Printable name for a given state
 * @ingroup debugcontrol
 * 
 * @param state The state 
 * @return const char* String name
 */
extern const char* dmc_op_state_name(dmc_cmd_op_state_t state);

/**
 * @brief Status of whether the DM needs the Breaks Spec updated
 * @ingroup debugcontrol
 * 
 * When the DM first boots or if the SBC modifies the DM memory, the
 * DM needs the Breaks Specification sent to it. This method returns the
 * status that the DM has sent.
 * 
 * @return bool true if the Breaks Spec is needed
 */
extern bool dmc_brks_needed();

/**
 * @brief Status of whether the target is the SBC (same board as debug monitor)
 * @ingroup debugcontrol
 * 
 * This is updated with Ready and Done status values received from the Debug Monitor.
 * 
 * @return bool True if the target is the Single Board Computer (same board) 
 */
extern bool dmc_tgt_is_sbc();

/**
 * @brief Status of whether the target was interrupted by the last ATTN generated
 * @ingroup debugcontrol
 * 
 * If the target was running when the last command was sent (ATTN asserted), this
 * status is set and this method returns `true`.
 * 
 * @return bool `true` if Target was interrupted by ATTN
 */
extern bool dmc_tgt_will_resume();

/**
 * @brief Initialize the module. Must be called once/only-once before module use.
 * @ingroup debugcontrol
 *
 * @return 0 if init good.
 */
extern int dmcomm_modinit();



#endif // DMCOMM_H_