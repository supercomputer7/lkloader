// SPDX-License-Identifier: GPL-2.0-only
/*
 * FKLOAD: boots an x86-64 Linux kernel from DOS.
 *
 * The kernel file is a small 16-bit part (setup) followed by the protected
 * mode kernel. FKLOAD only reads the header of the first part, loads the
 * second part and the initrd to extended memory, and enters the kernel with
 * the 32-bit boot protocol.
 */
#include "fkload.h"

#define MIN_PROTOCOL	0x020c		/* Linux 3.8, first with xloadflags */
#define MAX_INITRDS	8
#define PAGE		4096u

struct boot_params boot_params __attribute__((aligned(16)));
u8 buffer[BUFFER_SIZE] __attribute__((aligned(16)));

static char args[4096];			/* expanded command line of FKLOAD */
static unsigned args_len;
static char cmdline[4096];		/* for the kernel */
static unsigned cmdline_len;

static char *kernel_name;
static char *initrd_names[MAX_INITRDS];
static int initrd_count;
static const char *vga_mode;
static u32 memory_limit = 0xffffffff;	/* mem= */
static bool dry_run;

static const char usage[] =
	"FKLOAD " VERSION " - boots an x86-64 Linux kernel from DOS\n"
	"\n"
	"FKLOAD [/N] kernel [initrd=file[,file...]] [vga=mode] [kernel parameters]\n"
	"FKLOAD [/N] @file [more parameters]\n"
	"\n"
	"  @file   Read arguments from a text file. DOS limits a command line to\n"
	"          126 characters; a file may have up to 4000, on any number of\n"
	"          lines. Lines that start with # are comments.\n"
	"  vga=    WIDTHxHEIGHT[xBPP], a VESA mode number + 0x200, or normal.\n"
	"  /N      Load everything and show where it went, but do not boot.\n";

/* ---- arguments ---- */

static bool is_space(char c)
{
	return c && (u8)c <= ' ';
}

static void add_arg_char(char c)
{
	if (args_len >= sizeof(args) - 1)
		die("the arguments are too long");
	args[args_len++] = c;
}

static void add_arg_file(const char *name)
{
	bool comment = false, line_start = true;
	u32 size;
	int fd = dos_open(name, &size);
	unsigned i, n;

	if (size > BUFFER_SIZE)
		die("%s: too large for an argument file", name);
	n = dos_read(fd, buffer, BUFFER_SIZE);
	dos_close(fd);

	for (i = 0; i < n && buffer[i] != 0x1a; i++) {	/* Ctrl-Z ends a DOS text */
		char c = buffer[i];

		if (c == '\n' || c == '\r') {
			comment = false;
			line_start = true;
			c = ' ';
		} else if (line_start && c == '#') {
			comment = true;
		} else if (!is_space(c)) {
			line_start = false;
		}
		if (!comment)
			add_arg_char(c ? c : ' ');
	}
	add_arg_char(' ');
}

/*
 * Cuts the next word off *p. Double quotes protect spaces and stay in the
 * word, because the kernel understands them too.
 */
static char *next_word(char **p)
{
	char *s = *p, *word;
	bool quoted = false;

	while (is_space(*s))
		s++;
	if (!*s)
		return NULL;
	word = s;
	for (; *s && (quoted || !is_space(*s)); s++)
		if (*s == '"')
			quoted = !quoted;
	if (*s)
		*s++ = 0;
	*p = s;
	return word;
}

static void add_initrds(char *names)
{
	while (*names) {
		if (initrd_count == MAX_INITRDS)
			die("more than %u initrd files", (u32)MAX_INITRDS);
		initrd_names[initrd_count++] = names;
		while (*names && *names != ',')
			names++;
		if (*names)
			*names++ = 0;
	}
}

static void parse_mem(const char *value)
{
	u32 n;
	int shift = 0;

	if (!parse_number(&value, &n))
		return;			/* mem=nopentium */
	switch (*value | 0x20) {
	case 'g': shift = 30; break;
	case 'm': shift = 20; break;
	case 'k': shift = 10; break;
	}
	if (n <= 0xffffffff >> shift)	/* 4 GiB or more is no limit to us */
		memory_limit = n << shift;
}

static void add_kernel_parameter(const char *word)
{
	unsigned len = strlen(word);

	if (cmdline_len + len + 2 > sizeof(cmdline))
		die("the kernel command line is too long");
	if (cmdline_len)
		cmdline[cmdline_len++] = ' ';
	memcpy(cmdline + cmdline_len, word, len + 1);
	cmdline_len += len;
}

