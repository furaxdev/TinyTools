include ../size.mk

OUT := ../build/os
# No red zone and no SSE: the kernel does not set them up.
CFLAGS := $(SIZE_CFLAGS) -m64 -mno-red-zone -mgeneral-regs-only
QEMU := qemu-system-x86_64
QEMUFLAGS := -display none -serial mon:stdio -no-reboot

.PHONY: all run

all: $(OUT)/kernel

# Linked as ELF64, then rewrapped as ELF32 for QEMU's Multiboot1 loader.
# kernel.elf keeps the section headers so that size.sh can list them.
$(OUT)/kernel: boot.S kernel.c linker.ld Makefile ../size.mk
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(SIZE_LDFLAGS) -T linker.ld boot.S kernel.c -o $(OUT)/kernel.elf64
	objcopy -O elf32-i386 $(OUT)/kernel.elf64 $(OUT)/kernel.elf
	strip $(STRIP_FLAGS) -o $@ $(OUT)/kernel.elf

run: all
	@echo "Quitter QEMU : Ctrl-A puis X"
	$(QEMU) $(QEMUFLAGS) -kernel $(OUT)/kernel
