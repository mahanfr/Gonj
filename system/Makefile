CC      = gcc
LD      = ld
CFLAGS  = -ffreestanding -fPIE -fno-plt -fno-stack-protector -fno-asynchronous-unwind-tables \
          -fno-tree-loop-distribute-patterns -O2 -g -Wall -Wextra -Wmissing-prototypes -I.
LDFLAGS = -T linker.ld -static -nostdlib -z max-page-size=0x1000 -z noexecstack

rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$d,$2) $(filter $(subst *,%,$2),$d))

BUILD          := build
CORE_DIR       := core
LIB_DIR        := lib
FS_DIR         := lib/fs
DISK_PROG_DIR  := bin
CRT_DIR        := lib/crt

# Sources
LIB_COMMON_SRC := $(filter-out $(FS_DIR)/%, $(call rwildcard,$(LIB_DIR),*.c))
FS_SRC         := $(call rwildcard,$(FS_DIR),*.c)
CORE_SRC       := init.c $(call rwildcard,$(CORE_DIR),*.c)
CORE_PROGRAMS  := $(basename $(notdir $(CORE_SRC)))
DISK_SRC       := $(call rwildcard,$(DISK_PROG_DIR),*.c)
DISK_ELFS      := $(patsubst $(DISK_PROG_DIR)/%.c,$(BUILD)/%.elf,$(DISK_SRC))

# Objects
LIB_COMMON_SRC  := $(filter-out $(FS_DIR)/% $(CRT_DIR)/%, $(call rwildcard,$(LIB_DIR),*.c))
LIB_COMMON_OBJS := $(patsubst $(LIB_DIR)/%.c,$(BUILD)/lib/%.o,$(LIB_COMMON_SRC))
FS_OBJS         := $(patsubst $(FS_DIR)/%.c,$(BUILD)/lib/fs/%.o,$(FS_SRC))
CRT0_OBJ        := $(BUILD)/crt0.o
BUNDLE          := $(BUILD)/bundle.bin

CRT_OBJS := $(patsubst %.c,$(BUILD)/%.o,$(wildcard $(CRT_DIR)/*.c))
APP_ELFS := $(patsubst %.c,$(BUILD)/%.elf,$(wildcard apps/*.c))
APP_INC  := -nostdinc -isystem $(shell $(CC) -print-file-name=include) -Iinclude 

# Allow build/<core-program>.o to find core/<core-program>.c
vpath %.c $(CORE_DIR) $(DISK_PROG_DIR)

all: $(BUNDLE) $(DISK_ELFS) $(APP_ELFS)

$(BUILD)/mkbundle: ../tools/mkbundle.c
	@mkdir -p $(BUILD)
	gcc -O2 -Wall -o $@ $<

# Generic object rule: works for root files, core via vpath, and lib subdirs
$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/crt0.o: crt0.s
	@mkdir -p $(BUILD)
	$(CC) -c $< -o $@

# Font becomes part of the terminal server
$(BUILD)/font.o: ../assets/cp850-8x16.psf
	@mkdir -p $(BUILD)
	cd ../assets && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 \
		--rename-section .data=.rodata,alloc,load,readonly,data,contents \
		cp850-8x16.psf $(abspath $(BUILD)/font.o)

# Generic program link rule
$(BUILD)/%.elf: $(BUILD)/%.o $(LIB_COMMON_OBJS) $(CRT0_OBJ) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(BUILD)/$*.o $(LIB_COMMON_OBJS) $(CRT0_OBJ)

# fsd additionally links the filesystem library
$(BUILD)/fsd.elf: $(BUILD)/fsd.o $(LIB_COMMON_OBJS) $(FS_OBJS) $(CRT0_OBJ) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(BUILD)/fsd.o $(LIB_COMMON_OBJS) $(FS_OBJS) $(CRT0_OBJ)

# term additionally links the embedded font
$(BUILD)/term.elf: $(BUILD)/term.o $(BUILD)/font.o $(LIB_COMMON_OBJS) $(CRT0_OBJ) linker.ld
	$(LD) $(LDFLAGS) -o $@ $(BUILD)/term.o $(BUILD)/font.o $(LIB_COMMON_OBJS) $(CRT0_OBJ)

$(BUILD)/apps/%.o: apps/%.c
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -I.,$(CFLAGS)) $(APP_INC) -c $< -o $@

$(BUILD)/apps/%.elf: $(BUILD)/apps/%.o $(CRT_OBJS) $(LIB_COMMON_OBJS) $(CRT0_OBJ) linker.ld
	$(LD) $(LDFLAGS) -o $@ $< $(CRT_OBJS) $(LIB_COMMON_OBJS) $(CRT0_OBJ) 

$(BUNDLE): $(BUILD)/mkbundle $(CORE_PROGRAMS:%=$(BUILD)/%.elf)
	$(BUILD)/mkbundle $@ $(foreach p,$(CORE_PROGRAMS),$(p)=$(BUILD)/$(p).elf)

clean:
	rm -rf $(BUILD)

.PHONY: all clean
