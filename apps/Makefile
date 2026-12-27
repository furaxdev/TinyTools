# Every apps/<name>.c becomes the flat binary build/apps/<name>.
include ../size.mk

OUT := ../build/apps
CFLAGS := $(SIZE_CFLAGS) -m64 -mno-red-zone -mgeneral-regs-only
APPS := $(patsubst %.c,$(OUT)/%,$(wildcard *.c))

.PHONY: all

all: $(APPS)

# <name>.elf keeps the section headers so that size.sh can list them.
$(OUT)/%: %.c ../sdk/minimalos.h ../sdk/app.ld ../size.mk Makefile
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(SIZE_LDFLAGS) -T ../sdk/app.ld $< -o $@.elf
	objcopy -O binary $@.elf $@
