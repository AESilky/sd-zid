/**
 * @brief Breakpoint Commands and Display Functions
 * @file brkcmd.c
 * 
 * Pulled out separately because of the complexity.
 * 
 * Copyright 2026 AESilky
 * SPDX-License-Identifier: MIT License
 */
#include "brkcmd.h"
#include "cmds.h"
#include "dcb_shared.h"

#include "board.h"
#include "dcmsg.h"
#include "cmd_t.h"
#include "nbase.h"


// ====================================================================
// Local Data-Types and Structures
// ====================================================================

#define BAP_BRKNUM  0x0001
#define BAP_ENDIS   0x0002
#define BAP_OP      0x0004
#define BAP_ADDR    0x0008
#define BAP_ADDR_BU 0x0010
#define BAP_DATA    0x0020
#define BAP_DATA_DE 0x0040
#define BAP_SB      0x0080
#define BAP_SOFT    0x0100

typedef enum ARG_PROC_ {
    AP_ERR_MP = -3, // Error - Message printed
    AP_ERR_AS = -2, // Error - Already Supplied
    AP_ERR  = -1,   // Error
    AP_NOP = 0,
    AP_DONE = 1,
    AP_NONE = 2
} ap_status_t;

typedef struct ARG_PROC_DATA_ {
    uint16_t spec_sup;           // Break spec components supplied
    int argn;                   // The argument number we are on (for error printing)
    char* arg;                  // The argument value
    int brkn;                   // Break Number being processed
    int data_dle;               // Data Disable(-1)|Leave(0)|Enable(1)
    uint8_t data;               // Data Value
    uint8_t data_x;             // Data Don't Care
    int dle;                    // Disable(-1)|Leave(0)|Enable(1)
    dmbrk_op_t op;              // Operation
    uint16_t addr;              // Address
    bool ahb;                   // High-Byte Only
    bool alb;                   // Low-Byte Only
    bool aw;                    // Whole Word
    int bls;                    // Break(-1)|Leave(0)|Sync(1)
    int soft_dle;               // Soft-Break Disable(-1)|Leave(0)|Enable(1)
} arg_proc_data_s;

typedef ap_status_t(*ap_func) (arg_proc_data_s* apd);

// ====================================================================
// Constant Data (strings)
// ====================================================================

//-- Address                --//
const char brk_a_xx[]       = "XX";
const char brk_a_ah[]       = "AH";
const char brk_a_al[]       = "AL";
const char brk_a_aw[]       = "AW";

//-- Conditions             --//
const char brk_c_none[]     = "  ";
const char brk_c_if[]       = "IF";
const char brk_c_mr[]       = "MR";
const char brk_c_mw[]       = "MW";
const char brk_c_am[]       = "AM";
const char brk_c_pr[]       = "PR";
const char brk_c_pw[]       = "PW";
const char brk_c_ap[]       = "AP";
const char* const brk_c_opstrs[] = {
    brk_c_none, 
    brk_c_if, 
    brk_c_mw, 
    brk_c_mr,
    brk_c_am, 
    brk_c_pw,
    brk_c_pr, 
    brk_c_ap
    };

//-- Data                   --//
const char brk_d_eq[]      = "D=";
const char brk_d_dis[]     = "DD";
const char brk_d_en[]      = "DE";
const char brk_d_x[]       = "X";
const char brk_d_xx[]      = "XX";

//-- BREAK Printing Strings --//
const char brk_break[]     = "BREAK";
const char brk_data[]      = "DATA";
const char brk_data_used[] = "wDATA";
const char brk_disabled[]  = "DISABLED";
const char brk_mode[]      = "MODE";
const char brk_soft[]      = "SOFT";
const char brk_sync[]      = "SYNC";

//-- Common Error Message components --//
const char brk_err_smto[] = "specified more than once.";

// ====================================================================
// Data Section
// ====================================================================
static volatile bool _modinit_called;

static val_prvdr_fn _val_provider;
static bool _uc;                        // Use uppercase

// ====================================================================
// Command Entry Declarations
// ====================================================================

//
// DOT Commands
//

//
// NORMAL Commands
//
const cmd_handler_entry_t cmds_b1_entry;
const cmd_handler_entry_t cmds_b2_entry;
const cmd_handler_entry_t cmds_b3_entry;
const cmd_handler_entry_t cmds_b4_entry;
const cmd_handler_entry_t cmds_break_entry;
const cmd_handler_entry_t cmds_brk_entry;
const cmd_handler_entry_t cmds_brkman_entry;


