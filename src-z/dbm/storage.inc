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
sf_tgtintrpt	.equ	1	;  bit-1: Indicated Target Mode was interrupted by ATTN
sf_tgtint_m	.equ	00000010b
sf_brkspc_bad	.equ	2	;  bit-2: Break Spec is bad (not loaded or corrupted)
sf_brkspc_m	.equ	00000100b
;
	.global sspflag		; Single-Step was performed (non-zero, value may vary)
	.global zflag		; ZID state/status bits
zf_usezid	.equ	7	;  bit-7: Use ZID memory and ports for 'target' ops
zf_dbzed	.equ	6	;  bit-6: Using ZED to debug (RST8 rather than SPRST)
	.global brk_pc_inf	; save initial read from the Break-PC and Information port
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
	;; Verified Block Content Follows - Fletcher16 Sum is WORD at 0x02
	;;
	;; Breakpoint Information
	;; !!! Order is important - This matches the order sent from DOC !!!
	;;
	.global brksynconly	; Sync Only (no break) BOOL
	.global brksoften	; Soft Break (RST38) Enable BOOL
	.global brkdata		; Data Value
	.global brkdatax	; Data Don't Care
	.global bdataen		; Data Enables: xxxxxxN1
	.global brk1op		; Break-1 Operation
	.global brkNop		; Break-2N Operation
	;;; 4x Address Specifications -
	;;; 	ENABLE
	;;;	ADDR LOW
	;;;	ADDR HIGH
	;;;	ADDR L/H ENABLE [xxxxxxhl]
	;;;	(4 bytes)
	.global brk1en		; Break-1 enabled flag (separate from the condition)
	.global brk1addr
	.global brk1addrl	; Break-1 Address Low
	.global brk1addrh	; Break-1 Address High
	.global brk1addren	; Break-1 Address H/L Enable
	;;;;
	.global brk2en		; Break-2 enabled flag (separate from the condition)
	.global brk2addr
	.global brk2addrl	; Break-2 Address Low
	.global brk2addrh	; Break-2 Address High
	.global brk2addren	; Break-2 Address H/L Enable
	;;;;
	.global brk3en		; Break-3 enabled flag (separate from the condition)
	.global brk3addr
	.global brk3addrl	; Break-3 Address Low
	.global brk3addrh	; Break-3 Address High
	.global brk3addren	; Break-3 Address H/L Enable
	;;;;
	.global brk4en	; Break-4 enabled flag (separate from the condition)
	.global brk4addr
	.global brk4addrl	; Break-4 Address Low
	.global brk4addrh	; Break-4 Address High
	.global brk4addren	; Break-4 Address H/L Enable
	;;
	;; Index values for offset into vblock-buffer for Break Spec Items
	;;
i_brk_sync:		.equ	0+i_buf
i_brk_soft:		.equ	1+i_buf
i_brk_data:		.equ	2+i_buf
i_brk_datax:		.equ	3+i_buf
i_brk_den:		.equ	4+i_buf
i_brk1_op:		.equ	5+i_buf
i_brkn_op:		.equ	6+i_buf
i_brk1_aen:		.equ	7+i_buf
i_brk2_aen:		.equ	11+i_buf
i_brk3_aen:		.equ	15+i_buf
i_brk4_aen:		.equ	19+i_buf
	;;
	;; Index values from Break Address Enables block start
ibaen_en:		.equ	0	; Break Enabled
ibaen_addrl:		.equ	1	; Address Low
ibaen_addrh:		.equ	2	; Address High
ibaen_ahlen:		.equ	3	; Address H/L Enable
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

