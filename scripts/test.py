#!/usr/bin/env python3
"""Boots MinimalOS in QEMU, drives the mouse and keyboard, checks the screen.

Usage: scripts/test.py [screenshot.ppm]
"""
import json, os, shutil, struct, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
QEMU = "qemu-system-x86_64"
W, H = 1024, 768


def place(vm, app):
    """Initial window position and width, computed like the kernel does."""
    n = vm.apps.index(app)
    w = struct.unpack_from("<H", (ROOT / "build/apps" / app).read_bytes())[0]
    return min(40 + n * 250, W - 8 - w), 60 + n % 2 * 280, w


class VM:
    def __init__(self, tmp):
        self.tmp = Path(tmp)
        self.log = self.tmp / "serial"
        # The order of the modules gives the order of the icons.
        self.apps = subprocess.check_output(
            ["make", "-s", "--no-print-directory", "-C", "os", "modules"],
            cwd=ROOT, text=True).split()
        modules = ",".join(f"build/apps/{a}" for a in self.apps)
        self.proc = subprocess.Popen(
            [QEMU, "-display", "none", "-serial", f"file:{self.log}", "-no-reboot",
             "-qmp", "stdio", "-kernel", "build/os/kernel", "-initrd", modules],
            cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.proc.stdout.readline()
        self.cmd("qmp_capabilities")
        self.x, self.y = W // 2, H // 2

    def cmd(self, name, **args):
        self.proc.stdin.write(json.dumps({"execute": name, "arguments": args}) + "\n")
        self.proc.stdin.flush()
        while True:
            line = self.proc.stdout.readline()
            if not line:
                sys.exit("ÉCHEC : QEMU s'est arrêté (le noyau a planté ?)")
            reply = json.loads(line)
            if "error" in reply:
                sys.exit(f"ÉCHEC : {reply['error']}")
            if "return" in reply:
                return reply["return"]

    def send(self, *events):
        self.cmd("input-send-event", events=list(events))
        time.sleep(0.03)

    def move(self, x, y):
        while (self.x, self.y) != (x, y):
            dx = max(-100, min(100, x - self.x))
            dy = max(-100, min(100, y - self.y))
            self.send({"type": "rel", "data": {"axis": "x", "value": dx}},
                      {"type": "rel", "data": {"axis": "y", "value": dy}})
            self.x, self.y = self.x + dx, self.y + dy

    def button(self, down):
        self.send({"type": "btn", "data": {"button": "left", "down": down}})

    def click(self, x, y):
        self.move(x, y)
        self.button(True)
        self.button(False)

    def key(self, *qcodes):
        self.cmd("send-key", keys=[{"type": "qcode", "data": q} for q in qcodes])
        time.sleep(0.25)

    def screen(self, path=None):
        time.sleep(0.6)
        path = Path(path or self.tmp / "screen.ppm").resolve()
        self.cmd("screendump", filename=str(path))
        magic, size, _, data = path.read_bytes().split(b"\n", 3)
        assert (magic, size) == (b"P6", b"%d %d" % (W, H)), f"écran {size}"
        return lambda x, y: int.from_bytes(data[(y * W + x) * 3:][:3], "big")


def check(cond, what):
    if not cond:
        sys.exit(f"ÉCHEC : {what}")
    print(f"OK : {what}")


def main():
    if not shutil.which(QEMU):
        sys.exit(f"ERREUR : {QEMU} manque (apt-get install qemu-system-x86)")
    with tempfile.TemporaryDirectory() as tmp:
        vm = VM(tmp)
        try:
            run(vm)
        finally:
            vm.proc.kill()


def geometry(vm, app):
    """Initial window position and size, computed like the kernel does."""
    n = vm.apps.index(app)
    w, h = struct.unpack_from("<HH", (ROOT / "build/apps" / app).read_bytes())
    return min(130 + n * 70, W - 8 - w), 40 + n * 44, w, h


def run(vm):
    for _ in range(100):
        if vm.log.exists() and b"MinimalOS\r\n" in vm.log.read_bytes():
            break
        time.sleep(0.1)
    else:
        sys.exit("ÉCHEC : « MinimalOS » non reçu sur le port série")
    check(True, "démarrage, « MinimalOS » sur le port série")

    shot = sys.argv[1] if len(sys.argv) > 1 else None
    changed = lambda a, b, x, y, w, h: any(
        a(i, j) != b(i, j) for i in range(x, x + w, 3) for j in range(y, y + h, 3))
    task = lambda app: (80 + vm.apps.index(app) * 48, H - 24)

    def is_open(app):
        px = vm.screen()
        return px(task(app)[0], H - 3) == 0x3DAEE9

    def open_from_desktop(app):
        i = vm.apps.index(app)
        x, y = 16 + i // 8 * 90 + 42, 16 + i % 8 * 86 + 30
        vm.click(x, y)
        vm.click(x, y)

    def close(app):
        x, y, w, _ = geometry(vm, app)
        vm.click(x + w - 18, y + 16)

    empty = vm.screen(shot and shot + ".desk")
    check(empty(500, H - 20) != empty(500, H - 60), "bureau et barre des tâches")

    # File manager: open a folder, create one inside, send it to the trash.
    open_from_desktop("files")
    check(is_open("files"), "double-clic sur une icône du bureau")
    x, y, w, h = geometry(vm, "files")
    y += 32
    folder = (x + 140, y + 44, 3 * 96, 90)
    before = vm.screen()
    vm.click(x + w - 170, y + 22)            # "Nouveau dossier"
    after = vm.screen()
    check(changed(before, after, *folder), "nouveau dossier dans Fichiers")
    vm.click(x + w - 55, y + 22)             # "Supprimer"
    check(changed(after, vm.screen(), *folder), "suppression d'un dossier")

    # Double-click the text file of the home folder: it opens in Notes.
    time.sleep(0.6)
    col = 2                                  # Documents, Images, Bienvenue.txt
    fx, fy = x + 148 + col * 96 + 40, y + 52 + 30
    vm.click(fx, fy)
    vm.click(fx, fy)
    check(is_open("notes"), "ouverture d'un fichier texte dans Notes")

    nx, ny, nw, nh = geometry(vm, "notes")
    before = vm.screen()
    vm.key("ret")
    for q in ("s", "a", "l", "u", "t"):
        vm.key(q)
    check(changed(before, vm.screen(), nx + 16, ny + 76, 300, 160),
          "saisie au clavier dans Notes")

    # Maximise, restore, minimise, restore from the taskbar.
    vm.click(nx + nw - 44, ny + 16)
    px = vm.screen()
    check(px(5, 5) != empty(5, 5) and px(W - 5, H - 60) != empty(W - 5, H - 60),
          "agrandir une fenêtre")
    vm.click(W - 44, 16)
    check(vm.screen()(W - 5, H - 60) == empty(W - 5, H - 60), "restaurer une fenêtre")
    before = vm.screen()
    vm.click(nx + nw - 70, ny + 16)
    hidden = vm.screen()
    check(changed(before, hidden, nx + 20, ny + 40, 200, 100), "réduire une fenêtre")
    vm.click(*task("notes"))
    check(changed(hidden, vm.screen(), nx + 20, ny + 40, 200, 100),
          "restaurer depuis la barre des tâches")
    close("notes")
    check(not is_open("notes"), "fermeture d'une fenêtre")
    close("files")

    # Calculator: 7 * 6 =
    open_from_desktop("calc")
    x, y, _, _ = geometry(vm, "calc")
    display = (x + 14, y + 44, 80, 32)
    before = vm.screen()
    for col, row in ((0, 0), (3, 1), (2, 1), (2, 3)):    # 7 * 6 =
        vm.click(x + 8 + col * 48 + 20, y + 32 + 56 + row * 48 + 20)
    check(changed(before, vm.screen(shot and shot + ".calc"), *display),
          "clics dans la calculatrice")
    close("calc")

    # Start menu.
    vm.click(26, H - 24)
    menu_y = H - 48 - 8 - (64 + len(vm.apps) * 40 + 52)
    check(vm.screen()(12, menu_y + 100) != empty(12, menu_y + 100), "menu principal")
    vm.click(100, menu_y + 60 + vm.apps.index("paint") * 40 + 20)
    check(is_open("paint"), "lancement depuis le menu")
    x, y, _, _ = geometry(vm, "paint")
    y += 32
    vm.move(x + 40, y + 60)
    vm.button(True)
    for i in range(1, 13):
        vm.move(x + 40 + i * 20, y + 60 + (i % 2) * 60)
    vm.button(False)
    px = vm.screen()
    check(px(x + 50, y + 90) == 0x11131A, "trait continu à la souris dans Paint")

    open_from_desktop("settings")
    x, y, _, _ = geometry(vm, "settings")
    vm.click(x + 16 + 124 + 50, y + 32 + 70)
    check(vm.screen()(5, 5) != empty(5, 5), "changement de fond d'écran")
    vm.click(x + 16 + 50, y + 32 + 70)
    close("settings")

    # Snake moves, and its window can be dragged.
    vm.click(*task("snake"))
    x, y, w, h = geometry(vm, "snake")
    before = vm.screen()
    vm.key("up")
    time.sleep(0.5)
    check(changed(before, vm.screen(), x, y + 32, w, h - 28), "le serpent avance")
    before = vm.screen()
    vm.move(x + 120, y + 16)
    vm.button(True)
    vm.move(x + 180, y + 40)
    vm.button(False)
    check(changed(before, vm.screen(), x, y, 120, 60), "déplacement d'une fenêtre")

    vm.click(*task("files"))
    x, y, _, _ = geometry(vm, "files")
    vm.click(x + 40, y + 32 + 12 + 16)               # home, nothing selected
    home = vm.screen()
    vm.click(x + 40, y + 32 + 12 + 3 * 36 + 16)      # trash, in the sidebar
    vm.click(x + 154, y + 32 + 22)                   # up
    check(not changed(home, vm.screen(), x + 140, y + 90, 300, 100),
          "retour depuis la corbeille")
    vm.move(*task("calc"))                   # tooltip, for the screenshot
    vm.screen(shot)

    # "Éteindre" in the start menu stops the machine.
    vm.click(26, H - 24)
    vm.move(200, H - 48 - 8 - 26)
    vm.button(True)
    try:
        vm.proc.wait(10)
    except subprocess.TimeoutExpired:
        sys.exit("ÉCHEC : extinction")
    check(True, "extinction depuis le menu")


if __name__ == "__main__":
    os.chdir(ROOT)
    main()
