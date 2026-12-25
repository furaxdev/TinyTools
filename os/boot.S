/* Multiboot1 entry (32-bit protected mode, paging off) -> 64-bit long mode. */

	.section .multiboot, "ax"
	.code32
	.balign 4
	.long 0x1BADB002		/* magic */
	.long 0				/* flags: the loader reads the ELF headers */
	.long -0x1BADB002		/* checksum */

	.globl _start
_start:
	cld				/* the C ABI requires DF=0 */

	/* Identity-map the first 2 MiB (covers the kernel and VGA memory).
	 * The tables live in .bss, zeroed by the loader. */
	mov $pml4, %edi
	mov %edi, %cr3
	lea 0x1003(%edi), %eax		/* pdpt, present, writable */
	mov %eax, (%edi)
	add $0x10, %ah			/* pd, same flags */
	mov %eax, 0x1000(%edi)
	movb $0x83, 0x2000(%edi)	/* present, writable, 2 MiB page */

	mov %cr4, %eax
	or $0x20, %al			/* PAE */
	mov %eax, %cr4
	mov $0xC0000080, %ecx		/* EFER */
	rdmsr
	or $1, %ah			/* LME */
	wrmsr
	mov %cr0, %eax
	bts $31, %eax			/* PG */
	mov %eax, %cr0

	lgdt gdt
	ljmp $8, $long_mode

	.code64
long_mode:
	mov $stack_top, %esp
	call kmain
1:	hlt				/* interrupts are off: the CPU stays here */
	jmp 1b

	/* The unused null descriptor holds the GDT pointer. */
	.section .data.gdt, "aw"
gdt:
	.word 15			/* limit */
	.long gdt			/* base */
	.word 0
	.quad 0x00209A0000000000	/* 0x08: 64-bit code */

	.section .note.GNU-stack, "", @progbits
