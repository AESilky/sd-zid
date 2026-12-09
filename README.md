# ZID - Z80 In-circuit Debugger (ICD) and Single Board Computer (SBC)

The Z80 In-circuit-Debugger is intended to provide in-circuit (hardware and software) debugging functionality
for a Z80 based system.

The SBC is a full function Z80 single board computer that can run stand-alone plus be completely debugged by the ICD.

When used as an SBC the target connection can be connected to a size-matched backplane to create a compact RC-Bus system. The backplane is laid out to allow mounting back-to-back.

The PCB is a compact 4" x 5".
<p align="center">
  <img src="doc/assets/ZID_Main-wPODs.jpg" alt="Exp-BP w/OLED Panel" width="500">
</p>
This shows the ZID/SBC with a POD connected. The four POD alternatives provide different debugging orientations:

* Horizontal cable exiting to the low pin-number side of the Z80
* Horizontal cable exiting to the high pin-number side of the Z80
* Vertical cable exiting so the ICD is on the low pin-number side of the Z80
* Vertical cable exiting so the ICD is on the high pin-number side of the Z80

The two ATF1508s and the ATF1504 are on the back side of the board. The compact JTAG connector is next to Z80.\
(This happens to be a development board that has additional pin headers populated to allow connecting an analyzer and oscilloscope for monitoring. For example, the pins protruding from the left side of the board aren't typically there.)


## Features (ICD)

The debugger probe plugs in in place of the Z80 on the Target board (the board being debugged). Additionally, the debugger can be used for full function debugging of the SBC without any modifications to the board beyond 3 jumpers to select SBC vs External Target.

The debugger provides:

1. 20MHz operation. This allows debugging high speed boards. The actual 'top-speed' of the target depends on how tight the timing of the target board is, but debugging 16MHz targets should be handled without problems. Some boards might need the clock speed reduced for debugging.
2. Compact probe that connects via a small 40-pin FFC/FPC cable
3. Four probe configurations that allow the cable to exit in different directions (probe in different orientations with side or vertical cable exit)
4. Breakpoint and Single-Step hardware. Steps code and stops code execution when specified conditions are met, even with code in read-only memory (see below for details)
5. Breakpoint hardware allows checking two different conditions. For example; Port Write and Instruction Fetch
6. Either breakpoint condition (or both) can include the ability to not only check the operation but also a data value, including Don't-Care bits. The data value w/don't-care is shared if enabled on both.
7. Four breakpoint addresses total. One address on Condition A and Three addresses on Condition B (for example, a port read of a specific value with don't-care bits and 3 different instruction fetch locations)
8. Breakpoint conditions being met can either stop target code execution or simply provide a SYNC signal (can be used to trigger an oscilloscope/analyzer)
9. External breakpoint trigger allows stopping target code execution when some signal is generated externally. The polarity on the trigger is jumper selectable.
10. LED indicators for key Z80 control signals (WAIT, HALT, BUSACK) plus Target Running.
11. Completely buffered/isolated target signals; meaning that:
   * Problems with the target hardware will not keep the debugger from running
   * Test features like, continuous memory or port write or read can be used to track down hardware problems or exercise new hardware
   * Z80 control signals on the target are held in an inactive state when not running target code or accessing target resources (debug mode). This can make it easier to debug target board hardware by quieting signals to allow getting an analyzer ready to capture an operation.
   * Z80 MREQ and RFSH can optionally be passed to the target during refresh cycles when in debug mode (for that rare dynamic memory setup)
   * The target WAIT signal can be disconnected from the debugger to help debug hardware that is holding WAIT active
   * The target RESET signal can be disconnected from the debugger to help debug hardware that is spuriously generating reset signals
12. Switch that immediately runs the target system on boot/reset (no delay is incurred for target start up and no Debugger functionality is initialized, but the debug functionality is then not available)

## Breakpoint Conditions

The breakpoint logic allows selecting:

1. Instruction fetch from a specific address
2. Memory read from a specific address
3. Memory write to a specific address
4. Any memory operation (other than instruction fetch) on a specific address
5. Port (I/O) read from a specific address (16 or 8 bit address) or any address
6. Port write to a specific address (16 or 8 bit address) or any address
7. Any Port operation on a specific address (16 or 8 bit address) or any address
8. The breakpoints can also check for a specific data value for any operation except instruction fetch (for IF the data isn't valid soon enough to reliably generate a break, but a break could be set for Memory Read with the data value - it just breaks after the next instruction execution)
9. The data value break also allows specifying Don't-Care bits. This allows breaking on a port write of a specific bit, for example.
10. 'Soft' breakpoint detection can be enabled. This allows generating a break by including a RST38 in the code. When the RST is detected the hardware treats it as a break and enters Debug mode.

## Breakpoint Address Options

1. One breakpoint address that uses Condition-A, that can specify a Data-Value, with Don't-Care bits. The address can:
   * use the full 16 bits for memory operations, but optionally also for I/O operations
   * ignore the upper 8 address bits (typical I/O port use)
   * ignore the lower 8 address bits to detect memory access anywhere within a specified 'Page'
2. Three breakpoint addresses that share Condition-B, that can use the Data-Value, with Don't-Care bits shared with Breakpoint-1. The 3 addresses can:
   * be individually enabled/disabled
   * use the full 16 bits for memory operations, but optionally also for I/O operations
   * ignore the upper 8 address bits (typical I/O port use)
3. All breakpoints are handled in hardware and don't require any modifications to the target system board or code

## High-Level Debug Monitor Description

This section provides a very high-level description of the Debug Monitor functionality. For complete information, see the ZID User Manual.

The user interface is through a USB port connected terminal (or terminal emulator).

1. Display the CPU registers
2. Set the value of CPU registers that will be used when code is run
3. Display the contents of memory
4. Modify the contents of RAM memory
5. Display data from an I/O port
6. Write data to an I/O port
7. Run code and break when one of two specified conditions are met:
   * Breakpoint One and Two-Four can be any of the conditions listed in the previous section, plus the ability to specify a data value that must match what is written/read, but allowing Don't-Care bits.
   * Breakpoint Two through Four share a condition that can be different from that of breakpoint One.
8. Single-step code (even in ROM)
9. Step-Over Subroutine Calls. The debug monitor provides a 'Step-Over' that will automatically use Breakpoint-1 to break on the instruction after a Call (or Conditional Call). Saving time and manual set up for each operation.
10. Perform operations that can be helpful in troubleshooting/repairing hardware problems, including:
   * repetitive write of a specific data byte to a memory location
   * repetitive write of a specific data byte to a port
   * repetitive read from a port
   * run a memory test using a number of different approaches (data patterns)
11. Disassemble Code
12. Assemble Code into memory
13. Additional functionality like:
   * An HP-16C (like) calculator
   * Selection of number base (Decimal, Hex, Octal, Binary (auto switches to Hex for certain operations))
   * Entry of values in any base irrespective of the set base by using base indicators
   * Store and recall multiple configurations that include the number base, breakpoint conditions, calculator register values, etc.

## ATF1508/1504 JTAG Chain

The two ATF1508s and the ATF1504 used for the breakpoint and control logic are connected as a JTAG Chain. The JTAG chain is brought out to a compact JTAG connector that can be connected (via a short adaptor cable) to a standard Microchip JTAG Programming Cable.

# Single Board Computer (SBC)

In addition to the Hardware Debugger, the board functions as an Single Board Computer (SBC). It's an SBC that:

1. has an MMU that bank switches 128K Flash (ROM) and 128K SRAM in 4 16K blocks (64K) from 8 regions of ROM and 8 regions of RAM.
2. none of the Debugger ROM/RAM need be available while running the SBC code (2K of Flash and 1K of RAM needs to be reserved for the Debugger from the upper region of each of the Flash and SRAM)
3. 4 output port bits that are available as buffered signals on a connector
4. 4 input port bits that are read from buffered signals on a connector
5. RP2040 module that provides:
   1. USB Terminal port
   2. eeprom storage
   3. RTC via I2C
   4. SD Card via SPI. The SD card can be used as CP/M disk.
6. runs at 20MHz with 0 wait states for RAM access, 1 wait state for Flash access, and 0 additional wait states for the 4-IN and 4-OUT port bits. The RP2040 modules adds various wait states depending on the operation.
7. the ability to use the debug probe cable and port I/O cable to connect to a 3 position RC2014-Z80 backplane (details below).
   1. The RP2040 module interrupt signal can go to the backplane
   2. The backplane supports a bus-master accessing the SBC memory and ports
8. code and port operations can be completely debugged using the hardware debugger functionality without requiring any accommodations.

All of this is in a compact 4.0" x 5.0" board. The backplane matches the size with 3 RC2014-Z80 positions and includes a connector and port decoding for an OLED or TFT display panel and a serial keyboard. The backplane can be positioned on the same plane as the SBC or can be mounted back to back (the connecting cable makes a 'U'). Power is provided via a USB-C connection.

## Expansion Backplane

When using the SBC, even with full debugging, the Target connection can be used to connect to an expansion backplane to create a compact RC Bus system.


<p align="center">
This shows the backplane connected to the SBC via the Target and SBC-GPIO cables and mounted back to back.
  <img src="doc/assets/ExpansionBackplane_BASE.jpg" alt="Expansion Backplane" width="720">
</p>

The backplane features:

1. 3 full 80-pin positions
2. SBC GPIO (4 in and 4 out) connect via jumper options to multiple RC Bus signals (see below)
3. Bus power can come from the SBC or via a USB-C (power only) connector
4. Display connector for OLED, TFT, and other types of display panels
5. Display I/O (select) is decoded on board and the address is switch selectable (including disabled)
6. Contrast adjustment for OLED display panels
7. Serial keyboard connector with simple keyboard interface
8. Keyboard interface can generate a Z80 interrupt (or be polled)
9. Can be paired/connected back-to-back with the Debugger/SBC to create a compact complete system

### SBC GPIO Signals to RC Bus Options

Using jumpers on the backplane the SBC GPIO signals can be completely isolated (none connected) or can be jumpered to connect in the following ways:

| GPIO    | Backplane SW  | RC Bus Signal A | RC Bus Signal B |
| :---    | :---:         | :---:           | :---:           |
| GPI0    | DIP SW 1      | USER6           |                 |
| GPI1    | DIP SW 2      | USER7           |                 |
| GPI2    | DIP SW 3      | USER4           |                 |
| GPO0    |               | TX              | USER6           |
| GPO1    |               | RX              | USER7           |
| GPO2    |               | P60             | USER4           |
| GPO3    |               | USER4           | USER8           |
|         |               |                 |                 |
| MODINT- |               | INT-            | ZIRQ1 (USER1)   |

GPI3 is connected to a switch on the main board, so it isn't brought to the backplane.\
MODINT- is an open-collector signal on the main board that generates a Z80 interrupt.

### Bus Daisy-Chain or Parallel Signals

The three bus connectors have two sets of jumpers for selecting daisy-chain or parallel connection of:

1. Z80 IM2 Interrupt Enable Daisy-Chain -OR- Parallel Signals:
   * Interrupt Enable Input (P38) to Output (P39) Daisy-Chain
      * POS1 IEI 10k Pull-Up
      * POS1 IEO => POS2 IEI
      * POS2 IEO => POS3 IEI
      * POS3 IEO => Pin Header
   * Parallel
      * USER2: POS1 => POS2 => POS3
      * USER3: POS1 => POS2 => POS3
2. Z80 Bus Request/Acknowledge -OR- Parallel Signals:
   * Bus Request (P42) to Bus Acknowledge (P43) Daisy-Chain
      * POS1 Bus Request 10k Pull-Up
      * POS1 Bus Acknowledge => POS2 Bus Request
      * POS2 Bus Acknowledge => POS3 Bus Request
      * POS3 Bus Acknowledge => Pin Header
   * Parallel
      * P38: POS1 => POS2 => POS3
      * P39: POS1 => POS2 => POS3

### Power

The Bus power source is jumper selectable between:

* Main Board via the GPIO cable (there is no power on the Target cable)
* USB-C Connector (power only)

The backplane includes a bulk capacitor and reverse diode shunt.

### Port Decoding

The on-board ATF1502 decodes display and keyboard access I/O ports to various locations (including disabled) in small blocks by the upper 5 port address lines (A3 - A7).

Selecting A7..A3 OFF (0) disables. Other selections enable the display at four ports and the keyboard at four ports:

* x00/x01 : Display Control
* x02/x03 : Display Data
* x04/x05 : Keyboard Control
* x06/x07 : Keyboard Data

### Display Connection

The display connection uses either a 20-pin straight connector or a 2x10 (20 position) ribbon cable, and provides signals typically needed by OLED and TFT display panels.

The signals include:

* 8-bit Data
* Panel Select
* Data / Control (A0)
* Backlight Control
* Font-Select (or general purpose A/B signal)
* Contrast
* 5 Volt Power / Ground

<p align="center">
Using a compact TFT panel with Arduino Shield parallel signals (using an adaptor board):
  <img src="doc/assets/ExpansionBackplane_TFT.jpg" alt="Exp-BP w/TFT Panel" width="720">
</p>

<p align="center">
Using larger OLED panel flat mounted (for a compact, self-contained, SBC):
  <img src="doc/assets/ExpansionBackplane_OLED.jpg" alt="Exp-BP w/OLED Panel" width="720">
</p>

### Keyboard Connection

The keyboard connection is via a 4-Position Modular Phone Jack (telephone handset cable) or a 4-Pin Header. The connection provides:

* 5 Volt Power / Ground
* Open-Collector Clock Signal
* Open-Collector Data Signal

The clock and data lines are protected by TVS diodes.

The clock and data signals are connected to the ATF1502 such that it can drive and monitor the state of each. The connection allows implementing/connecting a keyboard in the fashion of the IBM PC-XT Keyboard. The ATF1502 has the ability to generate an interrupt to the main CPU (if jumper enabled).

### ATF1502 JTAG

A compact JTAG connector is provided for altering/updating the ATF1502 logic.
