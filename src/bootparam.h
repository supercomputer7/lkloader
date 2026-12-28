/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * The parts of struct boot_params ("zero page") that FKLOAD fills in.
 * Offsets are ABI: Documentation/arch/x86/zero-page.rst and boot.rst.
 */
#ifndef BOOTPARAM_H
#define BOOTPARAM_H

#include "types.h"

#define HDR_MAGIC		0x53726448	/* "HdrS" */
#define HDR_OFFSET		0x1f1
#define HDR_MAX_END		0x290

#define LOADED_HIGH		(1 << 0)
#define QUIET_FLAG		(1 << 5)
#define XLF_KERNEL_64		(1 << 0)

#define E820_MAX		128
#define E820_RAM		1

#define VIDEO_TYPE_VLFB		0x23

struct screen_info {
	u8  orig_x, orig_y;
	u16 ext_mem_k;
	u16 orig_video_page;
	u8  orig_video_mode, orig_video_cols;
	u8  flags, unused2;
	u16 orig_video_ega_bx;
	u16 unused3;
	u8  orig_video_lines, orig_video_isVGA;
	u16 orig_video_points;
	u16 lfb_width, lfb_height, lfb_depth;
	u32 lfb_base, lfb_size;
	u16 cl_magic, cl_offset;
	u16 lfb_linelength;
	u8  color_fields[8];	/* red, green, blue, reserved: size, position */
	u16 vesapm_seg, vesapm_off;
	u16 pages;
	u16 vesa_attributes;
	u32 capabilities;
	u32 ext_lfb_base;
	u8  reserved[2];
} __attribute__((packed));

struct setup_header {
	u8  setup_sects;
	u16 root_flags;
	u32 syssize;
	u16 ram_size;
	u16 vid_mode;
	u16 root_dev;
	u16 boot_flag;
	u16 jump;
	u32 header;
	u16 version;
	u32 realmode_swtch;
	u16 start_sys_seg;
	u16 kernel_version;
	u8  type_of_loader;
	u8  loadflags;
	u16 setup_move_size;
	u32 code32_start;
	u32 ramdisk_image;
	u32 ramdisk_size;
	u32 bootsect_kludge;
	u16 heap_end_ptr;
	u8  ext_loader_ver, ext_loader_type;
	u32 cmd_line_ptr;
	u32 initrd_addr_max;
	u32 kernel_alignment;
	u8  relocatable_kernel;
	u8  min_alignment;
	u16 xloadflags;
	u32 cmdline_size;
	u32 hardware_subarch;
	u64 hardware_subarch_data;
	u32 payload_offset, payload_length;
	u64 setup_data;
	u64 pref_address;
	u32 init_size;
	u32 handover_offset;
	u32 kernel_info_offset;
} __attribute__((packed));

struct e820_entry {
	u64 addr, size;
	u32 type;
} __attribute__((packed));

struct boot_params {
	struct screen_info screen_info;		/* 0x000 */
	u8  pad1[0x1e8 - 0x040];
	u8  e820_entries;			/* 0x1e8 */
	u8  eddbuf_entries;
	u8  edd_mbr_sig_buf_entries;
	u8  kbd_status;				/* 0x1eb */
	u8  pad2[HDR_OFFSET - 0x1ec];
	struct setup_header hdr;		/* 0x1f1 */
	u8  pad3[0x2d0 - HDR_OFFSET - sizeof(struct setup_header)];
	struct e820_entry e820_table[E820_MAX];	/* 0x2d0 */
	u8  pad4[0x1000 - 0xcd0];
} __attribute__((packed));

_Static_assert(sizeof(struct screen_info) == 0x40, "screen_info");
_Static_assert(__builtin_offsetof(struct boot_params, hdr.header) == 0x202, "header");
_Static_assert(__builtin_offsetof(struct boot_params, hdr.xloadflags) == 0x236, "xloadflags");
_Static_assert(__builtin_offsetof(struct boot_params, hdr.init_size) == 0x260, "init_size");
_Static_assert(__builtin_offsetof(struct boot_params, e820_table) == 0x2d0, "e820");
_Static_assert(sizeof(struct boot_params) == 0x1000, "boot_params");

#endif
