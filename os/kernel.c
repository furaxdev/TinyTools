/* MinimalOS: a polled, single-task desktop. Apps are Multiboot modules that
 * react to events (see sdk/minimalos.h). No interrupts, no protection. */
#include "../sdk/minimalos.h"
#include "font.h"

#define W 1024
#define H 768
#define PANEL 48		/* taskbar height */
#define TITLE 32		/* title bar height */
#define MAX_APPS 8
#define SLOT 0x200000u		/* memory of one app: 2 MiB */
#define SLOTS 0x2000000u	/* physical address of the first app */
#define APP_BASE 0x40000000ul	/* where the running app is mapped */

#define BACK ((u32 *)0x1000000)	/* back buffer */
#define WALL ((u32 *)0x1400000)	/* rendered wallpaper */

#define ACCENT 0x3DAEE9
#define INK 0xE6E9F0

extern unsigned long pd[];

static u32 *screen;
static u16 glyphs[256];		/* offset of each glyph in font_data */
static int ox, oy;		/* drawing origin */
static int cl, ct, cr = W, cb = H;	/* clip rectangle, screen coordinates */

static struct app_header head[MAX_APPS];
static struct win { u8 open, min, max; int x, y, w, h; } win[MAX_APPS], saved[MAX_APPS];
static u8 z[MAX_APPS];		/* open windows, bottom first */
static int apps, shown, menu, dirty = 1;
static u32 ticks;

static inline void outb(u16 port, u8 v)
{
	__asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port));
}

static inline u8 inb(u16 port)
{
	u8 v;
	__asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
	return v;
}

static inline void outw(u16 port, u16 v)
{
	__asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(port));
}

static inline void outl(u16 port, u32 v)
{
	__asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(port));
}

static inline u32 inl(u16 port)
{
	u32 v;
	__asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(port));
	return v;
}

/* n is in bytes, rounded up to 8: qwords make screen copies much faster. */
static void copy(void *dst, const void *src, unsigned long n)
{
	n = (n + 7) / 8;
	__asm__ volatile("rep movsq" : "+D"(dst), "+S"(src), "+c"(n) : : "memory");
}

static void fill(u32 *dst, u32 v, unsigned long n)
{
	__asm__ volatile("rep stosl" : "+D"(dst), "+c"(n) : "a"(v) : "memory");
}

/* ---- serial port (boot message, used by the tests) ---- */

static void serial_print(const char *s)
{
	outb(0x3F9, 0x00);	/* interrupts off */
	outb(0x3FB, 0x80);	/* divisor latch on */
	outb(0x3F8, 0x01);	/* 115200 baud */
	outb(0x3F9, 0x00);
	outb(0x3FB, 0x03);	/* 8N1 */
	outb(0x3FC, 0x03);
	for (; *s; s++) {
		while (!(inb(0x3FD) & 0x20))
			;
		outb(0x3F8, *s);
	}
}

/* ---- drawing ---- */

/* Coverage (0..16) of the corner pixel at (dx, dy) from the arc centre. */
static int corner(int dx, int dy, int r)
{
	int n = 0;

	for (int i = 1; i < 8; i += 2)
		for (int j = 1; j < 8; j += 2) {
			int x = dx * 8 - i, y = dy * 8 - j;

			n += x * x + y * y <= r * r * 64;
		}
	return n;
}

static void blend(u32 *p, u32 c, u32 a)		/* a: 0..256 */
{
	u32 d = *p;

	*p = (((d & 0xFF00FF) * (256 - a) + (c & 0xFF00FF) * a) >> 8 & 0xFF00FF) |
	     (((d & 0x00FF00) * (256 - a) + (c & 0x00FF00) * a) >> 8 & 0x00FF00);
}

