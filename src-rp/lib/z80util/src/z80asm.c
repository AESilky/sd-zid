/**
 * @brief Z80 Single-Line Assembler
 * @file z80asm.c
 *
 * Copyright 2026 AESilky
 * Portions generated with assistance from Gemini (Google AI).
 * SPDX-License-Identifier: MIT License
 */
#include "z80asm.h"
#include "z80stmts.h"
#include "slre.h"

#include <ctype.h>
#include <string.h>

/* ============================================================================
 * String & Slice Helpers
 * ============================================================================ */

static void trim_slice(const char** ptr, size_t* len) {
    if (!*ptr || *len == 0) {
        *ptr = NULL;
        *len = 0;
        return;
    }
    while (*len > 0 && isspace((unsigned char)(*ptr)[0])) {
        (*ptr)++;
        (*len)--;
    }
    while (*len > 0 && isspace((unsigned char)(*ptr)[*len - 1])) {
        (*len)--;
    }
    if (*len == 0) {
        *ptr = NULL;
    }
}

static bool slice_ieq(const char* ptr, size_t len, const char* lit) {
    if (!ptr || !lit || strlen(lit) != len) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        if (toupper((unsigned char)ptr[i]) != toupper((unsigned char)lit[i])) {
            return false;
        }
    }
    return true;
}

static bool is_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_' || c == '.';
}

static bool is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '.';
}

static bool is_valid_ident(const char* s, size_t len) {
    if (!s || len == 0 || !is_ident_start(s[0])) {
        return false;
    }
    for (size_t i = 1; i < len; i++) {
        if (!is_ident_char(s[i])) {
            return false;
        }
    }
    return true;
}

static bool is_label_start(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '.' || c == '$' || c == '%';
}

static bool is_label_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '.';
}

static bool is_numeric_label(const char* lbl, size_t len) {
    if (!lbl || len == 0) {
        return false;
    }
    return isdigit((unsigned char)lbl[0]) || lbl[0] == '$' || lbl[0] == '%';
}

/* Split operand string on the first top-level comma (ignoring () and quotes) */
static void split_operands(const char* ops, size_t ops_len, z80asm_stmt_t* stmt) {
    stmt->op1 = NULL;
    stmt->op1_len = 0;
    stmt->op2 = NULL;
    stmt->op2_len = 0;

    if (!ops || ops_len == 0) {
        return;
    }

    int paren_depth = 0;
    char in_quote = 0;
    size_t comma_idx = ops_len;

    for (size_t i = 0; i < ops_len; i++) {
        char c = ops[i];
        if (in_quote) {
            if (c == in_quote) {
                in_quote = 0;
            }
        }
        else if (c == '"' || c == '\'') {
            in_quote = c;
        }
        else if (c == '(') {
            paren_depth++;
        }
        else if (c == ')' && paren_depth > 0) {
            paren_depth--;
        }
        else if (c == ',' && paren_depth == 0) {
            comma_idx = i;
            break;
        }
    }

    stmt->op1 = ops;
    stmt->op1_len = comma_idx;
    trim_slice(&stmt->op1, &stmt->op1_len);

    if (comma_idx < ops_len) {
        stmt->op2 = ops + comma_idx + 1;
        stmt->op2_len = ops_len - (comma_idx + 1);
        trim_slice(&stmt->op2, &stmt->op2_len);
    }
}

/* ============================================================================
 * Host Value & Symbol Resolution
 * ============================================================================ */

static z80asm_status_t eval_value(
    const char* tkn,
    size_t              len,
    repsize_t           sz,
    const z80asm_ctx_t* ctx,
    uint32_t* out_val
) {
    if (!tkn || len == 0 || !out_val) {
        return Z80ASM_ERR_BAD_OPERAND;
    }
    if (len >= Z80ASM_MAX_TOKEN_LEN) {
        return Z80ASM_ERR_BAD_OPERAND;
    }

    /* 1. Check host symbol table first */
    if (ctx && ctx->lookup_sym) {
        uint16_t sym_val = 0;
        if (ctx->lookup_sym(tkn, len, &sym_val, ctx->user_ctx)) {
            if (sz == RS_BYTE && sym_val > 0xFF) {
                return Z80ASM_ERR_OUT_OF_RANGE;
            }
            *out_val = sym_val;
            return Z80ASM_OK;
        }
    }

    /* 2. Delegate numeric evaluation to host val_prvdr_fn */
    if (!ctx || !ctx->val_prvdr) {
        return Z80ASM_ERR_BAD_OPERAND;
    }

    char buf[Z80ASM_MAX_TOKEN_LEN];
    memcpy(buf, tkn, len);
    buf[len] = '\0';

    valstatus_t vstat = VP_INV_TOKEN;
    unsigned long val = ctx->val_prvdr(buf, sz, &vstat);

    switch (vstat) {
    case VP_OK:
        *out_val = (uint32_t)val;
        return Z80ASM_OK;
    case VP_INV_SIZE:
        return Z80ASM_ERR_OUT_OF_RANGE;
    case VP_TOKEN_UNKNOWN:
        return Z80ASM_ERR_UNRESOLVED;
    case VP_INV_DIGIT:
    case VP_INV_TOKEN:
    default:
        return Z80ASM_ERR_BAD_OPERAND;
    }
}

/* ============================================================================
 * Line Parser
 * ============================================================================ */

z80asm_status_t z80asm_parse_line(const char* line, z80asm_stmt_t* stmt) {
    if (!line || !stmt) {
        return Z80ASM_ERR_SYNTAX;
    }

    memset(stmt, 0, sizeof(*stmt));

    size_t line_len = strlen(line);
    while (line_len > 0 && (line[line_len - 1] == '\r' || line[line_len - 1] == '\n')) {
        line_len--;
    }

    /* 1. Split off ';' comment (respecting quotes) */
    size_t code_len = line_len;
    char in_quote = 0;
    for (size_t i = 0; i < line_len; i++) {
        char c = line[i];
        if (in_quote) {
            if (c == in_quote) {
                in_quote = 0;
            }
        }
        else if (c == '"' || c == '\'') {
            in_quote = c;
        }
        else if (c == ';') {
            stmt->comment = line + i;
            stmt->comment_len = line_len - i;
            code_len = i;
            break;
        }
    }

    const char* p = line;
    size_t rem = code_len;
    trim_slice(&p, &rem);

    if (rem == 0) {
        return Z80ASM_EMPTY;
    }

    /* 2. Check for leading label ("ident:" or "addr:") */
    if (is_label_start(p[0])) {
        size_t id_len = 1;
        while (id_len < rem && is_label_char(p[id_len])) {
            id_len++;
        }
        if (id_len < rem && p[id_len] == ':') {
            stmt->label = p;
            stmt->label_len = id_len;
            p += id_len + 1;
            rem -= id_len + 1;
            trim_slice(&p, &rem);

            if (rem == 0) {
                return Z80ASM_LABEL_ONLY;
            }
        }
    }

    /* 3. Extract mnemonic */
    if (rem == 0 || !isalpha((unsigned char)p[0])) {
        return Z80ASM_ERR_SYNTAX;
    }

    size_t mnem_len = 0;
    while (mnem_len < rem && isalpha((unsigned char)p[mnem_len])) {
        mnem_len++;
    }

    if (mnem_len < rem && !isspace((unsigned char)p[mnem_len])) {
        return Z80ASM_ERR_SYNTAX;
    }

    stmt->mnemonic = p;
    stmt->mnemonic_len = mnem_len;

    /* 4. Remaining slice is operands */
    p += mnem_len;
    rem -= mnem_len;
    trim_slice(&p, &rem);
    if (rem > 0) {
        split_operands(p, rem, stmt);
    }

    return Z80ASM_OK;
}

