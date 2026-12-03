/**
 * Implementation of the Debug Operation Controller (Application).
 *
 * This is the Main Application for this device.
 * It should initialize any other application (Core-1) modules used.
 *
 * Copyright 2023-26 AESilky
 * SPDX-License-Identifier: MIT License
 *
*/
#ifndef DC_H_
#define DC_H_

#include "cmt_t.h"
#include "dmcmdstat.h"
#include "dmcomm_t.h"
#include "num_t.h"
#include "util.h"
#include "z80reg.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct DMBRKCHNGVB_ {
    brkcfg_vblk_t brk_vblk;
    bool dirty;
} dm_brkcfg_vb_t;

#define PAGE_MASK 0x000000FF
#define ONEK_MASK 0x000003FF
typedef enum DM_MODE_ {
    DMM_UNKNOWN = 0,
    DMM_DEBUG,
    DMM_TARGET,
    DMM_ERROR = 0xFF
} dmmode_t;

/** Memory/Port Operation Structure */
typedef struct DM_MP_OPBUF {
    uint8_t addrL;
    uint8_t addrH;
    uint8_t cnt;                    // Count of bytes
    volatile uint8_t buf[PAGE + 1]; // Buffer. Only 1 page op is supported, but we add a pad
} dm_mp_opbuf_t;

/**
 * @brief Get the Debug Controller Banner.
 * @ingroup debugcontrol
 * 
 * 
 * @return const char* The banner
 */
extern const volatile char* dc_banner();

/**
 * @brief Get the shared DM Breakpoint Specification.
 * @ingroup debugcontrol
 * 
 * Contains the specification for all breakpoints sent to the DM.
 * 
 * @return volatile* Breakpoint Spec within a Verify Block w/dirty flag
 */
extern volatile dm_brkcfg_vb_t* dc_brk_spec_get();

static inline void dc_brkcfg_seal(volatile brkcfg_vblk_t* brk_spec) {
    vblk_seal((vblock_t*)brk_spec, VBLOCK_MAGIC, sizeof(brk_spec->brks_spec));
}

static inline bool dc_brkcfg_verify(const volatile brkcfg_vblk_t* brk_spec) {
    // Also confirm the received length matches the expected struct size
    if (brk_spec->buflen != sizeof(brk_spec->brks_spec)) {
        return false;
    }
    return vblk_verify((const vblock_t*)brk_spec, VBLOCK_MAGIC);
}

/**
 * @brief Get the Memory/Port Operation Buffer.
 * @ingroup debugcontrol
 * 
 * Memory & Port operations use an address, byte count, and multiple bytes in a buffer.
 * This returns a pointer to the memory/port operation structure needed to perform the operation.
 * 
 * @see dm_mem_get
 * @see dm_mem_set
 * @see dm_port_get
 * @see dm_port_put
 * 
 * @return dc_mb_opbuf_t pointer 
 */
extern volatile dm_mp_opbuf_t* dc_mp_opbuf_get();

/**
 * @brief Return the MP OpBuf filled with an address and byte count.
 * @ingroup debugcontrol
 *
 *
 * @param ob Pointer to the DC MP Op Buf
 * @param addr uint16_t address
 * @param cnt uint16_t count
 */
static volatile inline dm_mp_opbuf_t* dc_mp_opbuf_fill(uint16_t addr, uint8_t cnt) {
    volatile dm_mp_opbuf_t* ob = dc_mp_opbuf_get();
    ob->addrL = (uint8_t)(addr & 0x00FF);
    ob->addrH = (uint8_t)(addr >> 8);
    ob->cnt = cnt;
    return ob;
}

/**
 * @brief Enable or Disable the prompt.
 * @ingroup debugcontrol
 * 
 * 
 * @param enbl True=enable, False=disable
 * @return bool Previous value
 */
extern bool dc_prompt_en(bool enbl);

/**
 * @brief Set Uppercase operation.
 * @ingroup debugcontrol
 * 
 * 
 * @param uc True for uppercase operation
 */
extern void dc_set_uppercase(bool uc);

/**
 * @brief Use the Debugger's or Target's memory and ports for get/put operations
 * @ingroup debugcontrol
 * 
 * This sends a command to the debug monitor to tell it to use its own memory
 * and ports for get/put operations (for debug monitor troubleshooting) or use
 * the target's memory and ports (normal operation).
 * 
 * @param use_dbgr_mp True to use the DM memory/ports. False to use the Target memory/ports
 */
extern void dm_dbgr_mp(bool use_dbgr_mp);

/**
 * @brief Get all the Z80 registers from the Debug Monitor.
 * @ingroup debugcontrol
 *
 * This gets all the registers and displays them. The operation
 * is asynchronous, so the registers aren't available when the method returns.
 *
 * The passed in message handler (can be NULL) is executed when the
 * operation completes.
 *
 * @param on_cmplt1 Message Handler function called on completion (can be NULL)
 */
extern void dm_getallreg(msg_handler_fn on_cmplt1);

/**
 * @brief Get the current DM mode (typically DEBUG or TARGET, but can be ERROR)
 * @ingroup debugcontrol
 * 
 * @return dmmode_t The current mode 
 */
extern dmmode_t dm_get_mode();

/**
 * @brief Run the Target from the current PC.
 * @ingroup debugcontrol
 *
 * This starts the target running.
 *
 * @param on_cmplt1 Message Handler function called on completion (can be NULL)
 */
extern void dm_go(msg_handler_fn on_cmplt1);

