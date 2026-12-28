// SPDX-License-Identifier: GPL-2.0-only
/*
 * Extended memory, through the XMS 3.0 driver (HIMEMX, JEMMEX, ...).
 *
 * FKLOAD takes the largest free block, locks it to learn its physical
 * address, and puts everything where the kernel wants it inside that block.
 * So nothing that DOS, a disk cache or a RAM disk uses is ever overwritten,
 * and nothing has to move after loading.
 */
#include "fkload.h"

static u32 xms_entry;
static u16 handle;
static bool allocated, locked, a20_enabled;
static u32 block_base;

/* Returns AX, which is 1 for success in most functions. */
static u16 xms_call(u8 function, struct regs *r)
{
	r->eax = function << 8;
	farcall(xms_entry, r);
	return r->eax;
}

void xms_init(void)
{
	struct regs r;

	regs_init(&r);
	r.eax = 0x4300;
	intcall(0x2f, &r);
	if ((r.eax & 0xff) != 0x80)
		die("no XMS driver; load HIMEMX.EXE or JEMMEX.EXE in FDCONFIG.SYS");

	regs_init(&r);
	r.eax = 0x4310;
	intcall(0x2f, &r);
	xms_entry = ((u32)r.es << 16) | (r.ebx & 0xffff);

	regs_init(&r);
	if (xms_call(0x00, &r) < 0x0300)
		die("the XMS driver is older than version 3.0; use HIMEMX.EXE");

	regs_init(&r);
	if (xms_call(0x05, &r) != 1)
		die("cannot enable the A20 line");
	a20_enabled = true;
}

void xms_alloc_largest(struct xms_block *block)
{
	struct regs r;
	u32 kib;

	regs_init(&r);
	xms_call(0x88, &r);
	kib = r.eax;		/* 88h returns the size in all of EAX */
	if (!kib)
		die("no free extended memory");

	regs_init(&r);
	r.edx = kib;
	if (xms_call(0x89, &r) != 1)
		die("cannot allocate %u KiB of extended memory", kib);
	handle = r.edx;
	allocated = true;

	regs_init(&r);
	r.edx = handle;
	if (xms_call(0x0c, &r) != 1)
		die("cannot lock extended memory");
	locked = true;

	block_base = (r.edx << 16) | (r.ebx & 0xffff);
	block->base = block_base;
	if (kib > (0xfffff000 - block_base) >> 10)
		block->end = 0xfffff000;
	else
		block->end = block_base + (kib << 10);
}

/* Copies to a physical address in the block. XMS needs an even length. */
void xms_write(u32 phys, const void *src, u32 len)
{
	struct {
		u32 len;
		u16 src_handle;
		u32 src;
		u16 dst_handle;
		u32 dst;
	} __attribute__((packed)) move;
	struct regs r;

	move.len = (len + 1) & ~1;
	move.src_handle = 0;		/* a real-mode far pointer */
	move.src = far_ptr(src);
	move.dst_handle = handle;
	move.dst = phys - block_base;

	regs_init(&r);
	r.esi = (u32)&move;
	if (xms_call(0x0b, &r) != 1)
		die("copy to extended memory failed, XMS error %x", r.ebx & 0xff);
}

void xms_release(void)
{
	struct regs r;

	regs_init(&r);
	r.edx = handle;
	if (locked)
		xms_call(0x0d, &r);
	regs_init(&r);
	r.edx = handle;
	if (allocated)
		xms_call(0x0a, &r);
	regs_init(&r);
	if (a20_enabled)
		xms_call(0x06, &r);
	locked = allocated = a20_enabled = false;
}