/* ============================================================================
 * Operand Classification (Reusing z80stmts.h tokens)
 * ============================================================================ */

typedef enum {
    OP_NONE = 0,
    OP_REG8,        /* B, C, D, E, H, L, A (code 0..5, 7) */
    OP_REG16,       /* BC=0, DE=1, HL=2, SP=3 */
    OP_AF,          /* AF */
    OP_AF_ALT,      /* AF' */
    OP_IX,          /* IX */
    OP_IY,          /* IY */
    OP_IXH,         /* IXH (code=4) */
    OP_IXL,         /* IXL (code=5) */
    OP_IYH,         /* IYH (code=4) */
    OP_IYL,         /* IYL (code=5) */
    OP_I,           /* I */
    OP_R,           /* R */
    OP_CC,          /* NZ=0, Z=1, NC=2, C=3, PO=4, PE=5, P=6, M=7 */
    OP_IND_HL,      /* (HL) (code=6) */
    OP_IND_BC,      /* (BC) */
    OP_IND_DE,      /* (DE) */
    OP_IND_SP,      /* (SP) */
    OP_IND_C,       /* (C) */
    OP_IND_IX_D,    /* (IX) or (IX+d) / (IX-d) */
    OP_IND_IY_D,    /* (IY) or (IY+d) / (IY-d) */
    OP_IND_EXPR,    /* (nn) or (n) */
    OP_EXPR         /* Immediate value, target address, or symbol */
} op_kind_t;

typedef struct {
    op_kind_t   kind;
    uint8_t     code;       /* Reg8 (0..7) or Reg16 (0..3) code */
    uint8_t     cc_code;    /* Condition code (0..7) */
    const char* raw;        /* Raw expression/token slice */
    size_t      raw_len;
    const char* disp;       /* Displacement slice for (IX+d)/(IY+d) */
    size_t      disp_len;
    bool        disp_neg;   /* True if displacement has '-' sign */
} operand_t;

static void classify_operand(const char* s, size_t len, operand_t* op) {
    memset(op, 0, sizeof(*op));
    if (!s || len == 0) {
        op->kind = OP_NONE;
        return;
    }

    op->raw = s;
    op->raw_len = len;

    /* 1. Single-letter 8-bit registers & flags */
    if (len == 1) {
        switch (toupper((unsigned char)s[0])) {
        case 'B': op->kind = OP_REG8; op->code = 0; return;
        case 'C': op->kind = OP_REG8; op->code = 1; op->cc_code = 3; return; /* C is also carry flag */
        case 'D': op->kind = OP_REG8; op->code = 2; return;
        case 'E': op->kind = OP_REG8; op->code = 3; return;
        case 'H': op->kind = OP_REG8; op->code = 4; return;
        case 'L': op->kind = OP_REG8; op->code = 5; return;
        case 'A': op->kind = OP_REG8; op->code = 7; return;
        case 'I': op->kind = OP_I; return;
        case 'R': op->kind = OP_R; return;
        case 'Z': op->kind = OP_CC; op->cc_code = 1; return;
        case 'P': op->kind = OP_CC; op->cc_code = 6; return;
        case 'M': op->kind = OP_CC; op->cc_code = 7; return;
        default: break;
        }
    }

    /* 2. Two-letter condition codes & register pairs using z80stmts.h */
    if (slice_ieq(s, len, zdp_NZ)) { op->kind = OP_CC; op->cc_code = 0; return; }
    if (slice_ieq(s, len, zdp_NC)) { op->kind = OP_CC; op->cc_code = 2; return; }
    if (slice_ieq(s, len, zdp_PO)) { op->kind = OP_CC; op->cc_code = 4; return; }
    if (slice_ieq(s, len, zdp_PE)) { op->kind = OP_CC; op->cc_code = 5; return; }

    if (slice_ieq(s, len, zdp_BC)) { op->kind = OP_REG16; op->code = 0; return; }
    if (slice_ieq(s, len, zdp_DE)) { op->kind = OP_REG16; op->code = 1; return; }
    if (slice_ieq(s, len, zdp_HL)) { op->kind = OP_REG16; op->code = 2; return; }
    if (slice_ieq(s, len, zdp_SP)) { op->kind = OP_REG16; op->code = 3; return; }
    if (slice_ieq(s, len, zdp_AF)) { op->kind = OP_AF; return; }
    if (slice_ieq(s, len, "af'")) { op->kind = OP_AF_ALT; return; }
    if (slice_ieq(s, len, zdp_IX)) { op->kind = OP_IX; return; }
    if (slice_ieq(s, len, zdp_IY)) { op->kind = OP_IY; return; }

    /* Undocumented half-index registers (IXH, IXL, IYH, IYL) */
    if (slice_ieq(s, len, "ixh")) { op->kind = OP_IXH; op->code = 4; return; }
    if (slice_ieq(s, len, "ixl")) { op->kind = OP_IXL; op->code = 5; return; }
    if (slice_ieq(s, len, "iyh")) { op->kind = OP_IYH; op->code = 4; return; }
    if (slice_ieq(s, len, "iyl")) { op->kind = OP_IYL; op->code = 5; return; }

    /* 3. Indirect operands enclosed in (...) */
    if (len >= 2 && s[0] == '(' && s[len - 1] == ')') {
        const char* inner = s + 1;
        size_t inner_len = len - 2;
        trim_slice(&inner, &inner_len);

        if (slice_ieq(inner, inner_len, zdp_HL)) { op->kind = OP_IND_HL; op->code = 6; return; }
        if (slice_ieq(inner, inner_len, zdp_BC)) { op->kind = OP_IND_BC; return; }
        if (slice_ieq(inner, inner_len, zdp_DE)) { op->kind = OP_IND_DE; return; }
        if (slice_ieq(inner, inner_len, zdp_SP)) { op->kind = OP_IND_SP; return; }
        if (slice_ieq(inner, inner_len, "c")) { op->kind = OP_IND_C;  return; }
        if (slice_ieq(inner, inner_len, zdp_IX)) {
            op->kind = OP_IND_IX_D;
            op->disp = NULL;
            op->disp_len = 0;
            return;
        }
        if (slice_ieq(inner, inner_len, zdp_IY)) {
            op->kind = OP_IND_IY_D;
            op->disp = NULL;
            op->disp_len = 0;
            return;
        }

        /* Indexed with displacement: (IX+d) or (IX-d) / (IY+d) or (IY-d) */
        if (inner_len > 2 && (slice_ieq(inner, 2, zdp_IX) || slice_ieq(inner, 2, zdp_IY))) {
            bool is_ix = slice_ieq(inner, 2, zdp_IX);
            const char* rest = inner + 2;
            size_t rest_len = inner_len - 2;
            trim_slice(&rest, &rest_len);
            if (rest_len >= 2 && (rest[0] == '+' || rest[0] == '-')) {
                op->kind = is_ix ? OP_IND_IX_D : OP_IND_IY_D;
                op->disp_neg = (rest[0] == '-');
                op->disp = rest + 1;
                op->disp_len = rest_len - 1;
                trim_slice(&op->disp, &op->disp_len);
                return;
            }
        }

        /* General memory/port indirect: (nn) or (n) */
        op->kind = OP_IND_EXPR;
        op->raw = inner;
        op->raw_len = inner_len;
        return;
    }

    /* 4. Immediate value or symbol expression */
    op->kind = OP_EXPR;
}

