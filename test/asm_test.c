/**
 * @brief Test for the single-line assembler with automated, round-trip, and interactive options
 * @file asm_test.c
 *
 * Copyright 2026 AESilky
 * Portions generated with assistance from Gemini (Google AI).
 * SPDX-License-Identifier: MIT License
 */
#include "z80asm.h"
#include "z80disasm.h"
#include "z80allbin.h"

#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- Simple Host Symbol Table (Mirrors Debug Monitor Interface) --- */

#define MAX_TEST_SYMS 64

typedef struct {
    char     name[Z80ASM_MAX_TOKEN_LEN];
    uint16_t value;
    bool     used;
} sym_entry_t;

typedef struct {
    sym_entry_t entries[MAX_TEST_SYMS];
} sym_table_t;

static bool test_lookup_sym(const char* name, size_t len, uint16_t* value, void* user_ctx) {
    sym_table_t* tbl = (sym_table_t*)user_ctx;
    if (!tbl || !name || len == 0 || len >= Z80ASM_MAX_TOKEN_LEN) {
        return false;
    }

    for (size_t i = 0; i < MAX_TEST_SYMS; i++) {
        if (tbl->entries[i].used &&
            strlen(tbl->entries[i].name) == len &&
            strncmp(tbl->entries[i].name, name, len) == 0) {
            if (value) {
                *value = tbl->entries[i].value;
            }
            return true;
        }
    }
    return false;
}

static bool test_define_sym(const char* name, size_t len, uint16_t value, void* user_ctx) {
    sym_table_t* tbl = (sym_table_t*)user_ctx;
    if (!tbl || !name || len == 0 || len >= Z80ASM_MAX_TOKEN_LEN) {
        return false;
    }

    /* Update existing symbol if already defined */
    for (size_t i = 0; i < MAX_TEST_SYMS; i++) {
        if (tbl->entries[i].used &&
            strlen(tbl->entries[i].name) == len &&
            strncmp(tbl->entries[i].name, name, len) == 0) {
            tbl->entries[i].value = value;
            return true;
        }
    }

    /* Insert into first free slot */
    for (size_t i = 0; i < MAX_TEST_SYMS; i++) {
        if (!tbl->entries[i].used) {
            memcpy(tbl->entries[i].name, name, len);
            tbl->entries[i].name[len] = '\0';
            tbl->entries[i].value = value;
            tbl->entries[i].used = true;
            return true;
        }
    }
    return false;
}

/* --- Standalone Value Provider Stub (Implements num_t.h val_prvdr_fn) --- */

static unsigned long test_val_prvdr(const char* tkn, repsize_t sz, valstatus_t* status) {
    if (!tkn || *tkn == '\0') {
        if (status) *status = VP_INV_TOKEN;
        return 0;
    }

    char buf[Z80ASM_MAX_TOKEN_LEN];
    size_t len = strlen(tkn);
    if (len >= sizeof(buf)) {
        if (status) *status = VP_INV_TOKEN;
        return 0;
    }
    memcpy(buf, tkn, len + 1);

    int base = 10;
    const char* num_start = buf;

    if (len > 2 && buf[0] == '0' && (buf[1] == 'x' || buf[1] == 'X')) {
        base = 16;
        num_start = buf + 2;
    }
    else if (len > 1 && buf[0] == '$') {
        base = 16;
        num_start = buf + 1;
    }
    else if (len > 1 && buf[0] == '%') {
        base = 2;
        num_start = buf + 1;
    }
    else if (len > 1 && (buf[len - 1] == 'h' || buf[len - 1] == 'H') && isdigit((unsigned char)buf[0])) {
        base = 16;
        buf[len - 1] = '\0';
    }
    else if (len > 1 && (buf[len - 1] == 'b' || buf[len - 1] == 'B') &&
        (buf[0] == '0' || buf[0] == '1')) {
        base = 2;
        buf[len - 1] = '\0';
    }
    else if (!isdigit((unsigned char)buf[0])) {
        /* Identifier-like token that wasn't in the symbol table */
        if (status) *status = VP_TOKEN_UNKNOWN;
        return 0;
    }

    if (*num_start == '\0') {
        if (status) *status = VP_INV_TOKEN;
        return 0;
    }

    errno = 0;
    char* endptr = NULL;
    unsigned long val = strtoul(num_start, &endptr, base);
    if (errno != 0 || !endptr || *endptr != '\0') {
        if (status) *status = VP_INV_DIGIT;
        return 0;
    }

    if ((sz == RS_BYTE && val > 0xFFUL) ||
        (sz == RS_WORD && val > 0xFFFFUL)) {
        if (status) *status = VP_INV_SIZE;
        return 0;
    }

    if (status) *status = VP_OK;
    return val;
}

