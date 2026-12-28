/**
 * @brief Z80 Single-Line Assembler
 * @file z80asm.h
 *
 * Copyright 2026 AESilky
 * Portions generated with assistance from Gemini (Google AI).
 * SPDX-License-Identifier: MIT License
 */
#ifndef Z80ASM_H
#define Z80ASM_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "num_t.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Maximum machine code bytes emitted for a single Z80 instruction. */
#define Z80ASM_MAX_BYTES 6
/** Maximum length of a 'token' (label, constant, etc.) supported. */
#define Z80ASM_MAX_TOKEN_LEN 32

/**
 * Return codes for line parsing and assembly.
 */
    typedef enum {
        Z80ASM_OK = 0,              /* Line parsed/assembled successfully */
        Z80ASM_EMPTY,               /* Blank or comment-only line (0 bytes emitted) */
        Z80ASM_LABEL_ONLY,          /* Symbol label definition only (0 bytes emitted) */
        Z80ASM_ORG,                 /* Numeric address label only (ctx->pc updated, 0 bytes emitted) */
        Z80ASM_ERR_SYNTAX,          /* Line did not match valid assembly syntax */
        Z80ASM_ERR_UNKNOWN_MNEM,    /* Unrecognized mnemonic */
        Z80ASM_ERR_BAD_OPERAND,     /* Invalid register, addressing mode, or value */
        Z80ASM_ERR_OUT_OF_RANGE,    /* Value exceeds RS_BYTE/RS_WORD or JR offset (-128..+127) */
        Z80ASM_ERR_UNRESOLVED,      /* Undefined symbol/label */
        Z80ASM_ERR_SYM_TABLE        /* Host failed to store symbol (e.g., table full) */
    } z80asm_status_t;

    /**
     * Zero-copy slices pointing into the input source line.
     */
    typedef struct {
        const char* label;          /* Label name (excluding ':'), or NULL if none */
        size_t      label_len;

        const char* mnemonic;       /* Instruction mnemonic, or NULL */
        size_t      mnemonic_len;

        const char* op1;            /* First operand (trimmed), or NULL */
        size_t      op1_len;

        const char* op2;            /* Second operand (trimmed), or NULL */
        size_t      op2_len;

        const char* comment;        /* Comment starting with ';', or NULL */
        size_t      comment_len;
    } z80asm_stmt_t;

    /**
     * Callback to look up an existing symbol in the host's symbol table.
     * Returns true and sets *value if found; false otherwise.
     */
    typedef bool (*z80asm_sym_lookup_fn)(
        const char* name,
        size_t      len,
        uint16_t* value,
        void* user_ctx
        );

        /**
         * Callback to create or update a symbol in the host's symbol table.
         * Returns true on success; false if the host cannot store the symbol (e.g., full).
         */
    typedef bool (*z80asm_sym_define_fn)(
        const char* name,
        size_t      len,
        uint16_t    value,
        void* user_ctx
        );

        /**
         * Context passed to z80asm_assemble_line().
         */
    typedef struct {
        uint16_t             pc;            /* Current assembly address (for labels & JR/DJNZ) */
        val_prvdr_fn         val_prvdr;     /* Required numeric value provider from num_t.h */
        z80asm_sym_lookup_fn lookup_sym;    /* Optional symbol lookup callback (can be NULL) */
        z80asm_sym_define_fn define_sym;    /* Optional symbol define callback (can be NULL) */
        void* user_ctx;      /* Passed through to symbol callbacks */
    } z80asm_ctx_t;

    /**
     * Parse a single line of Z80 assembly into zero-copy token slices.
     */
    z80asm_status_t z80asm_parse_line(const char* line, z80asm_stmt_t* stmt);

    /**
     * Parse and assemble a single Z80 assembly line into machine code bytes.
     *
     * @param line      Null-terminated source line.
     * @param ctx       Assembly context (current PC, value provider, and symbol callbacks).
     *                  If a numeric label (e.g., "2000:") is present, ctx->pc is updated to it.
     * @param out_bytes Caller-provided 6-byte output buffer.
     * @param out_len   Number of machine code bytes written (0 for blank/label-only lines).
     * @param stmt_out  Optional pointer to receive the parsed statement slices (can be NULL).
     */
    z80asm_status_t z80asm_assemble_line(
        const char*     line,
        z80asm_ctx_t*   ctx,
        uint8_t         out_bytes[Z80ASM_MAX_BYTES],
        size_t*         out_len,
        z80asm_stmt_t*  stmt_out
    );

#ifdef __cplusplus
}
#endif

#endif /* Z80ASM_H */
