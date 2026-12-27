/* Snake: arrow keys. */
#include "../sdk/minimalos.h"

#define W 24
#define H 18
#define CELL 14

static int body[W * H];		/* cell numbers, head first */
static int len, dir, next, food, ticks;
static u32 seed;

static int on_snake(int cell, int n)
{
	for (int i = 0; i < n; i++)
		if (body[i] == cell)
			return 1;
	return 0;
}

static void step(void)
{
	int x = body[0] % W, y = body[0] / W;

	dir = next;
	x += (dir == KEY_RIGHT) - (dir == KEY_LEFT);
	y += (dir == KEY_DOWN) - (dir == KEY_UP);
	int head = y * W + x;

	if (x < 0 || y < 0 || x >= W || y >= H || on_snake(head, len - 1)) {
		len = 0;
		return;
	}
	int grow = head == food && len < W * H - 1;

	len += grow;
	for (int i = len - 1; i > 0; i--)
		body[i] = body[i - 1];
	body[0] = head;
	if (grow)
		do
			food = (seed = seed * 1103515245 + 12345) / 65536 % (W * H);
		while (on_snake(food, len));
}

APP("Snake", ICON_SNAKE, W * CELL, H * CELL + 28, 0)
{
	(void)b;
	if (!len) {
		len = 1;
		body[0] = H / 2 * W + 4;
		food = H / 2 * W + 12;
		dir = next = 0;		/* wait for a first arrow */
	}
	if (ev == EV_KEY && a >= KEY_UP && a <= KEY_RIGHT &&
	    (len == 1 || (a - 1) / 2 != (dir - 1) / 2))	/* no U-turn */
		next = a;
	if (ev == EV_TICK && next && ++ticks % 4 == 0)
		step();
	if (ev == EV_DRAW) {
		char buf[12];

		os->box(0, 0, W * CELL, H * CELL, 0, 0x14161F);
		for (int i = 0; i < len; i++)
			os->box(body[i] % W * CELL + 1, body[i] / W * CELL + 1,
				CELL - 2, CELL - 2, 4, i ? 0x4ECB8F : 0x7DF9C1);
		os->box(food % W * CELL + 2, food / W * CELL + 2,
			CELL - 4, CELL - 4, 5, 0xFF6B6B);
		os->text(os->text(12, H * CELL + 6, "Score : ", 0x8A90A6),
			 H * CELL + 6, os_num(len - 1, buf), 0xFFFFFF);
	}
}
