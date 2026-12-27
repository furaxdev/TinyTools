/* The bare minimum to write a static Linux program without a libc. */
static long sys(long nr, long a, long b, long c)
{
	long r;

	__asm__ volatile("syscall" : "=a"(r) : "a"(nr), "D"(a), "S"(b), "d"(c)
			 : "rcx", "r11", "memory");
	return r;
}

static void print(const char *s)
{
	long n = 0;

	while (s[n])
		n++;
	sys(1, 1, (long)s, n);
}

int main(int argc, char **argv);

__asm__(".globl _start\n"
	"_start:\n\t"
	"mov (%rsp), %rdi\n\t"
	"lea 8(%rsp), %rsi\n\t"
	"and $-16, %rsp\n\t"
	"call main\n\t"
	"mov %eax, %edi\n\t"
	"mov $231, %eax\n\t"		/* exit_group */
	"syscall\n");
