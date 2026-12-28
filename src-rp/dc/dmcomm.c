/**
 * Implementation of the Debug Monitor Communication (Hardware Control).
 * 
 * This provides the link between the Debug Controller (DC App) running here
 * and the Debug Monitor (DM) running on the Z80.
 * 
 * This should run on Core-0 (exclusively).
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 *
*/
#include "dmcomm.h"
#include "dmcmdstat.h"

#include "board.h"
#include "cmt.h"
#include "dbusc.h"
#include "debug_support.h"
#include "msgpost.h"
#include "shell.h"
#include "util.h"

#include <ctype.h>

// ====================================================================
// Local Constants
// ====================================================================


// ====================================================================
// Data Section
// ====================================================================

static volatile bool _modinit_called;

static volatile bool _dm_alive;             // The Debug Monitor is Alive
static volatile bool _tgt_is_sbc;           // The Target is the Single-Board-Computer
static volatile bool _tgt_will_resume;      // The Target was running when ATTN received and will resume
static volatile bool _dm_brk_spec_needed;   // The DM has indicated that the Break Spec needs to be sent
static volatile dmc_cmd_op_t _cmd_last;     // The last command operation (for debugging)
static volatile dmc_cmd_op_t* _cmd_op;      // The command operation to perform/in-process
static volatile dmc_cmd_op_t _cmd_op_cannop;    // Command Operation with NOP to use for cancelled operations


// ====================================================================
// Local/Private Method Declarations
// ====================================================================

/**
 * @brief Clear the current command
 */
static inline void _cmd_op_clr() {
    _cmd_op = &_cmd_op_cannop;
    _cmd_op_cannop.cmd = CMD_NONE;
    _cmd_op_cannop.ctrlrd_expctd = false;
}

/**
 * @brief Copy the current command to the last (archive) location
 */
static inline void _cmd_archive() {
    _cmd_last = *_cmd_op;
    _cmd_op_clr();
}


// ====================================================================
// Run-After/Delay/Sleep Methods
// ====================================================================



// ====================================================================
// Message Handler Methods
// ====================================================================

static void _handle_attn_off_fs(cmt_msg_t* msg) {
    // De-assert ATTN
    bc_attn_set_on(false);
}

static void _handle_cmd_done(cmt_msg_t* msg) {
    // Nothing important in the message
    if (_cmd_op->state != DMC_COS_CANCELLED) {
        _cmd_op->state = DMC_COS_COMPLETED;
    }
    cmt_msg_t msg_cd;
    msg_cd.data.v32_vp.val.v32u = _cmd_op->state;
    msg_cd.data.v32_vp.vptr = (void*)_cmd_op->cmd;
    if (_cmd_op->on_cmplt0) {
        // Exec a specific handler
        cmt_exec0_init(&msg_cd, _cmd_op->on_cmplt0);
        post_core0(&msg_cd);
    }
    else {
        // Post for a general handler
        cmt_msg_init(&msg_cd, MSG0_DM_CMD_CMPLT);
        post_core0(&msg_cd);
    }
    _cmd_archive();
    _cmd_op->state = DMC_COS_UNINITIALIZED; // Set it as 'uninitialized' so it doesn't get used
}

static void _handle_dbus_xfer_done(cmt_msg_t* msg) {
    // Handled mostly for debugging
    if (debug_mode_enabled()) {
        bool wr = (msg->id == MSG0_DBUS_DWRITE_XFER_DONE);
        char* op = (wr ? "WR:" : "RD\n");
        shell_printf("Data %s", op);
    }
}


// ====================================================================
// IRQ Methods
// ====================================================================

/**
 * @brief Handle a CTRL register read by providing a value
 * @ingroup debugcontrol
 *
 * The Host is reading the CTRL register.
 *
 * The function prototype is:
 * bool ctrlrd_irq_fn(uint8_t* d)
 * 
 * This is executed as an IRQ Handler, so make is quick! (no printing)
 * 
 * There is SPECIAL CASE HANDLING for a cancelled operation. If the 
 * current operation is cancelled and it is a NOP we handle the read and
 * return the NOP instruction.
 *
 * @return True if we supplied a value (no more processing required)
 */
static ctrl_hdlr_action_t _ctrl_rd_hdlr(uint8_t* d) {
    ctrl_hdlr_action_t handled = CHA_NOT_HANDLED;
    if (_cmd_op->ctrlrd_expctd || (_cmd_op->cmd == DMNOP && _cmd_op->state == DMC_COS_CANCELLED)) {
        // We were expecting a DM read (or this is a 'Special NOP'), give it the command
        *d = _cmd_op->cmd;
        // We shouldn't get another read for this operation
        _cmd_op->ctrlrd_expctd = false;
        if (_cmd_op->state != DMC_COS_CANCELLED) {
            _cmd_op->state = DMC_COS_INPROCESS;
        }
        handled = CHA_VALUE_SET;
    }
    return handled;
}