static void box(int x, int y, int w, int h, int r, u32 c)
{
	u32 a = c >> 24 ? c >> 24 : 256;

	x += ox, y += oy;
	for (int py = y < ct ? ct : y; py < y + h && py < cb; py++) {
		int ey = py - y < y + h - 1 - py ? py - y : y + h - 1 - py;

		for (int px = x < cl ? cl : x; px < x + w && px < cr; px++) {
			int ex = px - x < x + w - 1 - px ? px - x : x + w - 1 - px;
			u32 k = a;

			if (ex < r && ey < r)
				k = a * corner(r - ex, r - ey, r) >> 4;
			if (k == 256)
				BACK[py * W + px] = c;
			else
				blend(BACK + py * W + px, c, k);
		}
	}
}

static int text(int x, int y, const char *s, u32 c)
{
	while (*s) {
		u32 ch = (u8)*s++;

		if (ch >= 0xC0)		/* two-byte UTF-8: Latin-1 */
			ch = (ch & 3) << 6 | (*s++ & 63);
		const u8 *g = font_data + glyphs[ch];
		int cols = g[0] & 15, top = g[1] >> 4, rows = g[1] & 15, bit = 0;

		for (int j = 0; j < rows; j++)
			for (int i = 0; i < cols; i++, bit += 2) {
				int v = g[2 + bit / 8] >> bit % 8 & 3;
				int px = x + ox + i, py = y + oy + top + j;

				if (v && px >= cl && px < cr && py >= ct && py < cb)
					blend(BACK + py * W + px, c, v * 256 / 3);
			}
		x += g[0] >> 4;
	}
	return x;
}

static void font_init(void)
{
	int at = 0;

	for (unsigned i = 0; i < 95 + sizeof font_extra; i++) {
		glyphs[i < 95 ? i + 32 : font_extra[i - 95]] = at;
		at += 2 + ((font_data[at] & 15) * (font_data[at + 1] & 15) * 2 + 7) / 8;
	}
}

/* ---- icons: rounded boxes on a 48 x 48 grid ---- */

static const u32 ink[] = {
	0x3DAEE9, 0xFFFFFF, 0x2980C4, 0x6CC4F5, 0xFFC857, 0x2B2F3E,
	0xFF6B6B, 0x4ECB8F, 0x8A90A6, 0xB48EF5,
};

/* x, y, w, h, radius, colour; w = 0 ends an icon */
static const u8 shapes[] = {
	4,4,40,40,12,0,  12,12,10,24,5,1,  26,12,10,14,5,1,  26,30,10,6,3,1, 0,0,0,	/* logo */
	4,8,20,12,4,2,  4,13,40,30,5,2,  4,18,40,25,5,3, 0,0,0,				/* folder */
	9,4,30,40,5,1,  15,13,18,3,1,8,  15,21,18,3,1,8,  15,29,12,3,1,8, 0,0,0,	/* text */
	4,4,40,40,12,4,  12,11,24,27,3,1,  17,17,14,2,1,8,  17,23,14,2,1,8,
		17,29,9,2,1,8, 0,0,0,							/* notes */
	4,4,40,40,12,8,  11,10,26,9,3,5,  11,23,8,7,2,1,  20,23,8,7,2,1,
		29,23,8,7,2,0,  11,32,8,7,2,1,  20,32,8,7,2,1,  29,32,8,7,2,0, 0,0,0,	/* calculator */
	4,4,40,40,12,1,  11,11,11,11,5,6,  26,11,11,11,5,4,  11,26,11,11,5,7,
		26,26,11,11,5,9, 0,0,0,							/* paint */
	4,4,40,40,12,5,  10,30,20,8,4,7,  22,14,8,24,4,7,  22,14,16,8,4,7,
		33,29,8,8,4,6, 0,0,0,							/* snake */
	4,4,40,40,12,8,  21,9,6,30,3,1,  9,21,30,6,3,1,  13,13,22,22,11,1,
		19,19,10,10,5,8, 0,0,0,							/* settings */
	4,4,40,40,12,6,  15,17,18,21,4,1,  12,13,24,4,2,1,  20,9,8,5,2,1,
		20,21,2,13,1,6,  26,21,2,13,1,6, 0,0,0,					/* trash */
	4,4,40,40,12,9,  15,15,18,18,5,1, 0,0,0,					/* app */
	4,4,40,40,12,0,  11,13,13,8,3,1,  11,17,26,18,4,1, 0,0,0,			/* files */
	4,4,40,40,20,2,  10,10,28,28,14,1,  13,13,22,22,11,0,  22,10,4,28,1,1,
		10,22,28,4,1,1,  17,10,14,28,7,1,  20,13,8,22,4,0,  22,13,4,22,1,1,
		13,22,22,4,1,1, 0,0,0,							/* web */
};

