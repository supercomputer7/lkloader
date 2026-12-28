#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
#
# Boots FreeDOS in QEMU under several memory managers and runs FKLOAD there.
#
# Usage: tests/run.sh [test name...]
#   KERNEL=file   an x86-64 bzImage (default: the running kernel's)
#   JOBS=n        virtual machines at the same time (default 3)
#   TIMEOUT=s     limit for one virtual machine (default 300)
#
# Needs qemu-system-x86_64, mtools, sfdisk, cpio, unzip, curl and a statically
# linked busybox. Logs are left in build/test/.

set -euo pipefail
cd "$(dirname "$0")/.."

KERNEL=${KERNEL:-/boot/vmlinuz-$(uname -r)}
JOBS=${JOBS:-3}
TIMEOUT=${TIMEOUT:-300}
OUT=build/test
CACHE=build/freedos
FD_URL=https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/distributions/1.4/FD14-LiteUSB.zip
FD_SHA256=857dcd2ebf9d3d094320154db5fb5b830acba6fb98f981a95a0ca7ab3350338b
export MTOOLS_SKIP_CHECK=1

fail() { echo "error: $*" >&2; exit 1; }

for tool in qemu-system-x86_64 mcopy sfdisk cpio unzip curl busybox; do
	command -v $tool >/dev/null || PATH=$PATH:/usr/sbin:/sbin command -v $tool >/dev/null ||
		fail "$tool is not installed"
done
PATH=$PATH:/usr/sbin:/sbin
[ -r "$KERNEL" ] || fail "cannot read $KERNEL; set KERNEL to an x86-64 bzImage"
[ -f build/FKLOAD.COM ] || fail "run make first"

# ---- disks ----

mkdir -p $OUT $CACHE
if ! echo "$FD_SHA256  $CACHE/fd.zip" | sha256sum -c --status 2>/dev/null; then
	echo "Downloading FreeDOS 1.4"
	curl -sSfL -o $CACHE/fd.zip "$FD_URL"
	echo "$FD_SHA256  $CACHE/fd.zip" | sha256sum -c --status || fail "bad FreeDOS download"
fi
[ -f $CACHE/FD14LITE.img ] || unzip -oq $CACHE/fd.zip FD14LITE.img -d $CACHE

make_data_disk() {
	local root=$OUT/root img=$OUT/data.img

	rm -rf $root $img
	mkdir -p $root/1/bin $root/2
	cp "$(command -v busybox)" $root/1/bin/busybox
	install -m 755 tests/init $root/1/init
	head -c 5000001 /dev/urandom > $root/2/payload
	(cd $root/2 && sha256sum payload > payload.sha256)
	for i in 1 2; do
		(cd $root/$i && find . | cpio -o -H newc --quiet -R 0:0) > $root/$i.cpio
	done
	gzip -9 $root/1.cpio

	truncate -s 100M $img
	echo '2048,,0c' | sfdisk -q $img
	mformat -i $img@@1M -F -T $((98 * 2048)) -h 64 -s 32 -H 2048 ::
	mcopy -i $img@@1M "$KERNEL" ::/VMLINUZ
	mcopy -i $img@@1M $root/1.cpio.gz ::/INITRD.GZ
	mcopy -i $img@@1M $root/2.cpio ::/EXTRA.IMG
	mcopy -i $img@@1M build/FKLOAD.COM ::/
	head -c 100000 "$KERNEL" > $root/short
	mcopy -i $img@@1M $root/short ::/SHORT
	rm -rf $root
}

# boot_vm NAME "qemu options" "FDCONFIG lines" "batch lines"
boot_vm() {
	local name=$1 options=$2 config=$3 batch=$4
	local img=$OUT/$name.img c=$OUT/$name.img@@32256

	cp $CACHE/FD14LITE.img $img
	printf 'LASTDRIVE=Z\nFILES=40\n%s\nSHELL=\\COMMAND.COM \\ /E:1024 /P=\\TEST.BAT\n' \
		"$config" | sed 's/$/\r/' | mcopy -o -i $c - ::/FDCONFIG.SYS
	printf '@ECHO OFF\nPATH C:\\FREEDOS\\BIN\nD:\n%s\nECHO BATCH-END > COM1\nFDAPM POWEROFF\n' \
		"$batch" | sed 's/$/\r/' | mcopy -o -i $c - ::/TEST.BAT

	# shellcheck disable=SC2086
	timeout "$TIMEOUT" qemu-system-x86_64 -m 512 $options \
		-display none -no-reboot -nic none -monitor none \
		-serial file:$OUT/$name.log \
		-drive file=$img,format=raw,snapshot=on \
		-drive file=$OUT/data.img,format=raw,snapshot=on \
		2>$OUT/$name.err || true
	rm -f $img
}

# expect NAME REGEX...: each must match in the serial log
expect() {
	local name=$1 log=$OUT/$1.log ok=0 regex

	shift
	if grep -q 'terminating on signal' $OUT/$name.err; then
		echo "FAIL $name: still running after $TIMEOUT s"
		return 1
	fi
	for regex; do
		grep -aqE "$regex" "$log" || { echo "FAIL $name: no match for: $regex"; ok=1; }
	done
	[ $ok = 0 ] && echo "ok   $name"
	return $ok
}

# ---- tests ----

