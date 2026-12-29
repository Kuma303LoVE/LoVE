/* SPDX-License-Identifier: GPL-3.0-only
 * MENU > SYSTEM, CPU TEST: what an instruction really takes on the FM-1, and whether its
 * processor does what our compiler never asks of it: a product and a sum at once (r0 += r1 * r2 (f)), an operation and an access to
 * the memory in the same cycle (the first marked #), a loop without a branch (rep). FOR ONE BETA: to take out once read (this
 * file, fw/cputest.c, UI_NUMS, the crumb cpt), its numbers going to tools/cost/fm1sim.py.
 *
 * The things measured, in the order of the screen's numbers. Each is a few instructions, copied one after the other into RAM by fw/cputest.c
 * and run many times. Registers at the start: r0-r3 floats, r4 0.5, r5 1 + 2^-10, r6 words of RAM, r7 of the flash window, r8 r10 r11 the whole
 * numbers 3 5 7, r9 a word that holds its own address; r12 r14 r15 the runner's; each ends by going back to r12. */

/* uint32_t cpt_go(uint32_t *f): f[0..11] into r0..r11, the code at f[16] run f[17] times, r0..r3 then in f[12..15]; the timer's
 * steps it took (60 MHz: 6 cycles). In RAM: the second core runs it too */
	.section .text.cpt_go,"ax"
	.globl cpt_go
	.balign 4
cpt_go:
	[--sp] = {rets, r15-r4}
	sp += -8
	[sp+4] = r0
	r12 = r0
	r14 = [r12+64]
	r15 = [r12+68]
	r13 = 0x10404				/* T0_CNT */
	r0 = [r12+0]
	r1 = [r12+4]
	r2 = [r12+8]
	r3 = [r12+12]
	r4 = [r12+16]
	r5 = [r12+20]
	r6 = [r12+24]
	r7 = [r12+28]
	r8 = [r12+32]
	r9 = [r12+36]
	r10 = [r12+40]
	r11 = [r12+44]
	csync
	r12 = [r13+0]
	[sp+0] = r12
	r12 = cpt_back
	csync
1:	goto r14
cpt_back:
	if (--r15 != 0) goto 1b
	csync
	r12 = [r13+0]
	r13 = [sp+0]
	r12 = r12 - r13
	r13 = [sp+4]
	[r13+48] = r0
	[r13+52] = r1
	[r13+56] = r2
	[r13+60] = r3
	r0 = r12
	sp += 8
	{pc, r15-r4} = [sp++]

/* a thing measured: how many bytes; how many of it one copy holds (what is shown is for one); how many copies; how (below) */
	.macro SEQ n, copies, how=0
	.balign 2
	.short 9f - 8f
	.byte \n, \copies, \how, 0
8:
	.endm
	.macro END
9:
	.endm
#define SAME 1		/* must leave r0..r3 as the one before it did */
#define HIDE 2		/* not shown: for the one after it */
#define ODD 4		/* its code half a word off */
#define BOTH 8		/* the second core on the same code and the same words meanwhile */
#define APART 16	/* the second core on the same code, on other words */
#define HERE 32		/* run where it is, in the flash window */
#define FLASH 64	/* r6: words of the flash window, already in its cache */
#define COLD 128	/* r6: words of the flash window never read yet */

	.section .xtext.cpt_seq,"ax"
	.globl cpt_seq, cpt_seq_end, cpt_ret
	.balign 4
cpt_ret:
	goto r12
cpt_seq:
/* 0: nothing (the runner's own time, for one run: taken off all the others) */
	SEQ 1, 0
	END
/* 1 to 3: a whole number added, in 16 bits, in 32; a 48-bit instruction */
	SEQ 8, 8
	.rept 8
	r0 += r8
	.endr
	END
	SEQ 4, 8
	r0 = r8 + r11
	r1 = r8 + r11
	r2 = r8 + r11
	r3 = r8 + r11
	END
	SEQ 4, 8
	.rept 4
	r10 = 0x12345678
	.endr
	END