// ====================================================================
// Local/Private Method Declarations
// ====================================================================


// ====================================================================
// Local/Private Methods
// ====================================================================

static ap_status_t _ap_addr(arg_proc_data_s* apd) {
    // See if this is an address. It isn't straightforward, because
    // it could start or end with 'XX' to indicate that it should be the
    // HIGH or LOW byte only.
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    char* arg = apd->arg;
    uint16_t addr = 0;
    char s[16];
    char* sc = s;
    bool high_only = false;
    bool low_only = false;
    strcpynt(s, arg, 15);
    int sl = strlen(sc);
    if (sl > 2) {
        // See if they specified it as XXnn...
        if (strnicmp(brk_a_xx, sc, 2) == 0) {
            low_only = true;
            sc += 2;
            sl -= 2;
        }
        // See if they specified it as nnnXX
        else if (stricmp(brk_a_xx, (sc + (sl - 2))) == 0) {
            // HIGH only is only valid for Break 1
            if (apd->brkn != 0) {
                PRNERR("Low address byte DON'T CARE only valid on BREAK-1\n");
                goto ERR_PRN_;
            }
            high_only = true;
            sl -= 2;
            *(sc + (sl)) = '\0';
        }
    }
    // If needed, sc is adjusted. Try to get a value.
    addr_ind_t addr_ind;
    addr = cmd_get_port_addr(sc, false, &addr_ind);
    if (addr_ind == ADDR_INVALID) {
        goto ERR_;
    }
    if (high_only) {
        addr = ((addr & 0x00ff) << 8);
        apd->ahb = true;
    }
    else if (low_only) {
        addr = (addr & 0x00ff);
        apd->alb = true;
    }
    if (apd->spec_sup & BAP_ADDR) {
        PRNERR("Address %s\n", brk_err_smto);
    }
    // If HIGH|LOW Only was specified, see if the ADDR USE BYTE has already been specified
    if (high_only || low_only) {
        if (apd->spec_sup & BAP_ADDR_BU) {
            PRNERR("Address byte usage %s\n", brk_err_smto);
            goto ERR_;
        }
        apd->spec_sup |= BAP_ADDR_BU;
    }
    apd->addr = addr;
    apd->spec_sup |= BAP_ADDR;
    *apd->arg = '\0'; // Done with the argument
    status = AP_DONE;
FINALLY_:
    return (status);
ERR_:
    status = AP_ERR;
    goto FINALLY_;
ERR_PRN_:
    status = AP_ERR_MP;
    goto FINALLY_;
}

static ap_status_t _ap_addr_sz(arg_proc_data_s* apd) {
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    char* arg = apd->arg;
    if (strlen(arg) == 2) {
        if (stricmp(brk_a_aw, arg) == 0) {
            if (apd->spec_sup & BAP_ADDR_BU) {
                goto ERR_AS_;
            }
            apd->aw = true;
            goto DONE_;
        }
        if (stricmp(brk_a_ah, arg) == 0) {
            if (apd->spec_sup & BAP_ADDR_BU) {
                goto ERR_AS_;
            }
            apd->ahb = true;
            goto DONE_;
        }
        if (stricmp(brk_a_al, arg) == 0) {
            if (apd->spec_sup & BAP_ADDR_BU) {
                goto ERR_AS_;
            }
            apd->alb = true;
            goto DONE_;
        }
    }
FINALLY_:
    return (status);
DONE_:
    apd->spec_sup |= BAP_ADDR_BU;
    *apd->arg = '\0';
    status = AP_DONE;
    goto FINALLY_; 
ERR_AS_:
    PRNERR("Address byte usage specified multiple times.\n");
    status = AP_ERR_MP;
    goto FINALLY_;
}

static ap_status_t _ap_brkn(arg_proc_data_s* apd) {
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    if (apd->spec_sup & BAP_BRKNUM) {
        goto FINALLY_;
    }
    char* arg = apd->arg;
    if (strlen(arg) == 1) {
        char c = *arg;
        if (c >= '1' && c <= '4') {
            // It's a Break Number. See if one has already been specified...
            int n = c - '1';
            apd->brkn = n;
            apd->spec_sup |= BAP_BRKNUM;
            status = AP_DONE;
        }
        else if (c >= '0' && c <= '9') {
            goto ERROR_;
        }
    }
FINALLY_:
    return (status);
ERROR_:
    status = AP_ERR;
    goto FINALLY_;
}

