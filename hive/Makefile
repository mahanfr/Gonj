CC      = gcc
LD      = ld
CFLAGS  = -ffreestanding -fPIE -fno-plt -fno-stack-protector -fno-asynchronous-unwind-tables \
          -fno-tree-loop-distribute-patterns -O2 -g -Wall -Wextra -Wmissing-prototypes -I.
LDFLAGS = -T linker.ld -static -nostdlib -z max-page-size=0x1000 -z noexecstack

PROGRAMS = init echo pcilist
LIB_OBJS = build/crt0.o build/libgonj.o build/format.o build/malloc.o build/ipc.o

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

build/%.elf: build/%.o $(LIB_OBJS) linker.ld
	$(LD) $(LDFLAGS) -o $@ build/$*.o $(LIB_OBJS)

build/bundle.bin: build/mkbundle $(PROGRAMS:%=build/%.elf)
	build/mkbundle $@ $(foreach p,$(PROGRAMS),$(p)=build/$(p).elf)

clean:
	rm -rf build

.PHONY: all clean
