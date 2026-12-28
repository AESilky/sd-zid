/**
 * Implementation of the Debug Operation Controller (Application).
 * 
 * This is the Main Application for this device.
 * It should initialize any other application (Core-1) modules used.
 * 
 * It bridges the gap between applications (core-1) and hardware (Core-0)
 * Care should be taken in this module to understand what is being run
 * in Core-1 (Apps) and what is being run in Core-0 (HWRT).
 * 
 * Operations in cmd should be strictly Core-1, while interactions with 
 * dmcomm and dbusc should be strictly Core-0.
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 *
*/
#include "dc.h" // Declarations for the Debug Operations Controller methods
#include "dmcomm.h"

#include "cmd/cmds.h"
#include "dcmsg.h"
#include "dmcmdstat.h"
#include "z80reg.h"

#include "board.h"
#include "calc.h"
#include "cmt.h"
#include "dbusc.h"
#include "debug_support.h"
#include "msgpost.h"
#include "shell.h"
#include "util.h"
#include "nbase.h"
#include "num.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ====================================================================
// Local Constants and types
// ====================================================================

#define DM_VERSION_LEN 16   // Buffer len to hold: YYYYMMDDvNNN.nn and terminating null
#define DMSIM_STAT1DLY 30   // Delay (ms) before simulated status 1
#define DMSIM_STATnDLY  2   // Delay (ms) before simulated status 1

typedef void (*dm_op_func) (msg_handler_fn on_cmplt1);

// ====================================================================
// Data Section
// ====================================================================

static volatile bool _modinit_called;


static volatile dmc_cmd_op_t _dm_op_inproc;     // The DM operation requested/in-process
static volatile bool _dm_sim;                   // Simulate DM activity to allow stand-alone dev
static volatile uint8_t _dm_sim_bval;           //  simulation byte value
static volatile uint16_t _dm_sim_wval;          //  simulation word value
static volatile dm_stat_val_t _dm_status;       // The Debug Monitor's status
static volatile dmmode_t _mode;                 // The current mode (UNKNOWN/DEBUG/TARGET/ERROR)

volatile char dm_ver[DM_VERSION_LEN];   // DM version
volatile dm_mp_opbuf_t dm_mp_opbuf;             // DM memory/port operation buffer
volatile dm_brkcfg_vb_t dm_brk_spec_vb;         // Breakpoints Spec within a Verified Block w/dirty flag

static int _dm_brk_vblk_len;                      //  size of the Verified Block

static volatile dm_op_func _on_brkspec_cmplt;   // The Operation Function to call when sending the Break Spec is complete
static volatile msg_handler_fn _on_brkspec_cmplt1;

static volatile char _promptbuf[128];           // Buffer to build the prompt into

static volatile bool _brk_bell;                 // Ring the bell when a break is hit
static volatile bool _uc;                       // Upper case

_Static_assert(sizeof(dmbrk_spec_s) < 255, "Payload exceeds uint8_t buflen");

// ====================================================================
// Local/Private Method Declarations
// ====================================================================

static void _oc_brkchain(cmt_msg_t* msg);
static void _oc_dmver(cmt_msg_t* msg);

static void _oc1_dm_brk_hit(cmt_msg_t* msg);
static void _oc1_dm_ssdone(cmt_msg_t* msg);

static void _dm_cmd_request(
    dm_cmd_t cmd,
    volatile uint8_t* send_buf1, int send_cnt1,
    volatile uint8_t* send_buf2, int send_cnt2,
    volatile uint8_t* recv_buf, int recv_cnt,
    msg_handler_fn on_cmplt0,
    msg_handler_fn on_cmplt1,
    void* vpdata);
static void _dm_rst_exec();
static void _dm_sim_update_buf();
static void _dm_target_running();

static void _print_cpu(bool prompt_en);
static const char* _prompt_prov();

// === Format Functions for the disassembler (see: z80disasm.h) === //

// fmtbyte_t
static void _fmt_byte(char* buf, uint8_t v);
// fmtindex_t
static void _fmt_index(char* buf, int8_t v);
// fmtword_t
static void _fmt_word(char* buf, uint16_t v);