static ap_status_t _ap_endis(arg_proc_data_s* apd) {
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    char* arg = apd->arg;
    int al = strlen(arg);
    if (al > 0 && al < 3) {
        char c = *arg;
        if (c == 'D' || c == 'd') {
            // Because the DATA args [D=,DD,DE] also start with 'D' we need to
            // check the next character
            char cn = *(arg+1);
            if (!(cn == '\0' || (cn >= '0' && cn <= '9'))) {
                // The next character isn't null or a digit
                // It's not for us to process
                goto FINALLY_;
            }
            if (apd->spec_sup & BAP_ENDIS) {
                goto ERR_AS_;
            }
            apd->dle = -1;
            apd->arg++;     // Move forward a character
            apd->spec_sup |= BAP_ENDIS;
            status = AP_DONE;
        }
        else if (c == 'E' || c == 'e') {
            if (apd->spec_sup & BAP_ENDIS) {
                goto ERR_AS_;
            }
            apd->dle = 1;
            apd->arg++;     // Move forward a character
            apd->spec_sup |= BAP_ENDIS;
            status = AP_DONE;
        }
        if (status == AP_DONE && al == 2) {
            // If this is a valid Enable/Disable and there are 2 characters
            // see if the next character is a valid Break number
            ap_status_t s2 = _ap_brkn(apd);
            if (s2 != AP_DONE) {
                goto ERROR_;
            }
        }
    }
FINALLY_:
    return (status);
ERR_AS_:
    PRNERR("Enable/Disable %s\n", brk_err_smto);
    status = AP_ERR_MP;
    goto FINALLY_;
ERROR_:
    status = AP_ERR;
    goto FINALLY_;
}

static ap_status_t _ap_bs(arg_proc_data_s* apd) {
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    char* arg = apd->arg;
    int al = strlen(arg);
    if (al == 1 || al == 4 || al == 5) {
        char c = *arg;
        if ((al == 1 && (c == 'B' || c == 'b')) || (stricmp(brk_break, arg) == 0)) {
            // It is 'B'REAK...
            if (apd->spec_sup & BAP_SB) {
                goto ERR_AS_;
            }
            apd->bls = -1;
            apd->spec_sup |= BAP_SB;
            status = AP_DONE;
        }
        else if ((al == 1 && (c == 'S' || c == 's')) || (stricmp(brk_sync, arg) == 0)) {
            // It is 'S'YNC...
            if (apd->spec_sup & BAP_SB) {
                goto ERR_AS_;
            }
            apd->bls = 1;
            apd->spec_sup |= BAP_SB;
            status = AP_DONE;
        }
    }
FINALLY_:
    return (status);
ERR_AS_:
    PRNERR("BREAK/SYNC mode %s\n", brk_err_smto);
    status = AP_ERR_MP;
    goto FINALLY_;
}

static ap_status_t _ap_data(arg_proc_data_s* apd) {
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    char* arg = apd->arg;

    if (stricmp(brk_d_dis, arg) == 0) {
        if (apd->spec_sup & BAP_DATA_DE) {
            goto ERR_DE_AS_;
        }
        // Don't use data for this break
        apd->data_dle = -1;
        apd->spec_sup |= BAP_DATA_DE;
        goto DONE_;
    }
    if (stricmp(brk_d_en, arg) == 0) {
        if (apd->spec_sup & BAP_DATA_DE) {
            goto ERR_DE_AS_;
        }
        // Don't use data for this break
        apd->data_dle = 1;
        apd->spec_sup |= BAP_DATA_DE;
        goto DONE_;
    }
    if (strnicmp(brk_d_eq, arg, 2) == 0) {
        if (apd->spec_sup & BAP_DATA) {
            goto ERR_D_AS_;
        }
        arg += 2; // Move past the "D="
        uint8_t data = 0;
        uint8_t data_x = 0;
        // See if here are exactly 8 characters and they are all 0,1,X
        if (strlen(arg) == 8) {
            bool binx = true; // Assume good
            for (int i = 0; i < 8; i++) {
                char c = arg[i];
                if (c == '1') {
                    data |= (1u << (7 - i));
                }
                else if (c == 'X' || c == 'x') {
                    data_x |= (1u << (7 - i));
                }
                else if (c == '0') {
                    // Need this check just to count the valid characters
                }
                else {
                    // Not BinX
                    binx = false;
                    data = 0;
                    data_x = 0;
                    break;
                }
            }
            if (binx) {
                // If we make it to here and BinX is true - we are done
                goto DATA_OK_;
            }
        }
        // Use the value provider to get a byte value
        valstatus_t val_stat;
        uint32_t v = _val_provider(arg, RS_BYTE, &val_stat);
        if (val_stat != VP_OK) {
            status = AP_ERR;
            goto FINALLY_;
        }
        data = (uint8_t)(v & 0x000000ff);
DATA_OK_:
        // The data and don't care is good -
        // if the break number is known and Data-Enable or Data-Disable
        // haven't been specified, set as enabled
        if ((apd->spec_sup & BAP_BRKNUM) && !(apd->spec_sup & BAP_DATA_DE)) {
            // Mark this break as using data, but don't set that Data DE has been specified
            apd->data_dle = 1;
        }
        apd->data = data;
        apd->data_x = data_x;
        apd->spec_sup |= BAP_DATA;
        goto DONE_;
    }
FINALLY_:
    return (status);
DONE_:
    apd->arg = '\0';
    status = AP_DONE;
    goto FINALLY_;
ERR_D_AS_:
    PRNERR("DATA Value %s\n", brk_err_smto);
    status = AP_ERR;
    goto FINALLY_;
ERR_DE_AS_:
    PRNERR("DATA USE (Enable|Disable) %s\n", brk_err_smto);
    status = AP_ERR;
    goto FINALLY_;
}