static void icon(int x, int y, int id, int size)
{
	const u8 *s = shapes;

	for (; id; s += 3)	/* skip: 3-byte terminators */
		if (s[2])
			s += 3;
		else
			id--;
	for (; s[2]; s += 6)
		box(x + s[0] * size / 48, y + s[1] * size / 48,
		    s[2] * size / 48, s[3] * size / 48, s[4] * size / 48, ink[s[5]]);
}

/* ---- video ---- */

/* Bochs/QEMU display interface: W x H, 32 bpp, linear framebuffer. */
static void video_init(void)
{
	static const u16 mode[][2] = { {4, 0}, {1, W}, {2, H}, {3, 32}, {4, 0x41} };

	for (int i = 0; i < 5; i++) {
		outw(0x1CE, mode[i][0]);
		outw(0x1CF, mode[i][1]);
	}
	for (u32 dev = 0; dev < 32; dev++) {
		outl(0xCF8, 0x80000000u | dev << 11);
		if (inl(0xCFC) != 0x11111234)
			continue;
		outl(0xCF8, 0x80000010u | dev << 11);
		screen = (u32 *)(unsigned long)(inl(0xCFC) & ~15u);
	}
}

/* Sky gradient, a sun and three layers of rolling hills. */
static void wallpaper(int theme)
{
	static const u32 t[3][5] = {	/* sky top, sky bottom, hills back to front */
		{ 0x1B1F4B, 0xE58C8A, 0x8E5A9F, 0x5B3F86, 0x2E2556 },
		{ 0x0B2A4A, 0x9FE0E8, 0x3E9BC4, 0x1F6E9C, 0x0E466B },
		{ 0x12343B, 0xF2D49B, 0x74AD7A, 0x3C8C63, 0x1D5445 },
	};
	const u32 *c = t[theme];

	for (int y = 0; y < H; y++) {
		fill(BACK + y * W, c[0], W);
		for (int x = 0; x < W; x++)
			blend(BACK + y * W + x, c[1], y * 256 / H);
	}
	box(690, 250, 180, 180, 90, 0x30FFF2C0);
	box(720, 280, 120, 120, 60, 0xFFFFF2C0);
	for (int k = 0; k < 3; k++)
		for (int x = 0; x < W; x++) {
			int s = (x * (k + 2) / 3 + k * 217) % 512;

			if (s > 256)
				s = 512 - s;
			s = s * s * (768 - 2 * s) >> 16;	/* smooth wave */
			box(x, 420 + k * 90 - s * (130 - k * 30) / 256, 1, H, 0, c[2 + k]);
		}
	copy(WALL, BACK, W * H * 4);
}

/* ---- apps ---- */

static void launch(int id);

static void redraw(void)
{
	dirty = 1;
}

static Os os = { 0, 0, box, text, icon, launch, redraw };

static void call(int n, int ev, int a, int b)
{
	os.w = win[n].w;
	os.h = win[n].h;
	pd[APP_BASE / SLOT] = (SLOTS + n * SLOT) | 0x83;
	__asm__ volatile("invlpg (%0)" : : "r"(APP_BASE) : "memory");
	((void (*)(const Os *, int, int, int))(APP_BASE + sizeof(struct app_header)))
		(&os, ev, a, b);
}

struct module { u32 start, end, cmdline, pad; };

