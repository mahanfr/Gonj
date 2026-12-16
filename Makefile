LD = ld
CC = gcc
CFLAGS = -ffreestanding -fshort-wchar -Wall -Wextra -pedantic -Wmissing-prototypes -Wstrict-prototypes -Wold-style-definition -mno-red-zone \
		  -g -fno-omit-frame-pointer -fno-stack-protector -fno-pic -fno-pie -fno-tree-loop-distribute-patterns -O2
LDFLAGS = -T ./linker.ld -static -Bsymbolic -nostdlib
BUILD_DIR = build
SRC_DIR = src
MODULES_DIR = $(BUILD_DIR)/modules

ISODIR = $(BUILD_DIR)/isodir

rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$d,$2) $(filter $(subst *,%,$2),$d))

SRC = $(call rwildcard,$(SRC_DIR),*.c)
ASMSRC = $(call rwildcard,$(SRC_DIR),*.s)
MODULE_OBJS  = $(patsubst $(SRC_DIR)/%.c, $(MODULES_DIR)/%.o, $(SRC))
MODULE_OBJS += $(patsubst $(SRC_DIR)/%.s, $(MODULES_DIR)/%_asm.o, $(ASMSRC))

MKFS = /sbin/mkfs.vfat
TARGET = $(BUILD_DIR)/gonj.img
ASSETS = ./assets/cp850-8x16.psf

.PHONY: bootloader hive modules build bundle run

bootloader:
	$(MAKE) -C bootloader

hive:
	$(MAKE) -C hive

modules: always $(MODULE_OBJS)

$(MODULES_DIR)/interrupts/interrupts.o: $(SRC_DIR)/interrupts/interrupts.c
	@ echo CC $^
	mkdir -p $(@D)
	$(CC) -mno-red-zone -mgeneral-regs-only -ffreestanding -c $^ -o $@

$(MODULES_DIR)/%_asm.o: $(SRC_DIR)/%.s
	@ echo AS $^
	mkdir -p $(@D)
	$(CC) -m64 $(CFLAGS) -c $^ -o $@

$(MODULES_DIR)/%.o: $(SRC_DIR)/%.c
	@ echo CC $^
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $^ -o $@

build: modules bootloader kernel.c
	$(CC) -m64 -c kernel.c -o $(BUILD_DIR)/kernel.o $(C_KERNEL_FLAGS) -O2 $(CFLAGS)
	$(LD) $(LDFLAGS) -o $(BUILD_DIR)/gonj.elf \
		$(BUILD_DIR)/kernel.o $(MODULE_OBJS)

base-img: always
ifeq (,$(wildcard $(TARGET)))
	dd if=/dev/zero of=$(TARGET) bs=512 count=93750
endif

bundle: base-img build hive
	$(MKFS) $(TARGET)
	mmd -i $(TARGET) ::/EFI
	mmd -i $(TARGET) ::/EFI/BOOT
	mcopy -i $(TARGET) ./bootloader/build/bootx64.efi ::/EFI/BOOT
	mcopy -i $(TARGET) ./bootloader/startup.nsh ::
	mcopy -i $(TARGET) $(BUILD_DIR)/gonj.elf ::
	mcopy -i $(TARGET) $(ASSETS) ::
	mcopy -i $(TARGET) hive/build/bundle.bin ::
	@ echo DONE. CREATED $(TARGET)

run: bundle
	qemu-system-x86_64 -cpu qemu64,+smep -machine q35 \
    -drive if=pflash,format=raw,unit=0,file=./bootloader/OVMFbin/OVMF_CODE.fd,readonly=on \
    -drive if=pflash,format=raw,unit=1,file=./bootloader/OVMFbin/OVMF_VARS.fd \
    -drive file=$(TARGET) \
	-device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0 \
	-monitor telnet:127.0.0.1:5555,server,nowait \
    -net none -m 256M -k en-us \
	-vga std -display sdl \
	-serial stdio -d guest_errors

always:
	mkdir -p $(MODULES_DIR)
