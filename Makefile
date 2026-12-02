.SUFFIXES:
MAKEFLAGS += -r
CC=gcc
AS=as
LD=ld
CFLAGS=-ffile-prefix-map=$(CURDIR)=. -m32 -march=i686 -Os -g -ffreestanding -fno-pie -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -Wall -Wextra -MMD -MP -I.
QEMU=qemu-system-i386 -m 16M -boot d -cdrom dist/minixel.iso -serial stdio -nic none
LW_SRC=$(wildcard vendor/lwip/src/core/*.c vendor/lwip/src/core/ipv4/*.c vendor/lwip/src/netif/*.c)
LW_OBJ=$(patsubst vendor/lwip/src/%.c,build/lw/%.o,$(LW_SRC))
NETFLAGS=-Iport -Ivendor/lwip/src/include
KOBJ=$(LW_OBJ) build/netlib.o build/net.o build/socket.o build/fpu.o build/display.o build/start.o build/main.o build/hw.o build/memory.o build/proc.o build/info.o build/fs.o build/vectors.o build/root.o build/font.o build/consolefont.o build/storage.o build/minixfs.o
all: iso dist/minixel.img
iso: dist/minixel.iso
PANIC_TEST ?= 0
.PHONY: FORCE
build/panic-config: FORCE | build
	@printf '%s\n' '$(PANIC_TEST)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
build/fs.o: build/panic-config
ifeq ($(PANIC_TEST),1)
build/fs.o: CFLAGS += -DMINIXEL_PANIC_TEST
endif
build/net.o build/socket.o: CFLAGS += $(NETFLAGS)
build/lw/%.o: vendor/lwip/src/%.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(NETFLAGS) -c $< -o $@
-include $(LW_OBJ:.o=.d)
build dist:
	mkdir -p $@
build/%.o: kernel/%.c | build
	$(CC) $(CFLAGS) -c $< -o $@
build/%.o: kernel/%.S | build
	$(CC) -m32 -c $< -o $@
dist/kernel.debug.elf: $(KOBJ) kernel/link.ld | dist
	$(LD) -m elf_i386 --gc-sections -T kernel/link.ld -o $@ $(KOBJ)
dist/kernel.elf: dist/kernel.debug.elf
	objcopy --strip-all $< $@
build/kernel.bin: dist/kernel.elf | build
	objcopy -O binary $< $@
build/boot.bin: kernel/boot.S build/kernel.bin
	n=$$(wc -c < build/kernel.bin); end=$$(nm dist/kernel.debug.elf | awk '$$3=="bend" {print "0x"$$1}'); test -n "$$end" && $(CC) -m32 -x assembler-with-cpp -DKBLOCKS=$$(((n+2047)/2048)) -DKEND=$$end -c $< -o build/boot.o
	$(LD) -m elf_i386 -Ttext 0x7c00 --oformat binary build/boot.o -o $@
dist/minixel.iso: build/boot.bin build/kernel.bin tools/iso.py
	python3 tools/iso.py build/boot.bin build/kernel.bin $@.new
	mv $@.new $@
local/home.img: dist/minixel.img
	mkdir -p local
	test -f $@ || cp $< $@
run: iso local/home.img
	$(QEMU) -drive file=local/home.img,format=raw,if=ide,index=0
debug: iso
	$(QEMU) -S -gdb tcp:127.0.0.1:1234
clean:
	rm -rf build dist
-include $(wildcard build/*.d)
.PHONY: all iso run debug clean test size hosttest
hosttest:
	python3 tests/mouseqtest.py
	python3 tests/wmfasttest.py
	python3 tests/minixfstest.py
build/vectors.o: tools/vectors.py | build
	python3 $< > build/vectors.s
	$(AS) --32 build/vectors.s -o $@
build/root.o: build/root
	$(LD) -m elf_i386 -r -b binary $< -o $@
PROGRAMS=panic mcc wm help whoami id clear tty man more date time shutdown reboot yes strings ed sync check init sh ls cat echo pwd mkdir rmdir rm cp mv ln uname ps kill sleep uptime env true false test grep wc head tail sort uniq cut tr tee find stat du df od cmp touch chmod mem trace fetch basename dirname printf
# MINIXEL sbase default selection
SBASE_DEFAULT ?= 1
SBASE_COMMANDS = cat cmp head uniq echo true false basename dirname sleep pwd printenv unlink link rmdir yes tty env tee comm grep wc split sponge seq
ifeq ($(SBASE_DEFAULT),1)
PROGRAMS := $(filter-out $(SBASE_COMMANDS),$(PROGRAMS))
SBASE_BINS = $(addprefix build/sbase/,$(SBASE_COMMANDS))
endif

BINS=$(addprefix build/bin/,$(PROGRAMS))
build/root: $(BINS) tools/root.py Makefile $(shell find root -type f -o -type d)
	rm -f build/bin/welcome
	python3 tools/root.py $@ $(BINS) $(NETBINS) $(EXTRABINS) $(SBASE_BINS)
build/bin:
	mkdir -p $@
build/u-%.o: user/%.c user/u.h abi.h | build
	$(CC) $(CFLAGS) -c $< -o $@
build/crt.o: user/crt.S | build
	$(AS) --32 $< -o $@
build/tool-%.o: user/tools.c user/u.h abi.h | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
build/bin/mcc build/bin/ed build/bin/check build/bin/init build/bin/sh: build/bin/%: build/u-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@
$(filter-out build/bin/mcc build/bin/wm build/bin/ed build/bin/check build/bin/init build/bin/sh,$(BINS)): build/bin/%: build/tool-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@
build/glyph.o: font/bunix.hex Makefile | build
	python3 -c "from pathlib import Path; Path('build/font').write_bytes(bytes.fromhex(Path('$<').read_text()))"
	$(LD) -m elf_i386 -r -b binary build/font -o $@
CONSOLE_HEX = $(if $(wildcard local/nt-console.hex),local/nt-console.hex,font/courier.hex)
build/consolefont.o: $(CONSOLE_HEX) Makefile | build
	python3 -c "from pathlib import Path; Path('build/consolefont').write_bytes(bytes.fromhex(Path('$<').read_text()))"
	$(LD) -m elf_i386 -r -b binary build/consolefont -o $@
dist/minixel.img: | dist
	python3 tools/image.py $@
size: all
	python3 tools/size.py
test: all
	python3 tests/test.py
SOURCEFILES=$(wildcard kernel/* user/* tools/*.py tests/*.py tests/README.md font/*) $(shell find root -type f) Makefile abi.h netabi.h .gitignore STATUS README README.md DEVELOPMENT-ABI74 KERNEL-CAPACITY $(shell find libc -type f)
# MINIXEL base port source dependencies
SOURCEFILES += $(shell find libc ports vendor port -type f)

all: dist/minixel-source.tar.gz
dist/minixel-source.tar.gz: $(SOURCEFILES) | dist
	python3 tools/package.py
package: test
	cd dist && sha256sum minixel.iso minixel-source.tar.gz minixel.img kernel.elf kernel.debug.elf test-results.json > SHA256SUMS
.PHONY: package

# Optional native smoke build: stage a representative set of non-default
# upstream sbase commands as /bin/sbase-<name>.  Normal images are unchanged.
SBASE_SMOKE ?= 0
# All non-default commands plus the cmp alias used to verify file effects.
SBASE_SMOKE_COMMANDS = $(shell python3 -c 'import sys; sys.path.insert(0,"tools"); from mxports import SBASE_ALL,SBASE_DEFAULT; print(" ".join(n for n in SBASE_ALL if n not in SBASE_DEFAULT or n == "cmp"))')
NETCMDS=ifconfig route netstat ping dhclient host nc httpget
NETBINS=$(addprefix build/bin/,$(NETCMDS))
build/root: $(NETBINS)
build/netcmd-%.o: user/network.c user/u.h abi.h netabi.h | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
$(NETBINS): build/bin/%: build/netcmd-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

EXTRABINS=$(addprefix build/bin/,seq rev nl expand unexpand fold tac cksum which)
# sbase overrides matching extra utilities
ifeq ($(SBASE_DEFAULT),1)
EXTRABINS := $(filter-out $(addprefix build/bin/,$(SBASE_COMMANDS)),$(EXTRABINS))
endif
build/root: $(EXTRABINS)
build/extra-%.o: user/extra.c user/u.h abi.h | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
$(EXTRABINS): build/bin/%: build/extra-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

build/bin/wm: build/u-wm.o build/u-rt.o build/crt.o build/glyph.o build/consolefont.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

# Root archive limit follows the kernel filesystem constants.
build/root: kernel/fs.c kernel/k.h

# MCC-built default commands; no target GCC fallback.
ifeq ($(SBASE_DEFAULT),1)
$(SBASE_BINS) &: user/mcc.c abi.h $(shell find libc ports/sbase -type f) tools/mxports.py tools/mxlibc.py tests/mxlibctest.py tests/mxbase_r2test.py tests/mxbase_moretest.py tests/mxbase_finish_test.py tests/mccemu.py tests/editorcompilertest.py Makefile
	python3 tools/mxports.py --only sbase --output-dir build/sbase
build/root: $(SBASE_BINS)
endif

.PHONY: mxbase-force
build/mxbase-config: mxbase-force | build
	@printf '%s\n' '$(SBASE_DEFAULT)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
build/root: build/mxbase-config

# Test-only image with /bin/sbase-<name> aliases.  The all-command build is
# isolated under build/; no plain command names are overwritten.
ifeq ($(SBASE_SMOKE),1)
SBASE_SMOKE_BINS = $(addprefix build/sbase-smoke/sbase-,$(SBASE_SMOKE_COMMANDS))
# Grouped outputs ensure deleting an individual binary invalidates the build.
SBASE_ALL_NAMES := $(shell python3 -c 'import sys; sys.path.insert(0,"tools"); from mxports import SBASE_ALL; print(" ".join(SBASE_ALL))')
SBASE_ALL_BINS := $(addprefix build/sbase-all/,$(SBASE_ALL_NAMES))
.PHONY: sbase-all
sbase-all: $(SBASE_ALL_BINS)
$(SBASE_ALL_BINS) &: user/mcc.c abi.h tools/mxports.py tools/mxlibc.py tests/mxlibctest.py tests/mccemu.py tests/editorcompilertest.py $(shell find ports/sbase libc -type f) Makefile | build
	python3 tools/mxports.py --only sbase --all --output-dir build/sbase-all
build/sbase-smoke:
	mkdir -p $@
build/sbase-smoke/sbase-%: build/sbase-all/% | build/sbase-smoke
	cp $< $@
EXTRABINS += $(SBASE_SMOKE_BINS)
build/root: $(SBASE_SMOKE_BINS)
endif

.PHONY: mxsmoke-force
build/smoke-config: mxsmoke-force | build
	@printf '%s\n' '$(SBASE_SMOKE)' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
build/root: build/smoke-config

# HDD boot uses the same validated memory-map/A20 loader with 512-byte LBAs.
build/mbr.bin: kernel/mbr.S | build
	$(CC) -m32 -c $< -o build/mbr.o
	$(LD) -m elf_i386 -Ttext 0x7c00 --oformat binary build/mbr.o -o $@
build/diskboot.bin: kernel/boot.S build/kernel.bin
	n=$$(wc -c < build/kernel.bin); end=$$(nm dist/kernel.debug.elf | awk '$$3=="bend" {print "0x"$$1}'); test -n "$$end" && $(CC) -m32 -x assembler-with-cpp -DDISK_BOOT -DKBLOCKS=$$(((n+2047)/2048)) -DKEND=$$end -c $< -o build/diskboot.o
	$(LD) -m elf_i386 -Ttext 0x8000 --oformat binary build/diskboot.o -o $@
.PHONY: diskboot
diskboot: build/mbr.bin build/diskboot.bin
