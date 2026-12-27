/* Pixel painting: pick a colour, click or drag. */
#include "../sdk/minimalos.h"

#define W 80
#define H 50
#define CELL 5

static const u32 pal[] = {
	0xFFFFFF, 0x11131A, 0xFF6B6B, 0xFFB454, 0xFFE66D, 0x7DF9C1, 0x54A0FF, 0x6C5CE7,
};
static u8 canvas[H][W];	/* palette indexes; 0 = white */
static u8 colour;	/* XOR 1, so that black is the initial colour */

static int last_x, last_y;

/* Fills every cell from the previous point: fast drags leave no holes. */
static void stroke(int x, int y)
{
	int dx = x - last_x, dy = y - last_y;
	int n = ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)) / CELL + 1;

	for (int i = 1; i <= n; i++) {
		int px = last_x + dx * i / n, py = last_y + dy * i / n;

		if (px >= 0 && py >= 0 && px < W * CELL && py < H * CELL)
			canvas[py / CELL][px / CELL] = colour ^ 1;
	}
	last_x = x, last_y = y;
}

APP("Paint", ICON_PAINT, W * CELL, H * CELL + 40, 0)
{
	if (ev == EV_CLICK || ev == EV_DRAG) {
		if (b >= H * CELL) {
			if (a >= 0 && a < 8 * 32)
				colour = (a / 32) ^ 1;
		} else {
			if (ev == EV_CLICK)
				last_x = a, last_y = b;
			stroke(a, b);
		}
	}
	if (ev == EV_DRAW) {
		os->box(0, 0, W * CELL, H * CELL, 0, 0xFFFFFF);
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
				if (canvas[y][x])
					os->box(x * CELL, y * CELL, CELL, CELL, 0, pal[canvas[y][x]]);
		for (int i = 0; i < 8; i++) {
			int big = i == (colour ^ 1);

			os->box(i * 32 + 9 - big * 3, H * CELL + 9 - big * 3,
				22 + big * 6, 22 + big * 6, 11 + big * 3, pal[i]);
		}
	}
}
