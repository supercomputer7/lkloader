# SPDX-License-Identifier: GPL-2.0-only
# Needs only gcc and binutils that can produce 32-bit x86 code (gcc -m32).

VERSION := 0.1
CC      := gcc
LD      := ld
OBJCOPY := objcopy

CFLAGS  := -m16 -march=i386 -mregparm=3 -Os -std=gnu11 -Wall -Wextra \
	   -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
	   -fcf-protection=none -fno-asynchronous-unwind-tables \
	   -fno-strict-aliasing -mno-sse -mno-mmx -mpreferred-stack-boundary=2 \
	   -DVERSION='"$(VERSION)"'

OBJS := $(addprefix build/,start.o enter.o main.o util.o dos.o xms.o bios.o vesa.o jump.o)

all: build/FKLOAD.COM

build/FKLOAD.COM: build/fkload.elf
	$(OBJCOPY) -O binary $< $@

build/fkload.elf: $(OBJS) src/com.ld
	$(LD) -m elf_i386 --no-warn-rwx-segments -T src/com.ld -o $@ $(OBJS)

build/%.o: src/%.S Makefile | build
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: src/%.c $(wildcard src/*.h) Makefile | build
	$(CC) $(CFLAGS) -c $< -o $@

build:
	mkdir -p $@

test: build/FKLOAD.COM
	tests/run.sh

clean:
	rm -rf build

.PHONY: all test clean
