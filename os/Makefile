include ../size.mk

OUT := ../build/os
# No red zone and no SSE: the kernel does not set them up.
CFLAGS := $(SIZE_CFLAGS) -m64 -mno-red-zone -mgeneral-regs-only
QEMU := qemu-system-x86_64
comma := ,
empty :=
space := $(empty) $(empty)
# Each app is passed to the kernel as a Multiboot module.
# Order of the desktop and taskbar icons; apps not listed come last.
ORDER := files browser terminal notes calc paint snake settings
ALL := $(patsubst ../apps/%.c,%,$(wildcard ../apps/*.c))
SORTED := $(filter $(ALL),$(ORDER)) $(filter-out $(ORDER),$(ALL))
# Linux programs are modules too: the kernel tells them apart by their header.
PROGRAMS := $(patsubst ../programs/%.c,../build/programs/%,$(wildcard ../programs/*.c))
MODULES = $(subst $(space),$(comma),$(strip $(addprefix ../build/apps/,$(SORTED)) $(PROGRAMS)))
QEMUFLAGS := -serial mon:stdio -no-reboot -rtc base=localtime -nic user,model=rtl8139

.PHONY: all run modules

all: $(OUT)/kernel

# Linked as ELF64, then rewrapped as ELF32 for QEMU's Multiboot1 loader.
# kernel.elf keeps the section headers so that size.sh can list them.
$(OUT)/kernel: boot.S user.S kernel.c linux.c linux.h io.h font.h ../sdk/minimalos.h linker.ld Makefile ../size.mk
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(SIZE_LDFLAGS) -T linker.ld boot.S user.S kernel.c linux.c -o $(OUT)/kernel.elf64
	objcopy -O elf32-i386 $(OUT)/kernel.elf64 $(OUT)/kernel.elf
	strip $(STRIP_FLAGS) -o $@ $(OUT)/kernel.elf

modules:
	@echo $(SORTED)

run: all
	@echo "Quitter QEMU : fermer la fenêtre, ou Ctrl-A puis X dans ce terminal"
	$(QEMU) $(QEMUFLAGS) -kernel $(OUT)/kernel -initrd "$(MODULES)"