/* Helper: evaluate signed 8-bit displacement (-128..+127) for (IX+d) / (IY+d) */
static z80asm_status_t eval_disp(const operand_t* op, const z80asm_ctx_t* ctx, int8_t* out_d) {
    if (!op->disp || op->disp_len == 0) {
        *out_d = 0;
        return Z80ASM_OK;
    }
    uint32_t mag = 0;
    z80asm_status_t st = eval_value(op->disp, op->disp_len, RS_BYTE, ctx, &mag);
    if (st != Z80ASM_OK) {
        return st;
    }
    int32_t signed_d = op->disp_neg ? -(int32_t)mag : (int32_t)mag;
    if (signed_d < -128 || signed_d > 127) {
        return Z80ASM_ERR_OUT_OF_RANGE;
    }
    *out_d = (int8_t)signed_d;
    return Z80ASM_OK;
}

/* Helper: check if operand is standard 8-bit reg or (HL) (code 0..7) */
static bool is_reg8_or_hl(const operand_t* op) {
    return op->kind == OP_REG8 || op->kind == OP_IND_HL;
}

/* --- Zero-Operand Instruction Table (Using z80stmts.h) --- */

typedef struct {
    const char* mnem;
    uint8_t     len;
    uint8_t     b0;
    uint8_t     b1;
} zero_op_entry_t;

static const zero_op_entry_t zero_op_table[] = {
    { zdp_NOP,  1, 0x00, 0x00 },
    { zdp_RLCA, 1, 0x07, 0x00 },
    { zdp_RRCA, 1, 0x0F, 0x00 },
    { zdp_RLA,  1, 0x17, 0x00 },
    { zdp_RRA,  1, 0x1F, 0x00 },
    { zdp_DAA,  1, 0x27, 0x00 },
    { zdp_CPL,  1, 0x2F, 0x00 },
    { zdp_SCF,  1, 0x37, 0x00 },
    { zdp_CCF,  1, 0x3F, 0x00 },
    { zdp_HALT, 1, 0x76, 0x00 },
    { zdp_RET,  1, 0xC9, 0x00 },
    { zdp_EXX,  1, 0xD9, 0x00 },
    { zdp_DI,   1, 0xF3, 0x00 },
    { zdp_EI,   1, 0xFB, 0x00 },
    { zdp_NEG,  2, 0xED, 0x44 },
    { zdp_RETN, 2, 0xED, 0x45 },
    { zdp_RETI, 2, 0xED, 0x4D },
    { zdp_RRD,  2, 0xED, 0x67 },
    { zdp_RLD,  2, 0xED, 0x6F },
    { zdp_LDI,  2, 0xED, 0xA0 },
    { zdp_CPI,  2, 0xED, 0xA1 },
    { zdp_INI,  2, 0xED, 0xA2 },
    { zdp_OUTI, 2, 0xED, 0xA3 },
    { zdp_LDD,  2, 0xED, 0xA8 },
    { zdp_CPD,  2, 0xED, 0xA9 },
    { zdp_IND,  2, 0xED, 0xAA },
    { zdp_OUTD, 2, 0xED, 0xAB },
    { zdp_LDIR, 2, 0xED, 0xB0 },
    { zdp_CPIR, 2, 0xED, 0xB1 },
    { zdp_INIR, 2, 0xED, 0xB2 },
    { zdp_OTIR, 2, 0xED, 0xB3 },
    { zdp_LDDR, 2, 0xED, 0xB8 },
    { zdp_CPDR, 2, 0xED, 0xB9 },
    { zdp_INDR, 2, 0xED, 0xBA },
    { zdp_OTDR, 2, 0xED, 0xBB },
};

/* --- Instruction Group Encoders --- */

static z80asm_status_t encode_alu8(
    uint8_t             alu_op, /* 0=ADD, 1=ADC, 2=SUB, 3=SBC, 4=AND, 5=XOR, 6=OR, 7=CP */
    const operand_t* op,
    const z80asm_ctx_t* ctx,
    uint8_t             out_bytes[Z80ASM_MAX_BYTES],
    size_t* out_len
) {
    if (is_reg8_or_hl(op)) {
        out_bytes[0] = (uint8_t)(0x80 | (alu_op << 3) | op->code);
        *out_len = 1;
        return Z80ASM_OK;
    }
    if (op->kind == OP_IXH || op->kind == OP_IXL) {
        out_bytes[0] = 0xDD;
        out_bytes[1] = (uint8_t)(0x80 | (alu_op << 3) | op->code);
        *out_len = 2;
        return Z80ASM_OK;
    }
    if (op->kind == OP_IYH || op->kind == OP_IYL) {
        out_bytes[0] = 0xFD;
        out_bytes[1] = (uint8_t)(0x80 | (alu_op << 3) | op->code);
        *out_len = 2;
        return Z80ASM_OK;
    }
    if (op->kind == OP_IND_IX_D || op->kind == OP_IND_IY_D) {
        int8_t d = 0;
        z80asm_status_t st = eval_disp(op, ctx, &d);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (op->kind == OP_IND_IX_D) ? 0xDD : 0xFD;
        out_bytes[1] = (uint8_t)(0x80 | (alu_op << 3) | 6);
        out_bytes[2] = (uint8_t)d;
        *out_len = 3;
        return Z80ASM_OK;
    }
    if (op->kind == OP_EXPR) {
        uint32_t imm = 0;
        z80asm_status_t st = eval_value(op->raw, op->raw_len, RS_BYTE, ctx, &imm);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (uint8_t)(0xC6 | (alu_op << 3));
        out_bytes[1] = (uint8_t)(imm & 0xFF);
        *out_len = 2;
        return Z80ASM_OK;
    }
    return Z80ASM_ERR_BAD_OPERAND;
}