static ap_status_t _ap_op(arg_proc_data_s* apd) {
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    char* arg = apd->arg;
    if (stricmp(brk_c_if, arg) == 0) {
        apd->op = DMBRKOP_IF;
        goto CHK_DUP_;
    }
    if (stricmp(brk_c_mw, arg) == 0) {
        apd->op = DMBRKOP_MW;
        goto CHK_DUP_;
    }
    if (stricmp(brk_c_mr, arg) == 0) {
        apd->op = DMBRKOP_MR;
        goto CHK_DUP_;
    }
    if (stricmp(brk_c_am, arg) == 0) {
        apd->op = DMBRKOP_AM;
        goto CHK_DUP_;
    }
    if (stricmp(brk_c_pw, arg) == 0) {
        apd->op = DMBRKOP_PW;
        goto CHK_DUP_;
    }
    if (stricmp(brk_c_pr, arg) == 0) {
        apd->op = DMBRKOP_PR;
        goto CHK_DUP_;
    }
    if (stricmp(brk_c_ap, arg) == 0) {
        apd->op = DMBRKOP_AP;
        goto CHK_DUP_;
    }
FINALLY_:
    return (status);
CHK_DUP_:
    if (apd->spec_sup & BAP_OP) {
        goto ERR_AS_;
    }
    apd->spec_sup |= BAP_OP;
    status = AP_DONE;
    goto FINALLY_;
ERR_AS_:
    PRNERR("Operation %s\n", brk_err_smto);
    status = AP_ERR;
    goto FINALLY_;
}

static ap_status_t _ap_soft(arg_proc_data_s* apd) {
    ap_status_t status = AP_NOP;   // Start out saying that we didn't process it
    char* arg = apd->arg;
    int al = strlen(arg);
    if (al == 3) {
        if (stricmp("SBD", arg) == 0) {
            // It is 'S'oft'B'reak-'D'isable
            if (apd->spec_sup & BAP_SOFT) {
                goto ERR_AS_;
            }
            apd->soft_dle = -1;
            apd->spec_sup |= BAP_SOFT;
            status = AP_DONE;
        }
        else if (stricmp("SBE", arg) == 0) {
            // It is 'S'oft'B'read-'E'nable
            if (apd->spec_sup & BAP_SOFT) {
                goto ERR_AS_;
            }
            apd->soft_dle = 1;
            apd->spec_sup |= BAP_SOFT;
            status = AP_DONE;
        }
    }
FINALLY_:
    return (status);
ERR_AS_:
    PRNERR("Soft-Break Enable/Disable %s\n", brk_err_smto);
    status = AP_ERR_MP;
    goto FINALLY_;
}


/** @brief Print 0|1|X for the given bit from the Data spec */
static bool _prn_break_dx(const volatile dmbrk_d_s* dx, int bit) {
    bool x = false;
    char c = (dx->d & (1u << bit) ? '1' : '0');
    if (dx->dx & (1u << bit)) {
        c = 'X';
        x = true;
    }
    SHPC(c);
    return (x);
}

