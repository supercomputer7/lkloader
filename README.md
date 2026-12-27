# freedos-kernel-loader

`FKLOAD.COM` boots an x86-64 Linux kernel from FreeDOS. It does what LOADLIN
and LINLD did, for kernels of today: Linux 3.8 (boot protocol 2.12) and later.

    FKLOAD VMLINUZ initrd=INITRD.IMG root=/dev/sda2 ro

- Works in plain real mode and under JEMM386 or JEMMEX.
- Loads several initrds, such as a microcode image and an initramfs.
- Can set a VESA graphics mode for the kernel's framebuffer console.
- One 11 KB file, built with the normal Linux gcc. No DOS compiler needed.

It has been tested in QEMU only, not yet on a real PC.

## Requirements

- An x86-64 PC that boots DOS, so with a BIOS or a UEFI with CSM.
- An XMS 3.0 driver. FreeDOS has two, HIMEMX and JEMMEX. In `FDCONFIG.SYS`:

      DEVICE=C:\FREEDOS\BIN\HIMEMX.EXE

- Enough memory. A distribution kernel typically needs 70 to 100 MB in one
  piece, plus the initrd.
- The kernel and initrd on a drive that DOS can read, with 8.3 names.

## Usage

    FKLOAD [/N] kernel [initrd=file[,file...]] [vga=mode] [kernel parameters]
    FKLOAD [/N] @file [more parameters]

| Argument  | Meaning |
|-----------|---------|
| `initrd=` | One or more files, loaded one after the other. |
| `vga=`    | `1024x768`, `1024x768x32`, a VESA mode number + 0x200 (`0x317`, `791`), or `normal`. A mode that does not exist shows the list. |
| `mem=`    | Passed to the kernel, and the initrd is placed below it. |
| `@file`   | Read arguments from a text file. |
| `/N`      | Load everything, print where it went, return to DOS. |

DOS limits a command line to 126 characters, so for real use put the arguments
in a file and run `FKLOAD @LINUX.CFG`:

    # Arch Linux
    VMLINUZ
    initrd=UCODE.IMG,INITRD.IMG
    vga=1024x768
    root=UUID=0a3407de-014b-458b-b5c1-848e92a327a3 rw
    quiet

The file also avoids trouble with `<`, `>`, `|` and `%`, which COMMAND.COM
interprets itself.

FKLOAD flushes DOS disk caches before it starts Linux, but does not wait for
anything else. After an error it frees its memory and returns errorlevel 1.

## Building

    make

needs gcc and binutils that can produce 32-bit x86 code. The result is
`build/FKLOAD.COM`.

    make test KERNEL=/path/to/vmlinuz

boots FreeDOS 1.4 (downloaded once) in QEMU with different memory managers,
and Linux from there. See the top of `tests/run.sh` for what it needs.

## How it works

A bzImage is a small 16-bit setup program followed by the real kernel. Classic
loaders run the setup program, which asks the BIOS about memory and video and
then enters the kernel. That is fragile under DOS: setup needs real mode, but
with JEMM386 the CPU is in virtual-8086 mode, and leaving it makes everything
in upper memory vanish, including drivers the BIOS interrupts go through.

FKLOAD skips setup and uses the kernel's 32-bit boot protocol:

1. While DOS is fully alive, it collects what setup would have: the E820
   memory map and the video state (`bios.c`, `vesa.c`).
2. It allocates the largest free XMS block and picks the final addresses of
   the kernel and initrd inside it (`main.c`, `xms.c`). Files are read straight
   to those addresses. Memory of DOS, disk caches and RAM disks is not touched.
3. It switches to 32-bit protected mode, directly from real mode or through
   VCPI from virtual-8086 mode, and jumps to the kernel (`jump.c`, `enter.S`).

| File | Content |
|------|---------|
| `src/start.S` | Program entry, calls to DOS, BIOS and XMS |
| `src/main.c`  | Arguments, kernel header, placement, loading |
| `src/dos.c`, `xms.c`, `bios.c`, `vesa.c` | One service each |
| `src/jump.c`, `enter.S` | The switch from DOS to the kernel |
| `src/bootparam.h` | `struct boot_params`, the interface to the kernel |

## Limits

- No 32-bit kernels, ELF `vmlinux` files or unified kernel images.
- It cannot run in a Windows DOS box, or under a memory manager without VCPI.
- BIOS disk data (EDD) and APM data are not passed on. Current systems find
  their disks without it.
- `vga=ask` and text modes other than the current one are not supported.

## License

GPL-2.0, see [LICENSE](LICENSE).