/**
 * @brief Run the Target from the specified location.
 * @ingroup debugcontrol
 *
 * This starts the target running after loading the PC with the specified value.
 *
 * @param pc Word value to load the PC with before running
 * @param on_cmplt1 Message Handler function called on completion (can be NULL)
 */
extern void dm_goat(zregWv_t pc, msg_handler_fn on_cmplt1);

/**
 * @brief Get a region of target memory.
 * @ingroup debugcontrol
 * 
 * The dc_mp_opbuf must contain the address and byte count (0=256).
 * 
 * @param cnt The number of bytes to get (1 to 256)
 * @param on_cmplt1 Message Handler function called on completion. Pointer to buffer in msg.data.bptr
 */
extern void dm_mem_get(uint16_t cnt, msg_handler_fn on_cmplt1);

/**
 * @brief Set a region of target memory.
 * @ingroup debugcontrol
 *
 * The dc_mp_opbuf must contain the address, byte count (0=256), and values.
 * 
 * @param cnt The number of bytes to get (1 to 256)
 */
extern void dm_mem_set(uint16_t cnt);

/**
 * @brief Get a byte value from a target port (I/O).
 * @ingroup debugcontrol
 *
 * The dc_mp_opbuf must contain the address and byte count (0=256).
 * 
 * @param cnt The number of bytes to get (1 to 256)
 * @param on_cmplt1 Message Handler function called on completion. Value in msg.data.value8u
 * @return True=read request was accepted False=read not accepted
 */
extern void dm_port_get(uint16_t cnt, msg_handler_fn on_cmplt1);

/**
 * @brief Put byte values out to a target port (I/O).
 * @ingroup debugcontrol
 *
 * The dc_mp_opbuf must contain the address, byte count (0=256), and values.
 *
 * @param cnt The number of bytes to get (1 to 256)
 */
extern void dm_port_put(uint16_t cnt);

/**
 * @brief Send all Z80 registers to the Debug Monitor.
 * @ingroup debugcontrol
 *
 * This sends all the registers. The operation is asynchronous,
 * so the registers may not have been sent when the method returns.
 *
 * The passed in message handler (can be NULL) is executed when the
 * operation completes.
 *
 * @param on_cmplt1 Message Handler function called on completion (can be NULL)
 */
extern void dm_putallreg(msg_handler_fn on_cmplt1);

/**
 * @brief Set the communications with the DM to 'simulate' interactions.
 * @ingroup debugcontrol
 *
 * When set, this simulates interactions with the DM, allowing User Interface
 * functionality to be tested.
 *
 * @param simulate
 */
extern void dm_simulate(bool simulate);

/**
 * @brief Get the 'DM being Simulated' status.
 * @ingroup debugcontrol
 * 
 * 
 * @return bool True=Being Simulated
 */
extern bool dm_simulated();

/**
 * @brief Single-Step the Target from the current PC.
 * @ingroup debugcontrol
 *
 * This steps the target.
 *
 * @param on_cmplt1 Message Handler function called on completion (can be NULL)
 */
extern void dm_step(msg_handler_fn on_cmplt1);

/**
 * @brief Single-Step the Target from the specified location.
 * @ingroup debugcontrol
 *
 * This steps the target after loading the PC with the specified value.
 *
 * @param pc Word value to load the PC with before stepping
 * @param on_cmplt1 Message Handler function called on completion (can be NULL)
 */
extern void dm_stepat(zregWv_t pc, msg_handler_fn on_cmplt1);

/**
 * @brief Stop execution of the Target
 * @ingroup debugcontrol
 * 
 * This stops execution of the Target system and prints the CPU.
 * 
 * @param on_cmplt1 Message Handler function called on completion (can be NULL)
 */
extern void dm_stop(msg_handler_fn on_cmplt1);
/**
 * @brief Is the Target the SBC
 * @ingroup debugcontrol
 *
 * @return bool True=SBC False=Not SBC
 */
extern bool dm_tgt_is_sbc();

/**
 * @brief DM Version string.
 * @ingroup debugcontrol
 * 
 * Returns a constant, null terminated string, with the DM Version.
 * This returns the version last received from the DM. The DC retrieves the
 * version from the DM when it initializes.
 * 
 * To force retrieving an updated version from the DM use `dm_ver_get`.
 * 
 * @see `dm_ver_get(msg_handler_fn on_cmplt1)`
 * 
 * @return const char* 
 */
extern const char* dm_ver();

/**
 * @brief Get the DM Version string by making a call to the DM
 * @ingroup debugcontrol
 * 
 * This get the DM Version by making a call to the DM. When the call to
 * the DM is complete the `on_cmplt1` function will be called and the message
 * data `strconst` is the version retrieved.
 * 
 * To get the last version retrieved (cached - not forcing a call to the DM)
 * use `dm_ver`.
 * 
 * @see `dm_ver()`
 * 
 * @param on_cmplt1 Message handler to be called on complete 
 */
extern void dm_ver_get(msg_handler_fn on_cmplt1);

/**
 * Value provider that processes Z80 register names and falls back to the
 * numeric value provider.
 *
 * @param str Token to process
 * @param sz The desired representation size
 * @param status Indicator of the ability to process the token
 * @return uint32_t The resultant value
 */
uint32_t reg_num_valprov(const char* str, repsize_t sz, valstatus_t* status);

/**
 * @brief Initialize the module. Must be called once/only-once before module use.
 * @ingroup debugcontrol
 *
 * @return 0 if init good.
 */
extern int dc_modinit();


#endif // DC_H_
