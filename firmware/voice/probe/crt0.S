/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Bare entry for timing DemBoids in fm1-emu: expects to be jumped to at its first byte. */
	.section .text.crt0,"ax",@progbits
	.globl _start
_start:
	goto 1f
	rts
1:	cli
	sp = 0x01C7A000
	ssp = 0x01C7C000
	call main
	goto .
