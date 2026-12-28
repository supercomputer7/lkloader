// SPDX-License-Identifier: GPL-2.0-only
/*
 * vga=: an optional VESA graphics mode with a linear framebuffer, which the
 * kernel's simpledrm, vesadrm or vesafb can draw a console on.
 */
#include "fkload.h"

struct vbe_info {
	u32 signature;
	u16 version;
	u32 oem;
	u32 capabilities;
	u32 mode_list;		/* far pointer */
	u16 total_memory;	/* in 64 KiB units */
	u8  reserved[492];
} __attribute__((packed));

struct vbe_mode {
	u16 attributes;
	u8  win[14];
	u16 pitch;
	u16 width, height;
	u8  char_width, char_height;
	u8  planes, bpp, banks, memory_model, bank_size, image_pages;
	u8  reserved1;
	u8  color_fields[8];
	u8  direct_color;
	u32 framebuffer;
	u8  reserved2[212];
} __attribute__((packed));

_Static_assert(sizeof(struct vbe_info) == 512, "vbe_info");
_Static_assert(__builtin_offsetof(struct vbe_mode, framebuffer) == 40, "vbe_mode");
_Static_assert(sizeof(struct vbe_mode) == 256, "vbe_mode size");

static struct vbe_mode chosen;
static u16 chosen_number;
static u16 total_memory;

/* Reads a mode. True if it is direct color with a linear framebuffer. */
static bool get_mode(u16 number, struct vbe_mode *m)
{
	struct regs r;

	memset(m, 0, sizeof(*m));
	regs_init(&r);
	r.eax = 0x4f01;
	r.ecx = number;
	r.edi = (u32)m;
	intcall(0x10, &r);
	return (r.eax & 0xffff) == 0x004f &&
	       (m->attributes & 0x99) == 0x99 && m->framebuffer &&
	       (m->memory_model == 4 || m->memory_model == 6) && m->bpp >= 15;
}

/*
 * @spec is WIDTHxHEIGHT[xBPP], a mode number as in the kernel's vga= option
 * (VESA number + 0x200, such as 0x317 or 791), or "normal". Runs before
 * anything is loaded, so mistakes show up at once and the buffer is free.
 */
void vesa_select(const char *spec)
{
	struct vbe_info *info = (void *)buffer;
	struct vbe_mode *m = (void *)(buffer + sizeof(*info));
	u32 number = 0, width = 0, height = 0, bpp = 0;
	const char *p = spec;
	struct regs r;
	u16 seg, off, n;

	if ((p = skip_prefix(spec, "normal")) && !*p)
		return;

	p = spec;
	if (!parse_number(&p, &number))
		goto bad;
	if (*p == 'x') {
		width = number;
		number = 0;
		p++;
		if (!parse_number(&p, &height))
			goto bad;
		if (*p == 'x') {
			p++;
			if (!parse_number(&p, &bpp))
				goto bad;
		}
	} else if (number < 0x200 || number > 0x1fff) {
		goto bad;
	}
	if (*p)
		goto bad;

	memset(info, 0, sizeof(*info));
	info->signature = 0x32454256;	/* "VBE2" */
	regs_init(&r);
	r.eax = 0x4f00;
	r.edi = (u32)info;
	intcall(0x10, &r);
	if ((r.eax & 0xffff) != 0x004f || info->version < 0x0200)
		die("vga=%s: the video BIOS does not support VESA 2.0", spec);
	total_memory = info->total_memory;

	if (number) {
		chosen_number = number - 0x200;
		if (!get_mode(chosen_number, &chosen))
			die("vga=%s: the video BIOS has no such mode", spec);
		return;
	}

	/* Take the deepest mode of the right size. */
	seg = info->mode_list >> 16;
	off = info->mode_list;
	for (; (n = peek16(seg, off)) != 0xffff; off += 2) {
		if (get_mode(n, m) && m->width == width && m->height == height &&
		    (bpp ? m->bpp == bpp : m->bpp > chosen.bpp)) {
			chosen = *m;
			chosen_number = n;
		}
	}
	if (chosen_number)
		return;

	printf("Graphics modes of this video BIOS:\n");
	for (off = info->mode_list; (n = peek16(seg, off)) != 0xffff; off += 2)
		if (get_mode(n, m))
			printf(" %ux%ux%u", (u32)m->width, (u32)m->height, (u32)m->bpp);
	die("vga=%s: the video BIOS has no such mode", spec);
bad:
	die("vga=%s: expected WIDTHxHEIGHT[xBPP], a VESA mode number or normal", spec);
}

/* Switches to the chosen mode, if any. DOS messages are invisible after it. */
void vesa_enter(void)
{
	struct screen_info *si = &boot_params.screen_info;
	struct regs r;

	if (!chosen_number)
		return;
	regs_init(&r);
	r.eax = 0x4f02;
	r.ebx = chosen_number | 0x4000;	/* linear framebuffer */
	intcall(0x10, &r);
	if ((r.eax & 0xffff) != 0x004f)
		die("the video BIOS could not set VESA mode 0x%x", (u32)chosen_number);

	si->orig_video_isVGA = VIDEO_TYPE_VLFB;
	si->lfb_width = chosen.width;
	si->lfb_height = chosen.height;
	si->lfb_depth = chosen.bpp;
	si->lfb_base = chosen.framebuffer;
	si->lfb_size = total_memory;
	si->lfb_linelength = chosen.pitch;
	memcpy(si->color_fields, chosen.color_fields, sizeof(si->color_fields));
	si->pages = chosen.image_pages;
	si->vesa_attributes = chosen.attributes;
}
