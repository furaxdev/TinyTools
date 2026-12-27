/* Runs static x86_64 Linux programs in ring 3.
 *
 * One program at a time, in the 4 MiB at 0x400000; the desktop waits for it.
 * Only those two pages are accessible to the program. */
#include "../sdk/minimalos.h"
#include "io.h"
#include "linux.h"

#define USER 0x400000ul
#define USER_END 0x800000ul
#define USER_PHYS 0x4000000ul	/* 64 MiB */
#define STACK 0x10000ul		/* room kept for the stack */

extern u64 pml4[], pd[], gdt[];
extern char fault_entry[], syscall_entry[], timer_entry[];
extern long enter_user(u64 entry, u64 stack);
extern void leave_user(long status) __attribute__((noreturn));

u64 kernel_rsp, user_rsp;
u8 trap_stack[4096] __attribute__((aligned(16)));

static u32 tss[26];
static struct { u64 low, high; } idt[33];
static struct { char name[24]; const u8 *image; u32 size; } prog[16];
static int progs, running;
static u64 brk_start, brk_now;

/* Program output: the terminal's console and the serial port. */
static void output(const char *s, u64 n)
{
	while (n--) {
		con_put(*s);
		while (!(inb(0x3FD) & 0x20))
			;
		outb(0x3F8, *s++);
	}
}

static void print(const char *s)
{
	while (*s)
		output(s++, 1);
}

static void gate(int vector, void *handler)
{
	u64 h = (u64)handler;		/* the kernel is below 4 GiB */

	idt[vector].low = (h & 0xFFFF) | 0x08 << 16 |
			  0x8E00ul << 32 | (h >> 16) << 48;
}

void linux_init(void)
{
	u64 t = (u64)tss, r;
	struct __attribute__((packed)) { u16 limit; u64 base; } idtr = {
		sizeof idt - 1, (u64)idt
	};

	/* TSS: stack for exceptions from ring 3, no I/O ports for it. */
	tss[1] = (u64)trap_stack + sizeof trap_stack;
	tss[25] = sizeof tss << 16;
	gdt[5] = (sizeof tss - 1) | (t & 0xFFFFFF) << 16 | 0x89ul << 40 |
		 (t >> 24 & 0xFF) << 56;
	__asm__ volatile("ltr %w0" : : "r"(0x28));

	for (int i = 0; i < 32; i++)
		gate(i, fault_entry);
	gate(32, timer_entry);
	__asm__ volatile("lidt %0" : : "m"(idtr));

	/* PIC: IRQs at vector 32, only the timer unmasked. */
	static const u8 pic[][2] = {
		{0x20, 0x11}, {0x21, 0x20}, {0x21, 4}, {0x21, 1}, {0x21, 0xFE},
		{0xA1, 0xFF},
	};
	for (int i = 0; i < 6; i++)
		outb(pic[i][0], pic[i][1]);

	/* SYSCALL/SYSRET; interrupts and direction flag cleared on entry. */
	wrmsr(0xC0000080, 0x501);				/* EFER: SCE */
	wrmsr(0xC0000081, 0x0013000800000000ul);		/* STAR */
	wrmsr(0xC0000082, (u64)syscall_entry);			/* LSTAR */
	wrmsr(0xC0000084, 0x600);				/* SFMASK */

	/* SSE: every x86_64 program may use it. */
	__asm__ volatile("mov %%cr0, %0; and $~4, %0; or $2, %0; mov %0, %%cr0\n\t"
			 "mov %%cr4, %0; or $0x600, %0; mov %0, %%cr4" : "=r"(r));
}

/* A Multiboot module that is an ELF file becomes a command. */
void linux_add(const char *path, const u8 *image, u32 size)
{
	const char *name = path;
	int i = 0;

	/* an image above USER would be hidden while the program is mapped */
	if (progs == 16 || (u64)image + size > USER)
		return;
	for (; *path && *path != ' '; path++)
		if (*path == '/')
			name = path + 1;
	while (i < 23 && name[i] && name[i] != ' ')
		prog[progs].name[i] = name[i], i++;
	prog[progs].image = image;
	prog[progs].size = size;
	for (char *p = SHARED->programs; i && p < SHARED->programs + 200; p++)
		if (!*p) {
			copy(p, prog[progs].name, i);
			p[i] = ' ';
			break;
		}
	progs++;
}

/* Is [p, p + n) inside the program's memory? */
static int ok(u64 p, u64 n)
{
	return p >= USER && p <= USER_END && n <= USER_END - p;
}

