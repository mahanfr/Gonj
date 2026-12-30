LD = ld
CC = gcc
CFLAGS = -ffreestanding -fshort-wchar -Wall -Wextra -pedantic -Wmissing-prototypes -Wstrict-prototypes -Wold-style-definition -mno-red-zone \
		  -g -fno-omit-frame-pointer -fno-stack-protector -fno-pic -fno-pie -fno-tree-loop-distribute-patterns -O2 -MMD -MP
LDFLAGS = -T ./linker.ld -static -Bsymbolic -nostdlib
BUILD_DIR = build
KERNEL_DIR = kernel
KERNEL_BUILD_DIR = $(BUILD_DIR)/kernel

ISODIR = $(BUILD_DIR)/isodir

rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$d,$2) $(filter $(subst *,%,$2),$d))

SRC = $(call rwildcard,$(KERNEL_DIR),*.c)
ASMSRC = $(call rwildcard,$(KERNEL_DIR),*.s)
KERNEL_OBJS  = $(patsubst $(KERNEL_DIR)/%.c, $(KERNEL_BUILD_DIR)/%.o, $(SRC))
KERNEL_OBJS += $(patsubst $(KERNEL_DIR)/%.s, $(KERNEL_BUILD_DIR)/%_asm.o, $(ASMSRC))

MKFS = /sbin/mkfs.vfat
TARGET = $(BUILD_DIR)/gonj.img
ASSETS = ./assets/cp850-8x16.psf

.PHONY: bootloader system kernel bundle run

bootloader:
	$(MAKE) -C bootloader

system:
	$(MAKE) -C system

kernel: always $(KERNEL_OBJS)

$(KERNEL_BUILD_DIR)/interrupts/interrupts.o: $(KERNEL_DIR)/interrupts/interrupts.c
	@ echo CC $^
	mkdir -p $(@D)
	$(CC) -mno-red-zone -mgeneral-regs-only -ffreestanding -c $^ -o $@

$(KERNEL_BUILD_DIR)/%_asm.o: $(KERNEL_DIR)/%.s
	@ echo AS $^
	mkdir -p $(@D)
	$(CC) -m64 $(CFLAGS) -c $^ -o $@

$(KERNEL_BUILD_DIR)/%.o: $(KERNEL_DIR)/%.c
	@ echo CC $^
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $^ -o $@

build: kernel bootloader
	$(LD) $(LDFLAGS) -o $(BUILD_DIR)/gonj.elf $(KERNEL_OBJS)

base-img: always
ifeq (,$(wildcard $(TARGET)))
	dd if=/dev/zero of=$(TARGET) bs=512 count=93750
endif

bundle: base-img build system
	$(MKFS) $(TARGET)
	mmd -i $(TARGET) ::/EFI
	mmd -i $(TARGET) ::/EFI/BOOT
	mmd -i $(TARGET) ::/bin
	mcopy -i $(TARGET) ./bootloader/build/bootx64.efi ::/EFI/BOOT
	mcopy -i $(TARGET) ./bootloader/startup.nsh ::
	mcopy -i $(TARGET) $(BUILD_DIR)/gonj.elf ::
	mcopy -i $(TARGET) $(ASSETS) ::
	mcopy -i $(TARGET) system/build/bundle.bin ::
	mcopy -i $(TARGET) system/build/shell.elf system/build/apps/*.elf ::/bin 
	@ echo DONE. CREATED $(TARGET)

run: bundle
	qemu-system-x86_64 -cpu qemu64,+smep -machine q35 \
    -drive if=pflash,format=raw,unit=0,file=./bootloader/OVMFbin/OVMF_CODE.fd,readonly=on \
    -drive if=pflash,format=raw,unit=1,file=./bootloader/OVMFbin/OVMF_VARS.fd \
    -drive file=$(TARGET) \
	-device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0 \
	-monitor telnet:127.0.0.1:5555,server,nowait \
    -m 256M -k en-us \
	-netdev user,id=n0 -device e1000,netdev=n0 -object filter-dump,id=f0,netdev=n0,file=net.pcap \
	-vga std -display sdl \
	-serial stdio -d guest_errors

always:
	mkdir -p $(KERNEL_BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)
