/* Never ends: stopped with Ctrl+C. */
#include "linux.h"

int main(int argc, char **argv)
{
	(void)argc, (void)argv;
	print("Boucle infinie, Ctrl+C pour arrêter.\n");
	for (;;)
		;
}