long linux_call(u64 nr, u64 a, u64 b, u64 c)
{
	switch (nr) {
	case 1:					/* write */
		if (a != 1 && a != 2)
			return -9;		/* EBADF */
		if (!ok(b, c))
			return -14;		/* EFAULT */
		output((const char *)b, c);
		return c;
	case 20: {				/* writev */
		long total = 0;

		if (c > 1024 || !ok(b, c * 16))
			return -14;
		for (const u64 *v = (const u64 *)b; c--; v += 2) {
			long r = linux_call(1, a, v[0], v[1]);

			if (r < 0)
				return r;
			total += r;
		}
		return total;
	}
	case 12:				/* brk */
		if (a >= brk_start && a <= USER_END - STACK)
			brk_now = a;
		return brk_now;
	case 158:				/* arch_prctl(ARCH_SET_FS) */
		if (a != 0x1002 || !ok(b, 0))
			return -22;		/* EINVAL */
		wrmsr(0xC0000100, b);
		return 0;
	case 60:				/* exit */
	case 231:				/* exit_group */
		leave_user(a & 255);
	}
	char num[12];

	print("[appel système non géré : ");
	print(os_num(nr, num));
	print("]\n");
	return -38;				/* ENOSYS */
}

void fault(void)
{
	if (!running) {				/* kernel or app: reboot */
		outb(0x64, 0xFE);
		for (;;)
			;
	}
	print("Erreur de segmentation\n");
	leave_user(139);
}

/* While a program runs, Ctrl+C is the only input that matters. */
void timer(void)
{
	static u8 ctrl;

	outb(0x20, 0x20);			/* end of interrupt */
	while (inb(0x64) & 1) {
		u8 v = inb(0x60);

		if ((v & 0x7F) == 0x1D)
			ctrl = !(v & 0x80);
		if (ctrl && v == 0x2E) {
			ctrl = 0;
			print("^C\n");
			leave_user(130);
		}
	}
}

/* Copies the loadable segments; returns the entry point, or 0 if unsupported. */
static u64 load(const u8 *image, u32 size)
{
	const u64 *h = (const u64 *)image;
	u64 entry = h[3], phoff = h[4];
	u32 phnum = *(const u16 *)(image + 56);

	/* 64-bit little endian, ET_EXEC, x86_64 */
	if (size < 64 || image[4] != 2 || image[5] != 1 || h[2] << 32 != 0x003E000200000000ul ||
	    phoff > size || phnum > (size - phoff) / 56 || !ok(entry, 1))
		return 0;
	brk_start = USER;
	for (u32 i = 0; i < phnum; i++) {
		const u64 *p = (const u64 *)(image + phoff + i * 56);
		u64 offset = p[1], addr = p[2], filesz = p[4], memsz = p[5];

		if ((u32)p[0] != 1)		/* PT_LOAD */
			continue;
		if (!ok(addr, memsz) || addr + memsz > USER_END - STACK ||
		    filesz > memsz || offset > size || filesz > size - offset)
			return 0;
		u8 *to = (u8 *)addr;
		const u8 *from = image + offset;

		__asm__ volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(filesz)
				 : : "memory");
		if (addr + memsz > brk_start)
			brk_start = addr + memsz;
	}
	brk_now = brk_start = (brk_start + 4095) & ~4095ul;
	return entry;
}

/* argc, argv[], NULL, envp NULL, auxv AT_NULL, as the System V ABI wants. */
static u64 stack(const char *cmd)
{
	char *text = (char *)USER_END - 256;
	u64 *sp = (u64 *)(USER_END - 512), argc = 0;
	int n = 0;

	while (n < 255 && cmd[n])
		text[n] = cmd[n], n++;
	for (int i = 0; i < n && argc < 16; i++) {
		if (text[i] == ' ')
			text[i] = 0;
		else if (!i || !text[i - 1])
			sp[1 + argc++] = (u64)(text + i);
	}
	sp[0] = argc;
	return (u64)sp;
}

/* Runs "name arguments..." and returns its exit status, -1 if it cannot. */
int linux_run(const char *cmd)
{
	int n;

	for (n = 0; n < progs; n++) {
		int i = 0;

		while (prog[n].name[i] && prog[n].name[i] == cmd[i])
			i++;
		if (!prog[n].name[i] && (!cmd[i] || cmd[i] == ' '))
			break;
	}
	if (n == progs)
		return -1;

	/* map the two pages, user accessible at every level */
	u64 old[2] = { pd[2], pd[3] };

	pml4[0] |= 4;
	*(u64 *)(pml4[0] & ~4095ul) |= 4;
	pd[2] = USER_PHYS | 0x87;
	pd[3] = (USER_PHYS + 0x200000) | 0x87;
	__asm__ volatile("mov %%cr3, %%rax; mov %%rax, %%cr3" : : : "rax", "memory");
	fill((u32 *)USER, 0, (USER_END - USER) / 4);

	u64 entry = load(prog[n].image, prog[n].size);
	int status = -1;

	if (entry) {
		running = 1;
		status = enter_user(entry, stack(cmd));
		running = 0;
		wrmsr(0xC0000100, 0);
	}
	pd[2] = old[0];
	pd[3] = old[1];
	__asm__ volatile("mov %%cr3, %%rax; mov %%rax, %%cr3" : : : "rax", "memory");
	return status;
}