static void load_apps(const u32 *info)
{
	const struct module *m = (const struct module *)(unsigned long)info[6];

	if (!(info[0] & 8))	/* no module list */
		return;
	for (; apps < (int)info[5] && apps < MAX_APPS; apps++, m++) {
		u8 *slot = (u8 *)(unsigned long)(SLOTS + apps * SLOT);
		struct win *w = &win[apps];

		fill((u32 *)slot, 0, SLOT / 4);
		copy(slot, (const void *)(unsigned long)m->start, m->end - m->start);
		copy(&head[apps], slot, sizeof head[apps]);
		w->w = head[apps].w;
		w->h = head[apps].h;
		w->x = 130 + apps * 70;
		if (w->x > W - 8 - w->w)	/* stay on screen */
			w->x = W - 8 - w->w;
		w->y = 40 + apps * 44;
	}
}

static void fs_init(void)
{
	static const char hello[] =
		"Bienvenue dans MinimalOS !\n\n"
		"Double-clic pour ouvrir une icône.\n"
		"Les fichiers restent en mémoire\n"
		"jusqu'à l'extinction.";
	struct node *root = SHARED->node;

	fill((u32 *)SHARED, 0, sizeof *SHARED / 4);
	root->used = root->dir = 1;
	copy(root->name, "Accueil", 8);
	fs_new(DIR_ROOT, 1, "Documents");
	fs_new(DIR_ROOT, 1, "Images");
	fs_new(DIR_ROOT, 1, "Corbeille");
	int i = fs_new(DIR_ROOT, 0, "Bienvenue.txt");

	copy(SHARED->node[i].data, hello, sizeof hello - 1);
	SHARED->node[i].len = sizeof hello - 1;
}

/* ---- window manager ---- */

/* Removes window n from the z order, then puts it on top if asked. */
static void raise(int n, int open)
{
	int j = 0;

	for (int i = 0; i < shown; i++)
		if (z[i] != n)
			z[j++] = z[i];
	if (open)
		z[j++] = n;
	shown = j;
	win[n].open = open;
	win[n].min = 0;
}

/* Focused window: the highest one that is not minimised, or -1. */
static int top(void)
{
	for (int i = shown - 1; i >= 0; i--)
		if (!win[z[i]].min)
			return z[i];
	return -1;
}

static void launch(int id)
{
	for (int n = 0; n < apps; n++)
		if (head[n].icon == id) {
			raise(n, 1);
			return;
		}
}

static void maximise(int n)
{
	struct win *w = &win[n];

	if (w->max) {
		*w = saved[n];
		return;
	}
	saved[n] = *w;
	w->max = 1;
	w->x = w->y = 0;
	w->w = W;
	w->h = H - PANEL - TITLE;
}

/* ---- desktop ---- */

/* Desktop icons: one per app, then the trash. */
static void desk_pos(int i, int *x, int *y)
{
	*x = 16 + i / 8 * 90;
	*y = 16 + i % 8 * 86;
}

#define MENU_W 260
#define MENU_H (64 + apps * 40 + 52)
#define MENU_Y (H - PANEL - 8 - MENU_H)

static u8 rtc(u8 reg)
{
	outb(0x70, reg);
	return inb(0x71);
}

static char *bcd(char *p, u8 v)
{
	*p++ = '0' + (v >> 4);
	*p++ = '0' + (v & 15);
	return p;
}

static int inside(int px, int py, int x, int y, int w, int h)
{
	return px >= x && py >= y && px < x + w && py < y + h;
}

static int mx = W / 2, my = H / 2;
static int selected = -1;	/* desktop icon */

