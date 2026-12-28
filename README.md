# Z80 Utilities (primarily a Disassembler/Assembler)

Structured to be used as a Git Module, this repository contains various Z80 utilities, with the primary utilities being the Assembler and Disassembler.

## Assembler

The assembler is not _typical_, in that it doesn't read a Z80 source file as input and produce a binary file as output. Instead, it runs _in-line_, taking a source statement and producing the binary, memory, bytes for that instruction.

In runs in that fashion to allow assembling into memory as part of a debugger. It does have the capability of using a label map to allow referencing labels for the target of a jump, the value of a load, etc.

A test program is provide that allows entering assembly statements and printing the resulting bytes to standard output. See the section **Assembler Test** for the command syntax.

## Disassembler

The disassembler processes Z80 opcode and additional memory reads into Z80 source. The process is controlled by an external routine,
meaning that the disassembler accepts byte values from the external routine and indicates if more bytes are needed. It does not access
memory or file data on its own. This makes it extremely flexible in how it is integrated into a system or utility program.

A test program is provided that will feed all instructions to the disassembler and output the result to standard output. It also
accepts command line options to just disassemble selected instruction groups (single-byte, CB, DD, ED, or FD) or use byte data included
on the command line.

The test program can be used as an example to integrate the disassembler into a system.

## Assembler Test

The Assembler Test accepts input and prints the resulting bytes to standard output. The instructions are provided in the format: 

``` shell
> COMMAND ARGUMENTS ; Comment about what it does
OUTPUT
```

### Command Syntax

``` shell
> A                 ; Print the current Instruction Pointer
IP:0000

> A 1000            ; Set the Instruction Pointer
IP:1000

> A     LD  A,010h  ; Enter an instruction (values are in the current base or are supplied with a base)
3E 10

> A TEST:   2000    ; Set a label
TEST=2000

> A     JP  TEST    ; An instruction using a label
C3 00 20

> A 2000            ; Set the Instruction Pointer
IP:2000

> A     INC A       ; An instruction
3C

> A     JP  NC,TEST
D2 00 20

> A     JP  1000
C3 00 10
```
