; ==============
;
; ZID (Z80 In-Circuit Debugger) RP Module Debug Operation Controller (DOC)
;  Command and Response Constants - SEE: RPM-Progifc.md for the interface
;
; Copyright 2025-26 AESilky
; SPDX-License-Identifier: MIT License
;
; ==============
; Debug Monitor (DM) to Debug Operation Controller (DOC) State/Status indicators
;
DM_CMD_STAT_B	.equ	7
DM_CMD_STAT_M	.equ	10000000b


; ==============
; These are sent from the DM to the DOC when the DM initializes, a breakpoint is
; hit, and in response to commands sent from the DOC.
;
TGT_IS_SBC_M	.equ	00000001b	; added to status if running Target is SBC
TGT_INTRPTD_M	.equ	00000010b	; added to status if ATTN interrupted Target Mode
BRKSPEC_BAD_M	.equ	00000100b	; added to status if Break Spec isn't valid
;
DMINITOK	.equ	080h		; DM has finished initialization
DMOKCMDRD	.equ	088h		; OK, reading command
DMOPDONE	.equ	090h		; DOC requested operation complete
DMSSDONE	.equ	0A0h		; Single-Step done
DMBRKHIT	.equ	0A8h		; Breakpoint hit
DMTGTGO		.equ	0B0h		; DM transitioning to Target Mode
					; (so don't interrupt for a bit)
DMTESTSTRT	.equ	0E0h		; Auto Test Started
DMTESTDONE	.equ	0E8h		; Auto Test Done
DMTESTERR	.equ	0F0h		; Auto Test Finished with Error
;
DMCMDUK		.equ	0F8h		; Requested Command Unknown
DMRSTEXEC	.equ	0FEh		; DM executed a RST instruction (ERROR)

; ==============
; DOC Commands for the DM.
;
; In the descriptions for these commands, the _direction_ is relative to the
; DOC. So, 'GET REGISTERS+' means that the DOC wants all of the registers from
; the DC. While, 'PUT REGISTERS+' means that the DM should read all the register
; values from the DOC and assign them (as it known how to do).
;
; When the DM finishes processing the command (reading/writing data and doing
; any associated work) the DM writes DMOPDONE to the control port.
;
; All 16-bit transfers are low-byte then high-byte.
;

;; ==============
;;
;; NOTE: All commands have Bit-7 Set (indicating the value is for the DM)
;;	If a command is read and doesn't have Bit-7 set it should be ignored
;;
DCCMDIND	.equ	080h
;;
;; ==============
;; 0x Commands (other than NOP) are primarily used for information, config, test.
;;

; --------------
; Do Nothing, Stop an existing Auto-Test, Go IDLE.
;
DCNOP		.equ	080h

; --------------
; GET the firmware version
;
; DM Sends to the data register:
; 11 BYTES: YYYYMMDDVVV
;
DCVER		.equ	081h

; --------------
; USE TARGET Mem/Port - Use the Target memory/ports for GET and PUT operations.
; (the default)
;
DCTGTMP		.equ	082h

; --------------
; USE ZID Mem/Port - Use the ZID's memory/ports for GET and PUT operations.
; 
; This allows some diagnosing of the ZID's condition.
;
DCDBGRMP	.equ	083h

; --------------
; Run one of the AUTO-TEST routines.
; 
; DM Reads from the data register:
; 1 BYTE: The TEST
; Additional BYTES: # depends on test
;
DCATEST		.equ	084h

; --------------
; Get Error Info of the AUTO-TEST just completed.
; 
; DM Sends to the data register:
; 4 BYTES: ADDR_L,ADDR_H,EXP,READ
;
DCATERR		.equ	085h

; --------------
; SET Breakpoints Specification.
; 
; This command completely specifies the breakpoints using the
; breakpoint spec structure
;
; DM Reads from the data register:
; 17 BYTES: 4:VBLK, 13:BreakSpec 
;
DCPBRKSPEC	.equ	086h
DCPBRKSPEC_DL	.equ	17

; --------------
; STOP - Stop target execution.
; 
; This stops the target. It is treated as a NOP if the target wasn't running.
;
DCSTOP		.equ	087h

; --------------
; GET the complete set of registers (a different command can be used to just
; get a single register)
;
; DM Sends to the data register:
; 26 BYTES: IE/ID(bit-2),IV,(alts)F',A',C',B',E',D',L',H',
;	    (pri)C,B,E,D,L,H,F,A,SP[l/h],PC[l/h],IX[l/h],IY[l/h],
;
DCGREGALL	.equ	088h

; --------------
; PUT the complete set of registers (a different command can be used to just
; put a single register)
;
; DM Reads from the data register:
; 26 BYTES: IE/ID(bit-2),IV,(alts)F',A',C',B',E',D',L',H',
;	    (pri)C,B,E,D,L,H,F,A,SP[l/h],PC[l/h],IX[l/h],IY[l/h],
;
DCPREGALL	.equ	089h

; --------------
; Get IE/ID(bit-2) and IV
;
; DM Sends to the data register
; 2 BYTES: IE/ID(bit-2),IV
DCGIEDV		.equ	08Ah

; --------------
; Put IE/ID(bit-2) and IV
;
; DM Reads from the data register
; 2 BYTES: IE/ID(bit-2),IV
DCPIEDV		.equ	08Bh

;; ==============
;;
;; 2x and 3x Commands Get/Put single registers, bytes and pages of memory,
;; and ports (I/O).
;;

; --------------
; GET a (byte) register. The register is encoded in the lower 4 bits (using a
; value that is in the same order as the registers in the 'ALL' commands. The
; value can be used as an index if adjusted to skip IED and I.
; (this is not the encoding used by Zilog for the registers in OP Codes)
;   F': 0000
;   A': 0001
;   C': 0010
;   B': 0011
;   D': 0100
;   E': 0101
;   L': 0110
;   H': 0111
;   F : 1000
;   A : 1001
;   C : 1010
;   B : 1011
;   D : 1100
;   E : 1101
;   L : 1110
;   H : 1111
;
; DM Sends to the data register:
; 1 BYTE
;
DCGREG		.equ	090h		; 10..1F

; --------------
; PUT a register. The register is encoded in the lower 4 bits
; (the same as GET REG)
;   F': 0000
;   A': 0001
;   C': 0010
;   B': 0011
;   D': 0100
;   E': 0101
;   L': 0110
;   H': 0111
;   F : 1000
;   A : 1001
;   C : 1010
;   B : 1011
;   D : 1100
;   E : 1101
;   L : 1110
;   H : 1111
;
; DM Reads from the data register:
; 1 BYTE
;
DCPREG		.equ	0A0h		; 20..2F

;
; Register number values for the low 4-bits for DCGREG and DCPREG
DCRFP_N		.equ	00h
DCRAP_N		.equ	01h
DCRCP_N		.equ	02h
DCRBP_N		.equ	03h
DCREP_N		.equ	04h
DCRDP_N		.equ	05h
DCRLP_N		.equ	06h
DCRHP_N		.equ	07h
DCRF_N		.equ	08h
DCRA_N		.equ	09h
DCRC_N		.equ	0Ah
DCRB_N		.equ	0Bh
DCRE_N		.equ	0Ch
DCRD_N		.equ	0Dh
DCRL_N		.equ	0Eh
DCRH_N		.equ	0Fh

; --------------
; GET a 16-bit register. The register is encoded in the lower 2 bits
; in the same order as the registers in the 'ALL' commands.
;   SP: 00 
;   PC: 01
;   IX: 10
;   IY: 11
;   
; DM Sends to the data register:
; 2 BYTES (L/H)
;
DCGRP		.equ	0B0h		; 30..33

; --------------
; PUT a 16-bit register. The register is encoded in the lower 2 bits
;   SP: 00 
;   PC: 01
;   IX: 10
;   IY: 11
;   
; DM Reads from the data register:
; 2 BYTES (L/H)
;
DCPRP		.equ	0B4h		; 34..37

;
; Register number values for the low 2-bits for DCGRP and DCPRP
DCRSP_N		.equ	00h
DCRPC_N		.equ	01h
DCRIX_N		.equ	02h
DCRIY_N		.equ	03h

; --------------
; GET a region of memory (up to 256 bytes).
;   
; DM Reads from the data register:
; 3 BYTES: START ADDRESS (L/H), COUNT (0=256)
; DM Sends to the data register:
; n BYTES: VALUE0, VALUE1, ..., VALUEn
;
DCGM		.equ	0B8h

; --------------
; PUT a region of memory (up to 256 bytes).
;   
; DM Reads from the data register:
; 3 BYTES: ADDRESS (L/H), COUNT (0=256)
; n BYTES: VALUE0, VALUE1, ..., VALUEn
;
DCPM		.equ	0B9h

; --------------
; GET bytes from a port.
;   
; DM Reads from the data register:
; 3 BYTES: ADDRESS (L/H), COUNT (0=256)
; DM Sends to the data register:
; n BYTES: VALUE0, VALUE1, ..., VALUEn
;
DCGP		.equ	0BAh

; --------------
; PUT bytes to a port.
;   
; DM Reads from the data register:
; 3 BYTES: ADDRESS (L/H), COUNT (0=256)
; n BYTES: VALUE0, VALUE1, ..., VALUEn
;
DCPP		.equ	0BBh

;; ==============
;;
;; 5x Commands are GO, STEP.
;;

; --------------
; GO - Run the target from the current PC.
;
DCGO		.equ	0BCh

; --------------
; GO w/Registers - Run the target but read all the registers first.
;
; DM Reads from the data register:
; Same as DCGREGALL
;
DCGOWREG	.equ	0BDh

; --------------
; STEP - Single-Step the target from the current PC.
;
DCSTEP		.equ	0BEh

; --------------
; STEP AT - Single-Step the target but read all the registers first.
;
; DM Reads from the data register:
; Same as DCGREGALL
;
DCSTEPWREG	.equ	0BFh

