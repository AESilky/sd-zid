/**
 * Break commands.
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 */
#ifndef BRK_CMD_H_
#define BRK_CMD_H_

#include "dcb_shared.h"

extern void brkcmd_set_valprov(val_prvdr_fn fn);

extern void brkcmd_set_uppercase(bool uc);


extern int brkcmd_modinit();

#endif // BRK_CMD_H_
