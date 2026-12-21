CC      = gcc
LD      = ld
CFLAGS  = -ffreestanding -fPIE -fno-plt -fno-stack-protector -fno-asynchronous-unwind-tables \
          -fno-tree-loop-distribute-patterns -O2 -g -Wall -Wextra -Wmissing-prototypes -I.
LDFLAGS = -T linker.ld -static -nostdlib -z max-page-size=0x1000 -z noexecstack

PROGRAMS = init pci ahci usb term fsd shell
LIB_OBJS = build/crt0.o build/libgonj.o build/format.o build/malloc.o build/ipc.o build/console.o
# the kernel's own block layer, FAT/exFAT and VFS, copied unchanged (see INTEGRATE_FS.md)
FS_OBJS  = build/block.o build/fat.o build/exfat.o build/vfs.o build/str.o

vpath %.c block filesystems vfs utils

all: build/bundle.bin

build/mkbundle: ../tools/mkbundle.c
	@mkdir -p build
	gcc -O2 -Wall -o $@ $<

build/%.o: %.c gonj.h gonj_ipc.h
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

build/crt0.o: crt0.s
	@mkdir -p build
	$(CC) -c $< -o $@

# the console font becomes part of the terminal server (symbol _binary_cp850_8x16_psf_start)
build/font.o: ../assets/cp850-8x16.psf
	@mkdir -p build
	cd ../assets && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 \
		--rename-section .data=.rodata,alloc,load,readonly,data,contents cp850-8x16.psf ../hive/build/font.o

build/%.elf: build/%.o $(LIB_OBJS) linker.ld
	$(LD) $(LDFLAGS) -o $@ build/$*.o $(LIB_OBJS)

build/fsd.elf: build/fsd.o $(LIB_OBJS) $(FS_OBJS) linker.ld
	$(LD) $(LDFLAGS) -o $@ build/fsd.o $(LIB_OBJS) $(FS_OBJS)

build/term.elf: build/term.o build/font.o $(LIB_OBJS) linker.ld
	$(LD) $(LDFLAGS) -o $@ build/term.o build/font.o $(LIB_OBJS)

build/bundle.bin: build/mkbundle $(PROGRAMS:%=build/%.elf)
	build/mkbundle $@ $(foreach p,$(PROGRAMS),$(p)=build/$(p).elf)

clean:
	rm -rf build

.PHONY: all clean