// ====================================================================
// Run-After/Delay/Sleep Methods
// ====================================================================

static void _dm_ver_rad(void* d) { // Run after delay
    _dm_cmd_request(DMVER, NULL, 0, NULL, 0, (volatile uint8_t*)dm_ver, DM_VERSION_LEN - 1, _oc_dmver, NULL, NULL);
}


// ====================================================================
// Core-0 Message Handler Methods
// ====================================================================

static void _handle_dm_cmddone(cmt_msg_t* msg) {
    // We get this message if the DM is being simulated.
    //  Otherwise, the on_complete is executed directly
    //  when the status is received.
    dmc_cmd_op_state_t state_was = _dm_op_inproc.state;
    _dm_op_inproc.state = DMC_COS_COMPLETED;
    if (state_was == DMC_COS_INPROCESS && _dm_op_inproc.on_cmplt0) {
        cmt_exec0_init(msg, _dm_op_inproc.on_cmplt0);
        post_core0(msg);
    }
}

static void _handle_dm_statusrcvd(cmt_msg_t* msg) {
    dm_stat_val_t v = (dm_stat_val_t)msg->data.value8u;
    if (v & DM_CMDSTAT_IND) {
        // Debug Monitor sent a status
        if ((v & DMRSTEXEC) == DMRSTEXEC) {
            // The DM executed an unexpected RST command (an error). The DM can actually
            // still accept commands, but we want to let the user know that something
            // went wrong.
            _dm_rst_exec();
            goto FINALLY_;
        }
        // Mask the SBC and other status bits out (other status values might include them)
        dm_stat_val_t dms = (dm_stat_val_t)(v & ~(DMSTATCFG_M | DMTGTRESUME_M | DMSTATSBC_M));
        _dm_status = dms;
        switch (dms) {
        case DMIDLE:
            // We set a value to auto-return by the DMCOMM module for this.
            // so nothing needed here
            break;
        case DMOKCMDRD:
            // DM is responding to us, saying it is ready for a command
            if (_dm_sim) {
                dm_cmd_t cmd = _dm_op_inproc.cmd;
                if (cmd == DMGO || cmd == DMGOWREG || cmd == DMSTEP || cmd == DMSTEPWREG) {
                    // GO and STEP have a different status to signal they have started
                    msg->data.value8u = DMTGTGO;
                }
                else {
                    // Other commands will signal that they are done
                    msg->data.value8u = DMOPDONE;
                }
                int32_t delay = DMSIM_STATnDLY;
                cmt_msg_init(msg, MSG0_DM_STATUSRCVD);
                schedule_core0_msg_in_ms(delay, msg);
            }
            break;
        case DMOPDONE:
            // DM is responding to us, saying it finished the command
            // We also get a Command Done message.
            _mode = ((v & DMTGTRESUME_M) ? DMM_TARGET : DMM_DEBUG);
            if (_dm_sim) {
                cmt_msg_t oc_msg;
                int32_t delay = DMSIM_STATnDLY;
                oc_msg.data.v32_vp.vptr = (void*)_dm_op_inproc.cmd;
                oc_msg.data.v32_vp.val.v32u = DMC_COS_COMPLETED;
                _dm_op_inproc.state = DMC_COS_INPROCESS;
                cmt_msg_init(&oc_msg, MSG0_DM_CMD_CMPLT);
                schedule_core0_msg_in_ms(delay, &oc_msg);
            }
            break;
        case DMSSDONE:
            // DM Single-Step (requested) done
            _mode = DMM_DEBUG;
            if (_dm_sim) {
                // Simulate a step by incrementing the PC
                zregWv_t pc = regpc_gv();
                pc++;
                regpc_sv(pc);
                _oc1_dm_ssdone(msg);
            }
            else {
                // Get all the registers
                dm_getallreg(_oc1_dm_ssdone);
            }
            break;
        case DMBRKHIT:
            // DM hit a breakpoint
            _mode = DMM_DEBUG;
            // Get ALL the registers and let them know a break was hit
            dm_getallreg(_oc1_dm_brk_hit);
            break;
        case DMTGTGO:
            // DM is going to Target Mode
            _mode = DMM_TARGET;
            _dm_target_running();
            break;
        case DMCMDUK:
            // DM indicated that it doesn't know the command we sent
            volatile const dmc_cmd_op_t* oip = dmc_op_current();
            uint32_t cmd_ip = (uint32_t)oip->cmd;
            shell_printferr("%s [%02X]\n", dmm_cmd_unknown, cmd_ip);
            if (oip->on_cmplt0) {
                cmt_msg_t msgoc;
                // State and Command into v32_vp
                msgoc.data.v32_vp.val.v32u = (uint32_t)(DMC_COS_UNKNOWN);
                msgoc.data.v32_vp.vptr = (void*)cmd_ip;
                cmt_exec0_init(&msgoc, oip->on_cmplt0);
                post_core0(&msgoc);
            }
            break;
        default:
            _mode = DMM_ERROR;
            shell_printferr("\n%s [%02X]\n", dmm_status_error, (uint8_t)dms);
            break;
        }
    }
FINALLY_:
    return;
}


