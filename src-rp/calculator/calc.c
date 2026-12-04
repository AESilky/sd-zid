/**
 * Number operations support.
 *
 * Copyright 2026 AESilky
 * SPDX-License-Identifier: MIT License
 *
*/
#include "calc.h"

#include "board.h"
#include "cmd/cmds.h"

#include <stdio.h>

// ====================================================================
// Local Constants
// ====================================================================



// ====================================================================
// Data Section
// ====================================================================

static volatile bool _modinit_called;


// ====================================================================
// Local/Private Method Declarations
// ====================================================================



// ====================================================================
// Run-After/Delay/Sleep Methods
// ====================================================================



// ====================================================================
// Message Handler Methods
// ====================================================================



// ====================================================================
// IRQ Methods
// ====================================================================



// ====================================================================
// Local/Private Methods
// ====================================================================



// ====================================================================
// Public Methods
// ====================================================================

const uint32_t calc_result() {
    return *_calc_result;
}

uint32_t calc_valprov(const char* str, repsize_t sz, valstatus_t* status) {
    // Simple passthrough to the value provider in the calc commands
    return calccmd_valprov(str, sz, status);
}

void calc_x_set(uint32_t x) {
    // Call into the CMD implementation.
    calc_setX(x);
}


// ====================================================================
// Initialization/Start-Up Methods
// ====================================================================

int calc_modinit() {
    if (_modinit_called) {
        board_panic("!!! calc_modinit: Called more than once !!!");
    }
    _modinit_called = true;

    int retval = 0;

    return retval;
}