static void parse_args(void)
{
	static char tail[128];
	const u8 *psp = (const u8 *)0x80;	/* length, then the text */
	char *p = tail, *word;
	unsigned len;

	asm("" : "+r" (psp));		/* hide the constant address from gcc */
	len = psp[0] < 127 ? psp[0] : 127;
	memcpy(tail, psp + 1, len);

	while ((word = next_word(&p))) {
		if (word[0] == '@') {
			add_arg_file(word + 1);
			continue;
		}
		while (*word)
			add_arg_char(*word++);
		add_arg_char(' ');
	}

	p = args;
	while ((word = next_word(&p))) {
		const char *value;

		if (!kernel_name) {
			if (word[0] != '/' || word[2])
				kernel_name = word;
			else if ((word[1] | 0x20) == 'n')
				dry_run = true;
			else if (word[1] == '?' || (word[1] | 0x20) == 'h')
				break;
			else
				die("unknown option %s; try FKLOAD /?", word);
		} else if ((value = skip_prefix(word, "initrd="))) {
			add_initrds((char *)value);
		} else if ((value = skip_prefix(word, "vga="))) {
			vga_mode = value;
		} else {
			if ((value = skip_prefix(word, "mem=")))
				parse_mem(value);
			if ((value = skip_prefix(word, "quiet")) && !*value)
				boot_params.hdr.loadflags |= QUIET_FLAG;
			add_kernel_parameter(word);
		}
	}
}

/* ---- loading ---- */

/* Copies the rest of @fd to @phys, padded with zeros to 4 bytes. */
static void load_file(const char *name, int fd, u32 phys, u32 size)
{
	u32 done = 0;

	printf("Loading %s, %u KiB ", name, (size + 1023) >> 10);
	while (done < size) {
		u32 want = size - done;
		unsigned n;

		if (want > BUFFER_SIZE)
			want = BUFFER_SIZE;
		n = dos_read(fd, buffer, want);
		if (n != want)
			die("%s: unexpected end of file", name);
		while (n & 3)
			buffer[n++] = 0;
		xms_write(phys + done, buffer, n);
		done += want;
		if (!(done & 0xfffff))
			printf(".");	/* one per MiB */
		if (break_flag)
			die("interrupted");
	}
	printf("\n");
	dos_close(fd);
}

/* Reads and checks the setup header. Returns the size of the 16-bit part. */
static u32 read_header(int fd, u32 file_size)
{
	struct setup_header *hdr = &boot_params.hdr;
	const struct boot_params *image = (void *)buffer;
	u8 our_flags = hdr->loadflags;
	u32 end, setup_size;

	memset(buffer, 0, 1024);
	dos_read(fd, buffer, 1024);
	if (image->hdr.boot_flag != 0xaa55 || image->hdr.header != HDR_MAGIC)
		die("%s: not a Linux kernel image (bzImage)", kernel_name);

	end = 0x202 + buffer[0x201];
	if (end > HDR_MAX_END)
		end = HDR_MAX_END;
	memcpy(hdr, buffer + HDR_OFFSET, end - HDR_OFFSET);

	if (hdr->version < MIN_PROTOCOL)
		die("%s: boot protocol %u.%u is too old, need 2.12 (Linux 3.8)",
		    kernel_name, (u32)hdr->version >> 8, (u32)hdr->version & 0xff);
	if (!(hdr->xloadflags & XLF_KERNEL_64))
		die("%s: not an x86-64 kernel", kernel_name);

	setup_size = ((hdr->setup_sects ? hdr->setup_sects : 4) + 1) * 512u;
	if (file_size <= setup_size ||
	    ((file_size - setup_size + 15) >> 4) < hdr->syssize)
		die("%s: the file is truncated", kernel_name);
	if (cmdline_len > hdr->cmdline_size)
		die("the kernel accepts only %u characters of command line",
		    hdr->cmdline_size);

	hdr->loadflags |= our_flags;
	hdr->type_of_loader = 0xff;		/* no assigned ID */
	return setup_size;
}

static void print_version(int fd)
{
	/* The offset is relative to 0x200; the string is human readable. */
	dos_seek(fd, boot_params.hdr.kernel_version + 0x200u);
	memset(buffer, 0, 256);
	dos_read(fd, buffer, 255);
	if (boot_params.hdr.kernel_version)
		printf("Linux %s\n", (char *)buffer);
}

