/* Integer calculator: mouse or keyboard. */
#include "../sdk/minimalos.h"

static int acc, cur, op, typed;

static void press(int c)
{
	if (c >= '0' && c <= '9') {
		if (cur < 100000000)
			cur = cur * 10 + c - '0';
		typed = 1;
	} else if (c == 'c') {
		acc = cur = op = typed = 0;
	} else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '=' || c == '\n') {
		if (typed || !op) {
			if (op == '+')
				acc += (unsigned)cur;
			else if (op == '-')
				acc -= (unsigned)cur;
			else if (op == '*')
				acc *= (unsigned)cur;
			else if (op == '/')	/* a fault would reboot the machine */
				acc = cur && !(cur == -1 && acc < -2147483647) ? acc / cur : 0;
			else if (typed)
				acc = cur;
		}
		op = c == '=' || c == '\n' ? 0 : c;
		cur = typed = 0;
	}
}

APP("Calculatrice", ICON_CALC, 208, 256, 0)
{
	static const char keys[] = "789/456*123-c0=+";

	if (ev == EV_KEY)
		press(a);
	if (ev == EV_CLICK && a >= 8 && b >= 56 && a < 200 && b < 248)
		press(keys[(b - 56) / 48 * 4 + (a - 8) / 48]);
	if (ev == EV_DRAW) {
		char buf[12];

		os->box(10, 8, 188, 40, 8, 0x14161F);
		os->text(20, 20, os_num(typed ? cur : acc, buf), 0x7DF9C1);
		for (int i = 0; i < 16; i++) {
			int x = 8 + i % 4 * 48, y = 56 + i / 4 * 48;
			char label[2] = { keys[i] };

			os->box(x + 2, y + 2, 44, 44, 10,
				i == 14 ? 0x3DAEE9 : i % 4 == 3 ? 0x4B5070 : 0x343848);
			os->text(x + 20, y + 16, label, 0xFFFFFF);
		}
	}
}
