# TinyTools

Collection d'outils, **un binaire par outil**, sans runtime partagé inutile.
Objectif principal : **le moins d'octets possible**.

Premier chantier : l’OS **MinimalOS** (`os/`), x86_64, C freestanding. Les outils (`tools/<nom>/`) viendront ensuite, un par un.

## Utilisation

```sh
apt-get install clang binutils make qemu-system-x86   # outils de build et de test
make        # build
make size   # tailles et budget
make run    # démarre le noyau dans QEMU (Ctrl-A puis X pour quitter)
make test   # budget + message attendu sur le port série
```

## Règles de mesure

- La taille d'un binaire est la taille en octets (`stat -c %s`) du **fichier final** : `build/os/kernel` pour l'OS, en-têtes compris.
- `.bss` n'occupe aucun octet dans le fichier : affiché à part, non compté.
- Chaque binaire a un maximum dans `budget.txt`. `scripts/size.sh` échoue en cas de dépassement, ou si un binaire n'a pas de budget. Le budget est égal à la taille actuelle : toute augmentation doit être décidée et justifiée ici.
- Référence : clang 18.1.3, GNU binutils 2.42 (Ubuntu 24.04). Une autre version peut donner d'autres tailles.

Options (`size.mk`) : `-Os -ffreestanding -nostdlib -static -fno-pic`, sans tables de déroulement ni protection de pile ni CET, linker sans alignement de page (`-n`, `os/linker.ld`), puis `strip` sans symboles, `.comment`, `.note*`, `.eh_frame*` ni table des sections.

## Fonctionnement de MinimalOS

- `os/boot.S` : en-tête Multiboot1, passage du mode 32 bits au mode long 64 bits (2 premiers Mio en identité), appel de `kmain`, puis `hlt`.
- `os/kernel.c` : port série COM1 (115200 8N1), écran texte VGA, message `MinimalOS`.
- Le code 64 bits est emballé dans un **ELF 32 bits**, format accepté par le chargeur Multiboot1 de QEMU (`-kernel`).

## Taille actuelle : 339 octets

| Élément | Octets |
|---|---:|
| En-têtes ELF32 (fichier et segment) | 84 |
| En-tête Multiboot1 | 12 |
| Passage en mode long (`_start`) | 77 |
| Pile, appel de `kmain`, arrêt | 13 |
| `kmain` (série, VGA, message) | 125 |
| Texte du message (`.rodata`) | 12 |
| GDT (`.data`) | 16 |
| **Total** | **339** |

Coût de chaque fonctionnalité, mesuré en la retirant seule (les coûts se recouvrent et ne s'additionnent pas) :

| Sans… | Économie |
|---|---:|
| initialisation série (`serial_init`) | 41 |
| émission série (`serial_putc`) | 14 |
| effacement de l'écran | 24 |
| tout l'affichage VGA | 49 |
| message (la boucle d'affichage disparaît aussi) | 75 |

Essais mesurés :

| Essai | Résultat |
|---|---|
| GCC 13.3 au lieu de clang (`-Os`) | +11 octets |
| Clang `-Oz` au lieu de `-Os` (mesuré avant les réductions) | +3 octets |
| Initialisation série en table | +4 octets, rejeté |
| Tables de pages adressées par registre | −3 octets, gardé |
| Tables alignées dans le script de linker et non dans `boot.S` | évite environ 4 000 octets de remplissage |

## État d'avancement

- [x] Jalon 1 : squelette, règles de taille, noyau minimal, test QEMU.
- [ ] Jalon 2 : exécuter un premier programme Linux ELF statique (voir ci-dessous).

### Pour le jalon 2

- IDT et gestion des exceptions (une faute redémarre aujourd'hui la machine).
- GDT avec segments utilisateur et TSS, passage en ring 3, `syscall`/`sysret`.
- Gestion de la mémoire : carte mémoire Multiboot, allocation de pages, espace utilisateur.
- Chargeur ELF64 (le programme de test fourni en module Multiboot, sans système de fichiers).
- Premiers appels système : `write`, `exit`, `exit_group`.
