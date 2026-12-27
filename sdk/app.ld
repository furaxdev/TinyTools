ENTRY(app_main)
PHDRS { load PT_LOAD FLAGS(7); }
SECTIONS
{
	. = 0x40000000;
	.text : { KEEP(*(.header)) KEEP(*(.entry)) *(.text .text.*) } :load
	.rodata : { *(.rodata .rodata.*) } :load
	.data : { *(.data .data.*) } :load
	.bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :load
	/DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame*) }
	ASSERT(app_main == 0x40000018, "app_main must follow the header")
}
