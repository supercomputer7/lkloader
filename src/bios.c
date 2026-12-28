// SPDX-License-Identifier: GPL-2.0-only
/*
 * What the kernel's own 16-bit setup code would ask the BIOS. FKLOAD skips
 * that code and enters the kernel in 32-bit mode, so it asks instead.
 */
#include "fkload.h"

#define SMAP 0x534d4150

void read_e820(void)
{
	struct e820_entry *e = boot_params.e820_table;
	int n = 0;
	struct regs r;

	regs_init(&r);
	do {
		r.eax = 0xe820;
		r.ecx = sizeof(*e);
		r.edx = SMAP;
		r.edi = (u32)&e[n];
		r.es = our_segment();
		intcall(0x15, &r);
		if ((r.flags & CARRY) || r.eax != SMAP)
			break;
		if (e[n].size)
			n++;
	} while (r.ebx && n < E820_MAX);

	if (!n)
		die("the BIOS does not report a memory map (INT 15h E820h)");
	boot_params.e820_entries = n;
}

bool is_ram(u32 start, u32 end)
{
	u64 pos = start;
	int i;

	/* A range may span several entries, listed in any order. */
again:
	if (pos >= end)
		return true;
	for (i = 0; i < boot_params.e820_entries; i++) {
		struct e820_entry *e = &boot_params.e820_table[i];

		if (e->type == E820_RAM && e->addr <= pos && pos < e->addr + e->size) {
			pos = e->addr + e->size;
			goto again;
		}
	}
	return false;
}

/* Tell the kernel about the text screen, as vgacon needs it. */
void read_text_screen(void)
{
	struct screen_info *si = &boot_params.screen_info;
	struct regs r;
	u8 mode;

	regs_init(&r);
	r.eax = 0x0200;
	intcall(0x16, &r);
	boot_params.kbd_status = r.eax;

	regs_init(&r);
	r.eax = 0x0f00;
	intcall(0x10, &r);
	mode = r.eax & 0x7f;
	if (mode != 2 && mode != 3 && mode != 7) {
		regs_init(&r);
		r.eax = 0x0003;
		intcall(0x10, &r);
		regs_init(&r);
		r.eax = 0x0f00;
		intcall(0x10, &r);
	}
	si->orig_video_mode = r.eax & 0x7f;
	si->orig_video_cols = r.eax >> 8;
	si->orig_video_page = (r.ebx >> 8) & 0xff;

	regs_init(&r);
	r.eax = 0x0300;
	r.ebx = si->orig_video_page << 8;
	intcall(0x10, &r);
	si->orig_x = r.edx;
	si->orig_y = r.edx >> 8;

	regs_init(&r);
	r.eax = 0x1200;
	r.ebx = 0x10;
	intcall(0x10, &r);
	si->orig_video_ega_bx = r.ebx;

	regs_init(&r);
	r.eax = 0x1a00;
	intcall(0x10, &r);
	si->orig_video_isVGA = (r.eax & 0xff) == 0x1a;

	si->orig_video_lines = peek8(0x40, 0x84) + 1;
	si->orig_video_points = peek16(0x40, 0x85);
}

static void cpuid(u32 leaf, u32 *eax, u32 *edx)
{
	u32 ebx, ecx;

	asm volatile("cpuid" : "=a" (*eax), "=b" (ebx), "=c" (ecx), "=d" (*edx)
		     : "a" (leaf));
}

/* The kernel would just stop without a word. */
void check_long_mode(void)
{
	u32 before, after, eax, edx;

	/* CPUID exists if the ID flag can be changed. */
	asm volatile("pushfl; popl %0; movl %0, %1; xorl $0x200000, %1;"
		     "pushl %1; popfl; pushfl; popl %1; pushl %0; popfl"
		     : "=&r" (before), "=&r" (after));
	if ((before ^ after) & 0x200000) {
		cpuid(0x80000000, &eax, &edx);
		if (eax >= 0x80000001 && eax < 0x80010000) {
			cpuid(0x80000001, &eax, &edx);
			if (edx & (1u << 29))
				return;
		}
	}
	die("this CPU has no 64-bit mode, which an x86-64 kernel needs");
}