BIN='C:\FREEDOS\BIN'
HIMEMX="DOS=HIGH,UMB
DEVICE=$BIN\\HIMEMX.EXE"
JEMM386="$HIMEMX
DEVICE=$BIN\\JEMM386.EXE X=TEST NOVME NOINVLPG"
JEMMEX="DOS=HIGH,UMB
DEVICE=$BIN\\JEMMEX.EXE NOEMS X=TEST NOVME NOINVLPG"
BOOT='FKLOAD VMLINUZ initrd=INITRD.GZ,EXTRA.IMG console=ttyS0 panic=-1 > COM1'
BOOTED=('TEST cmdline: console=ttyS0 panic=-1' 'TEST payload: OK' 'TEST done')

test_himemx() {			# real mode
	boot_vm himemx "" "$HIMEMX" "$BOOT"
	expect himemx 'from real mode' "${BOOTED[@]}"
}

test_jemm386() {		# V86 mode, with the page frame of EMS
	boot_vm jemm386 "" "$JEMM386" "$BOOT"
	expect jemm386 'from virtual-8086 mode' "${BOOTED[@]}"
}

test_jemmex() {			# V86 mode, drivers in upper memory, disk cache
	boot_vm jemmex "-cpu max" "$JEMMEX" "LH LBACACHE BUF 20
$BOOT"
	expect jemmex 'from virtual-8086 mode' "${BOOTED[@]}"
}

test_bigmem() {			# RAM on both sides of 4 GiB, two CPUs
	boot_vm bigmem "-m 5G -smp 2" "$HIMEMX" "FKLOAD /N VMLINUZ initrd=EXTRA.IMG > COM1
$BOOT"
	expect bigmem 'Initrd       7[0-9a-f]+-' "${BOOTED[@]}"
}

test_vesa() {			# graphics mode set from V86 mode, response file
	boot_vm vesa "" "$JEMM386" "ECHO # a comment > BOOT.CFG
ECHO VMLINUZ >> BOOT.CFG
ECHO initrd=INITRD.GZ >> BOOT.CFG
ECHO initrd=EXTRA.IMG vga=1024x768 >> BOOT.CFG
ECHO console=ttyS0 >> BOOT.CFG
FKLOAD @BOOT.CFG panic=-1 > COM1"
	expect vesa 'from virtual-8086 mode' "${BOOTED[@]}" 'TEST (fb: 0 (simpledrm|vesadrm|VESA)|driver: .*(simple|vesa))'
}

test_errors() {			# also shows that memory is given back each time
	local i batch=""
	local commands=(
		'FKLOAD'
		'FKLOAD NOFILE'
		'FKLOAD INITRD.GZ'
		'FKLOAD SHORT'
		'FKLOAD VMLINUZ initrd=NOFILE'
		'FKLOAD VMLINUZ vga=123x45'
		'FKLOAD VMLINUZ vga=huge'
		'FKLOAD VMLINUZ initrd=INITRD.GZ mem=16M'
		'FKLOAD /N VMLINUZ initrd=INITRD.GZ,EXTRA.IMG mem=300M quiet "a=b  c"'
		'FKLOAD /N VMLINUZ'
	)
	for i in "${commands[@]}"; do
		batch+="$i > COM1
IF ERRORLEVEL 1 ECHO FAILED > COM1
"
	done
	boot_vm errors "" "$HIMEMX" "$batch"
	expect errors 'boots an x86-64' 'NOFILE: not found' 'INITRD.GZ: not a Linux' \
		'SHORT: the file is truncated' '1024x768x32' 'vga=123x45: the video BIOS has no' \
		'vga=huge: expected' 'not enough memory for an initrd' \
		'Initrd       12[0-9a-f]+-12bf' \
		'Command line mem=300M quiet "a=b  c"' 'BATCH-END'
	[ "$(grep -ac FAILED $OUT/errors.log)" = 8 ] ||
		{ echo "FAIL errors: wrong number of failed commands"; return 1; }
}

test_noxms() {
	boot_vm noxms "" "" "FKLOAD VMLINUZ > COM1"
	expect noxms 'no XMS driver' 'BATCH-END'
}

test_smallmem() {
	boot_vm smallmem "-m 48" "$HIMEMX" "FKLOAD VMLINUZ > COM1"
	expect smallmem 'not enough memory: the kernel needs' 'BATCH-END'
}

test_cpu32() {
	boot_vm cpu32 "-cpu qemu32" "$HIMEMX" "FKLOAD VMLINUZ > COM1"
	expect cpu32 'no 64-bit mode' 'BATCH-END'
}

ALL=(himemx jemm386 jemmex bigmem vesa errors noxms smallmem cpu32)
[ $# -gt 0 ] || set -- "${ALL[@]}"
for t; do
	declare -F "test_$t" >/dev/null || fail "no test called $t (have: ${ALL[*]})"
	rm -f $OUT/$t.log $OUT/$t.err
done

echo "Kernel: $(file -bL "$KERNEL" | grep -o 'version [^ ]*' || echo "$KERNEL")"
make_data_disk
status=0
for t; do
	while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do
		wait -n || status=1
	done
	test_$t &
done
while [ -n "$(jobs -p)" ]; do
	wait -n || status=1
	jobs >/dev/null
done
rm -f $OUT/data.img
exit $status