static void window(int n, int focus)
{
	struct win *w = &win[n];
	int x = w->x, y = w->y, r = w->max ? 0 : 10;

	for (int i = 1; i <= 4 && !w->max; i++)		/* soft shadow */
		box(x - i * 3, y - i * 3 + 6, w->w + i * 6, w->h + TITLE + i * 6,
		    10 + i * 3, (focus ? 0x18000000u : 0x0C000000u) | 1);
	box(x, y, w->w, w->h + TITLE, r, 0x242734);
	cb = y + TITLE;
	box(x, y, w->w, TITLE + r, r, focus ? 0x343949 : 0x2A2E3B);
	cb = H;
	icon(x + 8, y + 6, head[n].icon, 20);
	text(x + 36, y + 8, head[n].title, focus ? INK : 0x8A90A6);

	int bx = x + w->w - 27, by = y + 7;	/* minimise, maximise, close */

	box(bx, by, 18, 18, 9, focus ? 0xE0525F : 0x4A4F60);
	text(bx + 5, by + 1, "×", 0xFFFFFF);
	box(bx - 26, by, 18, 18, 9, 0x4A4F60);
	box(bx - 22, by + 4, 10, 10, 2, head[n].flags & APP_RESIZABLE ? INK : 0x6A6F80);
	box(bx - 20, by + 6, 6, 6, 1, 0x4A4F60);
	box(bx - 52, by, 18, 18, 9, 0x4A4F60);
	box(bx - 48, by + 11, 10, 2, 1, INK);

	ox = x, oy = y + TITLE;
	cl = x < 0 ? 0 : x, ct = oy;
	cr = x + w->w > W ? W : x + w->w, cb = oy + w->h > H ? H : oy + w->h;
	call(n, EV_DRAW, 0, 0);
	ox = oy = cl = ct = 0, cr = W, cb = H;

	if (head[n].flags & APP_RESIZABLE && !w->max)	/* resize grip */
		for (int i = 0; i < 3; i++)
			box(x + w->w - 5 - i * 4, y + TITLE + w->h - 5 - (2 - i) * 4,
			    3, 3, 1, 0x8A90A6);
}

static void draw(void)
{
	static int theme = -1;

	if (theme != SHARED->wallpaper)
		wallpaper(theme = SHARED->wallpaper);
	copy(BACK, WALL, W * H * 4);

	for (int i = 0; i <= apps; i++) {
		int x, y;
		const char *label = i < apps ? head[i].title : "Corbeille";

		desk_pos(i, &x, &y);
		if (i == selected)
			box(x, y, 84, 80, 10, 0x50FFFFFF);
		icon(x + 18, y + 6, i < apps ? head[i].icon : ICON_TRASH, 48);
		int tx = x + 42 - (text(0, H, label, 0)) / 2;	/* width: off screen */

		text(tx + 1, y + 59, label, 0);
		text(tx, y + 58, label, 0xFFFFFF);
	}

	for (int i = 0; i < shown; i++)
		if (!win[z[i]].min)
			window(z[i], z[i] == top());

	box(0, H - PANEL, W, PANEL, 0, 0xE61B1E28);
	if (menu)
		box(4, H - PANEL + 4, 44, 40, 8, 0x40FFFFFF);
	icon(10, H - PANEL + 8, ICON_LOGO, 32);
	for (int n = 0; n < apps; n++) {
		int x = 56 + n * 48;

		if (n == top())
			box(x, H - PANEL + 4, 44, 40, 8, 0x30FFFFFF);
		icon(x + 6, H - PANEL + 8, head[n].icon, 32);
		if (win[n].open)
			box(x + (n == top() ? 10 : 18), H - 4, n == top() ? 24 : 8, 3, 1,
			    ACCENT);
		if (!menu && inside(mx, my, x, H - PANEL, 48, PANEL)) {	/* tooltip */
			int tw = text(0, H, head[n].title, 0);

			box(x + 22 - tw / 2 - 10, H - PANEL - 34, tw + 20, 28, 8, 0x343949);
			text(x + 22 - tw / 2, H - PANEL - 28, head[n].title, INK);
		}
	}
	char t[6] = { 0 }, date[11] = { 0 };

	*bcd(t, rtc(4)) = ':';
	bcd(t + 3, rtc(2));
	char *p = bcd(date, rtc(7));
	*p++ = '/';
	p = bcd(p, rtc(8));
	*p++ = '/';
	bcd(bcd(p, 0x20), rtc(9));
	text(W - 58, H - PANEL + 7, t, 0xFFFFFF);
	text(W - 84, H - PANEL + 25, date, 0x8A90A6);

	if (menu) {
		int y = MENU_Y;

		box(8, y, MENU_W, MENU_H, 12, 0xF2242734);
		icon(24, y + 16, ICON_LOGO, 32);
		text(66, y + 24, "MinimalOS", 0xFFFFFF);
		for (int n = 0; n < apps; n++) {
			int iy = y + 60 + n * 40;

			if (inside(mx, my, 16, iy, MENU_W - 16, 40))
				box(16, iy, MENU_W - 16, 40, 8, 0x403DAEE9);
			icon(28, iy + 8, head[n].icon, 24);
			text(64, iy + 12, head[n].title, INK);
		}
		box(20, y + MENU_H - 52, MENU_W - 24, 1, 0, 0x4A4F60);
		box(20, y + MENU_H - 42, 112, 32, 8, 0x343949);
		text(36, y + MENU_H - 34, "Redémarrer", INK);
		box(144, y + MENU_H - 42, 112, 32, 8, 0xC0485A);
		text(176, y + MENU_H - 34, "Éteindre", 0xFFFFFF);
	}

	for (int i = 0; i < 16 * 24; i++) {	/* mouse cursor */
		int x = mx - 1 + i % 16, y = my - 1 + i / 16;

		if (x >= 0 && x < W && y >= 0 && y < H)
			blend(BACK + y * W + x, (cursor[i] >> 4) * 0x111111,
			      (cursor[i] & 15) * 256 / 15);
	}
	copy(screen, BACK, W * H * 4);
}

