/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * .COM entry point, and the glue for calling DOS, the BIOS and the XMS driver.
 *
 * C code is built with gcc -m16: real-mode code that uses 32-bit registers,
 * called with regparm(3) and 32-bit return addresses (calll/retl).
 */
	.code16
	.section .start, "ax"
	.globl	_start
_start:
	cld
	/* The NT flag is stuck at 0 on a 286 and at 1 on an 8086. */
	pushfw
	popw	%ax
	orb	$0x40, %ah
	pushw	%ax
	popfw
	pushfw
	popw	%ax
	testb	$0x40, %ah
	jz	old_cpu
	andb	$0xbf, %ah
	pushw	%ax
	popfw
	pushfw
	popw	%ax
	testb	$0x40, %ah
	jnz	old_cpu

	/* DOS sets SP to the end of our segment, less if memory is short. */
	cmpw	$__stack_limit, %sp
	jb	low_memory

	movw	$__bss_start, %di
	movw	$__bss_end, %cx
	subw	%di, %cx
	xorw	%ax, %ax
	rep stosb

	movzwl	%sp, %esp	/* gcc addresses the stack through %esp */
	calll	main
	movb	$0x4c, %ah
	int	$0x21

old_cpu:
	movw	$msg_cpu, %dx
	jmp	1f
low_memory:
	movw	$msg_mem, %dx
1:	movb	$0x09, %ah
	int	$0x21
	movw	$0x4c01, %ax
	int	$0x21

msg_cpu: .ascii	"FKLOAD: this needs an x86-64 CPU.\r\n$"
msg_mem: .ascii	"FKLOAD: not enough conventional memory.\r\n$"

/*
 * Load the registers from the struct regs at %edx, run \insn, store them back.
 * Offsets match struct regs in fkload.h. Not reentrant.
 */
	.macro	CALL_WITH_REGS insn:vararg
	pushal
	pushw	%ds
	pushw	%es
	movw	%dx, regs_ptr
	movw	%dx, %bx
	pushw	30(%bx)
	pushw	28(%bx)
	movl	(%bx), %eax
	movl	8(%bx), %ecx
	movl	12(%bx), %edx
	movl	16(%bx), %esi
	movl	20(%bx), %edi
	movl	24(%bx), %ebp
	movl	4(%bx), %ebx
	popw	%ds
	popw	%es
	\insn
	movl	%ebx, %cs:saved_ebx
	movw	%cs:regs_ptr, %bx
	movl	%eax, %cs:(%bx)
	movl	%ecx, %cs:8(%bx)
	movl	%edx, %cs:12(%bx)
	movl	%esi, %cs:16(%bx)
	movl	%edi, %cs:20(%bx)
	movl	%ebp, %cs:24(%bx)
	movw	%ds, %cs:28(%bx)
	movw	%es, %cs:30(%bx)
	pushfw
	popw	%cs:32(%bx)
	movl	%cs:saved_ebx, %eax
	movl	%eax, %cs:4(%bx)
	popw	%es
	popw	%ds
	popal
	cld
	retl
	.endm

	.text
/* void intcall(int number, struct regs *r) */
	.globl	intcall
intcall:
	movb	%al, 1f+1
	jmp	2f		/* discard the prefetched instruction */
2:	CALL_WITH_REGS 1: int $0

/* void farcall(u32 far_ptr, struct regs *r) */
	.globl	farcall
farcall:
	movl	%eax, far_target
	CALL_WITH_REGS lcallw *%cs:far_target

/* Ctrl-C: remember it and carry on, so the XMS block can be freed. */
	.globl	int23_handler
int23_handler:
	movb	$1, %cs:break_flag
	iretw

/* Critical error: fail the call instead of asking "Abort, Retry, Fail?". */
	.globl	int24_handler
int24_handler:
	movb	$3, %al
	iretw

	.data
	.balign	4
far_target:	.long 0
saved_ebx:	.long 0
regs_ptr:	.word 0
	.globl	break_flag
break_flag:	.byte 0

	.section .note.GNU-stack, "", @progbits