/** @brief Print the Break Mode and Data */
static void _prn_break_header(volatile dmbrk_spec_s* brk_spec) {
    const volatile dmbrk_d_s* data = &(brk_spec->ddc);
    bool adc = false;
    SHPF("%s=", brk_data);
    for (int i = 7; i >= 0; i--) {
        adc |= _prn_break_dx(data, i);
    }
    if (!adc) {
        // No Don't-Care bits - display as regular value in current base
        num_valstr_nb_eb(cmd_prnbuf, data->d, RS_BYTE, _uc);
        SHPF("(%s)", cmd_prnbuf);
    }
    const char* soften = ((brk_spec->bd_ctrl & DMBRK_BC_SOFT_M) ? "Enabled" : "Disabled");
    const char* mode = ((brk_spec->bd_ctrl & DMBRK_BC_SYNC_M) ? brk_sync : brk_break);
    SHPF(" %s:%s  %s:%s\n", brk_soft, soften, brk_mode, mode);
}

static void _prn_break_num(int bn) {
    SHPF("%s-%d ", brk_break, bn + 1); // BREAK-n
}

static void _prn_break_subline(volatile dmbrk_spec_s* brk_spec, int bn) {
    const volatile dmbrk_addr_s* brk_addr = &(brk_spec->brk_addr[bn]);
    int en_shft = bn * 2;
    uint8_t aen = (brk_spec->brk_aen >> en_shft) & DMBRK_ADDR_UW_M;

    // Address
    if (aen  == DMBRK_ADDR_UW_M) {
        // Both Bytes are used
        uint16_t word = wordFromBytes(brk_addr->ah, brk_addr->al);
        num_valstr_nb_eb(cmd_prnbuf, word, RS_WORD, _uc);
        SHPF("%s", cmd_prnbuf);
    }
    else if (aen == DMBRK_ADDR_UBL_M) {
        // Lower Byte
        num_valstr_nb_eb(cmd_prnbuf, brk_addr->al, RS_BYTE, _uc);
        SHPF("%s%s", brk_d_xx, cmd_prnbuf);
    }
    else if (aen == DMBRK_ADDR_UBH_M) {
        // Upper Byte
        num_valstr_nb_eb(cmd_prnbuf, brk_addr->ah, RS_BYTE, _uc);
        SHPF("%s%s", cmd_prnbuf, brk_d_xx);
    }
    else {
        // Not specified yet - print spaces
        SHPS(dcm_sps(nbase_width(RS_WORD)));
    }
    // Use Data or Not (only specified on 1 and 2)
    uint8_t udata_m = (bn < 1 ? DMBRK_BC_B1_DUSE_M : DMBRK_BC_Bn_DUSE_M);
    if (brk_spec->bd_ctrl & udata_m) {
        SHPF(" %s", brk_data_used);
    }
    else {
        SHPS(dcm_sps(6));
    }
    // Disabled?
    if (!((brk_spec->brk_en >> en_shft) & DMBRK_EN_M)) {
        SHPF(" [%s]", brk_disabled);
    }
}

/** @brief Print the Break Info for Break 1 or 2 (main configuration) */
static void _prn_break_mainline(volatile dmbrk_spec_s* brk_spec, int bn) {
    const dmbrk_op_t brk_op = (bn == 0 ? (brk_spec->b_ops & DMBRK_OP_M) : ((brk_spec->b_ops >> 4) & DMBRK_OP_M));
    _prn_break_num(bn);
    const char* const op_str = brk_c_opstrs[brk_op];
    SHPF("%s ", op_str);
    _prn_break_subline(brk_spec, bn);
}

static void _prn_break_spec(volatile dmbrk_spec_s* brk_spec) {
    _prn_break_header(brk_spec);
    // Break-1
    _prn_break_mainline(brk_spec, 0); // Break-1
    SHPC('\n');
    _prn_break_mainline(brk_spec, 1); // Break-2
    SHPC('\n');
    _prn_break_mainline(brk_spec, 2); // Break-3
    SHPC('\n');
    _prn_break_mainline(brk_spec, 3); // Break-4
    SHPC('\n');
}

// ====================================================================
// Execution Helper Method Array
// ====================================================================

/**
 * @brief Argument Processors.
 * 
 * Though argument order isn't strictly enforced, some order is
 * required in order to keep argument processors from acting on things
 * that aren't intended for them.
 * 
 * Therefore, the processors are placed in expected order below.
 */