static z80asm_status_t encode_cb_rot(
    uint8_t             rot_op, /* 0=RLC, 1=RRC, 2=RL, 3=RR, 4=SLA, 5=SRA, 7=SRL */
    const operand_t* op1,
    const operand_t* op2,
    const z80asm_ctx_t* ctx,
    uint8_t             out_bytes[Z80ASM_MAX_BYTES],
    size_t* out_len
) {
    if (op1->kind == OP_NONE) return Z80ASM_ERR_BAD_OPERAND;

    if (op2->kind == OP_NONE && is_reg8_or_hl(op1)) {
        out_bytes[0] = 0xCB;
        out_bytes[1] = (uint8_t)((rot_op << 3) | op1->code);
        *out_len = 2;
        return Z80ASM_OK;
    }
    if (op1->kind == OP_IND_IX_D || op1->kind == OP_IND_IY_D) {
        uint8_t r = 6; /* Standard (IX+d) */
        if (op2->kind != OP_NONE) {
            /* Undocumented: RLC (IX+d), r */
            if (op2->kind != OP_REG8) return Z80ASM_ERR_BAD_OPERAND;
            r = op2->code;
        }
        int8_t d = 0;
        z80asm_status_t st = eval_disp(op1, ctx, &d);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (op1->kind == OP_IND_IX_D) ? 0xDD : 0xFD;
        out_bytes[1] = 0xCB;
        out_bytes[2] = (uint8_t)d;
        out_bytes[3] = (uint8_t)((rot_op << 3) | r);
        *out_len = 4;
        return Z80ASM_OK;
    }
    return Z80ASM_ERR_BAD_OPERAND;
}

static z80asm_status_t encode_cb_bit(
    uint8_t             grp_op, /* 1=BIT, 2=RES, 3=SET */
    const operand_t* op1,
    const operand_t* op2,
    const z80asm_ctx_t* ctx,
    uint8_t             out_bytes[Z80ASM_MAX_BYTES],
    size_t* out_len
) {
    if (op1->kind != OP_EXPR || op2->kind == OP_NONE) {
        return Z80ASM_ERR_BAD_OPERAND;
    }

    uint32_t bit = 0;
    z80asm_status_t st = eval_value(op1->raw, op1->raw_len, RS_BYTE, ctx, &bit);
    if (st != Z80ASM_OK) return st;
    if (bit > 7) return Z80ASM_ERR_OUT_OF_RANGE;

    uint8_t base = (uint8_t)((grp_op << 6) | (bit << 3));

    if (is_reg8_or_hl(op2)) {
        out_bytes[0] = 0xCB;
        out_bytes[1] = (uint8_t)(base | op2->code);
        *out_len = 2;
        return Z80ASM_OK;
    }
    if (op2->kind == OP_IND_IX_D || op2->kind == OP_IND_IY_D) {
        int8_t d = 0;
        st = eval_disp(op2, ctx, &d);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (op2->kind == OP_IND_IX_D) ? 0xDD : 0xFD;
        out_bytes[1] = 0xCB;
        out_bytes[2] = (uint8_t)d;
        out_bytes[3] = (uint8_t)(base | 6);
        *out_len = 4;
        return Z80ASM_OK;
    }
    return Z80ASM_ERR_BAD_OPERAND;
}

