/* Text editor. Every keystroke is written to the file: nothing to save. */
#include "../sdk/minimalos.h"

static struct node *file(void)
{
	struct node *n = &SHARED->node[SHARED->file];

	return SHARED->file && n->used && !n->dir ? n : 0;
}

static void type(int c)
{
	struct node *n = file();

	if (!n) {
		SHARED->file = fs_new(DIR_DOCUMENTS, 0, "Sans titre.txt");
		if (!(n = file()))
			return;
	}
	if (c == '\b') {
		while (n->len && (n->data[--n->len] & 0xC0) == 0x80)
			;	/* whole UTF-8 sequence */
	} else if ((c >= ' ' || c == '\n') && n->len < FILE_MAX - 2) {
		if (c >= 128) {
			n->data[n->len++] = 0xC0 | c >> 6;
			c = 0x80 | (c & 63);
		}
		n->data[n->len++] = c;
	}
}

APP("Notes", ICON_NOTES, 440, 300, APP_RESIZABLE)
{
	(void)b;
	if (ev == EV_KEY)
		type((u8)a);
	if (ev != EV_DRAW)
		return;

	struct node *n = file();
	int x = 16, y = 44;

	os->box(0, 0, os->w, 32, 0, 0x1B1E28);
	os->text(16, 8, n ? n->name : "Nouveau document", 0x8A90A6);
	for (int i = 0; n && i < n->len;) {
		char c[3] = { n->data[i++] };

		if ((u8)c[0] >= 0xC0)
			c[1] = n->data[i++];
		if (c[0] == '\n') {
			x = 16, y += 20;
			continue;
		}
		if (x > os->w - 28)
			x = 16, y += 20;
		x = os->text(x, y, c, 0xE6E9F0);
	}
	os->box(x, y, 2, 16, 0, 0x3DAEE9);
}
