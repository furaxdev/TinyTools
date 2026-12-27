/* MinimalOS application kit.
 *
 * An app is one flat binary: a 24-byte header, then app_main(). The kernel maps
 * it at 0x40000000 (2 MiB for code, data and bss) and calls app_main() once per
 * event. .bss starts zeroed and keeps its contents between events. */
#ifndef MINIMALOS_H
#define MINIMALOS_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

enum {
	EV_DRAW,	/* redraw the whole client area */
	EV_KEY,		/* a = Latin-1 character, or KEY_* */
	EV_CLICK,	/* a, b = position in the client area */
	EV_DBLCLICK,	/* sent after the second EV_CLICK */
	EV_DRAG,	/* same, while the button is held */
	EV_TICK,	/* about 36 times per second */
};

enum { KEY_UP = 1, KEY_DOWN, KEY_LEFT, KEY_RIGHT };	/* '\b' = 8, '\n' = 10 */

enum {	/* icons */
	ICON_LOGO, ICON_FOLDER, ICON_TEXT, ICON_NOTES, ICON_CALC, ICON_PAINT,
	ICON_SNAKE, ICON_SETTINGS, ICON_TRASH, ICON_APP, ICON_FILES, ICON_WEB, ICON_TERMINAL,
};

/* Colours are 0xRRGGBB; a non-zero top byte is the opacity (0xAARRGGBB). */
typedef struct {
	int w, h;	/* client area size */
	/* rectangle with rounded corners of radius r */
	void (*box)(int x, int y, int w, int h, int r, u32 color);
	/* UTF-8 text, 16 pixels high; returns the x after the last character */
	int (*text)(int x, int y, const char *s, u32 color);
	void (*icon)(int x, int y, int icon, int size);
	void (*launch)(int icon);	/* opens the app that has this icon */
	void (*redraw)(void);		/* asks for EV_DRAW (after EV_TICK) */
	/* runs a Linux program ("name args"): exit status, or -1 */
	int (*run)(const char *command);
} Os;

#define APP_RESIZABLE 1

struct app_header { u16 w, h; u8 icon, flags; char title[18]; };

#define APP(title, icon, w, h, flags) \
	__attribute__((section(".header"), used)) \
	static const struct app_header app_header = { w, h, icon, flags, title }; \
	__attribute__((section(".entry"))) \
	void app_main(const Os *os, int ev, int a, int b)

/* ---- files: a small tree in memory, shared by all apps, lost at power off */

#define FILES 32
#define FILE_MAX 2016
enum { DIR_ROOT, DIR_DOCUMENTS, DIR_IMAGES, DIR_TRASH };	/* fixed nodes */

struct node { u8 used, dir, parent, pad; u16 len; char name[26], data[FILE_MAX]; };

struct shared {
	int wallpaper;		/* 0..2 */
	int folder;		/* folder shown by the file manager */
	int file;		/* file open in the editor, 0 if none */
	struct node node[FILES];
	int con_len;		/* terminal output */
	char con[4096];
	char programs[256];	/* names of the Linux programs */
};

#define SHARED ((struct shared *)0x1800000)

/* Creates a node and returns its index, or 0 when the table is full. */
static inline int fs_new(int parent, int dir, const char *name)
{
	for (int i = 1; i < FILES; i++) {
		struct node *n = &SHARED->node[i];

		if (n->used)
			continue;
		n->used = 1;
		n->dir = dir;
		n->parent = parent;
		n->len = 0;
		for (int j = 0; j < 25 && (n->name[j] = name[j]); j++)
			;
		return i;
	}
	return 0;
}

/* Appends to the terminal output, dropping the oldest half when it is full. */
static inline void con_put(char c)
{
	struct shared *s = SHARED;

	if (s->con_len == sizeof s->con) {
		for (int i = 0; i < s->con_len / 2; i++)
			s->con[i] = s->con[i + s->con_len / 2];
		s->con_len /= 2;
	}
	s->con[s->con_len++] = c;
}

/* Writes v in decimal at the end of buf (12 bytes) and returns its start. */
static inline char *os_num(int v, char *buf)
{
	unsigned u = v < 0 ? -(unsigned)v : (unsigned)v;
	char *p = buf + 11;

	*p = 0;
	do
		*--p = '0' + u % 10;
	while (u /= 10);
	if (v < 0)
		*--p = '-';
	return p;
}

#endif
