/**
 * Debugging flags and utilities.
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 */
#include "cmds.h"
#include "brkcmd.h"
#include "dcb_shared.h"

#include "debug_support.h"

#include "cmd_t.h"
#include "cmt.h"
#include "dbusc.h"
#include "dccfg.h"
#include "dcmsg.h"
#include "dmcomm.h"
#include "nbase.h"
#include "shell.h"
#include "util.h"
#include "z80disasm.h"
#include "z80reg.h"

#include "calculator/cmd/cmds.h"
#include "dbusc/cmd/cmds.h"
#include "number/cmd/cmds.h"


// ====================================================================
// Declarations
// ====================================================================

//
// DOT Commands
//
const cmd_handler_entry_t cmds_altscr_entry;
const cmd_handler_entry_t cmds_clrwait_entry;
const cmd_handler_entry_t cmds_dmcancel_entry;
const cmd_handler_entry_t cmds_dmdbgrmp_entry;
const cmd_handler_entry_t cmds_dmgetregs_entry;
const cmd_handler_entry_t cmds_dmputregs_entry;
const cmd_handler_entry_t cmds_dmsim_entry;
const cmd_handler_entry_t cmds_dmver_entry;
//
// NORMAL Commands
//
const cmd_handler_entry_t cmds_cpu_entry;
const cmd_handler_entry_t cmds_dec_entry;
const cmd_handler_entry_t cmds_dasm_entry;
const cmd_handler_entry_t cmds_disasm_entry;
const cmd_handler_entry_t cmds_dump_entry;
const cmd_handler_entry_t cmds_dumpa_entry;
const cmd_handler_entry_t cmds_examine_entry;
const cmd_handler_entry_t cmds_go_entry;
const cmd_handler_entry_t cmds_in_entry;
const cmd_handler_entry_t cmds_inc_entry;
const cmd_handler_entry_t cmds_ld_entry;
const cmd_handler_entry_t cmds_load_entry;
const cmd_handler_entry_t cmds_out_entry;
const cmd_handler_entry_t cmds_step_entry;
const cmd_handler_entry_t cmds_stop_entry;

struct CMD_DASM_CTX_;
/**
 * @brief Disassembly Completion Function prototype
 */
typedef void (*cmplt_fn)(struct CMD_DASM_CTX_* ctx);

// ====================================================================
// Local Constants
// ====================================================================

/** ASCII Character Long representation. (3 chars) */
const char* const _ascii_long[] = {
    "NL",  // 0
    "SH",  // 1
    "SX",  // 2
    "EX",  // 3
    "ET",  // 4
    "EQ",  // 5
    "AK",  // 6
    "BL",  // 7
    "BS",  // 8
    "HT",  // 9
    "LF",  // A
    "VT",  // B
    "FF",  // C
    "CR",  // D
    "SO",  // E
    "SI",  // F
    "DE",  // 10
    "D1",  // 11
    "D2",  // 12
    "D3",  // 13
    "D4",  // 14
    "NK",  // 15
    "SN",  // 16
    "EB",  // 17
    "CN",  // 18
    "EM",  // 19
    "SB",  // 1A
    "EC",  // 1B
    "FS",  // 1C
    "GS",  // 1D
    "RS",  // 1E
    "US",  // 1F
    "SP",  // 20
};
const char* const _ascii_del = "DL";

/** Structure to hold argument values between request and printing */
typedef struct AC_VALS_ {
    uint16_t    addr;
    uint16_t    cnt;
} addrcnt_vals_s;

/** Structure to hold argument values between request and printing */
typedef struct AI_VALS_ {
    uint16_t    addr;
    addr_ind_t  ind;
} addrind_vals_s;

typedef struct CMD_DASM_CTX_ {
    zda_ctx_t ctx;          // Disassembler Context
    uint16_t caddr;         // Current address
    uint8_t buf[Z80INST_MAX_BYTES]; // Data buffer
    uint8_t bi;             // Data byte index
    uint8_t bc;             // Data byte count (retrieved/left)
    int stmt_cnt;           // Number of statements left to disassemble
    cmplt_fn on_cmplt;      // Completion function
    void* data;             // Data to pass to completion function
} cmddasm_ctx_s;

// ====================================================================
// Data Section
// ====================================================================

static volatile bool _modinit_called;

static addrcnt_vals_s _addrcnt_vals;
static addrind_vals_s _addrind_vals;
static dccfg_t _gcfg;                   // GLOBAL/BASE Configuration
static dccfg_t _scfg;                   // Override Configuration
static dccfg_t _wcfg;                   // Working Configuration
static cmddasm_ctx_s _da_ctx;           // Disassembler Context
static uint16_t _dasm_addr;             // Disassemble address
static uint16_t _dump_addr;             // Dump address
static uint16_t _dump_addr_prev;        // Previous dump address
static val_prvdr_fn _val_provider;
static bool _uc;                        // Use uppercase

// ====================================================================
// Local/Private Declarations
// ====================================================================
static void _disasm_c(cmt_msg_t* msg);
static void _disasm_err(zda_ctx_t* ctx);


// ====================================================================
// Local/Private Methods
// ====================================================================

static const char* _flagbits(zregBv_t f) {
    __clrbuf();
    for (int i=0; i<8; i++) {
        bool b = (bool)(f & (0x80u >> i));
        if (i == 2 || i == 4) {
            cmd_prnbuf[i] = (b ? dsh : ul);
        }
        else {
            cmd_prnbuf[i] = (b ? dcm_regfb[i] : dot);
        }
    }
    cmd_prnbuf[8] = nul;

    return cmd_prnbuf;
}

// === Standard Methods

static void _disasm_ab(zda_ctx_t* ctx) {
    // Print the address and bytes (adding blank space for non-bytes)
    int bi = 0; // Byte index
    int mtb = 4; // Assume 4 total bytes
    num_valstr_nb_eb(cmd_prnbuf, ctx->addr, RS_WORD, _wcfg.uc.v.bval);
    SHPF("%s ", cmd_prnbuf);
    while (bi < ctx->bi) {
        num_valstr_nb_eb(cmd_prnbuf, ctx->d[bi], RS_BYTE, _uc);
        SHPF("%s ", cmd_prnbuf);
        bi++; mtb--;
    }
    int blnkbytewdth = ((nbase_width(RS_BYTE) + 1) * mtb); // White space for missing bytes
    // print blanks for empty bytes
    if (mtb) {
        SHPS(dcm_sps(blnkbytewdth));
    }
}

static void _disasm_cmplt() {
    if (_da_ctx.on_cmplt) {
        _da_ctx.on_cmplt(&_da_ctx);
        _da_ctx.on_cmplt = NULL;
    }
}

static void _disasm_list(zda_ctx_t* ctx) {
    _disasm_ab(ctx); // Print address and bytes
    // Print the statement and the comment
    const char* cmnt_ind = (*ctx->comment ? sc : mtstr);
    SHPF("%s\t\t%s%s\n", ctx->stmt, cmnt_ind, ctx->comment);
}

