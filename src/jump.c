// SPDX-License-Identifier: GPL-2.0-only
/*
 * Leaving DOS. In real mode the CPU can be switched to protected mode
 * directly. Under a memory manager such as JEMM386 it is in virtual-8086
 * mode, and the manager has to hand it over through VCPI (INT 67h, AH=DEh).
 */
#include "fkload.h"

void jump_real(void) __attribute__((noreturn));
void jump_vcpi(u32 vcpi_struct) __attribute__((noreturn));
extern char pm_entry[];
extern u32 patch_boot_params, patch_entry;

struct desc_ptr {
	u16 limit;
	u32 base;
} __attribute__((packed));

/* Selectors 0x10 and 0x18 are fixed by the boot protocol. */
static u64 gdt[7] __attribute__((aligned(16))) = {
	[1] = 0,			/* 0x08: TSS, for VCPI only */
	[2] = 0x00cf9a000000ffffull,	/* 0x10: flat 4 GiB code */
	[3] = 0x00cf92000000ffffull,	/* 0x18: flat 4 GiB data */
	/* 0x20..0x30 belong to the VCPI server */
};
struct desc_ptr gdt_desc, idt_desc;
u32 pm_entry_linear;
static u32 tss[26];

static struct {
	u32 cr3;
	u32 gdtr, idtr;		/* linear addresses of the descriptors */
	u16 ldtr, tr;
	u32 eip;
	u16 cs;
} __attribute__((packed)) vcpi_switch;

bool in_v86_mode(void)
{
	u32 msw;

	/* This program runs in 16-bit code, so PE means V86 mode. */
	asm("smswl %0" : "=r" (msw));
	return msw & 1;
}

/* AX = DExx; AH is 0 on success. */
static bool vcpi_call(u8 function, struct regs *r)
{
	r->eax = 0xde00 | function;
	intcall(0x67, r);
	return !(r->eax & 0xff00);
}

/* Checks early that jump_to_kernel() will be possible. */
void jump_check(void)
{
	struct regs r;
	u32 page;

	/* All 64 KiB must be below 640 KiB; the kernel sees no RAM above. */
	if (our_segment() >= 0x9000)
		die("do not load FKLOAD into upper memory");
	if (!in_v86_mode())
		return;

	regs_init(&r);
	if (!peek32(0, 0x67 * 4) || !vcpi_call(0x00, &r))
		die("the CPU is in virtual-8086 mode and the memory manager has no\n"
		    "VCPI to leave it. Run FKLOAD without EMM386, or outside Windows.");

	/* Paging goes off at the end, so our memory must not be remapped. */
	for (page = linear(0) >> 12; page <= linear((void *)0xffff) >> 12; page++) {
		regs_init(&r);
		r.ecx = page;
		if (!vcpi_call(0x06, &r) || (r.edx & ~0xfffu) != page << 12)
			die("the memory manager remapped conventional memory");
	}
}

static void prepare_vcpi(void)
{
	u32 aligned = (linear(buffer) + 0xfff) & ~0xfffu;
	u32 *directory = (u32 *)(aligned - linear(0));
	u32 *table = directory + 1024;
	u32 tss_base = linear(tss);
	struct regs r;

	/* The server fills in its part of the first 4 MiB and three descriptors. */
	memset(directory, 0, 0x2000);
	regs_init(&r);
	r.edi = (u32)table;
	r.esi = (u32)&gdt[4];
	if (!vcpi_call(0x01, &r))
		die("VCPI refused to describe its interface");
	directory[0] = (aligned + 0x1000) | 7;

	gdt[1] = 0x0000890000000000ull | (sizeof(tss) - 1) |
		 (u64)(tss_base & 0xffffff) << 16;

	vcpi_switch.cr3 = aligned;
	vcpi_switch.gdtr = linear(&gdt_desc);
	vcpi_switch.idtr = linear(&idt_desc);
	vcpi_switch.ldtr = 0;
	vcpi_switch.tr = 0x08;
	vcpi_switch.eip = pm_entry_linear;
	vcpi_switch.cs = 0x10;
}

void jump_to_kernel(u32 entry)
{
	bool v86 = in_v86_mode();

	patch_boot_params = linear(&boot_params);
	patch_entry = entry;
	pm_entry_linear = linear(pm_entry);
	gdt_desc.limit = sizeof(gdt) - 1;
	gdt_desc.base = linear(gdt);
	/* An empty IDT: nothing may interrupt us until the kernel has its own. */
	if (v86)
		prepare_vcpi();

	vesa_enter();

	asm volatile("cli");
	outb(0x80, 0x70);	/* NMI off */
	outb(0x00, 0xf0);	/* clear a pending FPU error */
	outb(0x00, 0xf1);
	outb(0xff, 0xa1);	/* mask all IRQs */
	outb(0xfb, 0x21);

	if (v86)
		jump_vcpi(linear(&vcpi_switch));
	jump_real();
}
