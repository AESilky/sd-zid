; ==============
;
; ZID (Z80 In-circuit Debugger) Debug Monitor Data Storage
;
; Copyright 2025-26 AESilky
; SPDX-License-Identifier: MIT License
;
; ==============

; ROM and RAM start and page count
;
DB_ROMBASE	.equ	00000h
DB_ROMPC	.equ	040h
DB_RAMBASE	.equ	04000h
DB_RAMPC	.equ	040h

; Memory locations
;
;  Registers
;  (!!! This order is important. It matches the save/restore and transfer to/from DOC order. !!!)
	.global	regied
ie_b		.equ	2	;  P/V is IE
	.global	regi
	.global	regfx
	.global	regax
	.global	regcx
	.global	regbx
	.global	regex
	.global	regdx
	.global	reglx
	.global	reghx
	.global regsav_
	.global	regc
	.global	regb
	.global	rege
	.global	regd
	.global	regl
	.global	regh
	.global	rstgtgo_
	.global	regf
	.global	rega
	.global	regsp
	.global	regpc
	.global	regix
	.global	regiy
;
ZREGBYTES	.equ	26	; Must match DOC
BYTEREG		.equ	BYTE
WORDREG		.equ	WORD
;
	.global	rpopix_
	.global	rpushiy_
	.global	regsav2
	.global	tempaf		; Temporary AF storage (saved by 'push')
	.global	tempsp		; Temporary SP storage (SP saved here, then set here)
	.global	asave
	.global	z80im		; Target Interrupt Mode
;
; Flag bytes
;
	.global dc_stat_bits	; Break-Spec needed, Target Mode Interrupted, Target is SBC
sf_issbc	.equ	0	;  bit-0: Indicates target is the SBC (same board)
sf_issbc_m	.equ	00000001b
sf_tgtresume	.equ	1	;  bit-1: Indicates Target Mode will be resumed
sf_tgtresume_m	.equ	00000010b
sf_brkspc_bad	.equ	2	;  bit-2: Break Spec is bad (not loaded or corrupted)
sf_brkspc_m	.equ	00000100b
;
	.global sspflag		; Single-Step was performed (non-zero, value may vary)
;
	.global zflag		; ZID state/status bits
zf_usezid	.equ	7	;  bit-7: Use ZID memory and ports for 'target' ops
zf_dbzed	.equ	6	;  bit-6: Using ZED to debug (RST8 rather than SPRST)
;
	.global sprst_inf	; save initial read from the Special-Reset Information port
;
	.global brk_pc		; SPRST PC (word)
	.global brk_pc_l	;  (low)
	.global brk_pc_h	;  (high)

;
; Config and Breakpoint Information Storage Block w/Validation
;
; Offset	Size		Field		Purpose
; 0x00		1 byte		magic (eg 0xA5)	Quick sanity check before running the loop
; 0x01		1 byte		len (2 to 253)	Number of payload bytes following len
; 0x02,0x03	2 bytes		fletcher16	Stored little-endian (E at +0, D at +1)
; 0x04		len bytes	payload[...]	Configuration fields (up to 253 bytes)
;
;
; Config and Breakpoint Information Storage Block w/Validation ('Verified Block')
; (Layout and validation documented in `storage.inc`)
;
; Index values for IX+n for Verified Block
i_magic:	.equ	0
i_buflen:	.equ	1
i_sum1:		.equ	2		; Fletcher16 Low Byte
i_sum2:		.equ	3		; Fletcher16 High Byte
i_buf:		.equ	4
;
	.global	brkspec_vblk	; Break Specification Validated Block
vbuf_magic_val	.equ	0A5h	; Magic Number value
	.global vbuf_magic	; Magic Number storage
	.global vbuf_len	; Length of content
	.global vbus_f16	; Verified Block Fletcher-16 Sums
	;;
	;; Verified Block Content Follows
	;;
	;; Breakpoint Information
	;; !!! Order is important - This matches the order sent from DOC !!!
	;;
	.global brk_bdctrl	; Break bits for the BD_CTRL port
	.global brk_ops		; Break 2n and 1 Operation
	;;;
	.global brk_addr_1l	; Break 1 ADDR L
	.global brk_addr_1h	; Break 1 ADDR H
	.global brk_addr_2l	; Break 2 ADDR L
	.global brk_addr_2h	; Break 2 ADDR H
	.global brk_addr_3l	; Break 3 ADDR L
	.global brk_addr_3h	; Break 3 ADDR H
	.global brk_addr_4l	; Break 4 ADDR L
	.global brk_addr_4h	; Break 4 ADDR H
	.global brk_addr_en	; Break Address Enables. LE=0 disables 2-4
	;;;
	.global brk_en		; Break enable bits - and with addr_en
	;;;
	.global brkdata		; Data Value
	.global brkdatax	; Data Don't Care
	;;
	;; Index values for offset into vblock-buffer for Break Spec Items
	;;
i_brk_bd_ctrl:		.equ	0+i_buf
i_brk_ops:		.equ	1+i_buf
i_brk_a1l:		.equ	2+i_buf
i_brk_a1h:		.equ	3+i_buf
i_brk_a2l:		.equ	4+i_buf
i_brk_a2h:		.equ	5+i_buf
i_brk_a3l:		.equ	6+i_buf
i_brk_a3h:		.equ	7+i_buf
i_brk_a4l:		.equ	8+i_buf
i_brk_a4h:		.equ	9+i_buf
i_brk_aen:		.equ	10+i_buf
i_brk_en:		.equ	11+i_buf
i_brk_data:		.equ	12+i_buf
i_brk_datax:		.equ	13+i_buf
	;;
	;; Verified Block - Verify
	;;
	.global vblk_verify


	.global doc_cmd		; last command from DOC
	.global doc_cnt		; byte count from DOC
	.global doc_addr	; target address from DOC
	.global	doc_buf		; transfer buffer for DOC

	.global dbmstk		; debug monitor stack (top)

	;
	; Target-GO code and PC locations
	;
	.global	tgtskip		; jump code
	.global tgtjump		; jump address

