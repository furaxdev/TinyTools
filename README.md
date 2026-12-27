# TinyTools

Collection d'outils, **un binaire par outil**, sans runtime partagé inutile.
Objectif principal : **le moins d'octets possible**.

Premier chantier : l’OS **MinimalOS** (`os/`), x86_64, C freestanding, avec son bureau et ses applications (`apps/`).

## Utilisation

```sh
apt-get install clang binutils make qemu-system-x86 python3   # build et test
make        # build
make run    # ouvre MinimalOS dans une fenêtre QEMU
make size   # tailles et budgets
make test   # budgets + bureau, navigateur et programmes Linux dans QEMU
```

Dans la fenêtre QEMU, cliquer pour capturer la souris, `Ctrl+Alt+G` pour la libérer.

## Le bureau

- Fond d'écran dessiné par le code (3 thèmes), icônes (double-clic), barre des tâches avec horloge et date, menu principal (redémarrer, éteindre).
- Fenêtres : déplacer, réduire, agrandir (ou double-clic sur le titre), redimensionner par le coin, fermer.
- Clavier **AZERTY**. La touche Windows ouvre le menu.

| Application | Rôle |
|---|---|
| Fichiers | dossiers, corbeille, ouverture des fichiers texte |
| Terminal | lance les programmes Linux ; `help`, `ls`, `cat`, `clear` |
| Navigateur | pages web en HTTP, texte et liens |
| Notes | éditeur, enregistre à chaque frappe |
| Calculatrice | entiers |
| Paint | dessin, 8 couleurs |
| Snake | flèches |
| Réglages | fond d'écran |

### Limites actuelles

- **Les fichiers sont en mémoire** : tout est perdu à l'extinction (pas de pilote de disque). 31 fichiers de 2 Kio au plus.
- **Pas de HTTPS** : seuls les sites en HTTP s'ouvrent. Pas d'images, de CSS, de JavaScript ni de formulaires. Réglages réseau fixes de QEMU (pas de DHCP).
- **Applications du kit sans protection** (les programmes Linux, eux, sont isolés) : elles tournent en ring 0. Une application qui plante redémarre la machine, et le navigateur lit des données venues du réseau : ne pas s'en servir pour des sites douteux.
- **QEMU** (ou Bochs) : affichage Bochs VBE et carte réseau RTL8139, pas testé sur du matériel réel.
- Le bureau n’utilise pas d’interruptions : le processeur tourne en boucle, même au repos.

## Programmes Linux

Le noyau exécute des binaires **ELF64 statiques Linux** non modifiés, en ring 3 : ils ne peuvent pas toucher au noyau. Dans le Terminal :

```
$ hello un deux    # arguments, SSE, brk
$ crash            # écrit dans le noyau : tué (statut 139)
$ loop             # Ctrl+C pour l'arrêter (statut 130)
```

Chaque `programs/<nom>.c` devient `build/programs/<nom>`, qui tourne aussi tel quel sous Linux (`make test` compare les deux sorties).

Appels système gérés : `write`, `writev`, `brk`, `arch_prctl(SET_FS)`, `exit`, `exit_group`. Les autres répondent `ENOSYS` et sont signalés dans le Terminal.

Limites : un programme à la fois, le bureau attend sa fin (sa sortie s'affiche alors) ; 4 Mio de mémoire à l'adresse `0x400000` ; pas de fichiers, d'entrée clavier, de processus ni de PIE. **Les programmes liés à la glibc ne marchent pas encore** (un essai s'arrête sur `set_tid_address`, `set_robust_list`, `rseq`, puis une erreur de segmentation).

## Écrire une application

```sh
scripts/new-app.sh meteo   # crée apps/meteo.c
make run                   # son icône apparaît sur le bureau
```

L'interface est dans `sdk/minimalos.h` : l'application reçoit des événements (`EV_DRAW`, `EV_KEY`, `EV_CLICK`…) et dessine avec `os->box`, `os->text` et `os->icon`. Chaque application est un binaire brut chargé comme module Multiboot, avec 2 Mio de mémoire à elle. 12 applications au plus. L'ordre des icônes est fixé par `ORDER` dans `os/Makefile`.

## Règles de mesure

- La taille d'un binaire est la taille en octets (`stat -c %s`) du **fichier final**, en-têtes compris.
- `.bss` n'occupe aucun octet dans le fichier : affiché à part, non compté.
- Chaque binaire a un maximum dans `budget.txt`. `scripts/size.sh` échoue en cas de dépassement, ou si un binaire n'a pas de budget. Le budget est égal à la taille actuelle.
- Référence : clang 18.1.3, GNU binutils 2.42 (Ubuntu 24.04). Une autre version peut donner d'autres tailles.

Options (`size.mk`) : `-Os -ffreestanding -nostdlib -static -fno-pic -fno-builtin`, sans tables de déroulement ni protection de pile ni CET, linker sans alignement de page, puis (noyau) `strip` sans symboles ni table des sections.

## Tailles actuelles

| Binaire | Octets |
|---|---:|
| `os/kernel` (noyau, bureau, programmes Linux) | 15 116 |
| `apps/browser` (pile réseau comprise) | 9 524 |
| `apps/terminal` | 1 522 |
| `apps/files` | 1 497 |
| `apps/snake` | 1 057 |
| `apps/calc` | 801 |
| `apps/notes` | 724 |
| `apps/paint` | 576 |
| `apps/settings` | 476 |
| **Total système** | **31 293** |
| `programs/hello`, `crash`, `loop` (programmes de test) | 501, 336, 266 |

Coût dans le noyau (tailles des symboles) :

| Élément | Octets |
|---|---:|
| Police lissée Inter, 111 caractères (`font_data`) | 2 085 |
| Curseur avec ombre | 384 |
| Icônes vectorielles (données et tracé) | 698 |
| Rectangles arrondis anticrénelés (`box`) | 649 |
| Texte (`text`) | 543 |
| Gestion des fenêtres, bureau, menu, entrées, démarrage (`kmain` et code intégré) | 7 126 |
| Jalon 2 en tout (12 420 → 15 116) | **2 696** |
| dont lancement et chargeur ELF (`linux_run`) | 814 |
| dont appels système (`linux_call`) | 614 |
| dont préparation des exceptions, `syscall`, SSE (`linux_init`) | 326 |
| dont liste des programmes (`linux_add`) | 227 |

Jalon 1, pour mémoire : le noyau sans bureau faisait 339 octets. Clang donnait alors 11 octets de moins que GCC.

La police vient d'[Inter](https://github.com/rsms/inter), licence SIL OFL 1.1 (`os/font-LICENSE.txt`). `os/font.h` est généré par `scripts/genfont.py` et versionné.

## État d'avancement

- [x] Jalon 1 : squelette, règles de taille, noyau minimal, test QEMU.
- [x] Bureau graphique, applications, kit, navigateur HTTP.
- [x] Jalon 2 : programmes Linux ELF statiques (exceptions, ring 3, chargeur ELF64, premiers appels système).
- [ ] Jalon 3 : programmes liés à une libc (auxv, TLS, `mmap`, fichiers, entrée clavier).
- [ ] Ensuite : disque et fichiers persistants.
