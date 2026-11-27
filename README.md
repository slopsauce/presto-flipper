# presto-flipper

Firmware C (pico-sdk + BTstack) pour le Pimoroni Presto : se connecte en BLE à un
Flipper Zero, affiche son écran en ×3 et le pilote depuis l'écran tactile.
Il fonctionne avec le firmware d'origine du Flipper : aucune app à installer.
Il passe par le même canal que l'app mobile officielle.

**État : fonctionne sur la carte** (Presto + Flipper Zero au firmware
d'origine) : appairage, miroir, touches, captures PNG, vidéos GIF, galerie,
batterie, LED, carte SD prêtée au Mac en clé USB.

![Galerie rendue sur PC par les tests](docs/screens-host.png)

## Build

```sh
export PICO_SDK_PATH=~/pico-sdk          # pico-sdk >= 2.3.0 (testé : 2.3.1, BTstack v1.8.2)
git -C $PICO_SDK_PATH submodule update --init lib/btstack lib/cyw43-driver lib/tinyusb
cmake -B build && cmake --build build -j
# build/presto_flipper.uf2 -> Presto en mode BOOTSEL
```

Les logs sortent sur l'USB CDC (`printf`). L'UART n'est pas utilisable : GPIO1 = D0 de l'écran.

## Utilisation

1. Sur le Flipper : Réglages > Bluetooth > ON, sans téléphone connecté.
   Il n'accepte qu'une connexion.
2. Le Presto liste les Flipper visibles. On en touche un.
3. Le Flipper affiche un code à 6 chiffres. On le tape sur le Presto.
   Les clés sont stockées en flash : les fois suivantes, la reconnexion est automatique.
4. Écran distant : croix et OK, RETOUR, luminosité −/+, BIP, Clic, Déco.
   - BIP fait biper, vibrer et clignoter le Flipper (`PlayAudiovisualAlert`).
   - Clic active ou coupe le clic du buzzer du Presto à chaque appui (orange = activé).
   - Déco. se déconnecte sans reconnexion automatique.
5. **Capture d'écran** : toucher l'image du Flipper enregistre un PNG sur la microSD du Presto.
6. **Vidéo** : un appui long (0,6 s) sur l'image démarre un enregistrement GIF, un toucher l'arrête.
7. **Galerie** : bouton Galerie sur l'écran de scan, ou en bas de l'écran distant. On y revoit les captures et les vidéos de la carte.

## Barre d'état et voyant

- **Barre d'état** : heure, batterie du Flipper (`Bat 87%`, `+` en charge), luminosité.
  - la batterie est lue par le RPC `property_get` avec la clé `pwrinfo.charge` (catégories du firmware : `devinfo`, `pwrinfo`, `pwrdebug`), à la connexion puis toutes les 30 s.
- **LED** : les 7 SK6812 derrière l'écran (GPIO33, PIO `ws2812`) servent de voyant, avec une intensité qui suit la luminosité de l'écran.

| État | Couleur |
|---|---|
| Recherche | bleu qui respire |
| Connexion | bleu clignotant |
| Code d'appairage | orange clignotant |
| Connecté | vert fixe |
| Enregistrement GIF | rouge pulsé |
| Carte prêtée en USB | violet |
| Capture | flash blanc |

## Carte SD sur l'ordinateur (USB)

- **Prêter la carte** : bouton USB de la galerie. Elle apparaît sur le Mac comme une clé « Presto microSD » (USB Mass Storage).
- **Accès exclusif** : tant qu'elle est prêtée, le Presto n'y touche pas. Les captures sont refusées avec un message, et la galerie affiche un écran dédié.
- **Rendre la carte** : l'éjecter dans le Finder, le Presto la reprend tout seul. On peut aussi la reprendre sans éjecter, après confirmation, au risque d'abîmer le système de fichiers si le Mac écrivait.
- **Implémentation** :
  - TinyUSB avec nos descripteurs (`usb_desc.c`) : CDC (console) + interface reset Raspberry Pi + MSC ;
  - même VID/PID (2E8A:0009) et mêmes chaînes que le périphérique stdio du SDK, donc picotool, le reset à 1200 bauds et `sdxfer` le retrouvent ;
  - `pico_stdio_usb` initialise toujours TinyUSB et appelle `tud_task()` en tâche de fond ;
  - capacité lue dans le registre CSD de la carte (CMD9) ;
  - lectures et écritures multi-blocs (CMD18/CMD25) par paquets de 4 Ko, SPI à 25 MHz : macOS vérifie la FAT (fsck) avant de monter, et abandonne si la carte est trop lente ;
  - au passage « absente » → « présente », le premier TEST UNIT READY renvoie UNIT ATTENTION (le support a changé), pour que macOS relise la carte et la monte ;
  - l'écran USB de la galerie affiche la taille de la carte, les Ko lus et écrits et les erreurs, rafraîchis toutes les 0,5 s.
- **macOS et grosses cartes FAT32** : avant de monter, macOS (FSKit msdos) lit toute la FAT, avec un délai de 20 s. En USB full speed (12 Mbit/s), on mesure environ 650 Ko/s derrière un hub. Une carte de 64 Go formatée avec des clusters de 16 Ko a une FAT d'environ 15 Mo, soit environ 23 s : elle ne monte pas. Formatée avec des clusters de 64 Ko (`sudo newfs_msdos -F 32 -c 128 -v PRESTO /dev/rdiskNs1`), la FAT tombe à environ 4 Mo et le montage prend environ 6 s.

## Captures d'écran

| Situation | Fichier |
|---|---|
| Horloge réglée | `/FlipperScreens/AAAA-MM-JJ/HH-MM-SS.png` (suffixe `-2`, `-3`… si plusieurs par seconde) |
| Horloge jamais réglée | `/FlipperScreens/sans-date/capture-NNNN.png` |

- **Image** : 512×256 (×4, plus net qu'un agrandissement par la visionneuse), ou 256×512 si l'app du Flipper est en portrait. PNG 1 bit à palette orange et noir, environ 16 Ko, non compressé.
- **Retour** : son d'obturateur, flash blanc de l'image, chemin du fichier affiché 4 s dans la barre d'état. En cas d'échec, l'erreur s'y affiche en rouge.
- **Heure** : le Presto n'a pas d'horloge sauvegardée.
  - À chaque connexion, il demande l'heure au Flipper (RPC `GetDateTime`, heure locale de son RTC) et la fait avancer avec son timer.
  - Elle sert aux noms de fichiers, aux dates FAT, et s'affiche dans la barre d'état.
  - Elle est perdue au redémarrage, jusqu'à la connexion suivante.
- **Carte SD** : FAT16, FAT32 ou exFAT (FatFs R0.16), en SPI à 12,5 MHz.
  - Elle peut être insérée ou retirée à chaud : le système de fichiers est remonté si une écriture échoue.
## Vidéos (GIF animé)

- **Commandes** : appui long sur l'image pour démarrer, toucher pour arrêter.
  - une barre rouge sous l'image se remplit pendant l'appui : l'enregistrement démarre quand elle est pleine (0,6 s) ;
  - relâcher avant donne une capture PNG ;
  - après une capture ou un démarrage, les touchers sur l'image sont ignorés 0,8 s (anti-rafale).
- **Pendant l'enregistrement** : cadre rouge autour de l'écran, `REC 0:12 / 2:00  64 Ko  3 perdues` dans la barre d'état, sons de début et de fin.
- **Images perdues** : nombre de trames différentes écrasées avant d'avoir été encodées (on garde toujours la plus récente).
  - il est remis à zéro à chaque enregistrement et rappelé dans le message de fin ;
  - il ne compte que les pertes côté Presto : le Flipper saute lui aussi des trames quand la liaison est occupée, mais la trame RPC n'a pas de numéro de séquence pour le détecter.
- **Fichier** : `/FlipperScreens/AAAA-MM-JJ/HH-MM-SS.gif`, à côté des captures. Lu en boucle, 512×256 (×4), ou 256×512 en portrait.
- **Arrêt automatique** dans quatre cas :
  - 2 min (`GIFREC_MAX_MS`) ;
  - 16 Mo (`GIFREC_MAX_BYTES`) ;
  - rotation paysage/portrait (le canevas d'un GIF est fixe) ;
  - perte du lien BLE. Le fichier est alors fermé proprement.
- **Contenu des images** : chaque trame reçue du Flipper devient une image du GIF.
  - elle reste affichée jusqu'à la suivante ; les délais sont calculés sur le temps total pour ne pas dériver (granularité 10 ms, minimum 20 ms) ;
  - seul le rectangle qui a changé est encodé ;
  - les trames identiques sont ignorées.
- **Taille** : environ 5 Ko/s sur une animation typique (test : 14,5 s, 201 images, 76 Ko), donc 2 min ≈ 0,6 Mo.
  - un `f_sync` toutes les 5 s limite les pertes en cas de coupure ; il manque alors seulement la fin du fichier.
- **Format** : GIF plutôt qu'APNG (il faudrait un vrai deflate), WebP (encodeur trop lourd) ou SVG (un rectangle par pixel).
  - l'encodeur (`gif1.c`) fait du LZW sur une table d'enfants directe (2 symboles, pas de hachage, 16 Ko de RAM).

## Galerie

- **Navigation** : dossiers datés, puis fichiers, du plus récent au plus ancien, 6 par page.
  - un seul dossier : il s'ouvre directement ;
  - au-delà de 128 fichiers, la liste est tronquée et le compteur affiche `+`.
- **Visionneuse** : l'image s'affiche dans le même cadre que l'écran recopié (×3, ou ×1,5 en portrait), avec les couleurs du fichier.
  - boutons Préc. et Suiv. (la liste boucle), Lecture/Pause et Début pour les GIF, Retour ;
  - Supprimer demande une confirmation : un deuxième toucher dans les 3 s. Un dossier vidé est supprimé aussi.
- **Lecture des GIF** : en boucle, au rythme des délais du fichier (0-1 cs lus comme 10 cs, comme les navigateurs).
  - si le décodage prend du retard de plus de 0,5 s, la lecture se recale plutôt que d'accélérer.
- **Fichiers acceptés** (`imgread.c`, lecture en flux, sans allocation, 512×512 max) :
  - nos PNG, et tout PNG 1 bit gris ou à palette en deflate « stored ». Les 5 filtres sont gérés. Un PNG compressé est refusé avec un message ;
  - GIF87a/89a : sous-rectangles, entrelacement, transparence, disposal 2. L'index 0 donne la couleur 0, tout autre index la couleur 1 (prévu pour les images à 2 couleurs).
- **Liaison BLE** : elle continue en arrière-plan.
  - en quittant la galerie, on retrouve l'écran qui correspond à l'état du lien ;
  - seul un appairage par code interrompt la galerie, puisqu'il faut taper le code ;
  - la galerie est refusée pendant un enregistrement.

- **Bouton BOOT** : il n'est pas utilisé comme déclencheur. Il sert aussi de bouton utilisateur sur GPIO46, mais il tire la CS de la flash et peut perturber l'exécution en XIP.

Le tactile est filtré (anti-rebond) : un contact est retenu après 20 ms, un relâchement après 40 ms. Une coupure isolée au milieu d'un appui est donc ignorée.

**Diagnostic** (désactivé par défaut) : un appui long (0,8 s) sur la barre d'état de l'écran distant l'active ou le coupe. Le réglage est mémorisé.
- Une fois activé, après chaque touche, la barre d'état affiche pendant 3 s ce qui est parti vers le Flipper, avec le MTU.
- Les logs USB par touche et par crédit ne sortent qu'en mode diagnostic.
- Exemple : `OK PSR ack 3/3 cr 958 q0 g3`.
- Événements envoyés : P = Press, S = Short, L = Long, r = Repeat, R = Release.
- `ack` : réponses OK du Flipper sur le nombre d'événements envoyés.
- `cr` : crédit d'envoi BLE. `q` : octets en attente. `g` : rebonds tactiles filtrés.
- En rouge : une erreur RPC, des messages perdus ou un blocage du contrôle de flux.
- Si le Flipper n'annonce pas de nouveau crédit 1,5 s après que le nôtre est tombé à 0 avec des données en attente, le firmware suppose son buffer vide (filet de sécurité, compté comme « bloc »).

Les appuis reproduisent le service input du Flipper (`applications/services/input/input.c`) :

- `Press` dès le contact ;
- `Long` après 300 ms, puis `Repeat` toutes les 150 ms ;
- au relâchement, `Short` (seulement si l'appui n'est pas devenu long), puis `Release`.

## Protocole (lu dans flipperzero-firmware et flipperzero-protobuf)

| Élément | Valeur |
|---|---|
| Annonce | UUID 16 bits `0x3080 \| couleur`, nom `Flipper xxx` |
| Service série | `8fe5b3d5-2e7f-4a98-2a48-7acc60fe0000` |
| TX (Flipper → nous) | `19ed82ae-ed21-4c9d-4145-228e61fe0000`, **indications**, ≤ MTU−3 par paquet |
| RX (nous → Flipper) | `…62fe0000`, write / write without response |
| Contrôle de flux | `…63fe0000`, notify, uint32 **big-endian** = octets autorisés |
| État RPC | `…64fe0000`, notify, ≠ 0 = session RPC ouverte |
| Sécurité | lien authentifié obligatoire (MITM). Le Flipper est `DISPLAY_ONLY`, nous `KEYBOARD_ONLY`. SC optionnel, bonding |
| MTU | jusqu'à 414 côté Flipper. BTstack est configuré à 517, donc on négocie 414 |
| RPC | `PB_Main` préfixé par sa longueur en varint. La session s'ouvre côté Flipper à la fin de l'appairage ou du rechiffrement |

- **Crédit d'envoi** : le Flipper ne renotifie son buffer (1024 octets) que lorsque notre crédit est **exactement** à 0.
  Le flux RX est donc découpé, au besoin au milieu d'un message protobuf (`tx_pump`).
- **Trame écran** (`gui_screen_frame`, champ 22) : 1024 octets au format pages u8g2.
  Le pixel (x, y) vaut `buf[x + (y/8)*128] >> (y%8) & 1`.
  L'orientation suit `canvas_set_orientation` : R0, R2 (flip), R3 (vertical), R1 (vertical flip).
  Le sens exact des rotations verticales reste **à valider** sur un vrai Flipper.

### Miroir du buzzer : impossible avec le firmware d'origine

Le RPC n'expose rien sur le haut-parleur. Ni `flipper.proto` ni `rpc_*.c` n'ont de message sur le son,
seulement `PlayAudiovisualAlert` dans l'autre sens.
Le piezo du Presto (GPIO43) sert donc au retour local : clic, sons de connexion, déconnexion et erreur.
Pour un vrai miroir, il faudrait modifier le firmware du Flipper.
Par exemple, publier les appels à `furi_hal_speaker_start/stop` dans un message RPC ajouté.

## Matériel (Presto)

| Fonction | Broches |
|---|---|
| Écran ST7701 RGB | D0..D17 = GPIO1..18, HSYNC 19, VSYNC 20, DE 21, DOTCLK 22. Init en SPI 9 bits sur SPI1 (CLK 26, DAT 27, CS 28) |
| Rétroéclairage | GPIO45 en PWM à 32 kHz (wrap 6200) sur CTRL de l'AP3031, même courbe que Pimoroni |
| Tactile | FT6236 en I2C1 (SDA 30, SCL 31), adresse 0x48, INT sur GPIO32 |
| Buzzer | GPIO43 en PWM |
| microSD | SPI0 : SCK 34, MOSI 35, MISO 36, CS 39 ; DAT1/DAT2 (37, 38) tirés au niveau haut |
| CYW43 | broches définies par le header de carte |
| Resets | écran GPIO44 (impulsion au démarrage), tactile GPIO42 (maintenu haut) |

- Les broches viennent de `pimoroni_presto.h`, le header de carte **fourni par le pico-sdk depuis la 2.3.0** (macros `PRESTO_*`).
- **Horloge à 150 MHz** : c'est la valeur nominale du RP2350 et le défaut de ce header.
  Le header de Pimoroni pour MicroPython, lui, fixe 200 MHz.

### Choix d'affichage

- **Palette 8 bits en 480×480**. Le framebuffer de 230 Ko tient en SRAM, sans PSRAM.
  C'est le chemin P8 du driver Pimoroni porté en C (`display.c`).
- Le rafraîchissement est d'environ 35 Hz à 150 MHz : le décodage palette impose une horloge PIO divisée par 8. Il serait d'environ 47 Hz à 200 MHz.
  C'est largement suffisant pour l'écran du Flipper, qui envoie peu de trames.
- **Le cœur 1 n'exécute que du code en RAM** après l'init : les deux ISR PIO et une boucle `wfe`.
  Le désassemblage le confirme : aucun appel hors RAM.
  D'où `PICO_FLASH_ASSUME_CORE1_SAFE=1`, et pas de multicore lockout.
  La gestion du lockout de Pimoroni utilise des valeurs magiques que le pico-sdk 2.2 et suivants n'emploient plus.
- BTstack et l'interface tournent dans le contexte async (`pico_cyw43_arch_none`), avec un timer de 10 ms.

## Fichiers

| Fichier | Rôle |
|---|---|
| `src/display.c` | scanout ST7701 (PIO1 + 4 DMA), palette, rétroéclairage |
| `src/flipper_ble.c` | scan, connexion, SM (code), découverte GATT, crédit TX |
| `src/rpc.c` | codec protobuf minimal, sans allocation, réassemblage du flux |
| `src/ui.c` | écrans, boutons, rendu de la trame, timings des touches |
| `src/screenshot.c`, `src/png1.c` | PNG 1 bit sans allocation, arborescence datée |
| `src/gifrec.c`, `src/gif1.c` | enregistrement GIF (rectangles modifiés, délais réels, limites) |
| `src/gallery.c`, `src/imgread.c` | galerie : listes, visionneuse, lecteurs PNG/GIF en flux |
| `src/ui_common.h`, `src/ui_common.c` | palette, géométrie et widgets partagés entre `ui.c` et `gallery.c` : boutons, lignes de liste, blit agrandi sans déchirure |
| `src/util.h` | échéances en ms sans débordement, confirmation en deux touchers, types `pixel_fn_t` / `write_fn_t` |
| `src/flipper_frame.h` | trame du Flipper : pixel logique selon l'orientation, taille, source agrandie |
| `src/leds.c`, `src/ws2812.pio` | LED d'état |
| `src/usb_desc.c`, `src/usb_disk.c`, `src/tusb_config.h` | USB composite, carte prêtée en mass storage |
| `src/sd_spi.c`, `src/sd_spi.h` | disk I/O FatFs pour la microSD en SPI |
| `src/clock.c` | horloge réglée depuis le Flipper |
| `third_party/fatfs` | FatFs R0.16 p2 (licence ChaN, de type BSD) |
| `src/touch.c`, `src/buzzer.c`, `src/settings.c` (TLV BTstack) | |
| `tools/genfont_flipper.py` | polices du Flipper (helvB08, HaxrCorp 4089 + accents composés) → `src/font_flipper.c` ; licences dans `tools/fonts/LICENSE-fonts.md` |

## Tests sur PC

`tests/run.sh` compile les harnais (codec RPC, encodeurs PNG et GIF, lecteurs,
galerie rendue sur PC), recrée une image SD FAT32 reproductible et affiche une
empreinte par écran rendu et par fichier écrit, pour vérifier qu'un refactor
ne change rien. Voir `tests/README.md`.

## Licence

Code sous licence MIT (`LICENSE`). Le driver d'écran porté de Pimoroni (MIT),
le programme PIO ws2812 (BSD-3-Clause), FatFs et les polices du Flipper
(X11, CC BY-SA 3.0) gardent leur licence : voir `THIRD_PARTY_NOTICES.md`.

Projet indépendant, sans lien avec Flipper Devices, Pimoroni ou Raspberry Pi.
