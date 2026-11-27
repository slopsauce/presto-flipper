# Tests sur PC

Rien ici ne tourne sur le Presto : ce sont des harnais C compilés avec gcc,
qui réutilisent les sources du firmware avec FatFs sur une image disque
(`sd.img`, créée par `mkfs.fat -F 32`, remplie et relue avec mtools).
Les résultats sont comparés à PIL (Pillow) et au codec protobuf officiel.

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
