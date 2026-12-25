/* One loadable segment at 1 MiB, byte-packed. */
ENTRY(_start)
PHDRS { load PT_LOAD FLAGS(7); }
SECTIONS
{
	. = 0x100000;
	.text : { KEEP(*(.multiboot)) *(.text .text.*) } :load
	.rodata : { *(.rodata .rodata.*) } :load
	.data : { *(.data .data.*) } :load
	.bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :load
	/DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame*) }
}