static z80asm_status_t encode_ld(
    const operand_t* dst,
    const operand_t* src,
    const z80asm_ctx_t* ctx,
    uint8_t             out_bytes[Z80ASM_MAX_BYTES],
    size_t* out_len
) {
    if (dst->kind == OP_NONE || src->kind == OP_NONE) {
        return Z80ASM_ERR_BAD_OPERAND;
    }

    /* 1. 8-bit register/memory loads: LD r, r' (excluding LD (HL),(HL) which is HALT) */
    if (is_reg8_or_hl(dst) && is_reg8_or_hl(src)) {
        if (dst->kind == OP_IND_HL && src->kind == OP_IND_HL) {
            return Z80ASM_ERR_BAD_OPERAND;
        }
        out_bytes[0] = (uint8_t)(0x40 | (dst->code << 3) | src->code);
        *out_len = 1;
        return Z80ASM_OK;
    }

    /* 2. 8-bit immediate loads: LD r, n | LD (HL), n */
    if (is_reg8_or_hl(dst) && src->kind == OP_EXPR) {
        uint32_t imm = 0;
        z80asm_status_t st = eval_value(src->raw, src->raw_len, RS_BYTE, ctx, &imm);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (uint8_t)(0x06 | (dst->code << 3));
        out_bytes[1] = (uint8_t)(imm & 0xFF);
        *out_len = 2;
        return Z80ASM_OK;
    }

    /* 3. Indexed 8-bit loads: LD r, (IX+d) / LD (IX+d), r / LD (IX+d), n */
    if ((dst->kind == OP_REG8) && (src->kind == OP_IND_IX_D || src->kind == OP_IND_IY_D)) {
        int8_t d = 0;
        z80asm_status_t st = eval_disp(src, ctx, &d);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (src->kind == OP_IND_IX_D) ? 0xDD : 0xFD;
        out_bytes[1] = (uint8_t)(0x46 | (dst->code << 3));
        out_bytes[2] = (uint8_t)d;
        *out_len = 3;
        return Z80ASM_OK;
    }
    if ((dst->kind == OP_IND_IX_D || dst->kind == OP_IND_IY_D) && src->kind == OP_REG8) {
        int8_t d = 0;
        z80asm_status_t st = eval_disp(dst, ctx, &d);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (dst->kind == OP_IND_IX_D) ? 0xDD : 0xFD;
        out_bytes[1] = (uint8_t)(0x70 | src->code);
        out_bytes[2] = (uint8_t)d;
        *out_len = 3;
        return Z80ASM_OK;
    }
    if ((dst->kind == OP_IND_IX_D || dst->kind == OP_IND_IY_D) && src->kind == OP_EXPR) {
        int8_t d = 0;
        uint32_t imm = 0;
        z80asm_status_t st = eval_disp(dst, ctx, &d);
        if (st != Z80ASM_OK) return st;
        st = eval_value(src->raw, src->raw_len, RS_BYTE, ctx, &imm);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (dst->kind == OP_IND_IX_D) ? 0xDD : 0xFD;
        out_bytes[1] = 0x36;
        out_bytes[2] = (uint8_t)d;
        out_bytes[3] = (uint8_t)(imm & 0xFF);
        *out_len = 4;
        return Z80ASM_OK;
    }

    /* 4. Special 8-bit accumulator / I / R / indirect loads */
    if (dst->kind == OP_REG8 && dst->code == 7) { /* LD A, ... */
        if (src->kind == OP_IND_BC) { out_bytes[0] = 0x0A; *out_len = 1; return Z80ASM_OK; }
        if (src->kind == OP_IND_DE) { out_bytes[0] = 0x1A; *out_len = 1; return Z80ASM_OK; }
        if (src->kind == OP_I) { out_bytes[0] = 0xED; out_bytes[1] = 0x57; *out_len = 2; return Z80ASM_OK; }
        if (src->kind == OP_R) { out_bytes[0] = 0xED; out_bytes[1] = 0x5F; *out_len = 2; return Z80ASM_OK; }
        if (src->kind == OP_IND_EXPR) {
            uint32_t addr = 0;
            z80asm_status_t st = eval_value(src->raw, src->raw_len, RS_WORD, ctx, &addr);
            if (st != Z80ASM_OK) return st;
            out_bytes[0] = 0x3A;
            out_bytes[1] = (uint8_t)(addr & 0xFF);
            out_bytes[2] = (uint8_t)((addr >> 8) & 0xFF);
            *out_len = 3;
            return Z80ASM_OK;
        }
    }
    if (src->kind == OP_REG8 && src->code == 7) { /* LD ..., A */
        if (dst->kind == OP_IND_BC) { out_bytes[0] = 0x02; *out_len = 1; return Z80ASM_OK; }
        if (dst->kind == OP_IND_DE) { out_bytes[0] = 0x12; *out_len = 1; return Z80ASM_OK; }
        if (dst->kind == OP_I) { out_bytes[0] = 0xED; out_bytes[1] = 0x47; *out_len = 2; return Z80ASM_OK; }
        if (dst->kind == OP_R) { out_bytes[0] = 0xED; out_bytes[1] = 0x4F; *out_len = 2; return Z80ASM_OK; }
        if (dst->kind == OP_IND_EXPR) {
            uint32_t addr = 0;
            z80asm_status_t st = eval_value(dst->raw, dst->raw_len, RS_WORD, ctx, &addr);
            if (st != Z80ASM_OK) return st;
            out_bytes[0] = 0x32;
            out_bytes[1] = (uint8_t)(addr & 0xFF);
            out_bytes[2] = (uint8_t)((addr >> 8) & 0xFF);
            *out_len = 3;
            return Z80ASM_OK;
        }
    }

    /* 5. 16-bit immediate loads: LD dd, nn | LD IX/IY, nn */
    if (dst->kind == OP_REG16 && src->kind == OP_EXPR) {
        uint32_t nn = 0;
        z80asm_status_t st = eval_value(src->raw, src->raw_len, RS_WORD, ctx, &nn);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (uint8_t)(0x01 | (dst->code << 4));
        out_bytes[1] = (uint8_t)(nn & 0xFF);
        out_bytes[2] = (uint8_t)((nn >> 8) & 0xFF);
        *out_len = 3;
        return Z80ASM_OK;
    }
    if ((dst->kind == OP_IX || dst->kind == OP_IY) && src->kind == OP_EXPR) {
        uint32_t nn = 0;
        z80asm_status_t st = eval_value(src->raw, src->raw_len, RS_WORD, ctx, &nn);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (dst->kind == OP_IX) ? 0xDD : 0xFD;
        out_bytes[1] = 0x21;
        out_bytes[2] = (uint8_t)(nn & 0xFF);
        out_bytes[3] = (uint8_t)((nn >> 8) & 0xFF);
        *out_len = 4;
        return Z80ASM_OK;
    }

    /* 6. 16-bit direct memory loads: LD HL/(nn), LD dd/(nn), LD IX/IY/(nn) */
    if (dst->kind == OP_REG16 && src->kind == OP_IND_EXPR) {
        uint32_t addr = 0;
        z80asm_status_t st = eval_value(src->raw, src->raw_len, RS_WORD, ctx, &addr);
        if (st != Z80ASM_OK) return st;
        if (dst->code == 2) { /* HL */
            out_bytes[0] = 0x2A;
            out_bytes[1] = (uint8_t)(addr & 0xFF);
            out_bytes[2] = (uint8_t)((addr >> 8) & 0xFF);
            *out_len = 3;
        }
        else {
            out_bytes[0] = 0xED;
            out_bytes[1] = (uint8_t)(0x4B | (dst->code << 4));
            out_bytes[2] = (uint8_t)(addr & 0xFF);
            out_bytes[3] = (uint8_t)((addr >> 8) & 0xFF);
            *out_len = 4;
        }
        return Z80ASM_OK;
    }
    if (dst->kind == OP_IND_EXPR && src->kind == OP_REG16) {
        uint32_t addr = 0;
        z80asm_status_t st = eval_value(dst->raw, dst->raw_len, RS_WORD, ctx, &addr);
        if (st != Z80ASM_OK) return st;
        if (src->code == 2) { /* HL */
            out_bytes[0] = 0x22;
            out_bytes[1] = (uint8_t)(addr & 0xFF);
            out_bytes[2] = (uint8_t)((addr >> 8) & 0xFF);
            *out_len = 3;
        }
        else {
            out_bytes[0] = 0xED;
            out_bytes[1] = (uint8_t)(0x43 | (src->code << 4));
            out_bytes[2] = (uint8_t)(addr & 0xFF);
            out_bytes[3] = (uint8_t)((addr >> 8) & 0xFF);
            *out_len = 4;
        }
        return Z80ASM_OK;
    }
    if ((dst->kind == OP_IX || dst->kind == OP_IY) && src->kind == OP_IND_EXPR) {
        uint32_t addr = 0;
        z80asm_status_t st = eval_value(src->raw, src->raw_len, RS_WORD, ctx, &addr);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (dst->kind == OP_IX) ? 0xDD : 0xFD;
        out_bytes[1] = 0x2A;
        out_bytes[2] = (uint8_t)(addr & 0xFF);
        out_bytes[3] = (uint8_t)((addr >> 8) & 0xFF);
        *out_len = 4;
        return Z80ASM_OK;
    }
    if (dst->kind == OP_IND_EXPR && (src->kind == OP_IX || src->kind == OP_IY)) {
        uint32_t addr = 0;
        z80asm_status_t st = eval_value(dst->raw, dst->raw_len, RS_WORD, ctx, &addr);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (src->kind == OP_IX) ? 0xDD : 0xFD;
        out_bytes[1] = 0x22;
        out_bytes[2] = (uint8_t)(addr & 0xFF);
        out_bytes[3] = (uint8_t)((addr >> 8) & 0xFF);
        *out_len = 4;
        return Z80ASM_OK;
    }

    /* 7. LD SP, HL / IX / IY */
    if (dst->kind == OP_REG16 && dst->code == 3) {
        if (src->kind == OP_REG16 && src->code == 2) { out_bytes[0] = 0xF9; *out_len = 1; return Z80ASM_OK; }
        if (src->kind == OP_IX) { out_bytes[0] = 0xDD; out_bytes[1] = 0xF9; *out_len = 2; return Z80ASM_OK; }
        if (src->kind == OP_IY) { out_bytes[0] = 0xFD; out_bytes[1] = 0xF9; *out_len = 2; return Z80ASM_OK; }
    }

    return Z80ASM_ERR_BAD_OPERAND;
}