/* --- Disassembler Formatters for Round-Trip Parsing --- */

static void rt_fmt_byte(char* buf, uint8_t v) {
    snprintf(buf, ZDA_FMT_BYTE_BUF_LEN, "0x%02X", v);
}

static void rt_fmt_word(char* buf, uint16_t v) {
    snprintf(buf, ZDA_FMT_WORD_BUF_LEN, "0x%04X", v);
}

static void rt_fmt_index(char* buf, int8_t i) {
    snprintf(buf, ZDA_FMT_INDEX_BUF_LEN, "%+d", i);
}

/* --- Test Helpers --- */

static const char* status_str(z80asm_status_t st) {
    switch (st) {
    case Z80ASM_OK:                 return "OK";
    case Z80ASM_EMPTY:              return "EMPTY";
    case Z80ASM_LABEL_ONLY:         return "LABEL_ONLY";
    case Z80ASM_ORG:                return "ORG";
    case Z80ASM_ERR_SYNTAX:         return "ERR_SYNTAX";
    case Z80ASM_ERR_UNKNOWN_MNEM:   return "ERR_UNKNOWN_MNEM";
    case Z80ASM_ERR_BAD_OPERAND:    return "ERR_BAD_OPERAND";
    case Z80ASM_ERR_OUT_OF_RANGE:   return "ERR_OUT_OF_RANGE";
    case Z80ASM_ERR_UNRESOLVED:     return "ERR_UNRESOLVED";
    case Z80ASM_ERR_SYM_TABLE:      return "ERR_SYM_TABLE";
    default:                        return "UNKNOWN";
    }
}

static void print_result(uint16_t pc, const char* line, z80asm_status_t st,
    const uint8_t* bytes, size_t len, const z80asm_stmt_t* stmt) {
    printf("%04X: ", pc);
    for (size_t i = 0; i < 4; i++) {
        if (i < len) {
            printf("%02X ", bytes[i]);
        }
        else {
            printf("   ");
        }
    }
    printf(" | %-16s | %s", status_str(st), line);
    if (stmt && stmt->label) {
        printf("  [label=%.*s]", (int)stmt->label_len, stmt->label);
    }
    printf("\n");
}

static void print_disasm_roundtrip(uint16_t addr, const uint8_t* bytes, size_t len, bool upper_case) {
    if (len == 0) {
        return;
    }

    zda_ctx_t dctx;
    int8_t ds = zda_begin(&dctx, addr, bytes[0], upper_case);
    for (size_t i = 1; ds > 0 && i < len; i++) {
        ds = zda_next(&dctx, bytes[i]);
    }

    if (ds == 0) {
        printf("      -> disasm: %s", dctx.stmt);
        if (dctx.comment[0] != '\0') {
            printf("  ; %s", dctx.comment);
        }
        printf("\n");
    }
    else {
        printf("      -> disasm error: %d\n", ds);
    }
}

static void format_bytes(const uint8_t* bytes, size_t len, char* buf, size_t buf_sz) {
    size_t pos = 0;
    buf[0] = '\0';
    for (size_t i = 0; i < len && pos + 4 < buf_sz; i++) {
        pos += (size_t)snprintf(buf + pos, buf_sz - pos, "%s%02X", (i > 0 ? " " : ""), bytes[i]);
    }
}

/* --- Starter Unit Tests --- */