/* 4 5: a float sum, each waiting for the one before; each on its own. 6 7: a product */
	SEQ 4, 12
	.rept 4
	r0 = r0 + r4 (f)
	.endr
	END
	SEQ 4, 12
	r0 = r0 + r4 (f)
	r1 = r1 + r4 (f)
	r2 = r2 + r4 (f)
	r3 = r3 + r4 (f)
	END
	SEQ 4, 12
	.rept 4
	r0 = r0 * r5 (f)
	.endr
	END
	SEQ 4, 12
	r0 = r0 * r5 (f)
	r1 = r1 * r5 (f)
	r2 = r2 * r5 (f)
	r3 = r3 * r5 (f)
	END
/* 8: a product then the sum that waits for it (the two) */
	SEQ 1, 24
	r1 = r0 * r5 (f)
	r0 = r1 + r4 (f)
	END
/* 9 to 11: product and sum in one: each waiting for the sum before, each on its own, each waiting for the other's product */
	SEQ 4, 12
	.rept 4
	r0 += r4 * r5 (f)
	.endr
	END
	SEQ 4, 12
	r0 += r4 * r5 (f)
	r1 += r4 * r5 (f)
	r2 += r4 * r5 (f)
	r3 += r4 * r5 (f)
	END
	SEQ 2, 24
	r1 -= r0 * r5 (f)
	r0 += r1 * r5 (f)
	END
/* 12 to 14: the larger, the smaller; whole to float; float to whole */
	SEQ 4, 12
	r0 = fmax(r4, r5)
	r1 = fmin(r4, r5)
	r2 = fmax(r4, r5)
	r3 = fmin(r4, r5)
	END
	SEQ 4, 12
	r0 = itof(r8)
	r1 = itof(r10)
	r2 = itof(r11)
	r3 = itof(r8)
	END
	SEQ 4, 12
	r0 = ftoi(r4) (trunc)
	r1 = ftoi(r5) (trunc)
	r2 = ftoi(r4) (trunc)
	r3 = ftoi(r5) (trunc)
	END
/* 15 16: a division, each waiting for the one before; the same and six sums that wait for nothing */
	SEQ 2, 16
	.rept 2
	r0 = r0 / r5 (f)
	.endr
	END
	SEQ 1, 8
	r0 = r0 / r5 (f)
	r1 = r1 + r4 (f)
	r2 = r2 + r4 (f)
	r3 = r3 + r4 (f)
	r1 = r1 + r4 (f)
	r2 = r2 + r4 (f)
	r3 = r3 + r4 (f)
	END
/* 17 to 19: whole numbers: a product; product and sum in 64 bits; the same, four, one factor read from the memory */
	SEQ 4, 12
	.rept 4
	r0 *= r8
	.endr
	END
	SEQ 4, 12
	.rept 4
	r1_r0 += r8 * r11 (s)
	.endr
	END
	SEQ 1, 12
	.rept 4
	r1_r0 += [r6 ++= 4] * r8 (s)
	.endr
	r6 += -16
	END
/* 20 to 24: a word read; read and at once in a float sum, in a whole one, as the next address; read at an index */
	SEQ 4, 16
	r0 = [r6+0]
	r1 = [r6+4]
	r2 = [r6+8]
	r3 = [r6+12]
	END
	SEQ 1, 32
	r1 = [r6+4]
	r0 = r0 + r1 (f)
	END
	SEQ 1, 32
	r1 = [r6+4]
	r0 += r1
	END
	SEQ 4, 12
	.rept 4
	r9 = [r9+0]
	.endr
	END
	SEQ 4, 12
	r0 = [r6+r8<<2]
	r1 = [r6+r10<<2]
	r2 = [r6+r11<<2]
	r3 = [r6+r8<<2]
	END
/* 25 26: a word written; a float sum at once written. 27 28: two words read at once; four */
	SEQ 4, 16
	[r6+0] = r0
	[r6+4] = r1
	[r6+8] = r2
	[r6+12] = r3
	END
	SEQ 1, 32
	r0 = r0 + r4 (f)
	[r6+0] = r0
	END
	SEQ 2, 24
	r1_r0 = d[r6+0]
	r3_r2 = d[r6+8]
	END
	SEQ 1, 32
	{r3-r0} = [r6++]
	r6 += -16
	END
/* 29 to 34: a jump; a branch not taken; a loop of 32 sums; a float condition true, false, on one instruction; a call and its return */
	SEQ 2, 24
	.rept 2
	goto 1f
	r0 += r8
1:
	.endr
	END
	SEQ 2, 24
	.rept 2
	if (r8 == 0) goto 1f
1:
	.endr
	END
	SEQ 1, 4
	r10 = 32
