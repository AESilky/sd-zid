#ifndef DMCMDSTAT_H_
#define DMCMDSTAT_H_

#include <stdint.h>

#define DM_CMDSTAT_IND 0x80  // Bit-7 on for DM CTRL Reg read/write

/**
 * The following are status the Debug Monitor (DM) writes to the CTRL register
 * Note: The names match those used in the DM assembler code
 * Also Note: DM status values always have Bit-7 set
 */
typedef enum DM_STATUS_VAL_ {
    DMIDLE      = 0x80,     // The Debug Monitor is idle
    DMOKCMDRD   = 0x88,     // OK, reading command
    DMOPDONE    = 0x90,     // DOC requested operation complete
    DMSSDONE    = 0xA0,     // Single-Step done
    DMBRKHIT    = 0xA8,     // Breakpoint hit
    DMTGTGO     = 0xB0,     // DM transitioning to Target Mode (GO or SS)
                            //  (don't interrupt for a bit)
    DMTESTRUN   = 0xE0,     // DM Auto-Test started
    DMTESTDONE  = 0xE8,     // DM Auto-Test complete
    DMTESTERR   = 0xF0,     // DM Auto-Test Failed
                            //
    DMCMDUK     = 0xF8,     // Requested command unknown
    DMRSTEXEC   = 0xFE,     // DM executed a RST instruction (ERROR)
} dm_stat_val_t;
#define DMSTATSBC_M 0x01    //  Bit added to status if target is SBC
#define DMTGTINTR_M 0x02    //  Bit added to status if Target Mode was interrupted
#define DMSTATCFG_M 0x04    //  Bit added if Break and other Config is needed 


/**
 * The following are the Debug Monitor (DM) commands. The DM reads these from
 * the CTRL register after it has sent a status.
 * Note1: The names match those used in the DM assembler code. Refer to the
 *  DM assembler code for the full descriptions (not repeated here).
 * 
 * Note2: DM command values always have Bit-7 set (80-FF)
 *  Bit-7 clear and Bit-6 set is used for SBC function status (40-7F).
 */
typedef enum DM_CMDS_ {
    DMNOP           = 0x80,
    DMVER           = 0x81, //
    DMTGTMP         = 0x82, // Use the Target's memory/ports for Get/Put operations (default)
    DMDBGRMP        = 0x83, // Use the Debugger's memory/ports for Get/Put operations
    //
    DMATEST         = 0x84, // Auto Test
    DMATERR         = 0x85, // Auto Test Error Info
    //
    DMPBRKPNTS      = 0x86, // Breakpoints Configure
    //
    DMGREGALL       = 0x88,	// 
    DMPREGALL       = 0x89,	//
    //
    DMGIEDV         = 0x8A,	// 
    DMPIEDV         = 0x8B,	// 
    DMGREG          = 0x90,	//  90..9F
    DMPREG          = 0xA0,	//  A0..AF
    DMGRP           = 0xB0,	//  B0..B3
    DMPRP           = 0xB4,	//  B4..B7
    //
    DMGM            = 0xB8,	// Get mem byte(s)
    DMPM            = 0xB9,	// Put mem byte(s)
    DMGP            = 0xBA,	// Get port byte(s)
    DMPP            = 0xBB,	// Put port byte(s)
    //
    DMGO            = 0xBC, // Target GO
    DMGOWREG        = 0xBD, // Go w/Registers
    DMSTEP          = 0xBE, // STEP
    DMSTEPWREG      = 0xBF, // Step w/Registers
    //
    CMD_NONE        = 0x00  // NOT A COMMAND!!! - Cannot be sent. Flag for NO OP IN PROGRESS.
} dm_cmd_t;
#define NOCMD ((dm_cmd_t)0)

