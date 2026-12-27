/* Arguments, SSE, the heap: what an ordinary program relies on. */
#include "linux.h"

int main(int argc, char **argv)
{
	print("Bonjour depuis un programme Linux !\n");
	for (int i = 1; i < argc; i++) {
		print("argument : ");
		print(argv[i]);
		print("\n");
	}
	volatile double x = 6.0, y = 7.0;	/* SSE registers */
	long heap = sys(12, 0, 0, 0);		/* brk */

	sys(12, heap + 4096, 0, 0);
	*(volatile int *)heap = x * y;
	if (*(int *)heap == 42)
		print("6 x 7 = 42\n");
	return 0;
}
