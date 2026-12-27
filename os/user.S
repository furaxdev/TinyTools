/* Ring 3 entry and exit, system calls, interrupts. See linux.c. */

/* long enter_user(u64 entry, u64 stack): returns when leave_user() is called. */
	.section .text.enter_user, "ax"
	.globl enter_user, leave_user
enter_user:
	push %rbx
	push %rbp
	push %r12
	push %r13
	push %r14
	push %r15
	mov %rsp, kernel_rsp(%rip)
	push $0x1B			/* user data */
	push %rsi
	push $0x202			/* interrupts on */
	push $0x23			/* user code */
	push %rdi
	/* Linux starts programs with cleared registers. */
	xor %eax, %eax
	xor %ebx, %ebx
	xor %ecx, %ecx
	xor %edx, %edx
	xor %esi, %esi
	xor %edi, %edi
	xor %ebp, %ebp
	xor %r8d, %r8d
	xor %r9d, %r9d
	xor %r10d, %r10d
	xor %r11d, %r11d
	xor %r12d, %r12d
	xor %r13d, %r13d
	xor %r14d, %r14d
	xor %r15d, %r15d
	iretq

/* void leave_user(long status): makes enter_user() return status. */
leave_user:
	mov kernel_rsp(%rip), %rsp
	mov %rdi, %rax
	pop %r15
	pop %r14
	pop %r13
	pop %r12
	pop %rbp
	pop %rbx
	ret

/* SYSCALL: every register but rax, rcx and r11 is preserved, as on Linux. */
	.section .text.syscall_entry, "ax"
	.globl syscall_entry
syscall_entry:
	mov %rsp, user_rsp(%rip)
	mov $trap_stack + 4096, %esp
	pushq user_rsp(%rip)
	push %rcx			/* return address */
	push %r11			/* flags */
	push %rdi
	push %rsi
	push %rdx
	push %r10
	push %r8
	push %r9
	push %r9			/* alignment */
	mov %rdx, %rcx
	mov %rsi, %rdx
	mov %rdi, %rsi
	mov %rax, %rdi
	call linux_call
	pop %r9
	pop %r9
	pop %r8
	pop %r10
	pop %rdx
	pop %rsi
	pop %rdi
	pop %r11
	pop %rcx
	pop %rsp
	sysretq

/* Any CPU exception. The kernel does not look at the frame. */
	.section .text.fault_entry, "ax"
	.globl fault_entry
fault_entry:
	cld
	call fault

/* IRQ0, only unmasked and enabled while a program runs. */
	.section .text.timer_entry, "ax"
	.globl timer_entry
timer_entry:
	push %rax
	push %rcx
	push %rdx
	push %rsi
	push %rdi
	push %r8
	push %r9
	push %r10
	push %r11
	cld
	call timer
	pop %r11
	pop %r10
	pop %r9
	pop %r8
	pop %rdi
	pop %rsi
	pop %rdx
	pop %rcx
	pop %rax
	iretq

	.section .note.GNU-stack, "", @progbits
