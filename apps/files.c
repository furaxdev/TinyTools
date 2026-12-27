/* File manager: places on the left, icons on the right. */
#include "../sdk/minimalos.h"

#define SIDE 140
#define TOP 44
#define CW 96
#define CH 84

static int sel;

/* Index of the n-th entry of the current folder, or 0. */
static int entry(int n)
{
	for (int i = 1; i < FILES; i++)
		if (SHARED->node[i].used && SHARED->node[i].parent == SHARED->folder &&
		    i != DIR_TRASH && !n--)	/* the trash is only in the sidebar */
			return i;
	return 0;
}

static void delete(int i)
{
	struct node *n = &SHARED->node[i];

	if (i <= DIR_TRASH)
		return;
	if (n->parent != DIR_TRASH) {
		n->parent = DIR_TRASH;
		return;
	}
	n->used = 0;
	for (int c = 1; c < FILES; c++)		/* and its content */
		if (SHARED->node[c].used && SHARED->node[c].parent == i) {
			SHARED->node[c].parent = DIR_TRASH;
			delete(c);
		}
}

APP("Fichiers", ICON_FILES, 580, 360, APP_RESIZABLE)
{
	int cols = (os->w - SIDE - 16) / CW;

	if (ev == EV_CLICK || ev == EV_DBLCLICK) {
		if (a < SIDE) {
			if (b >= 12 && b < 12 + 4 * 36)
				SHARED->folder = (b - 12) / 36, sel = 0;
		} else if (b < TOP) {
			if (ev != EV_CLICK)
				return;
			if (a < SIDE + 44)	/* up */
				SHARED->folder = SHARED->node[SHARED->folder].parent, sel = 0;
			else if (a >= os->w - 100)
				delete(sel), sel = 0;
			else if (a >= os->w - 240 && SHARED->folder != DIR_TRASH)
				sel = fs_new(SHARED->folder, 1, "Dossier");
		} else {
			int col = (a - SIDE - 8) / CW;

			sel = col >= 0 && col < cols ?
			      entry((b - TOP - 8) / CH * cols + col) : 0;
			if (ev == EV_DBLCLICK && sel) {
				if (SHARED->node[sel].dir) {
					SHARED->folder = sel;
					sel = 0;
				} else {
					SHARED->file = sel;
					os->launch(ICON_NOTES);
				}
			}
		}
	}
	if (ev != EV_DRAW)
		return;

	os->box(0, 0, SIDE, os->h, 0, 0x1B1E28);
	for (int i = 0; i < 4; i++) {
		if (i == SHARED->folder)
			os->box(8, 12 + i * 36, SIDE - 16, 32, 8, 0x403D7BFF);
		os->icon(16, 16 + i * 36, i == DIR_TRASH ? ICON_TRASH : ICON_FOLDER, 24);
		os->text(48, 20 + i * 36, SHARED->node[i].name, 0xE6E9F0);
	}
	os->box(SIDE + 10, 8, 28, 28, 8, 0x343848);
	os->text(SIDE + 20, 14, "«", 0xFFFFFF);
	os->text(SIDE + 52, 14, SHARED->node[SHARED->folder].name, 0xFFFFFF);
	os->box(os->w - 236, 8, 128, 28, 8, 0x343848);
	os->text(os->w - 224, 14, "Nouveau dossier", 0xE6E9F0);
	os->box(os->w - 100, 8, 90, 28, 8, sel > DIR_TRASH ? 0xC0485A : 0x343848);
	os->text(os->w - 88, 14, "Supprimer", 0xFFFFFF);
	os->box(SIDE, TOP, os->w - SIDE, 1, 0, 0x343848);

	int count = 0;
	for (int i; (i = entry(count)); count++) {
		struct node *n = &SHARED->node[i];
		int x = SIDE + 8 + count % cols * CW, y = TOP + 8 + count / cols * CH;

		if (i == sel)
			os->box(x, y, CW - 4, CH - 4, 10, 0x503D7BFF);
		os->icon(x + 22, y + 6, n->dir ? ICON_FOLDER : ICON_TEXT, 48);
		os->text(x + 6, y + 58, n->name, 0xE6E9F0);
	}
	if (!count)
		os->text(SIDE + 24, TOP + 20, "Ce dossier est vide", 0x8A90A6);
}
