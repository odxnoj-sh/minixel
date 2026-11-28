CC=gcc
AS=as
LD=ld
CFLAGS=-m32 -march=i686 -Os -g -ffreestanding -fno-pie -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables -ffunction-sections -fdata-sections -Wall -Wextra -MMD -MP -I.
QEMU=qemu-system-i386 -m 16M -boot d -cdrom dist/minixel.iso -serial stdio
KOBJ=build/start.o build/main.o
all: iso
iso: dist/minixel.iso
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
run: iso
	$(QEMU)
debug: iso
	$(QEMU) -S -s
clean:
	rm -rf build dist
-include $(wildcard build/*.d)
.PHONY: all iso run debug clean test size