static ctrl_hdlr_action_t _ctrl_wr_hdlr(uint8_t v) {
    // The host performed a WRITE to the CTRL port
    ctrl_hdlr_action_t handled = CHA_NOT_HANDLED;
    bool cmddone = false;
    if (v & DM_CMDSTAT_IND) {
        // Debug Monitor sent a status
        handled = CHA_WRITE_HANDLED;
        _dm_alive = true;
        // Mask the SBC bit out (other status values might include it - those three are guaranteed to)
        dm_stat_val_t dms = (dm_stat_val_t)(v & ~(DMSTATCFG_M | DMTGTRESUME_M | DMSTATSBC_M));
        // IDLE, READING COMMAND, and COMMAND DONE are guaranteed to include the additional status bits
        if (dms == DMIDLE || dms == DMOKCMDRD || dms == DMOPDONE) {
            _tgt_is_sbc = ((v & DMSTATSBC_M) != 0); // Assure that it's a BOOL
            _tgt_will_resume = ((v & DMTGTRESUME_M) != 0);
            _dm_brk_spec_needed = ((v & DMSTATCFG_M) != 0);
        }
        if (dms == DMOKCMDRD) {
            handled = CHA_WRITE_HANDLED_CLR_ATTN;
        }
        if (dms == DMOPDONE) {
            // Indicate that ATTN needs to be cleared at the end of this OP
            handled = CHA_WRITE_HANDLED_CLR_ATTN;
            // For Operation Done, we post Command Done in addition to status.
            cmddone = true;
        }
        else if (dms == DMTESTRUN) { // Auto-Test has started (they can take a while)
            // Indicate that ATTN needs to be cleared at the end of this OP
            handled = CHA_WRITE_HANDLED_CLR_ATTN;
        }
        else if (dms == DMTGTGO) { // DM it going into Target Mode (GO or Single-Step)
            // it could also be that the DM is returning to Target mode automatically.
            //
            // Indicate that ATTN needs to be cleared at the end of this OP
            handled = CHA_WRITE_HANDLED_CLR_ATTN;
            // For GO and SS - treat this status as 'complete' since BRKHIT and SSDONE
            // are handled differently from other command complete operations
            cmddone = true;
        }
        else if (dms == DMBRKHIT || dms == DMSSDONE) {
            // Break Hit or Single-Step Done don't require status handling
        }
        else if ((v & DMRSTEXEC) == DMRSTEXEC) {
            // DM is reporting that it executed an unexpected RST instruction.
            // This is sent when the problem occurs, not in response to a command.
            // Just post the status.
        }
        // Post the message with the status
        cmt_msg_t postmsg;
        postmsg.data.value8u = v;
        cmt_msg_init(&postmsg, MSG0_DM_STATUSRCVD);
        post_core0(&postmsg);
        if (cmddone) {
            cmt_msg_t cmd_done_msg;
            cmt_exec0_init(&cmd_done_msg, _handle_cmd_done);
            post_core0(&cmd_done_msg);
        }
        if (handled == CHA_WRITE_HANDLED_CLR_ATTN) {
            // ATTN will be cleared, cancel the Fail-Safe operation
            scheduled_msg_cancel3(MSG0_EXEC, _handle_attn_off_fs, 0);
        }
    }
    return handled;
}


// ====================================================================
// Local/Private Methods
// ====================================================================



// ====================================================================
// Public Methods
// ====================================================================

bool dm_available() {
    return _dm_alive;
}

volatile const dmc_cmd_op_t* dmc_op_current() {
    return _cmd_op;
}

volatile const dmc_cmd_op_t* dmc_op_last() {
    return &_cmd_last;
}

static void _dmc_op_cancel(cmt_msg_t* msg) {
    bool cancelled = false;
    bool stage_nop = false;
    switch (_cmd_op->state) {
    case DMC_COS_REQUESTING:
        cancelled = true;
        break;
    case DMC_COS_PENDING:
        // cancel any staged operation in the DBUS
        dbus_cancel_ops();
        cancelled = true;
        break;
    case DMC_COS_INPROCESS:
        // An operation has already been sent to DM
        // Cancel the DBUS operation and send a NOP to DM
        dbus_cancel_ops();
        cancelled = true;
        stage_nop = true;
        break;
    default:
        break;
    }
    if (cancelled) {
        _cmd_op->state = DMC_COS_CANCELLED;
        _cmd_archive();
        if (_cmd_op->on_cmplt0) {
            cmt_msg_t msg;
            msg.data.v32_vp.val.v32 = (int32_t)DMC_COS_CANCELLED;
            msg.data.v32_vp.vptr = (void*)_cmd_op->cmd;
            cmt_exec0_init(&msg, _cmd_op->on_cmplt0);
            post_core0(&msg);
        }
        if (stage_nop) {
            // Send a NOP to DM but don't mark it as IN_PROCESS here
            // (this is a special case operation)
            dmc_cmd_op_t special_nop;
            special_nop.cmd = DMNOP;
            special_nop.state = DMC_COS_CANCELLED; // We set it as cancelled
            _cmd_op = &special_nop;
            _cmd_op->ctrlrd_expctd = false;          // The DM might read, but 'Special NOP' handles it
            // If there is a scheduled message to set ATTN off - Cancel it!
            scheduled_msg_cancel3(MSG0_EXEC, _handle_attn_off_fs, 0);
            // Poke the DM to have it contact us to get a command
            bc_set_wait();
            bc_attn_force_off(); // When cancelling, FORCE ATTN OFF
            bc_attn_set_on(true);  // Raises ATTN
            bc_clear_wait();  // Release the Z80
            // Schedule ATTN OFF as a failsafe
            cmt_msg_t attn_msg;
            cmt_exec0_init(&attn_msg, _handle_attn_off_fs);
            schedule_core0_msg_in_ms(1800, &attn_msg);   // DM command complete should occur much sooner than this
        }
    }
    // Assure that CTRL Port operations are enabled
    dbus_start_ctrl_port();
}