1:	r0 += r8
	if (--r10 != 0) goto 1b
	END
	SEQ 2, 16
	.rept 2
	iff (r5 > r4) {
	r0 = r1
	}
	.endr
	END
	SEQ 2, 16
	.rept 2
	iff (r4 > r5) {
	r0 = r1
	}
	.endr
	END
	SEQ 1, 24
	call 1f
	goto 2f
1:	rts
2:
	END
/* 35 to 38: the loop without a branch: 2 sums, 32, 64 (their number in a register), 32 times four float sums */
	SEQ 1, 8
	rep 2 {
	r0 += r8
	}
	END
	SEQ 1, 4, HIDE
	.rept 32
	r0 += r8
	.endr
	END
	SEQ 1, 4, SAME
	rep 32 {
	r0 += r8
	}
	END
	SEQ 1, 2, HIDE
	.rept 64
	r0 += r8
	.endr
	END
	SEQ 1, 2, SAME
	r10 = 64
	rep r10 {
	r0 += r8
	}
	END
	SEQ 1, 2
	rep 32 {
	r0 = r0 + r4 (f)
	r1 = r1 + r4 (f)
	r2 = r2 + r4 (f)
	r3 = r3 + r4 (f)
	}
	END
/* 39 to 46: two at once (#), each after the same two one by one (not shown, its result compared):
 * a float sum and a word read; a product and a word written; product-and-sum and a word read; a float sum and a word read in 32 bits */
	.macro TWO a, b, c, d, how=0
	SEQ 2, 16, HIDE
	\a
	\b
	\c
	\d
	END
	SEQ 2, 16, SAME
	\a #
	\b
	\c #
	\d
	END
	.endm
	TWO "r0 = r0 + r4 (f)", "r1 = [r6+4]", "r2 = r2 + r4 (f)", "r3 = [r6+12]"
	TWO "r0 = r0 * r5 (f)", "[r6+4] = r1", "r2 = r2 * r5 (f)", "[r6+12] = r3"
	TWO "r0 += r4 * r5 (f)", "r1 = [r6+4]", "r2 += r4 * r5 (f)", "r3 = [r6+12]"
	TWO "r0 = r0 + r4 (f)", "r1 = [r6+132]", "r2 = r2 + r4 (f)", "r3 = [r6+136]"
/* a float sum and two words read; a whole sum and a word read; a float sum and a product; a float sum and a whole one */
	TWO "r0 = r0 + r4 (f)", "r3_r2 = d[r6+8]", "r1 = r1 + r4 (f)", "r3_r2 = d[r6+16]"
	TWO "r0 += r8", "r1 = [r6+4]", "r2 += r8", "r3 = [r6+12]"
	TWO "r0 = r0 + r4 (f)", "r1 = r1 * r5 (f)", "r2 = r2 + r4 (f)", "r3 = r3 * r5 (f)"
	TWO "r0 = r0 + r4 (f)", "r1 += r8", "r2 = r2 + r4 (f)", "r3 += r8"
/* 47 to 50: number 5 half a word off; number 5 while the second core does the same; number 20 while it reads the same words, other ones */
	.macro FOURS how
	SEQ 4, 12, \how
	r0 = r0 + r4 (f)
	r1 = r1 + r4 (f)
	r2 = r2 + r4 (f)
	r3 = r3 + r4 (f)
	END
	.endm
	.macro READS how, copies=16
	SEQ 4, \copies, \how
	r0 = [r6+0]
	r1 = [r6+4]
	r2 = [r6+8]
	r3 = [r6+12]
	END
	.endm
	FOURS ODD
	FOURS BOTH
	READS BOTH
	READS APART
/* 51 to 53: number 5 from the flash window; words read from the window, in its cache; a line of the window not in it (32 bytes) */
	SEQ 48, 1, HERE
	.rept 12
	r0 = r0 + r4 (f)
	r1 = r1 + r4 (f)
	r2 = r2 + r4 (f)
	r3 = r3 + r4 (f)
	.endr
	goto r12
	END
	READS FLASH
	SEQ 1, 8, COLD
	r0 = [r6+0]
	r6 += 32
	END
/* (54 55, fw/cputest.c: product-and-sum as the product then the sum give it, times in 256; 1 if it rounds once only) */
	.balign 2
cpt_seq_end:
