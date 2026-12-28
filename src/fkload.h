/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef FKLOAD_H
#define FKLOAD_H

#include "bootparam.h"
#include "types.h"

/* start.S; the offsets are known to CALL_WITH_REGS there */
struct regs {
	u32 eax, ebx, ecx, edx, esi, edi, ebp;
	u16 ds, es;
	u16 flags;
};
#define CARRY 1

void intcall(int number, struct regs *r);
void farcall(u32 far_ptr, struct regs *r);
extern volatile u8 break_flag;
void int23_handler(void);
void int24_handler(void);

static inline u16 our_segment(void)
{
	u16 seg;

	asm("movw %%ds, %0" : "=rm" (seg));
	return seg;
}

/* A .COM file has one segment, so a pointer is an offset into it. */
static inline u32 linear(const void *p)
{
	return ((u32)our_segment() << 4) + (u32)p;
}

static inline u32 far_ptr(const void *p)
{
	return ((u32)our_segment() << 16) | (u16)(u32)p;
}

static inline void outb(u8 value, u16 port)
{
	asm volatile("outb %0, %1; outb %%al, $0x80" : : "a" (value), "Nd" (port));
}

u8 peek8(u16 seg, u16 off);
u16 peek16(u16 seg, u16 off);
u32 peek32(u16 seg, u16 off);

/* util.c */
void *memcpy(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
size_t strlen(const char *s);
const char *skip_prefix(const char *s, const char *prefix);
bool parse_number(const char **s, u32 *value);
void printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void regs_init(struct regs *r);

/* dos.c: every failure ends in die() */
void die(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));
void dos_init(void);
void dos_flush_disks(void);
int dos_open(const char *name, u32 *size);
void dos_seek(int fd, u32 pos);
unsigned dos_read(int fd, void *buf, unsigned len);
void dos_close(int fd);

/* xms.c */
struct xms_block {
	u32 base, end;		/* physical addresses */
};
void xms_init(void);
void xms_alloc_largest(struct xms_block *block);
void xms_write(u32 phys, const void *src, u32 len);
void xms_release(void);

/* bios.c */
void read_e820(void);
bool is_ram(u32 start, u32 end);
void read_text_screen(void);
void check_long_mode(void);

/* vesa.c */
void vesa_select(const char *spec);
void vesa_enter(void);

/* jump.c */
bool in_v86_mode(void);
void jump_check(void);
void jump_to_kernel(u32 entry) __attribute__((noreturn));

/* main.c */
extern struct boot_params boot_params;
/* File data on its way to XMS, and scratch space before and after loading. */
#define BUFFER_SIZE 0x8000
extern u8 buffer[BUFFER_SIZE];

#endif
