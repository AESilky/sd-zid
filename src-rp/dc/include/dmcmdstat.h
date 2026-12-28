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
#define DMSTATSBC_M     0x01    //  Bit added to status if target is SBC
#define DMTGTRESUME_M   0x02    //  Bit added to status if Target Mode will be resumed
#define DMSTATCFG_M     0x04    //  Bit added if Break and other Config is needed 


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
    DMSTOP          = 0x87, // Stop execution (NOP if Target isn't running)
    //
    DMGREGALL       = 0x88,	// Get all registers
    DMPREGALL       = 0x89,	// Put all registers
    //
    DMGIEDV         = 0x8A,	// Get IE state
    DMPIEDV         = 0x8B,	// Put IE state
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
#define DMBRK_UA1_M     (0b00001000)
#define DMBRK_UA2n_M    (0b10000000)

/**
 * @brief Structure containing Data configuration for a breakpoint
 * @ingroup dmcomm
 * 
 * Used for Data, and Data-Don't-Care.
 */
typedef struct DMBRK_D_ {
    uint8_t     d;          // Data
    uint8_t     dx;         // Data Don't Care
} dmbrk_d_s;                //  (2 bytes)

/**
 * @brief Breakpoint Address specification.
 * @ingroup dmcomm
 * 
 * Used to specify breakpoint enable and address.
 * 
 * Specified using specific size data types (rather than) the actual data types.
 */
typedef struct DMBRK_ADDR_ {
    uint8_t     al;         // Address LOW
    uint8_t     ah;         // Address HIGH
} dmbrk_addr_s;               //  (2 bytes)

/**
 * @brief Overall Breakpoint Specification (sent to DM)
 * @ingroup dmcomm
 * 
 * Contains:
 *      - Bytes to be written directly to the Breakpoint Ports
 */
typedef struct DMBRK_SPEC_ {
    uint8_t         bd_ctrl;    // 7..5, 4:SOFT, 3:SYNC-M, 2:Bn-UseDATA, 1:B1-UseDATA
    uint8_t         b_ops;      // Break-1&2n Operation. NOTE: May contain OP when break is disabled
    dmbrk_addr_s    brk_addr[4];// Break-1..4 Address
    uint8_t         brk_aen;    // Break Address Enables: H4L4.H3L3.H2L2.H1L1 - L4..2 Disable address
    uint8_t         brk_en;     // Flags for each break enabled (2-bits) to be AND'ed with AEN at runtime
    dmbrk_d_s       ddc;        // Data and Don't-Care
} dmbrk_spec_s;             //  1+1+(4*2)+1+2=13 Bytes
// Defines for the combined break bytes
#define DMBRK_BC_SOFT_M     (0b00010000)    // Soft Break Enable - In BRD_CTRL
#define DMBRK_BC_SYNC_M     (0b00001000)    // SYNC-ONLY Mode - In BRD_CTRL
#define DMBRK_BC_Bn_DUSE_M  (0b00000100)    // B2n Use DATA - In BRD_CTRL
#define DMBRK_BC_B1_DUSE_M  (0b00000010)    // B1 Use DATA - In BRD_CTRL
#define DMBRK_ADDR_DIS_M    (0b00000000)    // Disable for B4..2 
#define DMBRK_ADDR_UBH_M    (0b00000010)    // HIGH-ONLY for B1 (disables B4..2)
#define DMBRK_ADDR_UBL_M    (0b00000001)    // LOW-ONLY
#define DMBRK_ADDR_UW_M     (0b00000011)    // HIGH and LOW
#define DMBRK_OP_M          (0b00000111)    // Operation mask
#define DMBRK_EN_M          (0x03)          // Flag for Break Enable that are AND'ed to the ADDR Enables

typedef struct __attribute__((packed)) BRKS_VBLK_S_ {
    uint8_t         magic;
    uint8_t         buflen;
    uint16_t        fletcher16;
    dmbrk_spec_s    brks_spec;
}  brkcfg_vblk_t;


/** @brief MMU Port Base (upper address specifies the Block) */
#define MMU_PORT_BASE 0x10

#endif // DMCMDSTAT_H_
