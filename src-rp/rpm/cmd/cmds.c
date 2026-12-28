/**
 * RP Module commands.
 *
 * Copyright 2026 AESilky
 * SPDX-License-Identifier: MIT License
 */
#include "cmds.h"
#include "rpm.h"

#include "board.h"
#include "cmd_t.h"
#include "dc.h"
#include "dcmsg.h"
#include "num.h"
#include "shell.h"
#include "util.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>

static volatile bool _modinit_called;


static const char red_led_name[] = "RED";
static const char red_led_short[] = "R";
static const char grn1_led_name[] = "GRN1";
static const char grn1_led_short[] = "G1";
static const char grn2_led_name[] = "GRN2";
static const char grn2_led_short[] = "G2";
static const char yel1_led_name[] = "YEL1";
static const char yel1_led_short[] = "Y1";
static const char yel2_led_name[] = "YEL2";
static const char yel2_led_short[] = "Y2";

#define MMU_DO_NOT_SET 0xFF
static volatile int _mmu_ndx;
static bool _mmu_set;
static volatile uint8_t _mmu_rgn_is[4];
static volatile uint8_t _mmu_rgn_set[4];


// Command structure declarations

static const cmd_handler_entry_t _cmd_leds_entry;
static const cmd_handler_entry_t _cmd_mmu_entry;


static int _exec_leds(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    uint8_t led_bits = rpm_leds();
    argv++; argc--; // Move past the command name
    if (argc == 1) {
        // There is one argument - it needs to be an absolute value to write to the LEDs
        valstatus_t status;
        uint32_t rv = reg_num_valprov(*argv, RS_BYTE, &status);
        if (status != VP_OK) {
            shell_printferr(dcm_invalid_arg);
            retval = -3;
            goto FINALLY_;
        }
        uint8_t lb = (uint8_t)(rv & 0xff);
        if (lb & ~LED_BITS) {
            shell_printferr("%s - Only LED_BITS (7..3) can be specified", dcm_invalid_arg);
            retval = -2;
            goto FINALLY_;
        }
        rpm_led_control(lb);
        goto LEDS_;
    }
    else {
        uint8_t leds_collected;
        while (argc > 0) {
            const char* val = *argv;
            if (stricmp("ALL", val) == 0 || stricmp("A", val) == 0) {
                leds_collected |= LED_BITS;
            }
            else if (stricmp(red_led_name, val) == 0 || stricmp(red_led_short, val) == 0) {
                leds_collected |= LED_RED;
            }
            else if (stricmp(grn2_led_name, val) == 0 || stricmp(grn2_led_short, val) == 0) {
                leds_collected |= LED_GREEN2;
            }
            else if (stricmp(grn1_led_name, val) == 0 || stricmp(grn1_led_short, val) == 0) {
                leds_collected |= LED_GREEN1;
            }
            else if (stricmp(yel2_led_name, val) == 0 || stricmp(yel2_led_short, val) == 0) {
                leds_collected |= LED_YELLOW2;
            }
            else if (stricmp(yel1_led_name, val) == 0 || stricmp(yel1_led_short, val) == 0) {
                leds_collected |= LED_YELLOW1;
            }
            else if (stricmp("ON", val) == 0 || stricmp("1", val) == 0) {
                led_bits |= leds_collected;
                leds_collected = 0;
            }
            else if (stricmp("OFF", val) == 0 || stricmp("0", val) == 0) {
                led_bits &= ~leds_collected;
                leds_collected = 0;
            }
            else {
                shell_printferr("%s - '%s'", dcm_invalid_arg, val);
                retval = -3;
                goto FINALLY_;
            }
            argv++; argc--;
        }
        rpm_led_control(led_bits);
    }
LEDS_:
    led_bits = rpm_leds();
    shell_printf("LED status: %02X", led_bits);

FINALLY_:
    shell_putc('\n');
    return (retval);
}

