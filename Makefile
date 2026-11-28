LD = ld
CC = gcc
CFLAGS = -Wall -Wextra
C_KERNEL_FLAGS = -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-asynchronous-unwind-tables
BUILD_FOLDER = build
ISODIR = $(BUILD_FOLDER)/isodir

.PHONY: build bundle run

build: boot.s kernel.c
	$(CC) -m32 -c boot.s -o $(BUILD_FOLDER)/boot.o
	$(CC) -m32 -c src/font.c -o $(BUILD_FOLDER)/font.o
	$(CC) -m32 -c kernel.c -o $(BUILD_FOLDER)/kernel.o $(C_KERNEL_FLAGS) -O2 $(CFLAGS)
	$(LD) -m elf_i386 -T linker.ld -o $(BUILD_FOLDER)/gonj.bin $(BUILD_FOLDER)/boot.o $(BUILD_FOLDER)/kernel.o $(BUILD_FOLDER)/font.o

bundle: build
	mkdir -p $(ISODIR)/boot/grub
	cp $(BUILD_FOLDER)/gonj.bin $(ISODIR)/boot/gonj.bin
	cp bootloader/grub.cfg $(ISODIR)/boot/grub/grub.cfg
	grub-mkrescue -o $(BUILD_FOLDER)/gonj.iso $(ISODIR)

run: build bundle
	qemu-system-x86_64 -cpu qemu64 -machine q35 \
    -drive if=pflash,format=raw,unit=0,file=./bootloader/OVMFbin/OVMF_CODE.fd,readonly=on \
    -drive if=pflash,format=raw,unit=1,file=./bootloader/OVMFbin/OVMF_VARS.fd \
    -drive file=$(BUILD_FOLDER)/gonj.iso,format=raw,if=none,media=cdrom,id=cd0,readonly=on \
    -device ide-cd,drive=cd0,bootindex=1 \
    -net none -m 256M \
    -k en-us \
	-vga std \
    -display sdl