// ====================================================================
// Core-1 Message Handler Methods
// ====================================================================

static void _handle_ctrl_rd_unexptd(cmt_msg_t* msg) {
    // Handled mostly for debugging (on Core-1)
    // The host performed a READ from the CTRL port when we weren't expecting it
    //  MSG data is the count of occurrences
    shell_printferr("Unexpected: %u Host CTRL RD(s)\n", msg->data.value32u);
}

static void _handle_ctrl_wr_unexptd(cmt_msg_t* msg) {
    // Handled mostly for debugging (on Core-1)
    // The host performed a WRITE to CTRL when we weren't expecting it
    //  MSG data is the count of occurrences
    shell_printferr("Unexpected: %u Host CTRL WR(s)\n", msg->data.value32u);
}

static void _handle_data_rd_unexptd(cmt_msg_t* msg) {
    // Handled mostly for debugging (on Core-1)
    // The host performed a READ from DATA when we weren't expecting it
    //  MSG data is the count of occurrences
    shell_printferr("Unexpected: %u Host DATA RD(s)\n", msg->data.value32u);
}

static void _handle_data_wr_unexptd(cmt_msg_t* msg) {
    // Handled mostly for debugging (on Core-1)
    // The host performed a WRITE to DATA when we weren't expecting it
    //  MSG data is the count of occurrences
    shell_printferr("Unexpected: %u Host DATA WR(s)\n", msg->data.value32u);
}

static void _handle_dm_status_unknown(cmt_msg_t* msg) {
    shell_printferr("\n\n%s [%02X].\n", dmm_status_error, msg->data.value8u);
}

// ====================================================================
// Local/Private Methods
// ====================================================================

/**
 * Send the Breaks Spec to the DM and then call the Op Function that was
 * originally called.
 *
 * @param op_func The function to call when sending the Breaks Spec is complete.
 * @param on_cmplt1 The Message Handler function that was originally passed to the Op Func
 */
static void _dm_brkspec_chain(dm_op_func op_func, msg_handler_fn on_cmplt1) {
    _on_brkspec_cmplt = op_func;
    _on_brkspec_cmplt1 = on_cmplt1;
    _dm_cmd_request(DMPBRKPNTS, (volatile uint8_t*)&(dm_brk_spec_vb.brk_vblk), _dm_brk_vblk_len, NULL, 0, NULL, 0, _oc_brkchain, NULL, NULL);
}

/* Request a DM Operation from Core-0 */
static void _dm_cmd_req_mh0(cmt_msg_t* msg) {
    dmc_cmd_op_t* dmc_cmd_op = (dmc_cmd_op_t*)msg->data.vptr;
    uint8_t cip = dmc_op_request(dmc_cmd_op);
    if (cip != 0) {
        shell_printferr("\nOperation in progress: %02X  Operation not requested: %02X\n", cip, dmc_cmd_op->cmd);
    }
}

