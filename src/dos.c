// SPDX-License-Identifier: GPL-2.0-only
/* DOS services (INT 21h) */
#include "fkload.h"

static bool dos_call(struct regs *r)
{
	intcall(0x21, r);
	return !(r->flags & CARRY);
}

static void set_vector(u8 number, void (*handler)(void))
{
	struct regs r;

	regs_init(&r);
	r.eax = 0x2500 | number;
	r.edx = (u32)handler;
	dos_call(&r);
}

/* DOS puts both vectors back when we exit. */
void dos_init(void)
{
	set_vector(0x23, int23_handler);
	set_vector(0x24, int24_handler);
}

/* Write out disk buffers, including those of caches such as LBACACHE. */
void dos_flush_disks(void)
{
	struct regs r;

	regs_init(&r);
	r.eax = 0x0d00;
	dos_call(&r);
}

void dos_seek(int fd, u32 pos)
{
	struct regs r;

	regs_init(&r);
	r.eax = 0x4200;
	r.ebx = fd;
	r.ecx = pos >> 16;
	r.edx = pos & 0xffff;
	if (!dos_call(&r))
		die("seek failed, DOS error %u", r.eax & 0xffff);
}

int dos_open(const char *name, u32 *size)
{
	struct regs r;
	int fd;

	regs_init(&r);
	r.eax = 0x3d00;
	r.edx = (u32)name;
	if (!dos_call(&r)) {
		u16 err = r.eax;

		if (err == 2 || err == 3)
			die("%s: not found", name);
		die("%s: cannot open, DOS error %u", name, (u32)err);
	}
	fd = r.eax & 0xffff;

	regs_init(&r);
	r.eax = 0x4202;
	r.ebx = fd;
	if (!dos_call(&r))
		die("%s: seek failed", name);
	*size = (r.edx << 16) | (r.eax & 0xffff);
	dos_seek(fd, 0);
	return fd;
}

unsigned dos_read(int fd, void *buf, unsigned len)
{
	struct regs r;

	regs_init(&r);
	r.eax = 0x3f00;
	r.ebx = fd;
	r.ecx = len;
	r.edx = (u32)buf;
	if (!dos_call(&r))
		die("read failed, DOS error %u", r.eax & 0xffff);
	return r.eax & 0xffff;
}

void dos_close(int fd)
{
	struct regs r;

	regs_init(&r);
	r.eax = 0x3e00;
	r.ebx = fd;
	dos_call(&r);
}