/* ---- input (PS/2, polled) ---- */

static void ps2_write(u16 port, u8 v)
{
	while (inb(0x64) & 2)
		;
	outb(port, v);
}

/* AZERTY, scancode set 1, from 0x00 to 0x39. Other codes are Latin-1. */
static const char keys[2][58] = {
	"\0\0&\xE9\"'(-\xE8_\xE7\xE0)=\b\tazertyuiop^$\n\0qsdfghjklm\xF9\xB2\0*wxcvbn,;:!\0*\0 ",
	"\0\0" "1234567890\xB0+\b\tAZERTYUIOP\0\0\n\0QSDFGHJKLM%\0\0\0WXCVBN?./\0\0*\0 ",
};

static int key_of(u8 code)
{
	static u8 shift, extended;

	if (code == 0xE0) {
		extended = 1;
		return 0;
	}
	int e = extended;

	extended = 0;
	if ((code & 0x7F) == 0x2A || (code & 0x7F) == 0x36) {
		if (!e)
			shift = !(code & 0x80);
		return 0;
	}
	if (code & 0x80)
		return 0;
	if (e) {		/* arrows; the "Windows" key opens the menu */
		if (code == 0x5B)
			menu ^= 1;
		return code == 0x48 ? KEY_UP : code == 0x50 ? KEY_DOWN :
		       code == 0x4B ? KEY_LEFT : code == 0x4D ? KEY_RIGHT : 0;
	}
	return code < 58 ? (u8)keys[shift][code] : 0;
}

/* ---- mouse actions ---- */

static int down, grab = -1, resize = -1, gx, gy, content = -1;

static void press(int twice)
{
	if (menu) {
		int y = MENU_Y;

		menu = 0;
		if (!inside(mx, my, 8, y, MENU_W, MENU_H))
			return;
		if (my >= y + MENU_H - 42) {
			if (mx >= 144)
				outw(0x604, 0x2000);	/* QEMU power off */
			else if (mx < 132)
				outb(0x64, 0xFE);	/* reset line */
		} else if (my >= y + 60 && (my - y - 60) / 40 < apps) {
			raise((my - y - 60) / 40, 1);
		} else {
			menu = 1;
		}
		return;
	}
	if (my >= H - PANEL) {
		int n = (mx - 56) / 48;

		if (mx < 52)
			menu = 1;
		else if (mx >= 56 && n < apps) {
			if (n == top())
				win[n].min = 1;
			else
				raise(n, 1);
		}
		return;
	}
	for (int i = shown - 1; i >= 0; i--) {
		int n = z[i], x = mx - win[n].x, y = my - win[n].y;
		struct win *w = &win[n];

		if (w->min || !inside(x, y, 0, 0, w->w, w->h + TITLE))
			continue;
		raise(n, 1);
		if (head[n].flags & APP_RESIZABLE && !w->max &&
		    x >= w->w - 16 && y >= w->h + TITLE - 16) {
			resize = n, gx = w->w - x, gy = w->h - y;
		} else if (y >= TITLE) {
			content = n;
			call(n, EV_CLICK, x, y - TITLE);
			if (twice)
				call(n, EV_DBLCLICK, x, y - TITLE);
		} else if (x >= w->w - 30) {
			raise(n, 0);
		} else if (x >= w->w - 56 || twice) {
			if (head[n].flags & APP_RESIZABLE)
				maximise(n);
		} else if (x >= w->w - 82) {
			w->min = 1;
		} else if (!w->max) {
			grab = n, gx = x, gy = y;
		}
		return;
	}
	selected = -1;
	for (int i = 0; i <= apps; i++) {
		int x, y;

		desk_pos(i, &x, &y);
		if (!inside(mx, my, x, y, 84, 80))
			continue;
		selected = i;
		if (!twice)
			return;
		selected = -1;
		if (i < apps) {
			raise(i, 1);
		} else {
			SHARED->folder = DIR_TRASH;
			launch(ICON_FILES);
		}
	}
}