/*
 * Request a command be sent to the Debug Monitor.
 * Calls the Debug Monitor Communications module, which prepares any data
 * transfers to/from the DM and pokes the DM to have it perform the operation.
 */
static void _dm_cmd_request(
    dm_cmd_t cmd,
    volatile uint8_t* send_buf1, int send_cnt1,
    volatile uint8_t* send_buf2, int send_cnt2,
    volatile uint8_t* recv_buf, int recv_cnt,
    msg_handler_fn on_cmplt0,
    msg_handler_fn on_cmplt1,
    void* vpdata)
{
    dmc_cmd_op_t dmc_cmd_op;
    dmc_cmd_op.cmd = cmd;
    dmc_cmd_op.on_cmplt0 = on_cmplt0;
    dmc_cmd_op.on_cmplt1 = on_cmplt1;
    dmc_cmd_op.vpdata = vpdata;
    dmc_cmd_op.ctrlrd_expctd = true;
    dmc_cmd_op.send_buf1 = send_buf1;
    dmc_cmd_op.send_cnt1 = send_cnt1;
    dmc_cmd_op.send_buf2 = send_buf2;
    dmc_cmd_op.send_cnt2 = send_cnt2;
    dmc_cmd_op.recv_buf = recv_buf;
    dmc_cmd_op.recv_cnt = recv_cnt;
    //
    // Save it as our operation in progress
    _dm_op_inproc = dmc_cmd_op;
    //
    // Are we simulating the DM?
    if (!_dm_sim) {
        cmt_msg_t msg;
        msg.data.vptr = (void*)&_dm_op_inproc;
        cmt_exec0_init(&msg, _dm_cmd_req_mh0);
        post_core0(&msg);
    }
    else {
        // Yes - schedule some messages to allow debugging the UI
        int32_t delay = DMSIM_STAT1DLY;
        cmt_msg_t msg;
        _dm_sim_bval++;
        _dm_sim_wval--;
        _dm_sim_update_buf();
        cmt_msg_init(&msg, MSG0_DM_STATUSRCVD);
        msg.data.value8u = DMOKCMDRD;
        schedule_core0_msg_in_ms(delay, &msg);
    }
}

static void _dm_rst_exec() {
    shell_printferr("\n%s\n", dmm_rst_exec);
}

static void _dm_sim_update_buf() {
    // Use the _dm_sim_bv, which increments with each operation, to put
    // an incrementing pattern in the dm_mp_opbuf buffer.
    volatile uint8_t* buf = dm_mp_opbuf.buf;
    for(int i = 0; i < 256; i++) {
        *(buf+i) = (uint8_t)((_dm_sim_bval + i) & 0xff);
    }
}

static void _dm_target_running() {
    // We started the Target Operation (GO,STEP), print the PC
    char buf[8];
    num_valstr_nb(buf, regpc_gv(), RS_WORD, _uc);
    shell_printf("%s=%s\n", dcm_pc, buf);
}

static void _print_cpu(bool prompt_en) {
    shell_putc('\n');
    dcc_cpudisp(prompt_en);
}


/* Prompt Provider for the Shell */
static const char* _prompt_prov() {
    char ied = (z80_intenbld() ? 'E' : 'D');
    nbase_t nb = nbase_get();
    char base;
    switch (nb) {
    case NB_BINARY:
        base = 'B';
        break;
    case NB_DECIMAL:
        base = 'D';
        break;
    case NB_HEX:
        base = 'H';
        break;
    case NB_OCTAL:
        base = 'O';
        break;
    default:
        base = '?';
        break;
    }
    char mode = (_mode == DMM_DEBUG ? 'D' : 'T');
    sprintf((char*)_promptbuf, "I%c.%c.%c >", ied, base, mode);

    return (char*)_promptbuf;
}

// ====================================================================
// On-Complete (Core-0) Methods
// ====================================================================

