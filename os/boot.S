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

	/* Identity-map the first 4 GiB with 2 MiB pages (RAM and framebuffer).
	 * The tables live in .bss, zeroed by the loader. */
	mov $pml4, %edi
	mov %edi, %cr3
	lea 0x1003(%edi), %eax		/* pdpt, present, writable */
	mov %eax, (%edi)
	lea 0x5003(%edi), %eax		/* last page directory */
	mov $4, %ecx
1:	mov %eax, 0x0FF8(%edi, %ecx, 8)	/* pdpt[ecx - 1] */
	sub $0x10, %ah			/* previous directory */
	loop 1b

	mov $pd, %edi
	mov $0x83, %eax			/* present, writable, 2 MiB page */
	mov $2048, %ecx
2:	mov %eax, (%edi)
	add $0x200000, %eax
	add $8, %edi
	loop 2b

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
	mov $0x10, %eax
	mov %eax, %ss
	mov $stack_top, %esp
	mov %ebx, %edi			/* Multiboot information */
	call kmain			/* never returns */

	/* The unused null descriptor holds the GDT pointer. */
	.section .data.gdt, "aw"
	.globl gdt
gdt:
	.word 7 * 8 - 1			/* limit */
	.long gdt			/* base */
	.word 0
	.quad 0x00209A0000000000	/* 0x08: kernel code, 64-bit */
	.quad 0x0000920000000000	/* 0x10: kernel data */
	.quad 0x0000F20000000000	/* 0x18: user data */
	.quad 0x0020FA0000000000	/* 0x20: user code, 64-bit */
	.quad 0, 0			/* 0x28: TSS, filled by linux_init */

	.section .note.GNU-stack, "", @progbits