static void _mmu_d_c() {
    shell_puts("MMU Registers BLOCK:REGION Mapping\n");
    for (int i = 0; i < 4; i++) {
        shell_printf(" BLOCK:%d REGION:% 2hu - ", i, _mmu_rgn_is[i]);
        if (_mmu_rgn_is[i] < 8) {
            shell_puts("FLASH\n");
        }
        else {
            shell_printf("RAM (%hu)\n", _mmu_rgn_is[i] - 8);
        }
    }
    shell_prompt_en(true);
    shell_prompt_again();
}
static void _mmu_s_c(cmt_msg_t* msg) {
    // If index is less than 4 and don't set - advance index
    while (_mmu_ndx < 4 && _mmu_rgn_set[_mmu_ndx] == MMU_DO_NOT_SET) {
        _mmu_ndx++;
    }
    if (_mmu_ndx == 4) {
        // Ready to display
        _mmu_ndx = 0;
        _mmu_d_c();
    }
    else {
        // Because the address changes for each one, they must be done one at a time
        volatile dm_mp_opbuf_t* ob = dc_mp_opbuf_get();
        ob->buf[0] = _mmu_rgn_set[_mmu_ndx];
        uint8_t blk = (_mmu_ndx << 6);
        uint16_t mmu_addr = wordFromBytes(blk, MMU_PORT_BASE);
        dc_mp_opbuf_fill(mmu_addr, BYTE);
        dm_port_put(BYTE, _mmu_s_c);
        // Also update our local for printing (so we don't need to read them again)
        _mmu_rgn_is[_mmu_ndx] = _mmu_rgn_set[_mmu_ndx];
        _mmu_ndx++;
    }
}
static void _mmu_r_c(cmt_msg_t* msg) {
    // If msg isn't NULL, store the value and continue
    if (msg) {
        uint8_t* buf = (uint8_t*)msg->data.v32_vp.vptr;
        _mmu_rgn_is[_mmu_ndx++] = buf[0];
    }
    // Read next MMU register or go Set or Print
    if (_mmu_ndx == 4) {
        _mmu_ndx = 0;
        if (_mmu_set) {
            // Set registers
            _mmu_s_c(NULL);
        }
        else {
            // Display
            _mmu_d_c();
        }
    }
    else {
        uint8_t blk = (_mmu_ndx << 6);
        uint16_t mmu_addr = wordFromBytes(blk, MMU_PORT_BASE);
        dc_mp_opbuf_fill(mmu_addr, BYTE);
        dm_port_get(BYTE, _mmu_r_c);
    }
}
static int _exec_mmu(int argc, char** argv, const char* unparsed) {
    int retval = 0;
    _mmu_rgn_set[0] = _mmu_rgn_set[1] = _mmu_rgn_set[2] = _mmu_rgn_set[3] = MMU_DO_NOT_SET;
    _mmu_set = false;

    argv++; argc--; // Move past the command name
    if (argc > 0) {

    }
    // Read the current mapping to allow setting and then display
    _mmu_r_c(NULL);
    shell_prompt_en(false);

    return (retval);
}


static const cmd_handler_entry_t _cmd_leds_entry = {
    _exec_leds,
    4,
    "sbcleds",
    "[BitsVal|(RED|GRN1|GRN2|YEL1|YEL2)...(ON|OFF)...]  ;Set LEDs",
    "Turn LEDs ON/OFF.\n Argument can be an absolute value used for the LED bits,\n or one or more LED Names followed by ON/OFF."
};

static const cmd_handler_entry_t _cmd_mmu_entry = {
    _exec_mmu,
    4,
    "sbcmmu",
    "[b r]...  ;Display/Set MMU Block:Region",
    "Display the MMU block to region mapping.\n Up to 4 BLOCK REGION pairs can be supplied to set the MMU.\n BLOCK:0-3 REGION:0-15 (FLASH:0-7 RAM:8-15)"
};


int rpmcmds_modinit() {
    if (_modinit_called) {
        board_panic("!!! rpmcmds_modinit: Called more than once !!!");
    }
    _modinit_called = true;

    int retval = 0;

    cmd_register(&_cmd_leds_entry);
    cmd_register(&_cmd_mmu_entry);

    return (retval);
}