static int run_builtin_tests(void) {
    printf("=== Running Built-in Assembler Unit Tests ===\n");
    sym_table_t syms;
    memset(&syms, 0, sizeof(syms));

    z80asm_ctx_t ctx = {
        .pc = 0x1000,
        .val_prvdr = test_val_prvdr,
        .lookup_sym = test_lookup_sym,
        .define_sym = test_define_sym,
        .user_ctx = &syms
    };

    const char* lines[] = {
        "; Comment-only line",
        "   ",
        "0x2000:",
        "start:",
        "label1: xor a ; clear A and set flags",
        "0x2100: nop",
        "        nop",
        "        xor 0x55",
        "        xor $AA",
        "        xor 0FFH",
        "        xor %10100101",
        "        xor 0x1234",     /* Expect ERR_OUT_OF_RANGE */
        "        xor undef_sym",  /* Expect ERR_UNRESOLVED */
        "        bogus a, b"      /* Expect ERR_UNKNOWN_MNEM */
    };

    size_t count = sizeof(lines) / sizeof(lines[0]);
    for (size_t i = 0; i < count; i++) {
        uint8_t out[Z80ASM_MAX_BYTES] = { 0 };
        size_t out_len = 0;
        z80asm_stmt_t stmt;

        z80asm_status_t st = z80asm_assemble_line(lines[i], &ctx, out, &out_len, &stmt);
        print_result(ctx.pc, lines[i], st, out, out_len, &stmt);

        if (st == Z80ASM_OK) {
            ctx.pc = (uint16_t)(ctx.pc + out_len);
        }
    }

    uint16_t val = 0;
    if (test_lookup_sym("label1", 6, &val, &syms)) {
        printf("Verified symbol 'label1' = 0x%04X\n\n", val);
    }

    return 0;
}

/* --- Exhaustive Disassemble -> Assemble Round-Trip Verification --- */

typedef struct {
    size_t total;
    size_t passed;
    size_t failed;
} rt_stats_t;

static void run_roundtrip_group(const char* group_name, const uint8_t* bin, size_t len,
    uint16_t* addr, bool upper_case, rt_stats_t* stats) {
    sym_table_t syms;
    memset(&syms, 0, sizeof(syms));

    z80asm_ctx_t asm_ctx = {
        .pc = 0x0000,
        .val_prvdr = test_val_prvdr,
        .lookup_sym = test_lookup_sym,
        .define_sym = test_define_sym,
        .user_ctx = &syms
    };

    size_t grp_total = 0;
    size_t grp_passed = 0;
    size_t grp_failed = 0;

    for (size_t i = 0; i < len; i++) {
        zda_ctx_t dctx;
        uint16_t inst_addr = *addr;
        int8_t ds = zda_begin(&dctx, inst_addr, bin[i], upper_case);

        while (ds > 0 && (i + 1) < len) {
            i++;
            (*addr)++;
            ds = zda_next(&dctx, bin[i]);
        }
        (*addr)++;

        if (ds != 0) {
            fprintf(stderr, "[%s] Disassembly error (%d) at offset %zu (addr 0x%04X)\n",
                group_name, ds, i, inst_addr);
            grp_total++;
            grp_failed++;
            continue;
        }

        grp_total++;

        /* Assemble the disassembled statement at the exact instruction PC */
        asm_ctx.pc = inst_addr;
        uint8_t out[Z80ASM_MAX_BYTES] = { 0 };
        size_t out_len = 0;
        z80asm_stmt_t stmt;

        z80asm_status_t ast = z80asm_assemble_line(dctx.stmt, &asm_ctx, out, &out_len, &stmt);

        bool match = (ast == Z80ASM_OK) &&
            (out_len == (size_t)dctx.bi) &&
            (memcmp(dctx.d, out, out_len) == 0);

        if (match) {
            grp_passed++;
        }
        else {
            grp_failed++;
            char exp_str[32];
            char got_str[32];
            format_bytes(dctx.d, dctx.bi, exp_str, sizeof(exp_str));
            format_bytes(out, out_len, got_str, sizeof(got_str));
            fprintf(stderr, "FAIL [%s @ 0x%04X] \"%s\" -> status=%s, expected=[%s], got=[%s]\n",
                group_name, inst_addr, dctx.stmt, status_str(ast), exp_str,
                (ast == Z80ASM_OK ? got_str : "none"));
        }
    }

    printf("  %-22s (%s): %4zu / %4zu passed",
        group_name, (upper_case ? "UPPER" : "lower"), grp_passed, grp_total);
    if (grp_failed > 0) {
        printf("  (%zu FAILED)", grp_failed);
    }
    printf("\n");

    stats->total += grp_total;
    stats->passed += grp_passed;
    stats->failed += grp_failed;
}