static z80asm_status_t encode_inc_dec(
    bool                is_dec,
    const operand_t* op,
    const z80asm_ctx_t* ctx,
    uint8_t             out_bytes[Z80ASM_MAX_BYTES],
    size_t* out_len
) {
    if (is_reg8_or_hl(op)) {
        out_bytes[0] = (uint8_t)((is_dec ? 0x05 : 0x04) | (op->code << 3));
        *out_len = 1;
        return Z80ASM_OK;
    }
    if (op->kind == OP_IND_IX_D || op->kind == OP_IND_IY_D) {
        int8_t d = 0;
        z80asm_status_t st = eval_disp(op, ctx, &d);
        if (st != Z80ASM_OK) return st;
        out_bytes[0] = (op->kind == OP_IND_IX_D) ? 0xDD : 0xFD;
        out_bytes[1] = is_dec ? 0x35 : 0x34;
        out_bytes[2] = (uint8_t)d;
        *out_len = 3;
        return Z80ASM_OK;
    }
    if (op->kind == OP_REG16) {
        out_bytes[0] = (uint8_t)((is_dec ? 0x0B : 0x03) | (op->code << 4));
        *out_len = 1;
        return Z80ASM_OK;
    }
    if (op->kind == OP_IX || op->kind == OP_IY) {
        out_bytes[0] = (op->kind == OP_IX) ? 0xDD : 0xFD;
        out_bytes[1] = is_dec ? 0x2B : 0x23;
        *out_len = 2;
        return Z80ASM_OK;
    }
    return Z80ASM_ERR_BAD_OPERAND;
}

static z80asm_status_t encode_push_pop(
    bool             is_pop,
    const operand_t* op,
    uint8_t          out_bytes[Z80ASM_MAX_BYTES],
    size_t* out_len
) {
    uint8_t base = is_pop ? 0xC1 : 0xC5;
    if (op->kind == OP_REG16 && op->code < 3) { /* BC, DE, HL */
        out_bytes[0] = (uint8_t)(base | (op->code << 4));
        *out_len = 1;
        return Z80ASM_OK;
    }
    if (op->kind == OP_AF) {
        out_bytes[0] = (uint8_t)(base | (3 << 4));
        *out_len = 1;
        return Z80ASM_OK;
    }
    if (op->kind == OP_IX || op->kind == OP_IY) {
        out_bytes[0] = (op->kind == OP_IX) ? 0xDD : 0xFD;
        out_bytes[1] = is_pop ? 0xE1 : 0xE5;
        *out_len = 2;
        return Z80ASM_OK;
    }
    return Z80ASM_ERR_BAD_OPERAND;
}

/* Helper: resolve relative branch offset e = target - (pc + 2) */
static z80asm_status_t eval_rel8(
    const operand_t* op,
    const z80asm_ctx_t* ctx,
    uint8_t* out_rel
) {
    if (op->kind != OP_EXPR) return Z80ASM_ERR_BAD_OPERAND;
    uint32_t target = 0;
    z80asm_status_t st = eval_value(op->raw, op->raw_len, RS_WORD, ctx, &target);
    if (st != Z80ASM_OK) return st;

    uint16_t pc = ctx ? ctx->pc : 0;
    int32_t diff = (int32_t)(uint16_t)target - (int32_t)(uint16_t)(pc + 2);
    if (diff < -128 || diff > 127) {
        return Z80ASM_ERR_OUT_OF_RANGE;
    }
    *out_rel = (uint8_t)(int8_t)diff;
    return Z80ASM_OK;
}

/* --- Main Single-Line Assembler Entry Point --- */

