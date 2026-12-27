/* Writes into the kernel: must be killed, and the desktop must survive. */
#include "linux.h"

int main(int argc, char **argv)
{
	(void)argc, (void)argv;
	print("Écriture dans le noyau...\n");
	*(volatile int *)0x100000 = 0;
	print("ERREUR : la mémoire du noyau n'est pas protégée\n");
	return 0;
}
