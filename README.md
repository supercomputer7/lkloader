# freedos-kernel-loader

**Boot a modern Linux kernel from the DOS prompt.**

`FKLOAD.COM` is a small DOS program that loads an x86-64 Linux kernel and its initrd
from a DOS drive, leaves DOS, and starts Linux. No reboot and no other boot loader.

![FKLOAD showing where it loaded a kernel and two initrds](docs/screenshot.png)

> [!WARNING]
> FKLOAD has been tested in QEMU, not yet on real hardware. Save your work before you
> start Linux: DOS does not come back.

## Motivation

Starting Linux from DOS used to be ordinary. LOADLIN and similar loaders did it for
years, but they were made for the kernels and PCs of their time. A kernel from a
current distribution is 64-bit, wants about 70 MB of memory in one piece before it has
even started, and comes with a large initramfs and a command line longer than DOS
allows.

FKLOAD is the same idea, written from scratch for today's kernels and the memory
managers that come with FreeDOS.

## Features

- **Current kernels.** Any x86-64 `bzImage` since Linux 3.8, straight from your
  distribution. No patches or special configuration.
- **Works with memory managers.** Boots from plain real mode, and from under JEMM386
  or JEMMEX.
- **Several initrds.** For example a microcode image and an initramfs.
- **Graphics console.** Sets a VESA mode that the kernel can draw its console on.
- **Argument files.** Keep a boot configuration in a text file, without the DOS limit
  of 126 characters.
- **Dry run.** Load everything, see where it went, and return to DOS.
- **Careful with DOS.** Files are loaded only into memory that DOS has handed out.
  Errors are explained, and you are back at the prompt with that memory freed.
- **Tiny, and easy to build.** One file of 11 KB, built with the gcc you already have.
  No DOS compiler.

## Quick start

1. Build it on Linux:

       make

2. Copy `build/FKLOAD.COM`, your kernel and your initramfs to a drive that DOS can
   read. Use short names (8.3), such as `VMLINUZ` and `INITRD.IMG`.

3. Make sure `FDCONFIG.SYS` loads an XMS driver. FreeDOS normally does this already:

       DEVICE=C:\FREEDOS\BIN\HIMEMX.EXE

4. In FreeDOS, try a dry run, with the parameters your system needs:

       FKLOAD /N VMLINUZ initrd=INITRD.IMG root=/dev/sda2 rw

5. If that looks right, run it again without `/N`.

On an installed Linux system, `cat /proc/cmdline` shows the parameters it was booted
with. Leave out `BOOT_IMAGE=` and `initrd=`.

## Usage

    FKLOAD [/N] kernel [initrd=file[,file...]] [vga=mode] [kernel parameters]
    FKLOAD [/N] @file [more parameters]

| Argument | Meaning |
|---|---|
| `kernel` | The kernel image. It comes before everything except `/N`. |
| `initrd=` | One or more files, passed to the kernel in this order. |
| `vga=` | The screen mode, see below. |
| `@file` | Read arguments from a text file. |
| `/N` | Dry run: load everything, but do not boot. |
| `/?` | Show a short help. |

Everything else goes to the kernel unchanged.

### Argument files

Put the arguments on as many lines as you like, up to 4000 characters. Lines that
start with `#` are comments. This is `LINUX.CFG` from the picture above:

    # My Linux system
    VMLINUZ
    initrd=UCODE.IMG,INITRD.IMG
    vga=1024x768
    root=UUID=0a3407de-014b-458b-b5c1-848e92a327a3 rw
    quiet

Boot it with `FKLOAD @LINUX.CFG`. To add something just once, append it:
`FKLOAD @LINUX.CFG single`.

A file also avoids trouble with `<`, `>`, `|` and `%`, which have a meaning of their own
at the DOS prompt.

### Screen modes

| | |
|---|---|
| no `vga=`, or `vga=normal` | stay in text mode |
| `vga=1024x768` | that size, with the most colors available |
| `vga=1024x768x16` | that size, with 16 bits per pixel |
| `vga=791`, `vga=0x317` | a VESA mode number, as in the kernel's documentation |

