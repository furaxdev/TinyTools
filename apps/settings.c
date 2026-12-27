/* Settings: wallpaper and information. */
#include "../sdk/minimalos.h"

APP("Réglages", ICON_SETTINGS, 400, 250, 0)
{
	static const char *const names[] = { "Crépuscule", "Océan", "Forêt" };
	static const u32 colours[] = { 0x8E5A9F, 0x2D7FB8, 0x3C8C63 };

	if (ev == EV_CLICK && b >= 40 && b < 120 && a >= 16 && a < 376)
		SHARED->wallpaper = (a - 16) / 124 % 3;
	if (ev != EV_DRAW)
		return;

	os->text(16, 14, "Fond d'écran", 0xFFFFFF);
	for (int i = 0; i < 3; i++) {
		int x = 16 + i * 124;

		if (i == SHARED->wallpaper)
			os->box(x - 3, 37, 118, 78, 12, 0x3DAEE9);
		os->box(x, 40, 112, 72, 10, colours[i]);
		os->text(x + 8, 120, names[i], 0xE6E9F0);
	}
	os->box(16, 152, os->w - 32, 1, 0, 0x343848);
	os->icon(16, 168, ICON_LOGO, 48);
	os->text(76, 172, "MinimalOS", 0xFFFFFF);
	os->text(76, 192, "x86_64 · le moins d'octets possible", 0x8A90A6);
}