/** Continue disassembly with data */
static void _disasm_c_d(cmt_msg_t* msg) {
    // Continue the disassembly, now with data
    volatile dm_mp_opbuf_t* ob = dc_mp_opbuf_get();
    volatile uint8_t* vbuf = ob->buf;
    uint16_t addr = _da_ctx.caddr;
    uint8_t b = *vbuf;
    int8_t s = _da_ctx.ctx.status;
    if (s == 0) {
        _da_ctx.bc--; _da_ctx.caddr++;
        s = zda_begin(&(_da_ctx.ctx), addr, b, _wcfg.uc.v.bval);
    }
    while (s > 0 && _da_ctx.bc) {
        b = *vbuf++; _da_ctx.bc--; _da_ctx.caddr++;
        s = zda_next(&(_da_ctx.ctx), b);
    }
    if (s < 0) {
        _disasm_err(&(_da_ctx.ctx));
        _disasm_cmplt();
        goto ERR_;
    }
    else if (s == 0) {
        // The statement is complete. Print it.
        _disasm_list(&(_da_ctx.ctx));
        // See if we should disassemble more statements
        _da_ctx.stmt_cnt--;
        if (_da_ctx.stmt_cnt > 0) {
            s = 1; // Indicate that we need another byte (for below)
        }
        else {
            // We are done
            _disasm_cmplt();
        }
    }
    if (s > 0) {
        // The statement isn't complete or we should do another
        //  we need more data.
        _da_ctx.bc = s;
        _disasm_c(msg);
    }
ERR_:
    return;
}
/** Continue the disassembly no data yet (note: msg may be NULL) */
static void _disasm_c(cmt_msg_t* msg) {
    // Continue the disassembly to get the data
    uint16_t addr = _da_ctx.caddr;
    uint8_t bc = _da_ctx.bc;
    // Read the data from 'addr' to start/continue the disassembly
    dc_mp_opbuf_fill(addr, bc);
    dm_mem_get(bc, _disasm_c_d);
}

static void _disasm_err(zda_ctx_t* ctx) {
    _disasm_ab(ctx); // Print address and bytes
    int s = ctx->status;
    if (s == ZDAE_INVALID_INSTRUCTION) {
        zda_invalid(ctx);
        SHPF("%s\t; %s", ctx->stmt, ctx->comment);
    }
    else {
        SHPF("Disassembler error: %d", s);
    }
    SHPC(nl);
}

/**
 * @brief Disassemble from a starting address for a number of statements
 * 
 * @param addr Address to start from
 * @param count The number of statements to disassemble
 * @param uc Uppercase flag (true for uppercase)
 * @param on_cmplt Completion function called when complete
 * @param data User data value to put in the context (available to the completion routine)
 */
static void _disasm(uint16_t addr, uint16_t count, bool uc, cmplt_fn on_cmplt, void* data) {
    _da_ctx.stmt_cnt = count;
    _da_ctx.caddr = addr;
    _da_ctx.on_cmplt = on_cmplt;
    _da_ctx.data = data;
    _da_ctx.bc = 1;     // A single byte is needed to start
    _da_ctx.ctx.status = 0; // Set the disassembly context status to 0 to start
    _disasm_c(NULL);
}

// fmtbyte_t (see: z80disasm.h)
static void _fmt_byte(char* buf, uint8_t v) {
    num_valstr_nb_eb(buf, v, RS_BYTE, _wcfg.uc.v.bval);
}

// fmtindex_t (see: z80disasm.h)
static void _fmt_index(char* buf, int8_t v) {
    char sign = (v < 0 ? '-' : '+');
    *buf++ = sign;
    num_valstr_nb_eb(buf, v, RS_BYTE, _wcfg.uc.v.bval);
}

// fmtword_t (see: z80disasm.h)
static void _fmt_word(char* buf, uint16_t v) {
    num_valstr_nb_eb(buf, v, RS_WORD, _wcfg.uc.v.bval);
}

/**
 * @brief Get an address from the token 
 * 
 * Returns a 16-bit address given the token. Sets 'valid' false if the
 * token can't be resolved to a 16-bit value.
 * 
 * Accepts a:
 *  1) number
 *  2) register pair
 *  3) number or register after or within '[' (byte indicator)
 *  4) number or register after or within '{' (word indicator)
 *  5) number or register after or within '(' ')' (byte or word)
 * 
 * @param tkn 
 * @return uint16_t 
 */
uint16_t cmd_get_addr16(const char* tkn, bool use_b_ub, addr_ind_t* addr_ind) {
    *addr_ind = ADDR_INVALID;
    uint16_t addr = 0;
    valstatus_t status;

    // Copy the token into a modifiable buffer
    size_t len = strcpynt(cmd_prnbuf, tkn, PRNBUFLEN);
    char* tknp = cmd_prnbuf;
    if (cmd_prnbuf[0] == '[') {
        // Indirect Byte
        if (cmd_prnbuf[len-1] == ']') {
            // NULL out closing bracket
            cmd_prnbuf[len-1] = nul;
        }
        tknp = cmd_prnbuf + 1;
        *addr_ind = ADDR_IND_BYTE;
    }
    else if (cmd_prnbuf[0] == '{') {
        // Indirect Word
        if (cmd_prnbuf[len - 1] == '}') {
            // NULL out closing brace
            cmd_prnbuf[len - 1] = nul;
        }
        tknp = cmd_prnbuf + 1;
        *addr_ind = ADDR_IND_WORD;
    }
    else if (cmd_prnbuf[0] == '(') {
        // Indirect (byte or word depending on context)
        if (cmd_prnbuf[len - 1] == ')') {
            // NULL out closing paren
            cmd_prnbuf[len - 1] = nul;
        }
        tknp = cmd_prnbuf + 1;
        *addr_ind = ADDR_IND;
    }
    // Now check for a value - either a number or a word register
    // See if it is simply a number
    if (isdigit((int)*tknp)) {
        // If it starts with a digit it is either a number or invalid
        addr = num_valprovider(tknp, RS_WORD, &status);
        if (status != VP_OK) {
            *addr_ind = ADDR_INVALID;
            goto FINALLY_;
        }
        if (*addr_ind == ADDR_INVALID) {
            *addr_ind = ADDR_ABS;
        }
        goto FINALLY_;
    }
    // See if it is a register pair
    const regaccess_t* rp = z80_ra_for_token(tknp);
    if (!rp || rp->sz != RS_WORD) {
        *addr_ind = ADDR_INVALID;
        goto FINALLY_;
    }
    addr = ((rp->getval()).v).wv;
    if (*addr_ind == ADDR_INVALID) {
        *addr_ind = ADDR_REGPAIR;
    }
FINALLY_:
    return addr;
}

/**
 * @brief Get a port address from the token
 *
 * Returns a 16-bit address value for a port given the token.
 * Sets 'valid' false if the token can't be resolved to a port address value.
 * 
 * If the number is specified as a byte the upper 8 address bits are pulled
 * from the Z80 register B if `use_b_ub` is true.
 *
 * Accepts a:
 *  1) number (<256 taken as byte, >=256 taken as word)
 *  2) register
 *  3) register pair
 *  4) number or register after or within '[' (byte indicator)
 *  5) number or register after or within '{' (word indicator)
 *
 * @param tkn
 * @return uint16_t
 */
uint16_t cmd_get_port_addr(const char* tkn, bool use_b_ub, addr_ind_t* addr_ind) {
    *addr_ind = ADDR_INVALID;
    uint16_t addr = 0;

    // See if it is an 8-bit register. We handle everything else with cmd_get_addr16.
    const regaccess_t* ra = z80_ra_for_token(tkn);
    if (ra && ra->sz == RS_BYTE) {
        // It is an 8-bit register, 
        *addr_ind = ADDR_REG;
        // Get the value
        addr = (uint16_t)(ra->getval().v.bv); 
    }
    else {
        addr = cmd_get_addr16(tkn, use_b_ub, addr_ind);
        if (*addr_ind == ADDR_INVALID)
            goto FINALLY_;
        if (*addr_ind == ADDR_REGPAIR || *addr_ind == ADDR_IND_WORD)
            goto FINALLY_;
    }
FINALLY_:
    return addr;
}