If the video BIOS does not have the mode, FKLOAD lists those it has. A graphics mode
needs a kernel with a driver for it (`simpledrm`, `vesafb` or similar).

## Requirements

- An x86-64 PC that can boot DOS: one with a BIOS, or UEFI with legacy boot (CSM).
- An XMS 3.0 driver. HIMEMX and JEMMEX from FreeDOS both work.
- Enough memory. `/N` shows what your kernel takes. The Ubuntu kernel in the picture
  needs 69 MB, and its initrds come on top.

## If it does not work

| Message or symptom | What to do |
|---|---|
| `no XMS driver` | Load HIMEMX or JEMMEX in `FDCONFIG.SYS`. |
| `not enough memory` | Remove RAM disks and large disk caches, which use the same memory. |
| `virtual-8086 mode ... no VCPI` | Boot without the memory manager, using only HIMEMX. DOS boxes in Windows cannot work. |
| `not a Linux kernel image` | Use the `vmlinuz` file, not an ELF `vmlinux` or a unified kernel image. |
| The screen stays as it was after `Starting Linux` | Remove `quiet`, and try with and without `vga=1024x768`. The kernel may have no driver for the current mode. |
| Linux starts, but does not find its root | Check `root=` and that the initramfs belongs to this kernel. |

After an error, the errorlevel is 1, so batch files can react to it.

## How it works

A `bzImage` starts with a small 16-bit program, called *setup*. It asks the BIOS about
memory and video, then enters the actual kernel. The traditional way to boot is to run
it.

Under DOS that is fragile. Setup needs real mode, but with JEMM386 the CPU is in
virtual-8086 mode. Leaving that mode makes upper memory disappear, along with any
drivers in it, and the next BIOS call may end up in one of them.

FKLOAD does not run setup. It uses the kernel's documented
[32-bit boot protocol](https://docs.kernel.org/arch/x86/boot.html) instead:

1. **Ask.** While DOS is still fully working, collect what setup would have: the memory
   map and the state of the screen.
2. **Load.** Allocate the largest free block of extended memory, choose the final
   addresses of the kernel and initrds inside it, and read the files directly to them.
   Nothing has to be moved later, so nothing of DOS is overwritten.
3. **Jump.** Flush the disk caches, switch to 32-bit protected mode, and enter the
   kernel. From virtual-8086 mode, the switch goes through VCPI, an interface that the
   memory manager offers for this purpose.

| Source | |
|---|---|
| `src/main.c` | arguments, kernel header, placement, loading |
| `src/start.S` | program entry, and calls to DOS, the BIOS and the XMS driver |
| `src/dos.c`, `xms.c`, `bios.c`, `vesa.c` | files, extended memory, memory map and text screen, graphics |
| `src/jump.c`, `enter.S` | the way from DOS to the kernel |
| `src/bootparam.h` | the data structure handed to the kernel |

The C code is compiled with `gcc -m16`, like the kernel's own setup.

## Limits

- 32-bit kernels are not supported.
- `vga=ask` and changing to other text modes are not supported.
- BIOS disk information (EDD) and APM data are not passed to the kernel.

## Testing

    make test KERNEL=/path/to/vmlinuz

boots FreeDOS 1.4 in QEMU, and Linux from there. FreeDOS is downloaded the first time.
The top of `tests/run.sh` lists the tools it needs.

The tests cover HIMEMX, JEMM386 and JEMMEX, two initrds (verified by checksum), a VESA
mode, 5 GB of memory with two CPUs, and the error messages. Kernels that have booted:

| Kernel | Tested with |
|---|---|
| Ubuntu 7.0.0 | the whole test suite |
| Arch Linux 7.3.6 | JEMM386 |
| Debian 5.10 | JEMM386 and a VESA mode |

Reports from real hardware are very welcome.

## Disclaimer

This is an independent project, not affiliated with or endorsed by the FreeDOS project
or the Linux kernel developers.

## License

GPL-2.0-only, see [LICENSE](LICENSE).