static const ap_func ap_funcs[] = {
    _ap_brkn,
    _ap_endis,
    _ap_data,
    _ap_op,
    _ap_bs,
    _ap_soft,
    _ap_addr_sz,
    _ap_addr,       // Address is most aggressive about taking arguments
    (ap_func)NULL
};

// ====================================================================
// Command Execution Methods
// ====================================================================

static int _exec_brk(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    // Collect things and do first pass verification
    arg_proc_data_s apd;
    memset(&apd, 0, sizeof(arg_proc_data_s));
    //  Get the spec to work with.
    volatile dm_brkcfg_vb_t* brk_spec_vb = dc_brk_spec_get();
    volatile brkcfg_vblk_t* brk_vblk = &(brk_spec_vb->brk_vblk);
    volatile dmbrk_spec_s* brks_spec = &(brk_vblk->brks_spec);

    apd.brkn = -1;  // Break Number not yet specified
    char* cmd = *argv;              // Get the command name to check for shortcuts
    int arg_num = 0;
    argv++; argc--;
    int arg_cnt = argc;
    if (stricmp(cmd, cmds_b1_entry.name) == 0) {
        apd.brkn = 0;   // 'b1' specifies BP-1
        apd.spec_sup |= BAP_BRKNUM;
    }
    else if (stricmp(cmd, cmds_b2_entry.name) == 0) {
        apd.brkn = 1;   // 'b2' specifies BP-2
        apd.spec_sup |= BAP_BRKNUM;
    }
    else if (stricmp(cmd, cmds_b3_entry.name) == 0) {
        apd.brkn = 2;   // 'b3' specifies BP-3
        apd.spec_sup |= BAP_BRKNUM;
    }
    else if (stricmp(cmd, cmds_b4_entry.name) == 0) {
        apd.brkn = 3;   // 'b4' specifies BP-4
        apd.spec_sup |= BAP_BRKNUM;
    }
    if (argc < 1) {
        goto FINALLY_;
    }
    ap_status_t status;
    do {
        const ap_func* apfs = ap_funcs;
        apd.arg = *argv++; argc--; arg_num++;
        apd.argn = arg_num;
        do {
            ap_func af = *apfs++;
            if (!af) {
                status = AP_NONE;  // None of the processors handled it
                break;
            }
            status = af(&apd);
        } while (status == AP_NOP);
    } while (status == AP_DONE && argc > 0); // Not an error and more args
    if (status != AP_DONE) {
        goto ERR_;
    }
    //
    // Done processing arguments.
    // If nothing was specified, or only the break number, all we do it print
    if ((apd.spec_sup & ~BAP_BRKNUM) == 0) {
        goto FINALLY_;
    }
    //
    // There is something to do. Make changes to a copy in case there is a problem -
    dmbrk_spec_s spec_cpy = *brks_spec;
    // Get the address spec for the correct Break
    volatile dmbrk_addr_s* brk_addr = (apd.brkn >= 0 ? &(spec_cpy.brk_addr[apd.brkn]) : NULL);
    bool dirty = true;
    int en_shft = (2 * apd.brkn);
    int op_shft = (apd.brkn == 0 ? 0 : 4);
    uint8_t op = DMBRKOP_DS;
    // Operation?
    if (apd.spec_sup & BAP_OP) {
        if (apd.brkn < 0) {
            PRNERR("Specifying operation ");
            goto ERR_BNR_;
        }
        op = apd.op;
        spec_cpy.b_ops = ((spec_cpy.b_ops & ~(DMBRK_OP_M << op_shft)) | (op << op_shft));
    }
    // Make sure 'op' is set to the correct operation for use below
    op = ((spec_cpy.b_ops >> op_shft) & DMBRK_OP_M);
    // Address?
    if (apd.spec_sup & (BAP_ADDR | BAP_ADDR_BU)) {
        // For Address or Byte Use, a Break# is needed.
        if (apd.brkn < 0) {
            const char* abu = (apd.spec_sup & BAP_ADDR ? "" : "byte usage ");
            PRNERR("Specifying address %s", abu);
            goto ERR_BNR_;
        }
        if (apd.spec_sup & BAP_ADDR) {
            brk_addr->ah = highByte(apd.addr);
            brk_addr->al = lowByte(apd.addr);
        }
        // 
        // If 'Use Byte' was specified - take what they specified
        if (apd.spec_sup & BAP_ADDR_BU) {
            if (apd.ahb) {
                spec_cpy.brk_aen = ((spec_cpy.brk_aen & ~(DMBRK_ADDR_UW_M << en_shft)) | (DMBRK_ADDR_UBH_M << en_shft));
            }
            else if (apd.alb) {
                spec_cpy.brk_aen = ((spec_cpy.brk_aen & ~(DMBRK_ADDR_UW_M << en_shft)) | (DMBRK_ADDR_UBL_M << en_shft));
            }
            else {
                spec_cpy.brk_aen = (spec_cpy.brk_aen | (DMBRK_ADDR_UW_M << en_shft));
            }
        }
        else if ((apd.spec_sup & BAP_ADDR) || (apd.spec_sup & BAP_OP)) {
            // Set the byte use based on the operation - Memory is WORD and Port is BYTE
            //  see if OP is specified in this command - else use current operation
            if (op >= DMBRKOP_PW && apd.addr < 256) {
                // Port op - use low byte
                spec_cpy.brk_aen = ((spec_cpy.brk_aen & ~(DMBRK_ADDR_UW_M << en_shft)) | (DMBRK_ADDR_UBL_M << en_shft));
            }
            else {
                // Memory op or an address larger than a byte was specified - use both bytes
                spec_cpy.brk_aen = (spec_cpy.brk_aen | (DMBRK_ADDR_UW_M << en_shft));
            }
        }
    }
    // Enable/Disable?
    if (apd.dle) {
        if (apd.brkn < 0) {
            // Enable or Disable without a Break Number means it applies to all
            if (apd.dle > 0) {
                // Only enable breaks that already have an operation and address set
                int n_shft = 0;
                uint8_t n_op = 0;
                bool ben = false;
                for (int i = 0; i < 4; i++) {
                    n_op = ((i == 0 ? spec_cpy.b_ops : spec_cpy.b_ops >> 4) & DMBRK_OP_M);
                    if (n_op && (spec_cpy.brk_aen >> n_shft) & DMBRK_ADDR_UW_M) {
                        spec_cpy.brk_en |= (DMBRK_EN_M << n_shft);
                        ben = true;
                    }
                    n_shft += 2;
                }
                if (!ben) {
                    shell_puts(" No valid breakpoints to enable.\n");
                }
            }
            else {
                // Disable all
                spec_cpy.brk_en = 0;
            }
            goto ENDIS_DONE_;
        }
        if (apd.dle > 0) {
            // Enable the selected Break
            //  Make sure the Break has an Operation and Address
            if (!op || !((spec_cpy.brk_aen >> en_shft) & DMBRK_ADDR_UW_M)) {
                PRNERR("Enabling break requires that an operation and address be set.\n");
                status = AP_ERR_MP;
                goto ERR_;
            }
            spec_cpy.brk_en |= (DMBRK_EN_M << en_shft);
        }
        else {
            // Disable the selected Break
            spec_cpy.brk_en &= ~(DMBRK_EN_M << en_shft);
        }
ENDIS_DONE_:
    }
    // Data and Don't Care?
    if (apd.spec_sup & BAP_DATA) {
        spec_cpy.ddc.d = apd.data;
        spec_cpy.ddc.dx = apd.data_x;
        if (apd.spec_sup & BAP_BRKNUM) {
            apd.spec_sup |= BAP_DATA_DE;
        }
    }
    // Use Data?
    if (apd.spec_sup & BAP_DATA_DE) {
        uint8_t em = (apd.brkn == 0 ? DMBRK_BC_B1_DUSE_M : DMBRK_BC_Bn_DUSE_M);
        if (apd.data_dle > 0) {
            spec_cpy.bd_ctrl |= em;
        }
        else if (apd.data_dle < 0) {
            spec_cpy.bd_ctrl &= ~em;
        }
    }
    // Was SoftBreak Enable/Disable specified?
    if (apd.soft_dle) {
        if (apd.soft_dle > 0) {
            spec_cpy.bd_ctrl |= DMBRK_BC_SOFT_M;
        }
        else {
            spec_cpy.bd_ctrl &= ~DMBRK_BC_SOFT_M;
        }
    }
    // Was BREAK/SYNC specified?
    if (apd.bls) {
        if (apd.bls > 0) {
            spec_cpy.bd_ctrl |= DMBRK_BC_SYNC_M;
        }
        else {
            spec_cpy.bd_ctrl &= ~DMBRK_BC_SYNC_M;
        }
    }
    // If 'Enable/Disable' wasn't specified and a break number, operation and address were specified
    //  - enable that break
    if (((apd.spec_sup & BAP_ENDIS) == 0) && (apd.spec_sup & (BAP_BRKNUM | BAP_OP | BAP_ADDR)) == (BAP_BRKNUM | BAP_OP | BAP_ADDR)) {
        spec_cpy.brk_en |= (DMBRK_EN_M << en_shft);
    }
    // If we get here copy the values back to the real spec (errors would have exited out)
    *brks_spec = spec_cpy;
    brk_spec_vb->dirty = dirty; // We say it"s changed even if the values set are the same
    dc_brkcfg_seal(brk_vblk);
    // For testing, verify the VBlock
    if (!dc_brkcfg_verify(brk_vblk)) {
        PRNERR("The Break Spec VBlock did not verify!\n");
    }
    // fall into printing
FINALLY_:
    _prn_break_spec(brks_spec);
    return (retval);
ERR_:
    if (status == AP_ERR_MP) {
        // Error - Message printed
        return -1;
    }
    if (status == AP_NONE) {
        PRNERR("Unknown or invalid argument: %s\n", apd.arg);
    }
    else {
        const char* dup = (arg_cnt < 2 ? "" : "or duplicate ");
        PRNERR("Invalid %sargument: %s\n", dup, apd.arg);
    }
    return (-1);
ERR_BNR_:
    PRNERR(" requires a break number.\n");
    return (-2);
}

