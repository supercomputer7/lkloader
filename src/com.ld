/* SPDX-License-Identifier: GPL-2.0-only */
/* A DOS .COM file: one 64 KiB segment, loaded at offset 0x100. */
OUTPUT_FORMAT("elf32-i386")
OUTPUT_ARCH(i386)
ENTRY(_start)
SECTIONS
{
	. = 0x100;
	.text : { *(.start) *(.text .text.*) }
	.rodata : { *(.rodata .rodata.*) }
	.data : { *(.data .data.*) }
	.bss (NOLOAD) : {
		__bss_start = .;
		*(.bss .bss.* COMMON)
		__bss_end = .;
	}
	/* Whatever is left above this is the stack. */
	__stack_limit = __bss_end + 0x1000;
	/DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame) }
}
ASSERT(__stack_limit < 0xfff0, "FKLOAD.COM does not fit in 64 KiB")
