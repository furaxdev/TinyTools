/* One loadable segment at 1 MiB, byte-packed. */
ENTRY(_start)
PHDRS { load PT_LOAD FLAGS(7); }
SECTIONS
{
	. = 0x100000;
	.text : { KEEP(*(.multiboot)) *(.text .text.*) } :load
	.rodata : { *(.rodata .rodata.*) } :load
	.data : { *(.data .data.*) } :load
	.bss (NOLOAD) : {
		*(.bss .bss.*) *(COMMON)
		/* Page tables and stack. Aligned here, not in an input section,
		 * which would page-align the whole segment in the file. */
		. = ALIGN(4096);
		pml4 = .; . += 6 * 4096;	/* PML4, PDPT, 4 page directories */
		pd = pml4 + 2 * 4096;
		. += 16384;	/* stack */
		stack_top = .;
	} :load
	/DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame*) }
}
