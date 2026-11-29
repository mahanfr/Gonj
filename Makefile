LD = ld
CC = gcc
CFLAGS = -ffreestanding -fshort-wchar -Wall -Wextra -pedantic -Wmissing-prototypes -Wstrict-prototypes -Wold-style-definition -mno-red-zone 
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

.PHONY: bootloader modules build bundle run

bootloader:
	$(MAKE) -C bootloader 

modules: always $(MODULE_OBJS)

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

bundle: build
	mkdir -p $(ISODIR)/boot/grub
	cp $(BUILD_DIR)/gonj.bin $(ISODIR)/boot/gonj.bin
	cp bootloader/grub.cfg $(ISODIR)/boot/grub/grub.cfg
	grub-mkrescue -o $(BUILD_DIR)/gonj.iso $(ISODIR)

run: build bundle
	qemu-system-x86_64 -cpu qemu64 -machine q35 \
    -drive if=pflash,format=raw,unit=0,file=./bootloader/OVMFbin/OVMF_CODE.fd,readonly=on \
    -drive if=pflash,format=raw,unit=1,file=./bootloader/OVMFbin/OVMF_VARS.fd \
    -drive file=$(BUILD_DIR)/gonj.iso,format=raw,if=none,media=cdrom,id=cd0,readonly=on \
    -device ide-cd,drive=cd0,bootindex=1 \
    -net none -m 256M -k en-us \
	-vga std -display sdl \
	-d int,cpu_reset -no-reboot -serial stdio

always:
	mkdir -p $(MODULES_DIR)
