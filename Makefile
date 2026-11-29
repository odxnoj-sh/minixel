.SUFFIXES:
MAKEFLAGS += -r
CC=gcc
AS=as
LD=ld
CFLAGS=-ffile-prefix-map=$(CURDIR)=. -m32 -march=i686 -Os -g -ffreestanding -fno-pie -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -Wall -Wextra -MMD -MP -I.
QEMU=qemu-system-i386 -m 16M -boot d -cdrom dist/minixel.iso -serial stdio
LW_SRC=$(wildcard vendor/lwip/src/core/*.c vendor/lwip/src/core/ipv4/*.c vendor/lwip/src/netif/*.c)
LW_OBJ=$(patsubst vendor/lwip/src/%.c,build/lw/%.o,$(LW_SRC))
NETFLAGS=-Iport -Ivendor/lwip/src/include
KOBJ=build/fpu.o build/display.o $(LW_OBJ) build/netlib.o build/net.o build/start.o build/main.o build/hw.o build/memory.o build/proc.o build/info.o build/fs.o build/vectors.o build/root.o build/font.o build/consolefont.o build/storage.o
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
build/net.o: CFLAGS += $(NETFLAGS)
build/lw/%.o: vendor/lwip/src/%.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(NETFLAGS) -c $< -o $@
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
	n=$$(wc -c < build/kernel.bin); $(CC) -m32 -x assembler-with-cpp -DKBLOCKS=$$(((n+2047)/2048)) -DKWORDS=$$(((n+3)/4)) -c $< -o build/boot.o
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
	python3 tools/mouseqtest.py
	python3 tools/wmfasttest.py
build/vectors.o: tools/vectors.py | build
	python3 $< > build/vectors.s
	$(AS) --32 build/vectors.s -o $@
build/root.o: build/root
	$(LD) -m elf_i386 -r -b binary $< -o $@
PROGRAMS=panic mcc wm help whoami id clear tty man more date time shutdown reboot yes strings ed sync check init sh ls cat echo pwd mkdir rmdir rm cp mv ln uname ps kill sleep uptime env true false test grep wc head tail sort uniq cut tr tee find stat du df od cmp touch chmod mem trace fetch basename dirname printf
BINS=$(addprefix build/bin/,$(PROGRAMS))
build/root: $(BINS) tools/root.py Makefile $(shell find root -type f -o -type d)
	rm -f build/bin/welcome
	python3 tools/root.py $@ $(BINS) $(NETBINS) $(EXTRABINS)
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
build/consolefont.o: font/courier.hex Makefile | build
	python3 -c "from pathlib import Path; Path('build/consolefont').write_bytes(bytes.fromhex(Path('$<').read_text()))"
	$(LD) -m elf_i386 -r -b binary build/consolefont -o $@
dist/minixel.img: | dist
	python3 tools/image.py $@
size: all
	python3 tools/size.py
test: all
	python3 tools/test.py
SOURCEFILES=$(shell find vendor port -type f) $(wildcard kernel/* user/* tools/*.py font/*) $(shell find root -type f) Makefile abi.h netabi.h .gitignore STATUS README
all: dist/minixel-source.tar.gz
dist/minixel-source.tar.gz: $(SOURCEFILES) | dist
	python3 tools/package.py
package: test
	cd dist && sha256sum minixel.iso minixel-source.tar.gz minixel.img kernel.elf kernel.debug.elf test-results.json > SHA256SUMS
.PHONY: package

-include $(LW_OBJ:.o=.d)
NETCMDS=wifi telnet ifconfig route netstat ping dhclient host nc httpget
NETBINS=$(addprefix build/bin/,$(NETCMDS))
build/root: $(NETBINS)
build/netcmd-%.o: user/network.c user/u.h abi.h netabi.h | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
$(NETBINS): build/bin/%: build/netcmd-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

EXTRABINS=$(addprefix build/bin/,seq rev nl expand unexpand fold tac cksum which)
build/root: $(EXTRABINS)
build/extra-%.o: user/extra.c user/u.h abi.h | build
	$(CC) $(CFLAGS) -DPROGRAM=u_$* -c $< -o $@
$(EXTRABINS): build/bin/%: build/extra-%.o build/u-rt.o build/crt.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@

build/bin/wm: build/u-wm.o build/u-rt.o build/crt.o build/glyph.o user/link.ld | build/bin
	$(LD) -m elf_i386 -z max-page-size=16 --gc-sections -s -T user/link.ld $(filter %.o,$^) -o $@