static int run_roundtrip_tests(void) {
    printf("=== Running Exhaustive Disassemble -> Assemble Round-Trip Tests ===\n");

    modinit_status_t mi = zda_modinit(rt_fmt_byte, rt_fmt_word, rt_fmt_index);
    if (mi != MI_SUCCESS) {
        fprintf(stderr, "zda_modinit failed: %d\n", mi);
        return 1;
    }

    rt_stats_t stats = { 0, 0, 0 };
    uint16_t addr = 0x1000;

    for (int pass = 0; pass < 2; pass++) {
        bool upper_case = (pass == 1);
        run_roundtrip_group("1-Byte Instructions", z80_1byte, z1b_len(), &addr, upper_case, &stats);
        run_roundtrip_group("2-Byte CB Group", z80_2byteCB, z2bCB_len(), &addr, upper_case, &stats);
        run_roundtrip_group("2-Byte DD Group", z80_2byteDD, z2bDD_len(), &addr, upper_case, &stats);
        run_roundtrip_group("2-Byte ED Group", z80_2byteED, z2bED_len(), &addr, upper_case, &stats);
        run_roundtrip_group("2-Byte FD Group", z80_2byteFD, z2bFD_len(), &addr, upper_case, &stats);
    }

    printf("\nRound-Trip Summary: %zu / %zu passed, %zu failed.\n",
        stats.passed, stats.total, stats.failed);

    return (stats.failed == 0) ? 0 : 1;
}

/* --- Main Entry Point --- */

int main(int argc, char** argv) {
    if (argc == 1) {
        int rc = run_builtin_tests();
        if (rc != 0) {
            return rc;
        }
        return run_roundtrip_tests();
    }

    if (argc == 2 && (strcmp(argv[1], "-r") == 0 || strcmp(argv[1], "--roundtrip") == 0)) {
        return run_roundtrip_tests();
    }

    sym_table_t syms;
    memset(&syms, 0, sizeof(syms));

    z80asm_ctx_t ctx = {
        .pc = 0x0000,
        .val_prvdr = test_val_prvdr,
        .lookup_sym = test_lookup_sym,
        .define_sym = test_define_sym,
        .user_ctx = &syms
    };

    /* Interactive REPL mode: ./z80asmtest -i [-u]  or  ./z80asmtest -ir [-u] */
    bool interactive = false;
    bool ir_mode = false;
    bool upper_case = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-i") == 0) {
            interactive = true;
        }
        else if (strcmp(argv[i], "-ir") == 0 || strcmp(argv[i], "--interactive-roundtrip") == 0) {
            interactive = true;
            ir_mode = true;
        }
        else if (strcmp(argv[i], "-u") == 0 || strcmp(argv[i], "--upper") == 0) {
            upper_case = true;
        }
    }

    if (interactive) {
        if (ir_mode) {
            modinit_status_t mi = zda_modinit(rt_fmt_byte, rt_fmt_word, rt_fmt_index);
            if (mi != MI_SUCCESS) {
                fprintf(stderr, "zda_modinit failed: %d\n", mi);
                return 1;
            }
        }

        char line[256];
        printf("Interactive Z80 single-line assembler%s (Ctrl+D to exit)\n",
            ir_mode ? " + disassembler round-trip" : "");
        while (true) {
            printf("%04X> ", ctx.pc);
            fflush(stdout);
            if (!fgets(line, sizeof(line), stdin)) {
                break;
            }
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == '\n')) {
                line[--l] = '\0';
            }

            uint8_t out[Z80ASM_MAX_BYTES] = { 0 };
            size_t out_len = 0;
            z80asm_stmt_t stmt;
            z80asm_status_t st = z80asm_assemble_line(line, &ctx, out, &out_len, &stmt);
            print_result(ctx.pc, line, st, out, out_len, &stmt);
            if (st == Z80ASM_OK) {
                if (ir_mode) {
                    print_disasm_roundtrip(ctx.pc, out, out_len, upper_case);
                }
                ctx.pc = (uint16_t)(ctx.pc + out_len);
            }
        }
        return 0;
    }

    /* Assemble each command-line argument as a sequential line */
    for (int i = 1; i < argc; i++) {
        uint8_t out[Z80ASM_MAX_BYTES] = { 0 };
        size_t out_len = 0;
        z80asm_stmt_t stmt;
        z80asm_status_t st = z80asm_assemble_line(argv[i], &ctx, out, &out_len, &stmt);
        print_result(ctx.pc, argv[i], st, out, out_len, &stmt);
        if (st == Z80ASM_OK) {
            ctx.pc = (uint16_t)(ctx.pc + out_len);
        }
    }

    return 0;
}
