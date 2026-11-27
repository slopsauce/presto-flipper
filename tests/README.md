# Tests sur PC

Rien ici ne tourne sur le Presto : ce sont des harnais C compilés avec gcc,
qui réutilisent les sources du firmware avec FatFs sur une image disque
(`sd.img`, créée par `mkfs.fat -F 32`, remplie et relue avec mtools).
Les résultats sont comparés à PIL (Pillow) et au codec protobuf officiel.

**Non-régression** : `./run.sh` compile tous les harnais (dossier `build/`),
recrée `sd.img` avec `make_fixture.py` (arborescence de captures fixe : PNG
« stored », portrait, GIF animé, PNG compressé refusé) et affiche une
empreinte par écran rendu et par fichier écrit. Avant un refactor :
`./run.sh > golden.txt`, après : `./run.sh | diff golden.txt -`.
Dépendances : gcc, Pillow, mkfs.fat, mtools. `host_stubs.c` et `pico/time.h`
remplacent l'USB et le SDK.

| Fichier | Vérifie |
|---|---|
| `rpc_harness.c` + `rpc_test.py` | encodage/décodage RPC contre les `.proto` du Flipper, flux découpé |
| `screenshot_host.c` + `host_disk.c` | chemins datés, PNG relu par PIL |
| `gif1_roundtrip.c` | encodeur GIF : bruit, resets LZW, sous-rectangles, délais |
| `gifrec_host.c` | animation simulée, limites, rotation |
| `imgread_host.c` | lecteurs PNG/GIF contre PIL (filtres, IDAT coupé, entrelacement, disposal) |
| `gallery_host.c`, `gallery_delete_host.c` | navigation, lecture, rendu des écrans, suppression |

Il faut aussi `ft.c` (un `get_fattime()` fixe) et de petits stubs (`pico/time.h`,
`display_fb()`...), définis dans chaque harnais ou à recréer.
