# Every programs/<name>.c becomes a static Linux executable, build/programs/<name>.
# It runs unchanged on Linux and on MinimalOS.
include ../size.mk

OUT := ../build/programs
PROGRAMS := $(patsubst %.c,$(OUT)/%,$(wildcard *.c))

.PHONY: all

all: $(PROGRAMS)

# -U_FORTIFY_SOURCE and SSE stay at the compiler's defaults: nothing special.
$(OUT)/%: %.c linux.h ../size.mk Makefile
	@mkdir -p $(OUT)
	$(CC) $(SIZE_CFLAGS) $(SIZE_LDFLAGS) $< -o $@.elf
	strip $(STRIP_FLAGS) -o $@ $@.elf