/** Print the Memory Dump Header */
static void _prn_mem_hdr(int sv, int ind, int pad, bool ia, bool f3) {
    int fw = (f3 ? 3 : nbase_width(RS_BYTE));   // field width
    int vw = nbase_width(RS_BYTE);              // value width
    int lp = fw-vw;                             // leading padding length
    int i;
    int v;
    char buf[4]; // value and NULL
    SHPF(dcm_sps(ind));
    for (i = 0; i < 16; i++) {
        v = ((sv + i) % 16);
        num_valstr_nb(buf, v, RS_BYTE, _uc);
        if (lp) SHPS(dcm_sps(lp));
        SHPF("%s%s", buf, dcm_sps(pad));
    }
    if (ia) {
        SHPF(dcm_sps(pad));
        for (i = 0; i < 16; i++) {
            v = ((sv + i) % 16);
            char h = (v < 10 ? '0' + v : 'A' + (v - 10));
            SHPC(h);
        }
    }
    SHPC(nl);
    SHPF(dcm_sps(ind));
    for (i = 0; i < 16; i++) {
        SHPF("%s%s", dcm_dashs(fw), dcm_sps(pad));
    }
    if (ia) {
        SHPF(dcm_sps(pad));
        for (i = 0; i < 16; i++) {
            SHPC(dsh);
        }
    }
}