static int _exec_brkman(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    if (argc > 1) {
        // We don't take any arguments.
        cmd_help_display(&cmds_brkman_entry, HELP_INVALID_USAGE);
        return (-1);
    }

    return (retval);
}



// ====================================================================
// Public Methods
// ====================================================================

void brkcmd_set_valprov(val_prvdr_fn fn) {
    _val_provider = (fn ? fn : num_valprovider);
}

void brkcmd_set_uppercase(bool uc) {
    _uc = uc;
}



// ====================================================================
// Command Entries
// ====================================================================

// -------------------------
// == DOT '.' Commands
// -------------------------


// -------------------------
// Normal Commands
// -------------------------
const cmd_handler_entry_t cmds_b1_entry = {
    _exec_brk,
    2,
    "b1",
    "Shortcut for `break 1 ...`",
    0
};
const cmd_handler_entry_t cmds_b2_entry = {
    _exec_brk,
    2,
    "b2",
    "Shortcut for `break 2 ...`",
    0
};
const cmd_handler_entry_t cmds_b3_entry = {
    _exec_brk,
    2,
    "b3",
    "Shortcut for `break 3 ...`",
    0
};
const cmd_handler_entry_t cmds_b4_entry = {
    _exec_brk,
    2,
    "b4",
    "Shortcut for `break 4 ...`",
    0
};
const cmd_handler_entry_t cmds_break_entry = {
    _exec_brk,
    5,
    "break",
    "[MODE] [<NUM> [E|D] [OP] [ADDR] [DATA] [SB]] [SOFT]  (see 'help break')",
    " 'NUM':1,2,3,4 'OP':IF,MR,MW,AM,PR,PW,AP 'D=':value|binX\n 'MODE':S,B 'SOFT':SBE,SBD\n Use `brkman` for a full explanation of arguments."
};
const cmd_handler_entry_t cmds_brk_entry = {
    _exec_brk,
    1,
    "brk",
    "\001break",
    0
};
const cmd_handler_entry_t cmds_brkman_entry = {
    _exec_brkman,
    4,
    "brkman",
    "Breakpoint command and arguments explanation (manual)",
    0
};


// ====================================================================
// Initialization/Start-Up Methods
// ====================================================================

int brkcmd_modinit() {
    if (_modinit_called) {
        board_panic("!!! brkcmd_modinit: Called more than once !!!");
    }
    _modinit_called = true;

    cmd_register(&cmds_b1_entry);
    cmd_register(&cmds_b2_entry);
    cmd_register(&cmds_b3_entry);
    cmd_register(&cmds_b4_entry);
    cmd_register(&cmds_break_entry);
    cmd_register(&cmds_brk_entry);
    cmd_register(&cmds_brkman_entry);

    // Set the default value provider
    brkcmd_set_valprov(NULL);

    return 0;
}