z80asm_status_t z80asm_assemble_line(
    const char* line,
    z80asm_ctx_t* ctx,
    uint8_t        out_bytes[Z80ASM_MAX_BYTES],
    size_t* out_len,
    z80asm_stmt_t* stmt_out
) {
    if (out_len) {
        *out_len = 0;
    }

    z80asm_stmt_t local_stmt;
    z80asm_stmt_t* stmt = stmt_out ? stmt_out : &local_stmt;

    z80asm_status_t status = z80asm_parse_line(line, stmt);
    if (status != Z80ASM_OK && status != Z80ASM_LABEL_ONLY) {
        return status;
    }

    /* Handle label if present: numeric address ("2000:") vs. symbolic ("loop:") */
    if (stmt->label && stmt->label_len > 0) {
        if (stmt->label_len >= Z80ASM_MAX_TOKEN_LEN) {
            return Z80ASM_ERR_SYNTAX;
        }

        if (is_numeric_label(stmt->label, stmt->label_len)) {
            if (!ctx || !ctx->val_prvdr) {
                return Z80ASM_ERR_BAD_OPERAND;
            }
            char buf[Z80ASM_MAX_TOKEN_LEN];
            memcpy(buf, stmt->label, stmt->label_len);
            buf[stmt->label_len] = '\0';

            valstatus_t vstat = VP_INV_TOKEN;
            unsigned long new_pc = ctx->val_prvdr(buf, RS_WORD, &vstat);
            if (vstat == VP_INV_SIZE) return Z80ASM_ERR_OUT_OF_RANGE;
            if (vstat != VP_OK)       return Z80ASM_ERR_BAD_OPERAND;

            ctx->pc = (uint16_t)new_pc;

            if (status == Z80ASM_LABEL_ONLY) {
                return Z80ASM_ORG;
            }
        }
        else {
            if (!is_valid_ident(stmt->label, stmt->label_len)) {
                return Z80ASM_ERR_SYNTAX;
            }
            if (ctx && ctx->define_sym) {
                if (!ctx->define_sym(stmt->label, stmt->label_len, ctx->pc, ctx->user_ctx)) {
                    return Z80ASM_ERR_SYM_TABLE;
                }
            }
        }
    }

    if (status == Z80ASM_LABEL_ONLY) {
        return Z80ASM_LABEL_ONLY;
    }

    operand_t op1, op2;
    classify_operand(stmt->op1, stmt->op1_len, &op1);
    classify_operand(stmt->op2, stmt->op2_len, &op2);

    size_t written = 0;
    z80asm_status_t res = Z80ASM_ERR_UNKNOWN_MNEM;

    /* 1. Zero-operand instructions */
    if (op1.kind == OP_NONE && op2.kind == OP_NONE) {
        size_t zcount = sizeof(zero_op_table) / sizeof(zero_op_table[0]);
        for (size_t i = 0; i < zcount; i++) {
            if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zero_op_table[i].mnem)) {
                out_bytes[0] = zero_op_table[i].b0;
                if (zero_op_table[i].len == 2) {
                    out_bytes[1] = zero_op_table[i].b1;
                }
                written = zero_op_table[i].len;
                res = Z80ASM_OK;
                goto done;
            }
        }
    }

    /* 2. LD */
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_LD)) {
        res = encode_ld(&op1, &op2, ctx, out_bytes, &written);
        goto done;
    }

    /* 3. 8-bit & 16-bit ALU operations */
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_ADD)) {
        if (op2.kind == OP_NONE) {
            res = encode_alu8(0, &op1, ctx, out_bytes, &written);
        }
        else if (op1.kind == OP_REG8 && op1.code == 7) {
            res = encode_alu8(0, &op2, ctx, out_bytes, &written);
        }
        else if (op1.kind == OP_REG16 && op1.code == 2 && op2.kind == OP_REG16) {
            out_bytes[0] = (uint8_t)(0x09 | (op2.code << 4));
            written = 1; res = Z80ASM_OK;
        }
        else if (op1.kind == OP_IX && (op2.kind == OP_REG16 || op2.kind == OP_IX) && op2.code != 2) {
            uint8_t rp = (op2.kind == OP_IX) ? 2 : op2.code;
            out_bytes[0] = 0xDD; out_bytes[1] = (uint8_t)(0x09 | (rp << 4));
            written = 2; res = Z80ASM_OK;
        }
        else if (op1.kind == OP_IY && (op2.kind == OP_REG16 || op2.kind == OP_IY) && op2.code != 2) {
            uint8_t rp = (op2.kind == OP_IY) ? 2 : op2.code;
            out_bytes[0] = 0xFD; out_bytes[1] = (uint8_t)(0x09 | (rp << 4));
            written = 2; res = Z80ASM_OK;
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_ADC)) {
        if (op2.kind == OP_NONE) {
            res = encode_alu8(1, &op1, ctx, out_bytes, &written);
        }
        else if (op1.kind == OP_REG8 && op1.code == 7) {
            res = encode_alu8(1, &op2, ctx, out_bytes, &written);
        }
        else if (op1.kind == OP_REG16 && op1.code == 2 && op2.kind == OP_REG16) {
            out_bytes[0] = 0xED; out_bytes[1] = (uint8_t)(0x4A | (op2.code << 4));
            written = 2; res = Z80ASM_OK;
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_SBC)) {
        if (op2.kind == OP_NONE) {
            res = encode_alu8(3, &op1, ctx, out_bytes, &written);
        }
        else if (op1.kind == OP_REG8 && op1.code == 7) {
            res = encode_alu8(3, &op2, ctx, out_bytes, &written);
        }
        else if (op1.kind == OP_REG16 && op1.code == 2 && op2.kind == OP_REG16) {
            out_bytes[0] = 0xED; out_bytes[1] = (uint8_t)(0x42 | (op2.code << 4));
            written = 2; res = Z80ASM_OK;
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_SUB) ||
        slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_AND) ||
        slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_XOR) ||
        slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_OR) ||
        slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_CP)) {
        const operand_t* target = &op1;
        if (op2.kind != OP_NONE) {
            if (op1.kind != OP_REG8 || op1.code != 7) {
                res = Z80ASM_ERR_BAD_OPERAND;
                goto done;
            }
            target = &op2;
        }
        uint8_t alu = 2; /* SUB */
        if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_AND)) alu = 4;
        else if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_XOR)) alu = 5;
        else if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_OR))  alu = 6;
        else if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_CP))  alu = 7;
        res = encode_alu8(alu, target, ctx, out_bytes, &written);
        goto done;
    }

    /* 4. INC / DEC / PUSH / POP */
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_INC)) {
        res = (op2.kind == OP_NONE) ? encode_inc_dec(false, &op1, ctx, out_bytes, &written) : Z80ASM_ERR_BAD_OPERAND;
        goto done;
    }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_DEC)) {
        res = (op2.kind == OP_NONE) ? encode_inc_dec(true, &op1, ctx, out_bytes, &written) : Z80ASM_ERR_BAD_OPERAND;
        goto done;
    }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_PUSH)) {
        res = (op2.kind == OP_NONE) ? encode_push_pop(false, &op1, out_bytes, &written) : Z80ASM_ERR_BAD_OPERAND;
        goto done;
    }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_POP)) {
        res = (op2.kind == OP_NONE) ? encode_push_pop(true, &op1, out_bytes, &written) : Z80ASM_ERR_BAD_OPERAND;
        goto done;
    }

    /* 5. Control flow: JP, JR, DJNZ, CALL, RET, RST */
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_JP)) {
        if (op2.kind == OP_NONE) {
            if (op1.kind == OP_IND_HL) {
                out_bytes[0] = 0xE9;
                written = 1; res = Z80ASM_OK; goto done;
            }
            if (op1.kind == OP_IND_IX_D && op1.disp_len == 0) {
                out_bytes[0] = 0xDD; out_bytes[1] = 0xE9;
                written = 2; res = Z80ASM_OK; goto done;
            }
            if (op1.kind == OP_IND_IY_D && op1.disp_len == 0) {
                out_bytes[0] = 0xFD; out_bytes[1] = 0xE9;
                written = 2; res = Z80ASM_OK; goto done;
            }
            if (op1.kind == OP_EXPR) {
                uint32_t nn = 0;
                res = eval_value(op1.raw, op1.raw_len, RS_WORD, ctx, &nn);
                if (res == Z80ASM_OK) {
                    out_bytes[0] = 0xC3;
                    out_bytes[1] = (uint8_t)(nn & 0xFF);
                    out_bytes[2] = (uint8_t)((nn >> 8) & 0xFF);
                    written = 3;
                }
                goto done;
            }
        }
        else if ((op1.kind == OP_CC || (op1.kind == OP_REG8 && op1.code == 1)) && op2.kind == OP_EXPR) {
            uint32_t nn = 0;
            res = eval_value(op2.raw, op2.raw_len, RS_WORD, ctx, &nn);
            if (res == Z80ASM_OK) {
                out_bytes[0] = (uint8_t)(0xC2 | (op1.cc_code << 3));
                out_bytes[1] = (uint8_t)(nn & 0xFF);
                out_bytes[2] = (uint8_t)((nn >> 8) & 0xFF);
                written = 3;
            }
            goto done;
        }
        res = Z80ASM_ERR_BAD_OPERAND;
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_JR)) {
        if (op2.kind == OP_NONE) {
            uint8_t rel = 0;
            res = eval_rel8(&op1, ctx, &rel);
            if (res == Z80ASM_OK) {
                out_bytes[0] = 0x18; out_bytes[1] = rel;
                written = 2;
            }
            goto done;
        }
        else if ((op1.kind == OP_CC || (op1.kind == OP_REG8 && op1.code == 1)) && op1.cc_code <= 3) {
            uint8_t rel = 0;
            res = eval_rel8(&op2, ctx, &rel);
            if (res == Z80ASM_OK) {
                out_bytes[0] = (uint8_t)(0x20 | (op1.cc_code << 3));
                out_bytes[1] = rel;
                written = 2;
            }
            goto done;
        }
        res = Z80ASM_ERR_BAD_OPERAND;
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_DJNZ)) {
        if (op2.kind == OP_NONE) {
            uint8_t rel = 0;
            res = eval_rel8(&op1, ctx, &rel);
            if (res == Z80ASM_OK) {
                out_bytes[0] = 0x10; out_bytes[1] = rel;
                written = 2;
            }
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_CALL)) {
        if (op2.kind == OP_NONE && op1.kind == OP_EXPR) {
            uint32_t nn = 0;
            res = eval_value(op1.raw, op1.raw_len, RS_WORD, ctx, &nn);
            if (res == Z80ASM_OK) {
                out_bytes[0] = 0xCD;
                out_bytes[1] = (uint8_t)(nn & 0xFF);
                out_bytes[2] = (uint8_t)((nn >> 8) & 0xFF);
                written = 3;
            }
        }
        else if ((op1.kind == OP_CC || (op1.kind == OP_REG8 && op1.code == 1)) && op2.kind == OP_EXPR) {
            uint32_t nn = 0;
            res = eval_value(op2.raw, op2.raw_len, RS_WORD, ctx, &nn);
            if (res == Z80ASM_OK) {
                out_bytes[0] = (uint8_t)(0xC4 | (op1.cc_code << 3));
                out_bytes[1] = (uint8_t)(nn & 0xFF);
                out_bytes[2] = (uint8_t)((nn >> 8) & 0xFF);
                written = 3;
            }
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_RET)) {
        if (op2.kind == OP_NONE && (op1.kind == OP_CC || (op1.kind == OP_REG8 && op1.code == 1))) {
            out_bytes[0] = (uint8_t)(0xC0 | (op1.cc_code << 3));
            written = 1;
            res = Z80ASM_OK;
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_RST)) {
        if (op2.kind == OP_NONE && op1.kind == OP_EXPR) {
            uint32_t vec = 0;
            res = eval_value(op1.raw, op1.raw_len, RS_BYTE, ctx, &vec);
            if (res == Z80ASM_OK) {
                if ((vec & ~0x38U) != 0) {
                    res = Z80ASM_ERR_OUT_OF_RANGE;
                    goto done;
                }
                out_bytes[0] = (uint8_t)(0xC7 | vec);
                written = 1;
            }
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

    /* 6. CB-prefix Bit & Rotate/Shift operations */
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_RLC)) { res = encode_cb_rot(0, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_RRC)) { res = encode_cb_rot(1, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_RL)) { res = encode_cb_rot(2, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_RR)) { res = encode_cb_rot(3, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_SLA)) { res = encode_cb_rot(4, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_SRA)) { res = encode_cb_rot(5, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_SRL)) { res = encode_cb_rot(7, &op1, &op2, ctx, out_bytes, &written); goto done; }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_BIT)) { res = encode_cb_bit(1, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_RES)) { res = encode_cb_bit(2, &op1, &op2, ctx, out_bytes, &written); goto done; }
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_SET)) { res = encode_cb_bit(3, &op1, &op2, ctx, out_bytes, &written); goto done; }

    /* 7. EX, IM, IN, OUT */
    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_EX)) {
        if (op1.kind == OP_REG16 && op1.code == 1 && op2.kind == OP_REG16 && op2.code == 2) {
            out_bytes[0] = 0xEB; written = 1; res = Z80ASM_OK; /* EX DE, HL */
        }
        else if (op1.kind == OP_AF && op2.kind == OP_AF_ALT) {
            out_bytes[0] = 0x08; written = 1; res = Z80ASM_OK; /* EX AF, AF' */
        }
        else if (op1.kind == OP_IND_SP) {
            if (op2.kind == OP_REG16 && op2.code == 2) {
                out_bytes[0] = 0xE3; written = 1; res = Z80ASM_OK;
            }
            else if (op2.kind == OP_IX) {
                out_bytes[0] = 0xDD; out_bytes[1] = 0xE3; written = 2; res = Z80ASM_OK;
            }
            else if (op2.kind == OP_IY) {
                out_bytes[0] = 0xFD; out_bytes[1] = 0xE3; written = 2; res = Z80ASM_OK;
            }
            else {
                res = Z80ASM_ERR_BAD_OPERAND;
            }
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_IM)) {
        if (op2.kind == OP_NONE && op1.kind == OP_EXPR) {
            uint32_t mode = 0;
            res = eval_value(op1.raw, op1.raw_len, RS_BYTE, ctx, &mode);
            if (res == Z80ASM_OK) {
                out_bytes[0] = 0xED;
                if (mode == 0) { out_bytes[1] = 0x46; written = 2; }
                else if (mode == 1) { out_bytes[1] = 0x56; written = 2; }
                else if (mode == 2) { out_bytes[1] = 0x5E; written = 2; }
                else res = Z80ASM_ERR_OUT_OF_RANGE;
            }
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_IN)) {
        if (op1.kind == OP_REG8 && op1.code == 7 && op2.kind == OP_IND_EXPR) {
            uint32_t port = 0;
            res = eval_value(op2.raw, op2.raw_len, RS_BYTE, ctx, &port);
            if (res == Z80ASM_OK) {
                out_bytes[0] = 0xDB; out_bytes[1] = (uint8_t)(port & 0xFF); written = 2;
            }
        }
        else if (op1.kind == OP_REG8 && op2.kind == OP_IND_C) {
            out_bytes[0] = 0xED; out_bytes[1] = (uint8_t)(0x40 | (op1.code << 3));
            written = 2; res = Z80ASM_OK;
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

    if (slice_ieq(stmt->mnemonic, stmt->mnemonic_len, zdp_OUT)) {
        if (op1.kind == OP_IND_EXPR && op2.kind == OP_REG8 && op2.code == 7) {
            uint32_t port = 0;
            res = eval_value(op1.raw, op1.raw_len, RS_BYTE, ctx, &port);
            if (res == Z80ASM_OK) {
                out_bytes[0] = 0xD3;
                out_bytes[1] = (uint8_t)(port & 0xFF);
                written = 2;
            }
        }
        else if (op1.kind == OP_IND_C && op2.kind == OP_REG8) {
            out_bytes[0] = 0xED;
            out_bytes[1] = (uint8_t)(0x41 | (op2.code << 3));
            written = 2;
            res = Z80ASM_OK;
        }
        else {
            res = Z80ASM_ERR_BAD_OPERAND;
        }
        goto done;
    }

done:
    if (res == Z80ASM_OK && out_len) {
        *out_len = written;
    }
    return res;
}
