/* Terminal: runs Linux programs, lists and shows files. */
#include "../sdk/minimalos.h"

static char line[80];
static int len;

static void say(const char *s)
{
	while (*s)
		con_put(*s++);
}

static int is(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static void enter(const Os *os)
{
	char num[12];

	line[len] = 0;
	say("$ ");
	say(line);
	say("\n");
	if (is(line, "help")) {
		say("help, clear, ls, cat <fichier>\nProgrammes Linux : ");
		say(SHARED->programs);
		say("\n");
	} else if (is(line, "clear")) {
		SHARED->con_len = 0;
	} else if (is(line, "ls")) {
		for (int i = 1; i < FILES; i++)
			if (SHARED->node[i].used && SHARED->node[i].parent == DIR_ROOT &&
			    i != DIR_TRASH) {
				say(SHARED->node[i].name);
				say(SHARED->node[i].dir ? "/\n" : "\n");
			}
	} else if (len > 4 && line[0] == 'c' && line[1] == 'a' && line[2] == 't' &&
		   line[3] == ' ') {
		int i = FILES - 1;

		while (i && !(SHARED->node[i].used && !SHARED->node[i].dir &&
			      is(SHARED->node[i].name, line + 4)))
			i--;
		if (i) {
			for (int j = 0; j < SHARED->node[i].len; j++)
				con_put(SHARED->node[i].data[j]);
			say("\n");
		} else {
			say("fichier introuvable\n");
		}
	} else if (len) {
		int status = os->run(line);

		if (status < 0) {
			say("commande inconnue ou programme non pris en charge (help)\n");
		} else if (status) {
			say("[statut ");
			say(os_num(status, num));
			say("]\n");
		}
	}
	len = 0;
}

APP("Terminal", ICON_TERMINAL, 520, 340, APP_RESIZABLE)
{
	(void)b;
	if (ev == EV_KEY) {
		if (a == '\n')
			enter(os);
		else if (a == '\b')
			len -= len > 0;
		else if ((u8)a >= ' ' && (u8)a < 127 && len < 78)
			line[len++] = a;
	}
	if (ev != EV_DRAW)
		return;

	os->box(0, 0, os->w, os->h, 0, 0x14161F);

	/* show the last lines that fit, the prompt being the last one */
	int rows = (os->h - 16) / 18, lines = 1;
	const char *s = SHARED->con, *end = s + SHARED->con_len, *from = end;

	while (from > s && !(from[-1] == '\n' && ++lines > rows))
		from--;
	int x = 10, y = 8;

	for (; from < end;) {
		char c[3] = { *from++ };

		if ((u8)c[0] >= 0xC0 && from < end)
			c[1] = *from++;
		if (c[0] == '\n')
			x = 10, y += 18;
		else
			x = os->text(x, y, c, 0xD5DAE6);
	}
	line[len] = 0;
	x = os->text(os->text(x, y, "$ ", 0x7DF9C1), y, line, 0xFFFFFF);
	os->box(x + 1, y, 7, 16, 0, 0x8A90A6);
}