static volatile const dmc_cmd_op_t* _oc_sanity_check(const char* cmd_str, dm_cmd_t cmd_expected, cmt_msg_t* msg) {
    dm_cmd_t cmd = (dm_cmd_t)msg->data.v32_vp.vptr;
    dmc_cmd_op_state_t state = (dmc_cmd_op_state_t)msg->data.v32_vp.val.v32u;
    volatile const dmc_cmd_op_t* dm_op = dmc_op_last();
    if (_dm_sim) {
        dm_op = &_dm_op_inproc;
    }
    //
    // Sanity check that the command requested is the one completed.
    if (cmd != cmd_expected) {
        shell_printferr("Operation: %s - Completed is not the one expected. Complete: %02X  Expected: %02X\n", cmd_str, cmd, cmd_expected);
        goto ERROR_;
    }
    if (state != DMC_COS_COMPLETED && state != DMC_COS_CANCELLED) {
        shell_printferr("Operation: %s - State not COMPLETED or CANCELLED: %02X\n", cmd_str, state);
        goto ERROR_;
    }
    return dm_op;
ERROR_:
    shell_prompt_en(true);
    shell_prompt_again();

    return (volatile const dmc_cmd_op_t*)NULL;
}

static void _oc_brkchain(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("SET BREAKS SPEC", DMPBRKPNTS, msg);

    if (!dm_op || !_on_brkspec_cmplt) {
        goto ERROR_;
    }

    // If the DM still says that its Breaks Spec is invalid, run the On-Complete function
    // with an error status.
    if (dmc_brks_needed()) {
        if (_on_brkspec_cmplt1) {
            cmt_msg_t fmsg;
            fmsg.data.v32_vp.val.v32u = (uint32_t)DMC_COD_ERROR;
            fmsg.data.v32_vp.vptr = msg->data.v32_vp.vptr;
            cmt_exec1_init(&fmsg, dm_op->on_cmplt1);
            post_core1(&fmsg);
        }
        goto ERROR_;
    }
    dm_brk_spec_vb.dirty = false;

    // Chain into the method that was originally called
    volatile dm_op_func fn = _on_brkspec_cmplt;
    _on_brkspec_cmplt = NULL;
    fn(_on_brkspec_cmplt1);

ERROR_:
    return;
}

