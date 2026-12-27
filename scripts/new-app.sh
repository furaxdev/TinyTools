#!/bin/sh
# Creates apps/<name>.c from a minimal template.
cd "$(dirname "$0")/.." || exit 1
case $1 in
''|*[!a-z0-9_-]*) echo "usage : $0 nom   (a-z, 0-9, _ et -)" >&2; exit 1 ;;
esac
[ ${#1} -le 17 ] || { echo "ERREUR : nom trop long (17 caractères au plus)" >&2; exit 1; }
[ ! -e "apps/$1.c" ] || { echo "ERREUR : apps/$1.c existe déjà" >&2; exit 1; }
cat > "apps/$1.c" <<END
#include "../sdk/minimalos.h"

APP("$1", ICON_APP, 280, 140, APP_RESIZABLE)
{
	(void)a, (void)b;
	if (ev == EV_DRAW)
		os->text(24, 24, "Bonjour, MinimalOS !", 0xE6E9F0);
}
END
echo "apps/$1.c créé. Lancer : make run"
