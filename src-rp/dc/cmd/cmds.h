/**
 * Debugging flags and utilities.
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 */
#ifndef DC_CMD_H_
#define DC_CMD_H_
#ifdef __cplusplus
extern "C" {
#endif

#include "num_t.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum ADDR_IND_ {
    ADDR_INVALID = 0,    /* Invalid token for address value                      */
    ADDR_ABS,               /* Absolute number value                                */
    ADDR_REG,               /* Address from 8-bit register                          */
    ADDR_REGPAIR,           /* Registers Pair value                                 */
    ADDR_IND_BYTE,          /* Indirect byte (via either number or reg-pair: '[')   */
    ADDR_IND_WORD,          /* Indirect word (via either number or reg-pair: '{')   */
    ADDR_IND,               /* Indirect number or reg-pair: '(')                    */
    ADDR_UPPERB             /* Port address used B for upper byte                   */
} addr_ind_t;


extern uint16_t cmd_get_addr16(const char* tkn, bool use_b_ub, addr_ind_t* addr_ind);

extern uint16_t cmd_get_port_addr(const char* tkn, bool use_b_ub, addr_ind_t* addr_ind);

extern void cmd_inv_arg(const char* arg, const char* rsn);

extern void cmd_inv_arg_at(int i, const char* rsn);

extern void cmd_inv_arg_rsn(const char* rsn);

extern void cmd_inv_dest();

/**
 * @brief Display the CPU (Z80) registers
 * @ingroup dc
 * 
 * @param prompt_en True to enable the prompt and re-prompt. False to leave it as is.
 */
extern void dcc_cpudisp(bool prompt_en);

/**
 * @brief Set the Value Provider to be used for processing command parameters
 * @ingroup dc
 * 
 * The num module has a provider that can process numeric tokens in the four
 * number bases.
 * 
 * Other modules may set a provider that processes additional tokens.
 * 
 * NOTE: Only one provider will be called, so it must be able to handle all
 * expected tokens.
 * 
 */
extern void dcc_set_valprov(val_prvdr_fn fn);

/**
 * @brief Set whether hex values should be printed in uppercase.
 * @ingroup dc
 * 
 * 
 * @param uc True for Uppercase
 */
extern void dcc_set_uppercase(bool uc);

extern void dccmds_modinit();

#ifdef __cplusplus
}
#endif
#endif // DC_CMD_H_