void dmc_op_cancel() {
    if (get_core_num() == 0) {
        _dmc_op_cancel(NULL);
    }
    else {
        cmt_msg_t exec;
        cmt_exec0_init(&exec, _dmc_op_cancel);
        post_core0(&exec);
    }
}

bool dmc_op_inprocess() {
    return (_cmd_op->state == DMC_COS_PENDING || _cmd_op->state == DMC_COS_INPROCESS);
}

uint8_t dmc_op_request(dmc_cmd_op_t* cmdop) {
    // Check if a command is in process
    if (dmc_op_inprocess()) {
        cmdop->state = DMC_COS_OTHER_IP;
        return _cmd_op->cmd;
    }
    //
    // There are 5 options when it comes to data transfers...
    //  1) No data
    //  2) Single send
    //  3) Double (chained) send
    //  4) Single receive
    //  5) Send then Receive
    //
    cmdop->state = DMC_COS_PENDING;
    _cmd_op = cmdop;
    bool data_xfer = false;
    if (_cmd_op->send_cnt1 || _cmd_op->recv_cnt) {
        data_xfer = true;
        if (_cmd_op->send_cnt1 && _cmd_op->send_cnt2) {
            // Chained Sends
            dbus_prep_send2(_cmd_op->send_buf1, _cmd_op->send_cnt1, _cmd_op->send_buf2, _cmd_op->send_cnt2);
        }
        else if (_cmd_op->send_cnt1 && _cmd_op->recv_cnt) {
            // Send then Receive
            dbus_prep_sendrecv(_cmd_op->send_buf1, _cmd_op->send_cnt1, _cmd_op->recv_buf, _cmd_op->recv_cnt);
        }
        else if (_cmd_op->send_cnt1) {
            // Single Send
            dbus_prep_send1(_cmd_op->send_buf1, _cmd_op->send_cnt1);
        }
        else {
            // Just Receive
            dbus_prep_recv(_cmd_op->recv_buf, _cmd_op->recv_cnt);
        }
    }
    _cmd_op->ctrlrd_expctd = true;
    if (data_xfer) dbus_start_dataop();
    // If there is a scheduled message to set ATTN off - Cancel it!
    scheduled_msg_cancel3(MSG0_EXEC, _handle_attn_off_fs, 0);
    // Poke the DM to have it contact us to get a command
    bc_attn_set_on(false);
    bc_attn_set_on(true);  // Raises ATTN
    //
    // Schedule ATTN OFF as a failsafe
    cmt_msg_t attn_msg;
    cmt_exec0_init(&attn_msg, _handle_attn_off_fs);
    schedule_core0_msg_in_ms(1800, &attn_msg);   // DM command complete should occur much sooner than this
    return (0);
}

static const char* _op_state_names[] = {
    "UNINITIALIZED",
    "REQUESTING",
    "PENDING",
    "INPROCESS",
    "COMPLETED",
    "CANCELLED",
    "OTHER-IS-IP",   // Another operation is in process
    "ERROR",
    "UNKNOWN"
};
const char* dmc_op_state_name(dmc_cmd_op_state_t state) {
    int ndx = (int)state % 9;
    return _op_state_names[ndx];
}

bool dmc_brks_needed() {
    return _dm_brk_spec_needed;
}

bool dmc_tgt_is_sbc() {
    return _tgt_is_sbc;
}

bool dmc_tgt_will_resume() {
    return _tgt_will_resume;
}

// ====================================================================
// Initialization/Start-Up Methods
// ====================================================================

int dmcomm_modinit() {
    if (_modinit_called) {
        board_panic("!!! dmcomm_modinit: Called more than once !!!");
    }
    _modinit_called = true;

    _dm_brk_spec_needed = true; // At init, indicate that the DM needs the Breaks Spec

    cmt_msg_hdlr_add(MSG0_DBUS_DREAD_XFER_DONE, _handle_dbus_xfer_done);
    cmt_msg_hdlr_add(MSG0_DBUS_DWRITE_XFER_DONE, _handle_dbus_xfer_done);

    // Set our CTRL handlers
    dbus_ctrl_rd_hdlr_set(_ctrl_rd_hdlr);
    dbus_ctrl_wr_hdlr_set(_ctrl_wr_hdlr);

    // Allow CTRL Port operations
    dbus_start_ctrl_port();

    return 0;
}