static void _oc_getallreg(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("GET ALL REGS", DMGREGALL, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    z80regs_seal();
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_go(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("GO", DMGO, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_gowreg(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("GO w/REG", DMGOWREG, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_memget(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("MEM GET", DMGM, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = (void*)dm_mp_opbuf.buf;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_memset(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("MEM SET", DMPM, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_portget(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("PORT GET", DMGP, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = (void*)dm_mp_opbuf.buf;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_portput(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("PORT PUT", DMPP, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_putallreg(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("PUT ALL REGS", DMPREGALL, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_step(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("STEP", DMSTEP, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_stepat(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("STEP AT", DMSTEPWREG, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = msg->data.v32_vp.vptr;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}

static void _oc_stop(cmt_msg_t* msg) {
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("STOP", DMSTOP, msg);

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        // Get all the registers before calling the completed method
        dm_getallreg(dm_op->on_cmplt1);
    }

ERROR_:
    return;
}

static void _oc_dmver(cmt_msg_t* msg) {
    // The version has been received
    volatile const dmc_cmd_op_t* dm_op = _oc_sanity_check("VERSION", DMVER, msg);
    dm_ver[DM_VERSION_LEN - 1] = 0;

    if (!dm_op) {
        goto ERROR_;
    }
    if (dm_op->on_cmplt1) {
        // Put the version string buffer in the VPTR of the Data
        cmt_msg_t msg_oc1;
        msg_oc1.data.v32_vp.val.v32u = (uint32_t)dm_op->state;
        msg_oc1.data.v32_vp.vptr = (void*)&dm_ver;
        cmt_exec1_init(&msg_oc1, dm_op->on_cmplt1);
        post_core1(&msg_oc1);
    }

ERROR_:
    return;
}


// ====================================================================
// On-Complete (Core-1) Methods
// ====================================================================

static void _oc1_dm_brk_hit(cmt_msg_t* msg) {
    shell_prompt_en(false);
    shell_printf("\n%s\n", dmm_break_hit);
    if (_brk_bell) {
        shell_putc(BEL);
    }
    _print_cpu(true);
}

static void _oc1_dm_ssdone(cmt_msg_t* msg) {
    // Single-Step done
    shell_prompt_en(false);
    shell_printf("\n%s\n", dmm_ss_done);
    _print_cpu(true);
}


// ====================================================================
// Public Methods
// ====================================================================

const volatile char* dc_banner() {
    // The banner is intended to be temporary, so we use the Prompt Buffer to build it.
    strcpy((char*)_promptbuf, dcm_banner);
    strcat((char*)_promptbuf, (const char*)dm_ver);
    strcat((char*)_promptbuf, "\n\n");
    return _promptbuf;
}

volatile dm_brkcfg_vb_t* dc_brk_spec_get() {
    return &dm_brk_spec_vb;
}

volatile dm_mp_opbuf_t* dc_mp_opbuf_get() {
    return &dm_mp_opbuf;
}

void dc_set_uppercase(bool uc) {
    _uc = uc;

}

void dm_dbgr_mp(bool use_dbgr_mp) {
    if (use_dbgr_mp) {
        _dm_cmd_request(DMDBGRMP, NULL, 0, NULL, 0, NULL, 0, NULL, NULL, NULL);
    }
    else {
        _dm_cmd_request(DMTGTMP, NULL, 0, NULL, 0, NULL, 0, NULL, NULL, NULL);
    }
}

void dm_getallreg(msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMGREGALL, NULL, 0, NULL, 0, z80reg_buf_get(), ZREGALLBYTES, _oc_getallreg, on_cmplt1, NULL);
}

dmmode_t dm_get_mode() {
    return _mode;
}

void _go_c(msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMGO, NULL, 0, NULL, 0, NULL, 0, _oc_go, on_cmplt1, NULL);
    _mode = DMM_TARGET;
}

void _goat_c(msg_handler_fn on_cmplt1) {
        _dm_cmd_request(DMGOWREG,
            z80reg_buf_get(), ZREGALLBYTES, NULL, 0, NULL, 0, _oc_gowreg, on_cmplt1, NULL);
    _mode = DMM_TARGET;
}

void dm_go(msg_handler_fn on_cmplt1) {
    bool brks_send = (dm_brk_spec_vb.dirty || dmc_brks_needed());
    bool zregs_mod = z80regs_modified();
    if (zregs_mod) {
        z80regs_seal();
        if (brks_send) {
            _dm_brkspec_chain(_goat_c, on_cmplt1);
        } else {
            _goat_c(on_cmplt1);
        }
    } else {
        if (brks_send) {
            _dm_brkspec_chain(_go_c, on_cmplt1);
        } else {
            _go_c(on_cmplt1);
        }
    }
}

void dm_goat(zregWv_t pc, msg_handler_fn on_cmplt1) {
    regpc_sv(pc);
    z80regs_seal();
    bool brks_send = (dm_brk_spec_vb.dirty || dmc_brks_needed());
    if (brks_send) {
        _dm_brkspec_chain(_goat_c, on_cmplt1);
    }
    _goat_c(on_cmplt1);
}

void dm_mem_get(uint16_t cnt, msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMGM, &(dm_mp_opbuf.addrL), WORD + BYTE, NULL, 0, (volatile uint8_t*)&dm_mp_opbuf.buf, cnt, _oc_memget, on_cmplt1, NULL);
}

void dm_mem_set(uint16_t cnt) {
    _dm_cmd_request(DMPM, &(dm_mp_opbuf.addrL), WORD + BYTE + cnt, NULL, 0, NULL, 0, _oc_memset, NULL, NULL);
}

void dm_port_get(uint16_t cnt, msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMGP, &(dm_mp_opbuf.addrL), WORD + BYTE, NULL, 0, (volatile uint8_t*)&dm_mp_opbuf.buf, cnt, _oc_portget, on_cmplt1, NULL);
}

void dm_port_put(uint16_t cnt, msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMPP, &(dm_mp_opbuf.addrL), WORD + BYTE + cnt, NULL, 0, NULL, 0, _oc_portput, on_cmplt1, NULL);
}

void dm_putallreg(msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMPREGALL, z80reg_buf_get(), ZREGALLBYTES, NULL, 0, NULL, 0, _oc_putallreg, on_cmplt1, NULL);
}

void dm_simulate(bool simulate) {
    _dm_sim = simulate;
}

bool dm_simulated() {
    return _dm_sim;
}

void _step_c(msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMSTEP, NULL, 0, NULL, 0, NULL, 0, _oc_step, on_cmplt1, NULL);
    _mode = DMM_TARGET;
}

void _stepat_c(msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMSTEPWREG, z80reg_buf_get(), ZREGALLBYTES, NULL, 0, NULL, 0, _oc_stepat, on_cmplt1, NULL);
    _mode = DMM_TARGET;
}

void dm_step(msg_handler_fn on_cmplt1) {
    bool brks_send = (dm_brk_spec_vb.dirty || dmc_brks_needed());
    bool zregs_mod = z80regs_modified();
    if (zregs_mod) {
        z80regs_seal();
        if (brks_send) {
            _dm_brkspec_chain(_stepat_c, on_cmplt1);
        }
        else {
            _stepat_c(on_cmplt1);
        }
    }
    else {
        if (brks_send) {
            _dm_brkspec_chain(_step_c, on_cmplt1);
        }
        else {
            _step_c(on_cmplt1);
        }
    }
}

void dm_stepat(zregWv_t pc, msg_handler_fn on_cmplt1) {
    regpc_sv(pc);
    z80regs_seal();
    bool brks_send = (dm_brk_spec_vb.dirty || dmc_brks_needed());
    if (brks_send) {
        _dm_brkspec_chain(_stepat_c, on_cmplt1);
    }
    else {
        _stepat_c(on_cmplt1);
    }
}

void dm_stop(msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMSTOP, NULL, 0, NULL, 0, NULL, 0, _oc_stop, on_cmplt1, NULL);
}

bool dm_tgt_is_sbc() {
    return dmc_tgt_is_sbc();
}

const char* dm_ver_str() {
    return (const char*)dm_ver;
}

void dm_ver_get(msg_handler_fn on_cmplt1) {
    _dm_cmd_request(DMVER, NULL, 0, NULL, 0, (volatile uint8_t*)dm_ver, DM_VERSION_LEN - 1, _oc_dmver, on_cmplt1, NULL);
}

uint32_t reg_num_valprov(const char* str, repsize_t sz, valstatus_t* status) {
    // If it starts with a digit it can't be a register
    if (isdigit((int)*str)) {
        return num_valprovider(str, sz, status);
    }
    // If it starts with an 'R','X','Y','Z' it could be a Calculator Register
    valstatus_t s;
    uint32_t v = calc_valprov(str, sz, &s);
    if (s != VP_TOKEN_UNKNOWN) {
        *status = s;
        goto FINALLY_;
    }
    const regaccess_t* pra = z80_ra_for_token(str);
    if (!pra) {
        // Couldn't get a Register Accessor for the token. Do a couple
        // quick checks to help with the status returned
        if (strlen(str) > 3) {
            *status = VP_INV_TOKEN;
            goto ERR_INVTKN_;
        }
        else {
            *status = VP_TOKEN_UNKNOWN;
            goto ERR_INVTKN_;
        }
    }
    // Make sure the register isn't too big for the requested size
    if (sz != RS_UNLIMIT && pra->sz > sz) {
        *status = VP_INV_SIZE;
        goto ERR_INVTKN_;
    }
    zval_t zv = pra->getval();
    zbwv_t bwv = zv.v;
    v = (zv.sz == RS_BYTE ? bwv.bv : bwv.wv);
    *status = VP_OK;
FINALLY_:
    return v;
ERR_INVTKN_:
    goto FINALLY_;
}



// ====================================================================
// Initialization/Start-Up Methods
// ====================================================================

int dc_modinit() {
    if (_modinit_called) {
        board_panic("!!! dc_modinit: Called more than once !!!");
    }
    _modinit_called = true;

    int retval = z80_modinit();
    if (retval != 0) goto _fail;
    retval = calc_modinit();
    if (retval != 0) goto _fail;
    retval = nbase_modinit();
    if (retval != 0) goto _fail;
    retval = num_modinit();
    if (retval != 0) goto _fail;

    // "Clear" our Z80 registers (non-zero values for debugging)
    regied_sv(0xFF); // F when pushed with I (using AF)
    regi_sv(0x55);   // Interrupt
    //
    regfx_sv(0x00);  // F'
    regax_sv(0x1A);  // A'
    regcx_sv(0x1C);  // C'
    regbx_sv(0x1B);  // B'
    regex_sv(0x1E);  // E'
    regdx_sv(0x1D);  // D'
    reglx_sv(0x11);  // L'
    reghx_sv(0x12);  // H'
    //
    regc_sv(0x2C);   // C
    regb_sv(0x2B);   // B
    rege_sv(0x2E);   // E
    regd_sv(0x2D);   // D
    regl_sv(0x21);   // L
    regh_sv(0x22);   // H
    regf_sv(0xFF);   // F
    rega_sv(0x0A);   // A
    //
    regsp_sv(0x544A);  // SP (Stack Pointer)
    regpc_sv(0x555B);  // PC (Program Counter)
    regix_sv(0x566C);  // IX (Index X)
    regiy_sv(0x577D);  // IY (Index Y)
    //
    // Mark that they are 'valid' so we don't automatically send them to DM


    // ZZZ for debug, fill our memory buffer with an incrementing pattern
    for (int i = 0; i < PAGE; i++) {
        dm_mp_opbuf.buf[i] = lowByte(i);
    }

    // ZERO and then initialize the Break-Spec VBuf
    _dm_brk_vblk_len = sizeof(brkcfg_vblk_t);
    memset((void*)&(dm_brk_spec_vb.brk_vblk), 0, _dm_brk_vblk_len);
    dm_brk_spec_vb.brk_vblk.buflen = sizeof(dmbrk_spec_s);
    dm_brk_spec_vb.brk_vblk.brks_spec.b_ops = (DMBRK_UA2n_M | DMBRK_UA1_M); // Indicate that ADDR should be used
    dc_brkcfg_seal(&dm_brk_spec_vb.brk_vblk);
    dm_brk_spec_vb.dirty = true;

    // ZERO the Version
    memset((void*)dm_ver, 0, DM_VERSION_LEN);
    cmt_run_after_ms(500, _dm_ver_rad, NULL);

    _mode = DMM_DEBUG;
    //
    cmt_msg_hdlr_add(MSG1_DBUS_CREAD_UNEXPECTED, _handle_ctrl_rd_unexptd);
    cmt_msg_hdlr_add(MSG1_DBUS_CWRITE_UNEXPECTED, _handle_ctrl_wr_unexptd);
    cmt_msg_hdlr_add(MSG1_DBUS_DREAD_UNEXPECTED, _handle_data_rd_unexptd);
    cmt_msg_hdlr_add(MSG1_DBUS_DWRITE_UNEXPECTED, _handle_data_wr_unexptd);
    cmt_msg_hdlr_add_for_core(MSG0_DM_CMD_CMPLT, _handle_dm_cmddone, 0);
    cmt_msg_hdlr_add_for_core(MSG0_DM_STATUSRCVD, _handle_dm_statusrcvd, 0);
    shell_set_promptprov(_prompt_prov);
    _uc = true;         // Start with Upper Case enabled
    _brk_bell = true;   // Start with BREAK bell enabled
    
    return retval;

_fail:
    board_panic("!!! dc_modinit, failed to init submodule !!!");
    return -1; // Won't reach this, but keeps the compiler from complaining.
}

