// SPDX-License-Identifier: GPL-2.0-only
#include "fkload.h"

void *memcpy(void *dst, const void *src, size_t n)
{
	void *d = dst;

	asm volatile("rep movsb" : "+D" (d), "+S" (src), "+c" (n) : : "memory");
	return dst;
}

void *memset(void *dst, int c, size_t n)
{
	void *d = dst;

	asm volatile("rep stosb" : "+D" (d), "+c" (n) : "a" (c) : "memory");
	return dst;
}

size_t strlen(const char *s)
{
	size_t n = 0;

	while (s[n])
		n++;
	return n;
}

/* Returns what follows @prefix in @s, or NULL if @s does not start with it. */
const char *skip_prefix(const char *s, const char *prefix)
{
	while (*prefix)
		if (*s++ != *prefix++)
			return NULL;
	return s;
}

/* Decimal or 0x hexadecimal. Moves *s past the number. */
bool parse_number(const char **s, u32 *value)
{
	const char *p = *s;
	u32 base = 10, n = 0;
	bool any = false;

	if (p[0] == '0' && (p[1] | 0x20) == 'x') {
		base = 16;
		p += 2;
	}
	for (;; p++) {
		u8 c = *p | 0x20;
		u32 digit;

		if (*p >= '0' && *p <= '9')
			digit = *p - '0';
		else if (base == 16 && c >= 'a' && c <= 'f')
			digit = c - 'a' + 10;
		else
			break;
		if (n > (0xffffffff - digit) / base)
			return false;
		n = n * base + digit;
		any = true;
	}
	*s = p;
	*value = n;
	return any;
}

static void put_char(char c)
{
	struct regs r;

	if (c == '\n')
		put_char('\r');
	regs_init(&r);
	r.eax = 0x0200;
	r.edx = (u8)c;
	intcall(0x21, &r);
}

static void put_number(u32 n, u32 base, int width)
{
	char digits[12];
	int i = 0;

	do {
		digits[i++] = "0123456789abcdef"[n % base];
		n /= base;
	} while (n);
	while (width-- > i)
		put_char('0');
	while (i)
		put_char(digits[--i]);
}

/* %s, %c, %u, %x, and %08x for addresses */
static void vprintf(const char *fmt, va_list ap)
{
	for (; *fmt; fmt++) {
		int width = 0;

		if (*fmt != '%') {
			put_char(*fmt);
			continue;
		}
		fmt++;
		if (*fmt == '0') {
			width = fmt[1] - '0';
			fmt += 2;
		}
		switch (*fmt) {
		case 's': {
			const char *s = va_arg(ap, const char *);

			while (*s)
				put_char(*s++);
			break;
		}
		case 'c':
			put_char(va_arg(ap, int));
			break;
		case 'u':
			put_number(va_arg(ap, u32), 10, width);
			break;
		case 'x':
			put_number(va_arg(ap, u32), 16, width);
			break;
		default:
			put_char(*fmt);
		}
	}
}

void printf(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
}

void die(const char *fmt, ...)
{
	struct regs r;
	va_list ap;

	printf("\nFKLOAD: ");
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");

	xms_release();
	regs_init(&r);
	r.eax = 0x4c01;
	intcall(0x21, &r);
	__builtin_unreachable();
}

void regs_init(struct regs *r)
{
	memset(r, 0, sizeof(*r));
	r->ds = r->es = our_segment();
}

#define PEEK(bits, suffix, reg)						\
u##bits peek##bits(u16 seg, u16 off)					\
{									\
	u##bits v;							\
									\
	asm volatile("movw %1, %%fs; mov" suffix " %%fs:(%2), %0"	\
		     : reg (v) : "r" (seg), "r" ((u32)off));		\
	return v;							\
}
PEEK(8, "b", "=q")
PEEK(16, "w", "=r")
PEEK(32, "l", "=r")
