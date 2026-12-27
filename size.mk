# Size rules shared by every binary. Changing a flag changes the measurements.
CC := clang

SIZE_CFLAGS := -Os -ffreestanding -nostdlib -static -fno-pic -fno-pie \
	-fno-asynchronous-unwind-tables -fno-unwind-tables -fno-stack-protector \
	-fcf-protection=none -ffunction-sections -fdata-sections \
	-fno-builtin -Wall -Wextra -Werror

# -n: no page alignment between sections. One RWX segment is intentional.
SIZE_LDFLAGS := -Wl,-n -Wl,--gc-sections -Wl,--build-id=none \
	-Wl,--no-warn-rwx-segments

# Removes symbols, useless sections and the ELF section header table.
STRIP_FLAGS := -s -R .comment -R '.note*' -R '.eh_frame*' --strip-section-headers
