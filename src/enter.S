/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * The way out of DOS: to 32-bit protected mode without paging, then to the
 * kernel's 32-bit entry point. See "32-bit Boot Protocol" in the kernel's
 * Documentation/arch/x86/boot.rst for the state it expects.
 *
 * The addresses are patched into the code because after the switch no data
 * segment or register is certain until pm_entry has set it.
 */
	.code16
	.text

/* void jump_real(void): the CPU is in real mode. */
	.globl	jump_real
jump_real:
	cli
	lgdtl	gdt_desc
	lidtl	idt_desc
	pushl	$0x10
	pushl	pm_entry_linear
	movl	%cr0, %eax
	orb	$1, %al
	movl	%eax, %cr0
	lretl

/* void jump_vcpi(u32 linear_of_switch_struct): the CPU is in V86 mode. */
	.globl	jump_vcpi
jump_vcpi:
	cli
	movl	%eax, %esi
	movw	$0xde0c, %ax
	int	$0x67
	hlt			/* DE0C does not return */

	.code32
	.globl	pm_entry
pm_entry:
	movl	$0x18, %eax
	movl	%eax, %ds
	movl	%eax, %es
	movl	%eax, %fs
	movl	%eax, %gs
	movl	%eax, %ss

	/* Leave the paging set up for VCPI. This page is identity mapped. */
	movl	%cr0, %eax
	andl	$0x7fffffff, %eax
	movl	%eax, %cr0
	jmp	1f
1:	xorl	%eax, %eax
	movl	%eax, %cr3
	movl	%eax, %cr4
	movl	%eax, %dr7

	.byte	0xbe		/* movl $boot_params, %esi */
	.globl	patch_boot_params
patch_boot_params: .long 0
	.byte	0xb8		/* movl $entry, %eax */
	.globl	patch_entry
patch_entry:	.long 0
	leal	0x1e8(%esi), %esp	/* boot_params.scratch, as a tiny stack */
	xorl	%ebx, %ebx
	xorl	%ebp, %ebp
	xorl	%edi, %edi
	jmp	*%eax

	.section .note.GNU-stack, "", @progbits
