/**
 * DC and Break - Shared definitions.
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 */
#ifndef DCB_SHARED_H_
#define DCB_SHARED_H_
#ifdef __cplusplus
extern "C" {
#endif

#include "dc.h"

#include "board.h"
#include "num.h"
#include "shell.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// ====================================================================
// Local Constants
// ====================================================================

#define SHPF shell_printf
#define SHPC shell_putc
#define SHPS shell_puts
#define PRNERR shell_printferr

extern const char at;
extern const char dot;
extern const char dsh;
extern const char nl;
extern const char nul;
extern const char sp;
extern const char ul;

extern const char mtstr[];
extern const char sc[];
//
extern const char* const dash_s;
extern const char* const dot_s;
//
#define PRNBUFEND 80
#define PRNBUFLEN 81
extern char cmd_prnbuf[];


// ====================================================================
// Local/Private Methods
// ====================================================================

// === Inline Methods

static inline void __clrbuf() {
    memset(cmd_prnbuf, sp, PRNBUFLEN); cmd_prnbuf[PRNBUFEND] = nul;
}

static inline uint16_t __getval(zval_t* pval) {
    uint16_t v;
    if (pval->sz == RS_BYTE) {
        v = pval->v.bv;
    }
    else {
        v = pval->v.wv;
    }
    return v;
}

static inline void __setval(zval_t* pval, uint32_t v) {
    if (pval->sz == RS_BYTE) {
        pval->v.bv = (zregBv_t)lowByte(v);
    }
    else {
        pval->v.wv = (zregWv_t)(v & 0xFFFF);
    }
}



#ifdef __cplusplus
}
#endif
#endif // DCB_SHARED_H_