/** Register mask values for the low 4 - bits for DMGREG and DMPREG */
typedef enum DM_REG_MASK_ {
    DMRFP_M     = 0x0,	// 
    DMRAP_M     = 0x1,	// 
    DMRCP_M     = 0x2,	// 
    DMRBP_M     = 0x3,	// 
    DMREP_M     = 0x4,	// 
    DMRDP_M     = 0x5,	// 
    DMRLP_M     = 0x6,	// 
    DMRHP_M     = 0x7,	// 
    DMRF_M      = 0x8,	// 
    DMRA_M      = 0x9,	// 
    DMRC_M      = 0xA,	// 
    DMRB_M      = 0xB,	// 
    DMRE_M      = 0xC,	// 
    DMRD_M      = 0xD,	// 
    DMRL_M      = 0xE,	// 
    DMRH_M      = 0xF,	// 
} dm_reg_mask_t;

typedef enum DM_BRK_OP_ {
    DMBRKOP_DS  = 0x0,  // Disabled
    DMBRKOP_IF  = 0x1,	// Instruction Fetch
    DMBRKOP_MW  = 0x2,	// Memory Write
    DMBRKOP_MR  = 0x3,	// Memory Read
    DMBRKOP_AM  = 0x4,	// Any Memory Operation (except Refresh)
    DMBRKOP_PW  = 0x5,	// Port (I/O) Write
    DMBRKOP_PR  = 0x6,	// Port (I/O) Read
    DMBRKOP_AP  = 0x7	// Any Port (I/O) Operation
} dmbrk_op_t;

/**
 * @brief Structure containing Data configuration for a breakpoint
 * @ingroup dmcomm
 * 
 * Used for Data, and Data-Don't-Care.
 * 
 * Specified using specific size data types (rather than) the actual data types.
 */
typedef struct DMBRK_D_ {
    uint8_t     d;          // Data
    uint8_t     dx;         // Data Don't Care
    uint8_t     brk;        // Use for Break-x Bitfield [xxxxxxN1]
} dmbrk_d_s;                //  (3 bytes)

/**
 * @brief Breakpoint Address specification.
 * @ingroup dmcomm
 * 
 * Used to specify breakpoint enable and address.
 * 
 * Specified using specific size data types (rather than) the actual data types.
 */
typedef struct DMBRK_EA_ {
    uint8_t     en;         // Enable (bool)
    uint8_t     al;         // Address LOW
    uint8_t     ah;         // Address HIGH
    uint8_t     aen;        // Address HIGH/LOW Enable [xxxxxxhl]
} dmbrk_ea_s;               //  (4 bytes)

#define DMBRK_ADDR_NA  (0b00000000)
#define DMBRK_ADDR_UBH (0b00000010)
#define DMBRK_ADDR_UBL (0b00000001)
#define DMBRK_ADDR_UW  (0b00000011)

/**
 * @brief Overall Breakpoint Specification (sent to DM)
 * @ingroup dmcomm
 * 
 * Contains:
 *      - Data and Don't-Care spec (shared)
 *      - Break-1 Operation
 *      - Break-2..4 Operation
 *      - Array of Enable and Address spec
 *          0. Break-1
 *          1. Break-2
 *          2. Break-3
 *          3. Break-4
 */
typedef struct DMBRK_SPEC_ {
    uint8_t     sync_only;  // SYNC Only (no break - bool)
    uint8_t     soft_en;    // SOFT BP (RST38) Enable
    dmbrk_d_s   ddc;        // Data and Don't-Care
    dmbrk_op_t  b1_op;      // Break-1 Operation. NOTE: May contain OP when break is disabled
    dmbrk_op_t  bn_op;      // Break-2..4 Operation. NOTE: May contain OP when break is disabled
    dmbrk_ea_s  brk_aen[4]; // Break-1..4 Enable and Address
} dmbrk_spec_s;             //  (1 + 3 + 1 + 1 + (4 * 4)) = 22 Bytes

typedef struct __attribute__((packed)) BRKS_VBLK_S_ {
    uint8_t         magic;
    uint8_t         buflen;
    uint16_t        fletcher16;
    dmbrk_spec_s    brks_spec;
}  brkcfg_vblk_t;

#endif // DMCMDSTAT_H_