static u32 align_up(u32 n, u32 align)
{
	return (n + align - 1) & ~(align - 1);
}

/*
 * Picks the address at which the kernel will also run, so it need not move
 * itself over something else. It needs init_size bytes from there on.
 */
static u32 place_kernel(const struct xms_block *block, u32 *end, u32 size)
{
	const struct setup_header *hdr = &boot_params.hdr;
	u32 window = align_up(hdr->init_size > size ? hdr->init_size : size, PAGE);
	u32 load = hdr->pref_address;

	if (load < block->base) {
		if (!hdr->relocatable_kernel)
			die("this kernel is not relocatable and must run at %08x,\n"
			    "but free extended memory starts at %08x", load, block->base);
		load = align_up(block->base, hdr->kernel_alignment);
	}
	if (load < block->base || load >= block->end || window > block->end - load)
		die("not enough memory: the kernel needs %u MiB at %08x, but free\n"
		    "extended memory is %08x-%08x", (window >> 20) + 1, load,
		    block->base, block->end);
	*end = load + window;
	return load;
}

/* As high as possible, to stay out of the kernel's way. */
static u32 place_initrd(const struct xms_block *block, u32 kernel_end, u32 size)
{
	u32 top = block->end;
	u32 max = boot_params.hdr.initrd_addr_max;

	if (max < top)
		top = max + 1;
	if (memory_limit < top)
		top = memory_limit;
	if (top < kernel_end || size > top - kernel_end ||
	    ((top - size) & ~(PAGE - 1)) < kernel_end)
		die("not enough memory for an initrd of %u KiB", size >> 10);
	return (top - size) & ~(PAGE - 1);
}

int main(void)
{
	struct setup_header *hdr = &boot_params.hdr;
	int kernel_fd, initrd_fd[MAX_INITRDS];
	u32 file_size, setup_size, kernel_size;
	u32 initrd_file_size[MAX_INITRDS], initrd_size = 0;
	u32 kernel, kernel_end, initrd = 0, pos;
	struct xms_block block;
	int i;

	dos_init();
	parse_args();
	if (!kernel_name) {
		printf("%s", usage);
		return 1;
	}

	/* Find every problem we can before the slow part. */
	check_long_mode();
	jump_check();
	xms_init();
	read_e820();
	if (vga_mode)
		vesa_select(vga_mode);

	kernel_fd = dos_open(kernel_name, &file_size);
	setup_size = read_header(kernel_fd, file_size);
	kernel_size = file_size - setup_size;
	print_version(kernel_fd);
	for (i = 0; i < initrd_count; i++) {
		initrd_fd[i] = dos_open(initrd_names[i], &initrd_file_size[i]);
		if (initrd_file_size[i] > 0x7ffffff0 - initrd_size)
			die("the initrd files are too large");
		initrd_size += align_up(initrd_file_size[i], 4);
	}

	xms_alloc_largest(&block);
	kernel = place_kernel(&block, &kernel_end, kernel_size);
	if (initrd_size)
		initrd = place_initrd(&block, kernel_end, initrd_size);
	if (!is_ram(kernel, kernel_end) ||
	    (initrd_size && !is_ram(initrd, initrd + initrd_size)))
		die("the XMS driver and the BIOS disagree about where memory is");

	dos_seek(kernel_fd, setup_size);
	load_file(kernel_name, kernel_fd, kernel, kernel_size);
	pos = initrd;
	for (i = 0; i < initrd_count; i++) {
		load_file(initrd_names[i], initrd_fd[i], pos, initrd_file_size[i]);
		pos += align_up(initrd_file_size[i], 4);
	}

	hdr->code32_start = kernel;
	hdr->ramdisk_image = initrd;
	hdr->ramdisk_size = initrd_size;
	hdr->cmd_line_ptr = linear(cmdline);

	if (dry_run) {
		printf("Free XMS     %08x-%08x\n", block.base, block.end);
		printf("Kernel       %08x-%08x\n", kernel, kernel_end);
		if (initrd_size)
			printf("Initrd       %08x-%08x\n", initrd, initrd + initrd_size);
		printf("Command line %s\n", cmdline);
		xms_release();
		return 0;
	}

	dos_flush_disks();
	printf("Starting Linux from %s mode...\n", in_v86_mode() ? "virtual-8086" : "real");
	read_text_screen();
	jump_to_kernel(kernel);
}
