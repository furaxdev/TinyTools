#!/usr/bin/env python3
"""Boots MinimalOS in QEMU, drives the mouse and keyboard, checks the screen.

Usage: scripts/test.py [screenshot.ppm]
"""
import http.server, json, os, shutil, socket, struct, subprocess, sys, tempfile, threading, time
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
    def __init__(self, tmp, nic="user"):
        self.tmp = Path(tmp)
        self.log = self.tmp / "serial"
        # The order of the modules gives the order of the icons.
        self.apps = subprocess.check_output(
            ["make", "-s", "--no-print-directory", "-C", "os", "modules"],
            cwd=ROOT, text=True).split()
        programs = sorted(p.stem for p in (ROOT / "programs").glob("*.c"))
        modules = ",".join([f"build/apps/{a}" for a in self.apps] +
                           [f"build/programs/{p}" for p in programs])
        self.proc = subprocess.Popen(
            [QEMU, "-display", "none", "-serial", f"file:{self.log}", "-no-reboot",
             "-qmp", "stdio", "-nic", f"{nic},model=rtl8139", "-kernel", "build/os/kernel", "-initrd", modules],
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
        dns(tmp)


PAGES = {
    "/": b"<title>t</title><h1>Page de test</h1><p>Bonjour &eacute; \xe2\x80\x99</p>"
         b"<a href=next>Lien</a>" + b"<p>ligne</p>" * 400,
    "/next": b"<h1>Seconde page</h1>",
}
asked = []


class Web(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        asked.append(self.path)
        if self.path == "/move":
            self.send_response(302)
            self.send_header("Location", "/")
            self.end_headers()
            return
        self.send_response(200)
        self.end_headers()
        self.wfile.write(PAGES.get(self.path, b"?"))

    def log_message(self, *args):
        pass


def type_text(vm, text):
    """Types on the AZERTY layout: qcodes name US key positions."""
    keys = {".": ("shift", "comma"), ":": ("dot",), "/": ("shift", "dot"),
            "a": ("q",), "q": ("a",), "z": ("w",), "w": ("z",), "m": ("semicolon",),
            "|": ("spc",)}
    for c in text:
        vm.key("shift", c) if c.isdigit() else vm.key(*keys.get(c, (c,)))


def fake_network(peer, seen):
    """The whole network seen by the guest: gateway ARP and a DNS server."""
    def read(n):
        data = b""
        while len(data) < n:
            part = peer.recv(n - len(data))
            if not part:
                raise OSError
            data += part
        return data

    def send(frame):
        peer.sendall(struct.pack(">I", len(frame)) + frame)

    gw = bytes.fromhex("525500000202")
    try:
        while True:
            f = read(struct.unpack(">I", read(4))[0])
            kind, p = f[12:14], f[14:]
            if kind == b"\x08\x06" and p[7] == 1:
                send(f[6:12] + gw + kind + p[:6] + b"\0\2" + gw + p[24:28] + p[8:18])
            elif kind == b"\x08\x00" and p[9] == 17 and p[22:24] == b"\0\x35":
                query = p[28:]
                seen.append(query[12:-4])
                # a CNAME, then the address: names as compression pointers
                answer = (query[:2] + b"\x81\x80\0\1\0\2\0\0\0\0" + query[12:] +
                          b"\xc0\x0c\0\5\0\1\0\0\0\x3c\0\4\1b\xc0\x0c" +
                          b"\xc0\x0c\0\1\0\1\0\0\0\x3c\0\4\x0a\0\2\x63")
                udp = p[22:24] + p[20:22] + struct.pack(">HH", 8 + len(answer), 0)
                ip = struct.pack(">BBHIBBH", 0x45, 0, 28 + len(answer), 0, 64, 17, 0)
                send(f[6:12] + gw + kind + ip + p[16:20] + p[12:16] + udp + answer)
            elif kind == b"\x08\x00" and p[9] == 6 and p[33] == 2:
                seen.append(p[16:20])
    except OSError:
        pass


def dns(tmp):
    """A second machine, isolated: checks that a host name is resolved."""
    listener = socket.create_server(("127.0.0.1", 0))
    vm = VM(tmp, f"socket,connect=127.0.0.1:{listener.getsockname()[1]}")
    try:
        seen = []
        peer = listener.accept()[0]
        threading.Thread(target=fake_network, args=(peer, seen), daemon=True).start()
        time.sleep(2)
        vm.click(80 + vm.apps.index("browser") * 48, H - 24)
        x, y, _, _ = geometry(vm, "browser")
        vm.click(x + 300, y + 32 + 20)
        type_text(vm, "test.local")
        vm.key("ret")
        time.sleep(2)
        check(seen[:2] == [b"\4test\5local\0", bytes((10, 0, 2, 99))],
              f"résolution DNS puis connexion à l'adresse reçue ({seen[:2]})")
    finally:
        vm.proc.kill()


def browser(vm, shot):
    """Loads pages from a local server, seen as 10.0.2.2 by the guest."""
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Web)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    vm.click(80 + vm.apps.index("browser") * 48, H - 24)
    x, y, w, h = geometry(vm, "browser")
    y += 32
    vm.click(x + 300, y + 20)
    type_text(vm, f"10.0.2.2:{server.server_port}/move")
    blank = vm.screen()
    vm.key("ret")
    time.sleep(2)
    check(asked[:2] == ["/move", "/"], f"requête HTTP et redirection ({asked})")
    px = vm.screen(shot and shot + ".web")
    check(any(px(i, j) != blank(i, j) for i in range(x + 16, x + 200, 2)
              for j in range(y + 50, y + 120, 2)), "page affichée")
    for j in range(y + 60, y + 200):  # the link is the only blue underline
        row = [i for i in range(x + 16, x + 80) if px(i, j) == 0x1D6FD0]
        if len(row) > 15:
            vm.click(row[len(row) // 2], j - 8)
            break
    time.sleep(2)
    check(asked[-1] == "/next", f"clic sur un lien ({asked})")
    vm.click(x + w - 18, y - 16)
    server.shutdown()


def terminal(vm, shot):
    """Runs the Linux programs, and compares with what the host's Linux says."""
    host = subprocess.run([ROOT / "build/programs/hello", "un", "deux"],
                          capture_output=True, check=True, timeout=10).stdout
    check(b"6 x 7 = 42" in host, "hello tourne sur le Linux de la machine de build")

    def serial_has(text):
        for _ in range(50):
            if text in vm.log.read_bytes():
                return True
            time.sleep(0.1)
        return False

    def command(line):
        type_text(vm, line.replace(" ", "|"))
        vm.key("ret")

    vm.click(80 + vm.apps.index("terminal") * 48, H - 24)
    command("hello un deux")
    check(serial_has(host), "même sortie dans MinimalOS que sous Linux")
    command("crash")
    check(serial_has("Erreur de segmentation".encode()),
          "programme fautif tué, noyau protégé")
    command("loop")
    check(serial_has(b"Ctrl+C"), "programme sans fin lancé")
    vm.key("ctrl", "c")
    check(serial_has(b"^C"), "arrêt par Ctrl+C")
    command("hello un deux")
    time.sleep(1)
    check(vm.log.read_bytes().count(host) == 2, "le système survit aux trois cas")
    vm.screen(shot and shot + ".term")
    x, y, w, _ = geometry(vm, "terminal")
    vm.click(x + w - 18, y + 16)


def geometry(vm, app):
    """Initial window position and size, computed like the kernel does."""
    n = vm.apps.index(app)
    w, h = struct.unpack_from("<HH", (ROOT / "build/apps" / app).read_bytes())
    return min(130 + n * 70, W - 8 - w), min(40 + n * 44, H - 88 - h), w, h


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

    browser(vm, shot)
    terminal(vm, shot)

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