static const char* _regallstr() {
    __clrbuf();
    int cp = 0;
    int len = 4;
    int pad = 1;
    nbase_t nb = nbase_get();
    if (nb == NB_BINARY) {
        // Displaying all the registers in binary isn't supported
        // temp switch to hex
        nbase_set(NB_HEX);
        pad = 2;
    }
    else if (nb == NB_HEX) {
        pad = 2;
    }
    len -= pad;
    cp = pad;
    num_valstr_nb(cmd_prnbuf+cp, rega_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp +=pad;
    num_valstr_nb(cmd_prnbuf+cp, regb_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regc_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regd_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, rege_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regh_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regl_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regf_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += (pad + 4);
    num_valstr_nb(cmd_prnbuf+cp, regax_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regbx_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regcx_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regdx_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regex_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, reghx_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, reglx_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf+cp, regfx_gv(), RS_BYTE, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    // put the nbase back (in case we changed it)
    nbase_set(nb);

    return cmd_prnbuf;
}

static const char* _regallwstr() {
    __clrbuf();
    int cp = 0;
    int len = 7;
    int pad = 1;
    nbase_t nb = nbase_get();
    if (nb == NB_BINARY) {
        // Displaying all the word registers in binary isn't supported
        // temp switch to hex
        nbase_set(NB_HEX);
        pad = 3;
    }
    else if (nb == NB_HEX) {
        pad = 3;
    }
    else if (nb == NB_DECIMAL) {
        pad = 2;
    }
    len -= pad;
    cp = pad;
    num_valstr_nb(cmd_prnbuf + cp, regix_gv(), RS_WORD, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf + cp, regiy_gv(), RS_WORD, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf + cp, regpc_gv(), RS_WORD, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    num_valstr_nb(cmd_prnbuf + cp, regsp_gv(), RS_WORD, _uc);
    cp += len; cmd_prnbuf[cp] = sp; cp += pad;
    // put the nbase back (in case we changed it)
    nbase_set(nb);

    return cmd_prnbuf;
}

void cmd_inv_arg(const char* arg, const char* rsn) {
    PRNERR(dcm_invalid_arg);
    if (arg)
        PRNERR(": '%s'", arg);
    if (rsn)
        PRNERR(" %s", rsn);
    SHPC(nl);
}

void cmd_inv_arg_at(int i, const char* rsn) {
    PRNERR(dcm_invalid_arg);
    PRNERR(" #%d", i);
    if (rsn)
        PRNERR(" %s", rsn);
    SHPC(nl);
}

void cmd_inv_arg_rsn(const char* rsn) {
    PRNERR(dcm_invalid_arg);
    if (rsn)
        PRNERR(" %s", rsn);
    SHPC(nl);
}

void cmd_inv_dest() {
    PRNERR(dcm_invalid_dest);
    SHPC(nl);
}


// ====================================================================
// Message Handlers
// ====================================================================

static void _handle_dm_getregs(cmt_msg_t* msg) {
    SHPC(nl);
    dcc_cpudisp(true);
}

static void _handle_dm_putregs(cmt_msg_t* msg) {
    SHPF("\nRegisters Sent\n");
    shell_prompt_again();
}


// ====================================================================
// Run After Handlers
// ====================================================================


// ====================================================================
// Command Executors
// ====================================================================

/* **************************************************************** */
/* DOT Commands (for dev/debug/test)                                */
/* **************************************************************** */

static int _exec_clrwait(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc > 0) {
        // We don't take any arguments.
        cmd_help_display(&cmds_clrwait_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    bc_clear_wait();
    return (retval);
}

static int _exec_dm_cancel(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc > 0) {
        // We don't take any arguments.
        cmd_help_display(&cmds_dmcancel_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    dmc_op_cancel();
    SHPS("Any waiting status on a DM operation is cancelled\n (the DM may still perform the operation).\n");
    shell_prompt_en(true); // Turn the prompt on as a way to restore after a missed operation
    return (retval);
}

static int _exec_dm_dbgrmp(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc != 2) {
        // We only take 1 argument.
        cmd_help_display(&cmds_dmdbgrmp_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    bool v = bool_from_str(argv[1]);
    const char* msg;
    if (v) {
        // Use the debugger's memory and ports (debugger troubleshooting)
        dm_dbgr_mp(true);
        msg = "debugger";
    }
    else {
        // Use the target's memory and ports (normal operation)
        dm_dbgr_mp(false);
        msg = "target";
    }
    SHPF("Using the %s's memory and ports.\n", msg);
    return (retval);
}

static int _exec_dm_getregs(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc > 0) {
        // We don't take any arguments.
        cmd_help_display(&cmds_dmgetregs_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    dm_getallreg(_handle_dm_getregs);
    return (retval);
}

static int _exec_dm_putregs(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc > 0) {
        // We don't take any arguments.
        cmd_help_display(&cmds_dmputregs_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    dm_putallreg(_handle_dm_putregs);
    return (retval);
}

static int _exec_dm_simulate(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc > 2) {
        // We only take 0 or 1 arguments.
        cmd_help_display(&cmds_dmsim_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    bool v;
    if (argc > 1) {
        v = bool_from_str(argv[1]);
        dm_simulate(v);
    }
    v = dm_simulated();
    const char* sim = (v ? "SIMULATED" : "PHYSICAL");
    SHPF("DM %s\n", sim);
    b_status_print();
    bool cip = dmc_op_inprocess();
    volatile const dmc_cmd_op_t* cop = dmc_op_current();
    volatile const dmc_cmd_op_t* col = dmc_op_last();
    if (cip) {
        SHPF(" DM current operation: %02X  state: %02X %s\n", (uint8_t)cop->cmd, (uint8_t)cop->state, dmc_op_state_name(cop->state));
    }
    SHPF(" DM last operation   : %02X  state: %02X %s\n", (uint8_t)col->cmd, (uint8_t)col->state, dmc_op_state_name(col->state));
    SHPC('\n');
    return (retval);
}

static void _dmver_c(cmt_msg_t* msg) {
    // msg data v32_vp.val  is DMC_COS_COMPLETED|DMC_COS_CANCELLED
    //                .vptr is string value
    if (msg->data.v32_vp.val.v32 == DMC_COS_COMPLETED) {
        SHPF("DM Version: %s\n", (const char*)msg->data.v32_vp.vptr);
    }
    else {
        SHPF("DM Version Get - Operation not completed\n");
    }
    shell_prompt_en(true);
    shell_prompt_again();
}
static int _exec_dm_version(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc > 2) {
        // We only take 0 or 1 arguments.
        cmd_help_display(&cmds_dmver_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    shell_prompt_en(false);
    argv++,argc--;  // Skip the command name
    if (argc > 0) {
        if (stricmp("-f", *argv) == 0) {
            dm_ver_get(_dmver_c);
        }
    }
    else {
        const char* ver_str = dm_ver_str();
        // Set up a msg the same way the dm_ver_get does for a callback
        cmt_msg_t msg;
        msg.data.v32_vp.val.v32 = DMC_COS_COMPLETED;
        msg.data.v32_vp.vptr = (void*)ver_str;
        cmt_exec1_init(&msg, _dmver_c);
        post_core1(&msg);   // Post to our completion so it works the same as '-f'
    }
    shell_prompt_en(false);
    return (retval);
}

static int _exec_s2test(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc > 2) {
        // We only take 0 or 1 arguments.
        cmd_help_display(&cmds_altscr_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    bool v;
    if (argc > 1) {
        v = bool_from_str(argv[1]);
        const char* vstr = (v ? "=>2\e[?1049h" : "=>1\e[?1049l");
        SHPF("Screen: %s\n", vstr);
    }

    return (retval);
}



/* **************************************************************** */
/* NORMAL Commands (DC Specific - general operation)                */
/* **************************************************************** */


static int _exec_cpu(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc > 1) {
        // We don't take any arguments.
        cmd_help_display(&cmds_cpu_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    shell_prompt_en(false);
    dcc_cpudisp(true);
    return (retval);
}

static int _exec_dec(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc < 1 || argc > 2) {
        // We require 1 argument and can accept 2.
        cmd_help_display(&cmds_dec_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    // First argument is the destination
    const regaccess_t* dest = z80_ra_for_token(*argv); // ZZZ expand to memory and user vars
    if (!dest) {
        cmd_inv_dest();
        retval = -1;
        goto FINALLY_;
    }
    uint32_t decval = 1;
    valstatus_t status;
    zval_t dval;
    dval.sz = dest->sz;
    argc--; argv++; // Next arg
    if (argc) {
        decval = _val_provider(*argv, dval.sz, &status);
        if (status != VP_OK) {
            if (status == VP_INV_SIZE) {
                cmd_inv_arg(NULL, dcm_size);
                retval = -2;
                goto FINALLY_;
            }
            cmd_inv_arg(NULL, NULL);
            retval = -3;
            goto FINALLY_;
        }
    }
    zval_t zv = dest->getval();
    uint16_t dv = __getval(&zv);
    dv -= decval;
    __setval(&dval, dv);
    dest->setval(&dval);
    num_valstr_nb(cmd_prnbuf, dv, dval.sz, _uc);
    SHPF("%s: %s\n", dest->name, cmd_prnbuf);
FINALLY_:
    return (retval);
}

static int _exec_dasm_cli(int argc, char** argv) {
    // This reads bytes from the command line and disassembles them.
    //  argc and argv have already been advanced to the first byte
    //
    // First, run through all the values to make sure they are valid
    valstatus_t status;
    uint8_t b;
    for (int i = 0; i < argc; i++) {
        b = _val_provider(*(argv + i), RS_BYTE, &status);
        if (status != VP_OK) {
            shell_printferr("%s '%s'\n", *(argv+i));
            return (-1);
        }
    }
    // Okay, they are all valid bytes. Start calling the disassemble.
    uint16_t addr = 0;
    zda_ctx_t ctx;
    for (int i = 0; i < argc; i++) {
        b = _val_provider(*(argv + i), RS_BYTE, &status);
        // no need to check status - all arguments were checked above
        int8_t s = zda_begin(&ctx, addr, b, _wcfg.uc.v.bval);
        if (s == 0) {
            goto NEXT_X_;
        }
        while (s > 0 && ++i < argc) {
            // feed the disassembler additional bytes
            // s indicates the minimum needed, but we only feed one at a time
            addr++; // move to next address
            b = _val_provider(*(argv + i), RS_BYTE, &status);
            s = zda_next(&ctx, b);
        }
        if (s < 0 || i >= argc) {
            // There was a problem.
            _disasm_err(&ctx);
            return (-1);
        }
    NEXT_X_:
        // s is 0, list the disassembly
        // The statement is complete. Print it.
        _disasm_list(&ctx);
        addr++;
    }
    return (0);
}
static void _dasm_oc(cmddasm_ctx_s* ctx) {
    // Disassembler passes the 'next address'
    _dasm_addr = ctx->caddr;
    shell_prompt_en(true);
    shell_prompt_again();
}
static int _exec_dasm(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--;argv++; // Move past command
    // See if they just want to disassemble provided values
    if (argc > 1 && strcmp("?", *argv) == 0) {
        // Yes - use the dedicated exec
        argc--;argv++; // Move past the "?"
        return (_exec_dasm_cli(argc, argv));
    }
    if (argc > 2) {
        // We take 0, 1, or 2 arguments.
        cmd_help_display(&cmds_dasm_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    uint16_t addr = _dasm_addr;
    uint16_t cnt = 16;
    if (argc > 0) {
        // If location is ".", use the last ending address for the start.
        if (strcmp(*argv, dot_s) != 0) {
            valstatus_t status;
            uint32_t v = _val_provider(*argv, RS_WORD, &status);
            if (status != VP_OK) {
                cmd_inv_arg_rsn(dcm_loc);
                retval = 1;
                goto FINALLY_;
            }
            addr = (uint16_t)v;
        }
        argc--;argv++;
    }
    if (argc > 0) {
        // Get the count
        valstatus_t status;
        uint32_t v = _val_provider(*argv, RS_WORD, &status);
        if (status != VP_OK) {
            cmd_inv_arg_rsn(dcm_count);
            retval = 2;
            goto FINALLY_;
        }
        cnt = (uint16_t)v;
    }
    // Past the sources of any errors
    shell_prompt_en(false);
    _disasm(addr, cnt, _wcfg.uc.v.bval, _dasm_oc, (void*)false);
FINALLY_:
    return retval;
}

static void _dump_c(cmt_msg_t* msg) {
    uint16_t addr = _addrcnt_vals.addr;
    uint16_t cnt = _addrcnt_vals.cnt;
    uint16_t paddr;
    nbase_t nbs = nbase_get(); // Save the current number base
    nbase_t nb = (nbs == NB_BINARY ? NB_HEX : nbs);
    // We don't support a memory dump in binary. Temporarily set to HEX.
    nbase_set(nb);
    int indent = (nbase_width(RS_WORD) + 1);
    bool showascii = (nb == NB_HEX);
    _prn_mem_hdr(0, indent, 1, showascii, false);
    //
    // Now print the values...
    //
    paddr = addr & 0xFFF0; // Start the line at a 0
    int bvpad = nbase_width(RS_BYTE) + 1;
    volatile dm_mp_opbuf_t* ob = dc_mp_opbuf_get();
    volatile uint8_t* vbuf = ob->buf;
    uint8_t v;
    char abuf[17];
    while (cnt > 0) {
        if ((paddr & 0x000F) == 0) {
            // Time for a new line
            SHPC(nl);
            num_valstr_nb(cmd_prnbuf, paddr, RS_WORD, _uc);
            SHPF("%s ", cmd_prnbuf);
            // Pad with blank values if needed
            while (paddr < addr) {
                SHPS(dcm_sps(bvpad));
                if (showascii) {
                    abuf[(paddr & 0x000F)] = sp;
                }
                paddr++;
            }
        }
        v = *vbuf++;
        num_valstr_nb(cmd_prnbuf, v, RS_BYTE, _uc);
        SHPF("%s ", cmd_prnbuf);
        if (showascii) {
            uint8_t c = (v < sp || (v > 0x7E) ? dot : (uint8_t)v);
            int abufndx = (paddr & 0x000F);
            abuf[abufndx++] = c;
            abuf[abufndx] = nul;
        }
        addr++; paddr++; cnt--;
        if (showascii && ((paddr & 0x000F) == 0)) {
            SHPC(sp);
            SHPS(abuf);
        }
    }
    // If printing ASCII, finish out the last line
    if (showascii && (addr & 0x000F)) {
        while (paddr & 0x000F) {
            SHPS(dcm_sps(bvpad));
            paddr++;
        }
        SHPC(sp);
        SHPS(abuf);
    }
    _dump_addr = addr;
    SHPC(nl);
    nbase_set(nbs);     // Put the original base back
    shell_prompt_en(true);
    shell_prompt_again();
}
static int _exec_dump(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--;argv++; // Move past command
    if (argc > 2) {
        // We take 0, 1, or 2 arguments.
        cmd_help_display(&cmds_dump_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    uint16_t addr = _dump_addr;
    uint16_t pa = _dump_addr;
    uint16_t cnt = 256;
    if (argc > 0) {
        // If location is ".", use the last ending address + 1 for the start.
        // If location is "-", backup by 2x the number of bytes last displayed.
        if (strcmp(*argv, dash_s) == 0) {
            uint16_t diff = (_dump_addr > _dump_addr_prev ? (_dump_addr - _dump_addr_prev) : (_dump_addr_prev - _dump_addr));
            addr = _dump_addr - (2*diff);
        }
        else if (strcmp(*argv, dot_s) != 0) {
            valstatus_t status;
            uint32_t v = _val_provider(*argv, RS_WORD, &status);
            if (status != VP_OK) {
                cmd_inv_arg_rsn(dcm_loc);
                retval = 1;
                goto FINALLY_;
            }
            addr = (uint16_t)v;
        }
        argc--;argv++;
    }
    if (argc > 0) {
        // Get the count
        valstatus_t status;
        uint32_t v = _val_provider(*argv, RS_WORD, &status);
        if (status != VP_OK) {
            cmd_inv_arg_rsn(dcm_count);
            retval = 2;
            goto FINALLY_;
        }
        cnt = (uint16_t)(v & ONEK_MASK);
    }
    // Past sources of errors, set the previous address
    _dump_addr_prev = pa;
    cnt = (cnt > 256 ? 256 : cnt); // ZZZ - temp, support max count of 256 (0)
    // Get the memory from the target
    dc_mp_opbuf_fill(addr, lowByte(cnt));
    dm_mem_get(cnt, _dump_c);
    _addrcnt_vals.addr = addr;
    _addrcnt_vals.cnt = cnt;
    shell_prompt_en(false);
FINALLY_:
    return retval;
}

static void _dumpa_c(cmt_msg_t* msg) {
    uint16_t addr = _addrcnt_vals.addr;
    uint16_t cnt = _addrcnt_vals.cnt;
    uint16_t paddr;
    nbase_t nbs = nbase_get(); // Save the current number base
    nbase_t nb = (nbs == NB_BINARY ? NB_HEX : nbs);
    // We don't support a memory dump in binary. Temporarily set to HEX.
    // (the number base is used to display the address and byte number)
    nbase_set(nb);
    int indent = (nbase_width(RS_WORD) + 1);
    _prn_mem_hdr(0, indent, 1, false, true); // Force width 3 for the values
    //
    // Now print the values...
    //
    paddr = addr & 0xFFF0; // Start the line at a 0
    int bvpad = 4;
    volatile dm_mp_opbuf_t* ob = dc_mp_opbuf_get();
    volatile uint8_t* vbuf = ob->buf;
    uint8_t v;
    while (cnt > 0) {
        if ((paddr & 0x000F) == 0) {
            // Time for a new line
            SHPC(nl);
            num_valstr_nb(cmd_prnbuf, paddr, RS_WORD, _uc);
            SHPF("%s ", cmd_prnbuf);
            // Pad with blank values if needed
            while (paddr < addr) {
                SHPS(dcm_sps(bvpad));
                paddr++;
            }
        }
        v = *vbuf++;
        // Turn value into the Long ASCII representation
        if (v <= 0x20 || v == 0x7F || (v > 0xA0 && v < 0xFF)) {
            SHPC(sp);
        }
        else if (v > 0x20 && v < 0x7F) {
            SHPS(dcm_sps(2));
        }
        if (v > 0x7F) {
            SHPC(dot);
        }
        v &= 0x7F;  // remove bit-7
        if (v <= 0x20) {
            SHPS(_ascii_long[v]);
        }
        else if (v == 0x7F) {
            SHPS(_ascii_del);
        }
        else {
            SHPC(v);
        }
        SHPC(sp);
        addr++; paddr++; cnt--;
    }
    _dump_addr = addr;
    SHPC(nl);
    shell_prompt_en(true);
    shell_prompt_again();
    nbase_set(nbs);
}
static int _exec_dumpa(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--;argv++; // Move past command
    if (argc > 2) {
        // We take 0, 1, or 2 arguments.
        cmd_help_display(&cmds_dumpa_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    uint16_t addr = _dump_addr;
    uint16_t cnt = 256;
    if (argc > 0) {
        // If location is ".", use the last address for the start.
        if (strcmp(*argv, dot_s) != 0) {
            valstatus_t status;
            uint32_t v = _val_provider(*argv, RS_WORD, &status);
            if (status != VP_OK) {
                cmd_inv_arg_rsn(dcm_loc);
                retval = 1;
                goto FINALLY_;
            }
            addr = (uint16_t)v;
        }
        argc--;argv++;
    }
    if (argc > 0) {
        // Get the count
        valstatus_t status;
        uint32_t v = _val_provider(*argv, RS_WORD, &status);
        if (status != VP_OK) {
            cmd_inv_arg_rsn(dcm_count);
            retval = 2;
            goto FINALLY_;
        }
        cnt = (uint16_t)(v & PAGE_MASK);
    }
    cnt = (cnt > 256 ? 256 : cnt); // ZZZ - temp, support max count of 256
    // Get the memory from the target
    dc_mp_opbuf_fill(addr, lowByte(cnt));
    dm_mem_get(cnt, _dumpa_c);
    _addrcnt_vals.addr = addr;
    _addrcnt_vals.cnt = cnt;
    shell_prompt_en(false);
FINALLY_:
    return retval;
}

static void _exam_c(cmt_msg_t* msg) {
    uint16_t addr = _addrind_vals.addr;
    addr_ind_t addr_ind = _addrind_vals.ind;
    uint16_t value;
    repsize_t sz;
    uint8_t* buf = (uint8_t*)msg->data.v32_vp.vptr;
    if (addr_ind == ADDR_IND_WORD) {
        sz = RS_WORD;
        value = (uint16_t)((buf[1] << 8) | buf[0]);
    }
    else {
        sz = RS_BYTE;
        value = (uint16_t)(buf[0]);
    }
    if (addr_ind != ADDR_ABS) SHPC(at);
    num_valstr_nb(cmd_prnbuf, addr, RS_WORD, _uc);
    SHPS(cmd_prnbuf);
    num_valstr_nb(cmd_prnbuf, value, sz, _uc);
    SHPF(" = %s", cmd_prnbuf);
    SHPC(nl);
    shell_prompt_en(true);
    shell_prompt_again();
}
static int _exec_examine(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    const char* name;
    uint16_t value;
    repsize_t sz;
    if (argc != 2) {
        // We require exactly 1 argument.
        cmd_help_display(&cmds_examine_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    argc--; argv++; // Move past the command
    // Argument is the location
    // See if it is for a register or memory
    //  check for a register first
    const regaccess_t* reg = z80_ra_for_token(*argv);
    if (reg) {
        // It is a register, get the name and value
        zval_t zv = reg->getval();
        name = reg->name;
        sz = zv.sz;
        value = (sz == RS_BYTE ? zv.v.bv : zv.v.wv);
        num_valstr_nb(cmd_prnbuf, value, sz, _uc);
        SHPF("REG %s = %s", name, cmd_prnbuf);
        SHPC(nl);
        goto FINALLY_;
    }
    // It wasn't a register, try to get an address
    addr_ind_t addr_ind;
    uint16_t addr = cmd_get_addr16(*argv, false, &addr_ind);
    if (addr_ind == ADDR_INVALID) {
        cmd_inv_arg_rsn(dcm_addr);
        retval = -2;
        goto FINALLY_;
    }
    if (addr_ind == ADDR_IND_WORD) {
        dc_mp_opbuf_fill(addr, WORD);
        dm_mem_get(WORD, _exam_c);
    }
    else {
        dc_mp_opbuf_fill(addr, BYTE);
        dm_mem_get(BYTE, _exam_c);
    }
    _addrind_vals.addr = addr;
    _addrind_vals.ind = addr_ind;
    shell_prompt_en(false);
FINALLY_:
    return (retval);
}

static void _go_c(cmt_msg_t* msg) {
    if (msg->data.v32_vp.val.v32u == (uint32_t)DMC_COD_ERROR) {
        PRNERR("Error trying to run Target.");
    }
    else {
        SHPF("%s\n", dmm_running);
    }
    shell_prompt_en(true);
    shell_prompt_again();
}
static int _exec_go(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc > 1) {
        // We can accept 1.
        cmd_help_display(&cmds_go_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    // Argument is the PC
    if (argc) {
        valstatus_t status;
        zregWv_t pc = _val_provider(*argv, RS_WORD, &status);
        if (status != VP_OK) {
            if (status == VP_INV_SIZE) {
                cmd_inv_arg(NULL, dcm_size);
                retval = -2;
                goto FINALLY_;
            }
            cmd_inv_arg(NULL, NULL);
            retval = -3;
            goto FINALLY_;
        }
        dm_goat(pc, _go_c);
    }
    else {
        dm_go(_go_c);
    }
    shell_prompt_en(false);
FINALLY_:
    return (retval);
}

static void _in_c(cmt_msg_t* msg) {
    uint16_t addr = _addrind_vals.addr;
    addr_ind_t addr_ind = _addrind_vals.ind;
    uint16_t value;
    repsize_t sz = RS_WORD; // used for address
    uint8_t* buf = (uint8_t*)msg->data.v32_vp.vptr;
    if (addr_ind == ADDR_UPPERB) {
        // B register was used for upper 8 address bits, print 8 bit address
        addr = lowByte(addr);
        sz = RS_BYTE;
    }
    value = (uint16_t)(buf[0]);
    num_valstr_nb(cmd_prnbuf, addr, sz, _uc);
    SHPS(cmd_prnbuf);
    num_valstr_nb(cmd_prnbuf, value, RS_BYTE, _uc);
    SHPF(" = %s", cmd_prnbuf);
    SHPC(nl);
    shell_prompt_en(true);
    shell_prompt_again();
}
static int _exec_in(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc != 1) {
        // We require exactly 1 argument.
        cmd_help_display(&cmds_in_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    // Argument is the port.
    addr_ind_t addr_ind;
    uint16_t addr = cmd_get_port_addr(*argv, true, &addr_ind);
    if (addr_ind == ADDR_INVALID) {
        cmd_inv_arg_rsn(dcm_addr);
        retval = -2;
        goto FINALLY_;
    }
    // Save off the addr and indicator and get the value from the DM
    _addrind_vals.addr = addr;
    _addrind_vals.ind = addr_ind;
    dc_mp_opbuf_fill(addr, BYTE);
    dm_port_get(BYTE, _in_c);
    shell_prompt_en(false);
FINALLY_:
    return retval;
}

static int _exec_inc(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc < 1 || argc > 2) {
        // We require 1 argument and can accept 2.
        cmd_help_display(&cmds_inc_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    // First argument is the destination
    const regaccess_t* dest = z80_ra_for_token(*argv); // ZZZ expand to memory and user vars
    if (!dest) {
        cmd_inv_dest();
        retval = -1;
        goto FINALLY_;
    }
    uint32_t decval = 1;
    valstatus_t status;
    zval_t dval;
    dval.sz = dest->sz;
    argc--; argv++; // Next arg
    if (argc) {
        decval = _val_provider(*argv, dval.sz, &status);
        if (status != VP_OK) {
            if (status == VP_INV_SIZE) {
                cmd_inv_arg(NULL, dcm_size);
                retval = -2;
                goto FINALLY_;
            }
            cmd_inv_arg(NULL, NULL);
            retval = -3;
            goto FINALLY_;
        }
    }
    zval_t zv = dest->getval();
    uint16_t dv = __getval(&zv);
    dv += decval;
    __setval(&dval, dv);
    dest->setval(&dval);
    num_valstr_nb(cmd_prnbuf, dv, dval.sz, _uc);
    SHPF("%s: %s\n", dest->name, cmd_prnbuf);
FINALLY_:
    return (retval);
}

static int _exec_load(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc < 3) {
        // We require at least 2 arguments.
        cmd_help_display(&cmds_load_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    argc--; argv++; // Move past the command
    // First argument is the destination
    repsize_t sz;
    uint32_t srcval;
    valstatus_t status;
    //  check for a register first
    const regaccess_t* reg = z80_ra_for_token(*argv);
    if (reg) {
        // It is a register, check that there is only 1 more argument (the value)
        argc--; argv++; // Move past the destination
        if (argc > 1) {
            cmd_inv_arg_rsn(dcm_invalid_argtm);
            return (-1);
        }
        sz = reg->sz;
        srcval = _val_provider(*argv, sz, &status);
        if (status != VP_OK) {
            if (status == VP_INV_SIZE) {
                cmd_inv_arg(NULL, dcm_size);
                retval = -2;
                goto FINALLY_;
            }
            cmd_inv_arg(NULL, NULL);
            retval = -3;
            goto FINALLY_;
        }
        zval_t dval;
        __setval(&dval, srcval);
        reg->setval(&dval);
        goto FINALLY_;
    }
    // It wasn't a register, try to get an address
    addr_ind_t addr_ind;
    uint16_t addr = cmd_get_addr16(*argv, false, &addr_ind);
    if (addr_ind == ADDR_INVALID) {
        cmd_inv_arg_rsn(dcm_addr);
        retval = -2;
        goto FINALLY_;
    }
    // We have a memory address. Do they want to load bytes or words?
    sz = (addr_ind == ADDR_IND_WORD ? RS_WORD : RS_BYTE);
    argc--; argv++; // Next arg starts the values
    volatile dm_mp_opbuf_t* ob = dc_mp_opbuf_get();
    uint16_t cnt = 0;
    while (argc && cnt < 256) {
        srcval = _val_provider(*argv, sz, &status);
        if (status != VP_OK) {
            if (status == VP_INV_SIZE) {
                cmd_inv_arg_at(cnt+2, dcm_size);
                retval = -2;
                goto FINALLY_;
            }
            cmd_inv_arg_at(cnt+2, NULL);
            retval = -3;
            goto FINALLY_;
        }
        if (sz == RS_WORD) {
            ob->buf[cnt++] = lowByte(srcval);
            ob->buf[cnt++] = highByte(srcval);
        }
        else {
            ob->buf[cnt++] = lowByte(srcval);
        }
        argc--; argv++; // Next arg
    }
    dc_mp_opbuf_fill(addr, lowByte(cnt));
    dm_mem_set(cnt);
FINALLY_:
    return (retval);
}

static int _exec_out(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc < 3) {
        // We require at least 2 arguments.
        cmd_help_display(&cmds_out_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    argc--; argv++; // Move past the command
    // First argument is the port
    // Argument is the port.
    addr_ind_t addr_ind;
    uint16_t addr = cmd_get_port_addr(*argv, true, &addr_ind);
    if (addr_ind == ADDR_INVALID) {
        cmd_inv_arg_rsn(dcm_addr);
        retval = -2;
        goto FINALLY_;
    }
    // Save off the addr and indicator and get the values
    _addrind_vals.addr = addr;
    _addrind_vals.ind = addr_ind;
    argc--; argv++; // Next arg starts the values
    uint32_t pval;
    valstatus_t status;
    uint16_t cnt = 0;
    volatile dm_mp_opbuf_t* ob = dc_mp_opbuf_get();
    while (argc && cnt < 256) {
        pval = _val_provider(*argv, RS_BYTE, &status);
        if (status != VP_OK) {
            if (status == VP_INV_SIZE) {
                cmd_inv_arg_at((cnt + 2), dcm_size);
                retval = -2;
                goto FINALLY_;
            }
            cmd_inv_arg_at(cnt + 2, NULL);
            retval = -3;
            goto FINALLY_;
        }
        ob->buf[cnt++] = lowByte(pval);
        argc--; argv++; // Next arg
    }
    dc_mp_opbuf_fill(addr, lowByte(cnt));
    dm_port_put(cnt, NULL);
FINALLY_:
    return (retval);
}

static void _step_c(cmt_msg_t* msg) {
    SHPS("\nSTEP\n");
    // We don't expect a SS to take long,
    // so we don't re-enable the prompt and re-prompt.
    // SS Complete will display the CPU registers.
}
static int _exec_step(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    argc--; argv++; // Move past the command
    if (argc > 1) {
        // We can accept 1.
        cmd_help_display(&cmds_step_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    // Argument is the PC
    if (argc) {
        valstatus_t status;
        zregWv_t pc = _val_provider(*argv, RS_WORD, &status);
        if (status != VP_OK) {
            if (status == VP_INV_SIZE) {
                cmd_inv_arg(NULL, dcm_size);
                retval = -2;
                goto FINALLY_;
            }
            cmd_inv_arg(NULL, NULL);
            retval = -3;
            goto FINALLY_;
        }
        dm_stepat(pc, _step_c);
    }
    else {
        dm_step(_step_c);
    }
    shell_prompt_en(false);
FINALLY_:
    return (retval);
}

static void _stop_c(cmt_msg_t* msg) {
    SHPF("%s\n", dmm_stopped);
    dcc_cpudisp(true);
}
static int _exec_stop(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc > 1) {
        // We don't take any arguments.
        cmd_help_display(&cmds_stop_entry, HELP_INVALID_USAGE);
        return (-1);
    }
    if (dm_get_mode() != DMM_TARGET) {
        PRNERR(" if you say so...\n");
    }
    dm_stop(_stop_c);
    shell_prompt_en(false);
//FINALLY_:
    return (retval);
}


// ====================================================================
// Public Methods
// ====================================================================

void _cpudisp_dsm_c(cmddasm_ctx_s* ctx) {
    bool prompt_en = (bool)ctx->data;
    if (prompt_en) {
        shell_prompt_en(true);
        shell_prompt_again();
    }
}
void dcc_cpudisp(bool prompt_en) {
    //
    nbase_t nb = nbase_get();
    int pad = 0;
    if (nb == NB_BINARY) {
        // Displaying all the registers in binary isn't supported
        // temp switch to hex
        nbase_set(NB_HEX);
        pad = 1;
    }
    else if (nb == NB_HEX) {
        pad = 1;
    }
    const char* sbcind = (dm_tgt_is_sbc() ? dcm_tgtsbc : dcm_blank);

    __clrbuf();
    SHPF(dcm_sps(18));
    SHPF("F:%s",_flagbits(regf_gv()));
    SHPF(dcm_sps(5));
    num_valstr_nb(cmd_prnbuf, regi_gv(), RS_BYTE, _uc);
    SHPF("I:%s",cmd_prnbuf);
    SHPF(dcm_sps(5+pad));
    SHPF("F':%s\n\n", _flagbits(regfx_gv()));
    SHPF(dcm_reghdr);
    SHPF("\n%s\n\n",_regallstr());
    SHPF(dcm_regwhdr);
    SHPF("\n%s\n%s\n", _regallwstr(), sbcind);
    nbase_set(nb);
    if (_wcfg.dacpu.v.bval) {
        // The PC address should be disassembled, so disable the prompt
        shell_prompt_en(false);
        _disasm(regpc_gv(), 1, _wcfg.uc.v.bval, _cpudisp_dsm_c, (void*)prompt_en);
    }
    else if (prompt_en) {
        shell_prompt_en(true);
        shell_prompt_again();
    }
}


void dcc_set_valprov(val_prvdr_fn fn) {
    _val_provider = (fn ? fn : num_valprovider);
    brkcmd_set_valprov(_val_provider);
    calc_set_valprov(_val_provider);    // Set the same value provider for calculator
}

void dcc_set_uppercase(bool uc) {
    _uc = uc;
    dc_set_uppercase(uc);
    brkcmd_set_uppercase(uc);
}

// ====================================================================
// Command Entries
// ====================================================================

// -------------------------
// == DOT '.' Commands
// -------------------------

const cmd_handler_entry_t cmds_altscr_entry = {
    _exec_s2test,
    5,
    ".altscr",
    "[0|1]",
    "TEST VT/XTERM Alt-Screen: 1 switch to #2, 0 switch to #1"
};
const cmd_handler_entry_t cmds_clrwait_entry = {
    _exec_clrwait,
    5,
    ".clrwait",
    0,
    "Clear the WAIT signal and re-initialize MSEL and AUTO-RDWR PIO SMs (for dev/test)"
};
const cmd_handler_entry_t cmds_dmcancel_entry = {
    _exec_dm_cancel,
    6,
    ".dmcancel",
    0,
    "Cancel waiting state on an outstanding DM operation (for dev)"
};
const cmd_handler_entry_t cmds_dmdbgrmp_entry = {
    _exec_dm_dbgrmp,
    5,
    ".dmmp",
    "0|1",
    "Use the DM's memory and ports for debug operations"
};
const cmd_handler_entry_t cmds_dmgetregs_entry = {
    _exec_dm_getregs,
    5,
    ".getreg",
    0,
    "Request the DM send all registers (for test)"
};
const cmd_handler_entry_t cmds_dmputregs_entry = {
    _exec_dm_putregs,
    5,
    ".putreg",
    0,
    "Send all registers to the DM (for test)"
};
const cmd_handler_entry_t cmds_dmsim_entry = {
    _exec_dm_simulate,
    6,
    ".dmsim",
    "[0|1]",
    "Simulate interactions with DM (for dev)"
};
const cmd_handler_entry_t cmds_dmver_entry = {
    _exec_dm_version,
    6,
    ".dmver",
    "[-f]",
    "Display the DM Version.\n  -f Force a read from DM (don't just use stored value)"
};

// -------------------------
// Normal Commands
// -------------------------

const cmd_handler_entry_t cmds_cpu_entry = {
    _exec_cpu,
    2,
    "cpu  ;Disaply registers",
    0,
    "CPU register display or all registers and flags. Disassembles PC if configured."
};
const cmd_handler_entry_t cmds_dec_entry = {
    _exec_dec,
    3,
    "decrement",
    "dest [val]  ;Decrement register or location",
    "Decrement a register or memory location (the 'destination'). Optionally by a value."
};
const cmd_handler_entry_t cmds_dasm_entry = {
    _exec_dasm,
    3,
    "dasm",
    "\001disasm",
    0
};
const cmd_handler_entry_t cmds_disasm_entry = {
    _exec_dasm,
    3,
    "disasm",
    "[loc [count]]|[? n1 n2...]  ;Disassemble",
    "Disassemble memory starting from 'loc' for 'count' statements. Dot (.) can be used\n\
  for the location to allow specifying count while continuing a disassembly.\n\
  The default count is 16 statements.\n\
  The '?' form disassembles the byte values provided."
};
const cmd_handler_entry_t cmds_dump_entry = {
    _exec_dump,
    1,
    "dump",
    "[loc [count]]  ;Dump memory",
    "Dump memory starting from 'loc' for 'count' bytes. Dot (.) can be used\n\
  for the location to allow specifying count while continuing a dump.\n\
  Minus (-) can be used to back up one page.\n\
  The default count is 256 bytes (1 page). If the base is HEX, the dump\n\
  also includes ASCII characters.\n\
   SEE: DASCII to dump characters and control codes in extended format"
};
const cmd_handler_entry_t cmds_dumpa_entry = {
    _exec_dumpa,
    2,
    "dascii",
    "[loc [count]]  ;Dump as ASCII",
    "Dump memory in ASCII starting from 'loc' for 'count' bytes.\n\
  The dump shows ASCII characters and control codes (mnemonics).\n\
  The argument usage is the same as the DUMP command.\n\
   SEE: DUMP to dump byte values"
};
const cmd_handler_entry_t cmds_examine_entry = {
    _exec_examine,
    1,
    "examine",
    "reg/loc  ;Examine a register or location",
    "Examine the value of a register or memory location."
};
const cmd_handler_entry_t cmds_go_entry = {
    _exec_go,
    1,
    "go",
    "[pc]  ;Run the target",
    "Run the target, optionally specifying a starting PC."
};
const cmd_handler_entry_t cmds_kill_entry = {
    _exec_stop,
    1,
    "kill",
    "\001stop",
    0
};
const cmd_handler_entry_t cmds_ld_entry = {
    _exec_load,
    2,
    "ld",
    "\001load",
    0
};
const cmd_handler_entry_t cmds_in_entry = {
    _exec_in,
    1,
    "in",
    "port  ;Input from a port",
    "Input a value (byte) from a port.\n\
  If 'port' is specified as a word value that value will be used\n\
  as the address. If 'port' is specified as a byte value, the current\n\
  value of the B register will be used for the upper 8 bits of the address.\n\
  If multiple values are provided, they are output to the same port in order."
};
const cmd_handler_entry_t cmds_inc_entry = {
    _exec_inc,
    3,
    "increment",
    "dest [val]  ;Increment a register or memory",
    "Increment a register or memory location (the 'destination'). Optionally by a value."
};
const cmd_handler_entry_t cmds_load_entry = {
    _exec_load,
    1,
    "load",
    "dest val [val ...]  ;Load a register or memory",
    "Load a destination with a value.\n\
  If 'dest' is a memory location multiple values can be provided.\n\
  Multiple values are stored in consecutive locations."
};
const cmd_handler_entry_t cmds_out_entry = {
    _exec_out,
    1,
    "out",
    "port val [val ...]  ;Output to a port",
    "Output a value (byte) to a port.\n\
  If 'port' is specified as a word value that value will be used.\n\
  If 'port' is specified as a byte value, the current value of the\n\
  B register will be used for the upper byte. If multiple values\n\
  are provided, they are output to the same port in order."
};
const cmd_handler_entry_t cmds_step_entry = {
    _exec_step,
    1,
    "step",
    "[pc]  ;Single-Step",
    "Single-Step the target, optionally specifying a starting PC."
};
const cmd_handler_entry_t cmds_stop_entry = {
    _exec_stop,
    4,
    "stop",
    0,
    "Stop Target execution."
};



// ====================================================================
// Initialization/Start-Up Methods
// ====================================================================

void dccmds_modinit() {
    if (_modinit_called) {
        board_panic("!!! dccmds_modinit: Called more than once !!!");
    }
    _modinit_called = true;

    // Init our settings
    dccfg_clr(&_wcfg);
    dccfg_load(&_gcfg, 0);   // Load the GLOBAL Config
    dccfg_load(&_scfg, 1);   // Load the SAVED Config
    dccfg_overlay(&_wcfg, &_gcfg, &_scfg);
    dcc_set_uppercase(_wcfg.uc.v.bval);
    // Register our commands  
    //  DOT (.) Commands  
    cmd_register(&cmds_altscr_entry);
    cmd_register(&cmds_clrwait_entry);
    cmd_register(&cmds_dmcancel_entry);
    cmd_register(&cmds_dmdbgrmp_entry);
    cmd_register(&cmds_dmgetregs_entry);
    cmd_register(&cmds_dmputregs_entry);
    cmd_register(&cmds_dmsim_entry);
    cmd_register(&cmds_dmver_entry);
    //  Regular Commands
    cmd_register(&cmds_cpu_entry);
    cmd_register(&cmds_dec_entry);
    cmd_register(&cmds_dasm_entry);
    cmd_register(&cmds_disasm_entry);
    cmd_register(&cmds_dump_entry);
    cmd_register(&cmds_dumpa_entry);
    cmd_register(&cmds_examine_entry);
    cmd_register(&cmds_go_entry);
    cmd_register(&cmds_in_entry);
    cmd_register(&cmds_inc_entry);
    cmd_register(&cmds_kill_entry);
    cmd_register(&cmds_ld_entry);
    cmd_register(&cmds_load_entry);
    cmd_register(&cmds_out_entry);
    cmd_register(&cmds_step_entry);
    cmd_register(&cmds_stop_entry);
    //
    // initialize the rest of the commands that we make available.
    //
    brkcmd_modinit();
    calccmds_modinit();
    dbusccmds_modinit();
    numcmds_modinit();
    zda_modinit(_fmt_byte, _fmt_word, _fmt_index);
    //
    // Set things that modify the setups
    dcc_set_valprov(reg_num_valprov);  // Set the Z80 register & number provider
}