static void mouse(const u8 *p)
{
	static u32 last;
	static int lx, ly;

	mx += p[1] - (p[0] << 4 & 0x100);
	my -= p[2] - (p[0] << 3 & 0x100);
	mx = mx < 0 ? 0 : mx >= W ? W - 1 : mx;
	my = my < 0 ? 0 : my >= H ? H - 1 : my;

	int now = p[0] & 1;

	if (now && !down) {
		int twice = ticks - last < 18 && inside(mx, my, lx - 5, ly - 5, 11, 11);

		last = twice ? 0 : ticks;
		lx = mx, ly = my;
		press(twice);
	} else if (now && grab >= 0) {
		int y = my - gy;	/* the title bar stays reachable */

		win[grab].x = mx - gx;
		win[grab].y = y < 0 ? 0 : y > H - PANEL - TITLE ? H - PANEL - TITLE : y;
	} else if (now && resize >= 0) {
		struct win *w = &win[resize];

		w->w = mx - w->x + gx;
		w->h = my - w->y + gy;
		if (w->w < head[resize].w)
			w->w = head[resize].w;
		if (w->h < head[resize].h)
			w->h = head[resize].h;
	} else if (now && content >= 0) {
		call(content, EV_DRAG, mx - win[content].x, my - win[content].y - TITLE);
	}
	if (!now)
		grab = resize = content = -1;
	down = now;
}

void kmain(const u32 *info)
{
	u8 packet[3], got = 0, minute = 0;
	u16 last = 0;

	font_init();
	video_init();
	fs_init();
	load_apps(info);
	ps2_write(0x64, 0xA8);		/* enable the mouse port */
	ps2_write(0x64, 0xD4);		/* next byte goes to the mouse */
	ps2_write(0x60, 0xF4);		/* start reporting */
	serial_print("MinimalOS\r\n");

	for (;;) {
		u8 status = inb(0x64);

		if (status & 1) {
			u8 v = inb(0x60);

			if (status & 0x20) {	/* mouse */
				if (!got && (v == 0xFA || !(v & 8)))
					continue;	/* acknowledge, or out of sync */
				packet[got++] = v;
				if (got == 3)
					got = 0, mouse(packet), dirty = 1;
			} else {
				int k = key_of(v), n = top();

				if (k && n >= 0)
					call(n, EV_KEY, k, 0);
				dirty = 1;
			}
			continue;	/* drain the input before drawing */
		}

		/* Timer: PIT channel 0 (set up by the BIOS) wraps at 36 Hz. */
		outb(0x43, 0);
		u16 count = inb(0x40);

		count |= inb(0x40) << 8;
		if (count > last) {
			ticks++;
			for (int i = 0; i < shown; i++)
				call(z[i], EV_TICK, 0, 0);
			int n = top();

			if (ticks % 4 == 0 && n >= 0 && head[n].icon == ICON_SNAKE)
				dirty = 1;
		}
		last = count;
		if (rtc(2) != minute)
			minute = rtc(2), dirty = 1;
		if (dirty)
			draw(), dirty = 0;
	}
}
