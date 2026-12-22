# Analyse du lien « NAV » et de l'IMU — C-Modul CM19

> Firmware applicatif `imow 3.2.047 (2022-12-16)`, désassemblé dans `re/imow.lst`.
> Mission de **curiosité technique**, hors périmètre de la passerelle MVP.
> Fichiers liés : [`ANALYSE-STATIQUE.md`](ANALYSE-STATIQUE.md), [`PARAM-TABLE.md`](PARAM-TABLE.md),
> [`../PROTOCOLE-UART-IMOW.md`](../PROTOCOLE-UART-IMOW.md), [`../HARDWARE.md`](../HARDWARE.md).

---

## 0. En bref

| Question | Réponse courte | Confiance |
|---|---|---|
| Qu'y a-t-il au bout du lien NAV ? | Un **microcontrôleur séparé**, avec son propre firmware (`nav.bin`) et ses propres versions HW/FW, qui embarque un **capteur 3 axes** (« IMU »). Il n'existe que sur le matériel **CM19**. Son emplacement physique (sur la carte du module, ou dans la tondeuse via la nappe) **n'est pas prouvé** par le code. | forte / emplacement : à mesurer |
| Format de trame ? | Le code Pawn ne voit **jamais les octets sur le fil** : il manipule des messages `(commande 16 bits, données, longueur)`. Le framing (en-tête, checksum) est fait par le natif C `ComNav_*`, dans le firmware de base de l'EFM32, **absent du dump**. On connaît en revanche **les 15 commandes et leurs charges utiles**. | forte |
| Données IMU ? | **Un seul capteur 3 axes** : `X=courant/min/max`, idem Y et Z. Les valeurs sont des **int16 big-endian**. Ce ne sont **pas** trois capteurs accéléro/gyro/magnéto. | forte |
| Cadence ? | Le timer `NAV_Timer250ms` tourne à 4 Hz, mais la machine d'états avance toutes les **1,25 s**. Dans cette version, les mesures IMU arrivent **à l'initiative du NAV**. Elles sont poussées vers la tondeuse **à chaque mise à jour GPS**. | moyenne |
| Mise à jour du NAV ? | En 2 temps. (1) Le cloud dépose `nav.bin` dans la flash du C-Modul (File Transfer `FT_*`). (2) Le NAV **vient lui-même lire le fichier** via un mini-système de fichiers distant (`fopen/fread/fseek/flength/fclose` à travers le lien). | forte |
| Surprise | Le NAV est un **2ᵉ client du bus COM de la tondeuse**. Le C-Modul lui sert de **proxy** : il intercale les requêtes du NAV entre les siennes et lui renvoie les réponses. Le NAV **écrit les points de carte** dans la tondeuse (paramètre `0x6709`). | forte |
| À reprendre sur l'ESP32 ? | **Non pour le MVP.** Seule piste optionnelle : écrire des données de magnétomètre dans le paramètre tondeuse `0x01A8`, comme le faisaient les anciens modules MI4C avec leur MAG3110 (§6.4). | — |

---

## 1. Qui est à l'autre bout ?

### 1.1 Ce que le code prouve

1. **Il s'agit d'un processeur programmable.** Il répond à une requête `whoami`, qui renvoie une chaîne d'au plus 32 caractères. Il donne aussi une **version HW** et une **version FW** au format STIHL `%02dv%03d`, le même que l'étiquette du module (`HW 02v000`).
2. **Il a son propre firmware, livré sous forme de fichier `nav.bin`**, que le C-Modul reçoit du cloud et lui transmet (§5).
3. **Le NAV n'est activé que sur CM19.** Au démarrage, `sub_00cbc` lit l'identité du module (`rM2M_GetId`) et positionne `0xfb0` selon le nom :

   | Nom du module | `0xfb0` |
   |---|---|
   | `C-Module` | 0x01 |
   | `MI4C` / `MI4C_L` | 0x04 / 0x08 |
   | `MI6C` / `MI6C_L` | 0x10 / 0x20 |
   | **`CM19`** | **0x40** |

   Le bit de feature `0xfb4 & 0x80` (« NAV ») n'est posé **que si `0xfb0 & 0x40`**, c'est-à-dire sur CM19. Toutes les fonctions NAV (`ComNav_Init`, `sub_198b0`, `StartUpdate`) testent ce bit. Hors CM19, on obtient le message « *Feature NAV_UPDATE not available* ».
4. **Il remplace le magnétomètre des anciens modules.**
   - Sur **MI4C/MI4C_L**, le firmware initialise un **MAG3110** sur l'I²C local (`sub_0e0c4`, appelé seulement si `0xfb0 & 0xC`). Adresse `0x1C` (7 bits `0x0E`), 400 kHz, `CTRL_REG2=0x80` (reset automatique), `CTRL_REG1=0x29` (actif). Lecture de 6 octets à partir du registre `0x01`.
   - Sur **CM19**, il n'y a pas de MAG3110 : les mêmes données X/Y/Z viennent **du NAV**. Elles ont le même format et partent vers le même paramètre de la tondeuse (§4.3).
5. **Il participe à la navigation pendant la tonte.**
   - Sa mise à jour est **refusée tant que la tondeuse n'est pas à la station** (« *iMow not docked (%d) waiting…* », état tondeuse `0x3c28` ∉ {6, 7}).
   - Il **écrit les points de carte** dans la tondeuse (§3.3).
6. **Le lien utilise des natifs dédiés.** Le firmware n'utilise pas `rM2M_UartInit` comme pour COM ou GPS, mais `ComNav_Init/Close/Write` (N76–78), réservés à cette variante matérielle. Le lien tourne à **230400 bauds**, un débit typique d'une liaison carte-à-carte courte.

### 1.2 Où se trouve-t-il physiquement ?

Le code ne le dit pas. Deux hypothèses restent ouvertes :

| Hypothèse | Pour | Contre |
|---|---|---|
| **A. Sur la carte C-Modul** : 2ᵉ MCU + IMU, peut-être la puce QFN près de l'en-tête `SWD BLE` | Un en-tête SWD dédié implique un 2ᵉ MCU programmable sur la carte. Le C-Modul sert de proxy vers la tondeuse, ce qui est logique si le NAV n'a pas d'accès direct au bus. Le lien 230400 est rapide. | L'inventaire photo (`HARDWARE.md`) n'a pas identifié d'IMU. L'en-tête est sérigraphié « BLE », pas « NAV ». |
| **B. Dans la tondeuse**, relié par la nappe 20 points | La mise à jour exige la tondeuse à la station. Les points de carte sont écrits dans la tondeuse. | Si le NAV était dans la tondeuse, pourquoi passerait-il par le C-Modul pour parler à la NSR ? |

> **Test décisif (sans démonter la tondeuse)**
> - Avec l'espion `sniffer/`, cherchez une activité à **230400 bauds** sur les broches de la nappe, module branché et tondeuse allumée.
>   - Si vous en trouvez : hypothèse **B**. Le NAV est dans la tondeuse, et la passerelle le laissera « orphelin » (voir §6).
>   - Sinon, sondez les pistes entre l'EFM32 et la puce QFN proche de `SWD BLE` : hypothèse **A**.
> - Relevez aussi le marquage de cette puce QFN. Les photos actuelles ne sont pas assez nettes pour le lire.

> **Démontage de la tondeuse (2026-12-17, `HARDWARE.md`)** : **aucune IMU** sur la carte principale ni
> sur la carte de puissance. La carte principale porte un PIC24HJ256, un DSP TI C5505 (avec sa flash
> SPI de 512 Ko), un FPGA Lattice MachXO2 et des multiplexeurs analogiques ; la carte de puissance,
> le DSP moteur F28027. L'hypothèse **B** perd son argument le plus simple (une IMU visible).
> Elle reste possible si le « NAV » est l'un de ces processeurs, le C5505 en tête (il démarre
> sur une flash externe, ce qui irait avec une mise à jour `nav.bin` ; pure conjecture). Le test au
> sniffer à 230400 bauds sur la nappe reste décisif.

> **Macro du C-Modul (2026-12-17)** : la « puce QFN près de `SWD BLE` » est une **empreinte non
> peuplée**. Il n'y a donc ni BLE ni 2ᵉ MCU à cet endroit, et le candidat de l'hypothèse **A** disparaît.
> Une 3ᵉ hypothèse devient sérieuse :
>
> **C. Le NAV n'existe pas sur cet exemplaire.** Le code NAV ne s'active que si le module se déclare
> CM19 **et** a le bit de fonction `0x80` (§1.1). Une carte « C-MODUL M6 » sans IMU et avec des
> empreintes non peuplées ressemble à une version d'équipement réduite. Dans ce cas, toute la
> machinerie NAV dort, et la passerelle n'a rien à remplacer de ce côté.
> Le sniffer à 230400 bauds tranche entre B et C : aucune activité = C (ou A ailleurs sur la carte).

---

## 2. Transport et framing

### 2.1 Ce que voit le code Pawn

```c
ComNav_Init(230400, 0x11 /*8N1*/, funcidx("NAV_ComRx"));      // @0x16e78
ComNav_Write(cmd16, data{}, len);                               // @0x17ba0 (via sub_17b70)
public NAV_ComRx(cmd16, const data{}, len);                     // @0x18740 (callback)
```

Différence fondamentale avec le lien COM :

| | Lien **COM** (tondeuse) | Lien **NAV** |
|---|---|---|
| Couche trame | **En Pawn** : `sub_11028` construit `STX, LEN, DEST, SRC, SERVICE, …, CKS`, et `iMow_UartRx` les décode octet par octet | **En C**, dans le natif `ComNav_*`. Le Pawn ne reçoit que des messages déjà découpés et vérifiés |
| Identifiant | `SERVICE` sur 8 bits | **Commande sur 16 bits** (`0x0100`…`0x8004`) |
| Endianness des champs | big-endian | **mixte** : fichiers/handles en little-endian, mesures en big-endian (§2.3) |
| Débit | 38400 | 230400 |

**Conséquence :** l'en-tête, la longueur et le checksum réellement transmis sur le fil **ne sont pas récupérables par analyse statique de ce dump**.

- Le natif `ComNav_*` est implémenté dans le firmware de base rapidM2M, qui réside dans la **flash interne de l'EFM32**.
- Le dump SPI contient bien une image de firmware de base (`0x00000–0x5FFFF`, code Thumb avec ses natifs `rM2M_*`). Mais c'est une **autre variante** : Wi-Fi ATWINC1500, natif `Mx_GetSysValues`, et **aucun** `ComNav_*` ni `MI4C_*`.

Pour obtenir le framing, il reste deux voies :

- **Sniffer** le lien à 230400 bauds. Les codes de commande du §3 serviront alors de repères (par exemple, chercher `00 80` ou `80 00` répété toutes les 1,25 s pendant la négociation).
- **Lire la flash interne de l'EFM32** via `SWD µC`, si elle n'est pas verrouillée.

### 2.2 Sens des messages

Le module envoie des **requêtes** ; le NAV répond **avec le même code de commande**. Font exception :

- les commandes `0x01xx`, où c'est **le NAV qui interroge** et le module qui répond (§5) ;
- `0x0201`, qui arrive spontanément ;
- `0x0301`, dans les deux sens.

### 2.3 Petit décodeur de `rM2M_Pack` (déduit)

Les octets « type » passés à `rM2M_Pack` ont été déduits de leurs usages. Le modèle ci-dessous est **cohérent avec les 40 appels du firmware** :

| Bit | Sens |
|---|---|
| `0x01` | **GET** : lire le buffer vers la variable (sinon : écrire) |
| `0x02` | big-endian (sinon : little-endian) |
| `0x20` / `0x40` | taille 16 / 32 bits |
| `0x80` | signé |

Exemples : `0xa3` = lecture s16 BE ; `0xa2` = écriture s16 BE ; `0x41` = lecture u32 LE ; `0x22` = écriture u16 BE ; `0xc0` = écriture s32 LE.

---

## 3. Les 15 commandes du protocole NAV

Sources : `casetbl` de `NAV_ComRx` @0x18dbc, et les appels à `sub_17b70` (l'enveloppe de `ComNav_Write`).

> ⚠️ **Piège du désassembleur :** pour les `casetbl`, `amxdis.py` affiche des cibles **décalées de +4 octets**. Le vrai début de chaque cas se trouve 4 octets avant le label affiché. Par exemple, le cas `0x8000` affiche `L_18764`, mais le code commence en `0x18760`. Cela vaut aussi pour le `switch` d'état de `sub_17110`.

### 3.1 Identification (C-Modul → NAV)

| Cmd | Requête (C→N) | Réponse (N→C) | Traitement |
|---|---|---|---|
| `0x8000` | vide | `whoami` : chaîne ASCII (≤ 32 car.) | Copiée en `0x10f8` → registre cloud `0x7a` (bloc 2, chaîne 32). État → 4 |
| `0x8002` | vide | 2 octets : `HW = d[1] v d[0]` | Affichée. État → 5 |
| `0x8001` | vide | 2 octets : `FW = d[1] v d[0]` | Registres cloud `0x78`/`0x79` + chaîne `"%02d.%03d"` **écrite dans la tondeuse** (ligne `0xD1` = idx `0x5FFF`, 20 o). État → 0xB (« prêt ») |

### 3.2 Mesure

| Cmd | Sens | Données |
|---|---|---|
| `0x0201` | N→C | **7 octets** : `[statut=0x00][X s16 BE][Y s16 BE][Z s16 BE]`. Si `statut≠0` ou `len≠7` → « *No valid IMU data (%d, len=%d)* » |
| `0x0201` | C→N | 2 octets `00 32` (u16 BE = **50**). Code **mort** dans 3.2.047 (voir ci-dessous) |
| `0x0200` | N→C | ignoré (probablement un acquittement) |

Le seul envoi de `0x0201` se trouve dans l'état 3 de la machine d'états, et **aucun chemin ne mène à l'état 3**. Le NAV émet donc ses mesures de lui-même, ou bien c'est un reste d'une version antérieure. La valeur 50 était vraisemblablement une période ou un nombre d'échantillons.

### 3.3 Proxy du bus COM de la tondeuse

| Cmd | Sens | Données |
|---|---|---|
| `0x0300` | C→N | 1 octet : `01` = session COM avec la tondeuse **établie**, `00` = pas de session. N'est pas envoyé pendant une mise à jour NAV (« *NOT SendComActive … Update running* »). |
| `0x0300` | N→C | ignoré |
| `0x0301` | N→C | **Requête COM du NAV vers la tondeuse** : `[SERVICE][PAYLOAD…]`, soit la trame COM **sans** `STX/LEN/DEST/SRC/CKS`. Acceptée dans les états 0xB, 6 et 7 ; sinon le module répond `0x0300 [00]`. |
| `0x0301` | C→N | **Réponse de la tondeuse**, relayée de la même façon (`sub_11da4` → `sub_1976c`) |

Fonctionnement côté code COM :

1. `sub_11960` (changement d'état de la session COM) envoie `0x0300 [01]` quand la session passe à l'état 3, sauf si `OpMode & 0x400`. Il envoie `[00]` dans les états 0 et 1.
2. L'ordonnanceur COM `sub_0fcb0` regarde d'abord si le NAV a une requête en attente (`sub_194f0`, drapeau `0xd3b0`). Si c'est le cas, il l'envoie **à la place** de son propre polling. La requête est marquée « origine NAV » (`buf+0x108 = 2`, verrou `0x61c8`).
3. À la réception, si la requête était d'origine NAV, la réponse repart vers le NAV en `0x0301`, sinon elle est traitée normalement. C'est l'origine des deux compteurs du log `[DBG] COM Statistic: …, COM: %d/%d/%d, NAV: %d/%d/%d`.
4. **Chien de garde :** dans l'état 0xB, si la session est active et que le NAV n'a rien envoyé en `0x0301` depuis plus de 5 s, le module rouvre le port et renvoie `0x0300`.
5. Le module journalise ces événements avec l'ID `0x262` (`NAVDBG_*`) :

   | Code | Événement |
   |---|---|
   | 0 / 1 | session activée / désactivée |
   | 2 | première requête NAV |
   | 3 | NAV muet 3 s (`NAVDBG_Timer`) |
   | 5 | NACK sur une requête NAV |
   | 6 | timeout sur une requête NAV |
   | 7 | erreur de `ComNav_Write` |

**Points de carte.** Le module **inspecte** au passage les requêtes du NAV. Si `SERVICE = 0x21` (WriteParam) et `index = 0x6709`, il décode `[idx u16 BE][a s16 BE][b s16 BE][c s16 BE]` et appelle `sub_167d0`, le module « RMP » (ReadMapPoints). Pendant une lecture de carte demandée par le cloud (`iReadMapPointsTrigger`), il stocke jusqu'à **256 points × 6 octets** dans la config 7 (`0x601` octets = 1 + 256×6). Ces points sont affichés par `[RMP] MapPoint: %4d: %d/%d 0x%08x`.

➡️ **C'est le NAV qui fournit la carte (points du périmètre ou des zones) à la tondeuse.**

### 3.4 Système de fichiers distant (NAV → C-Modul)

Les requêtes viennent du NAV ; tous les champs entiers sont en **little-endian sur 4 octets**.

| Cmd | Requête N→C | Action dans le C-Modul | Réponse C→N |
|---|---|---|---|
| `0x0100` | `nom\0` + `flags` (LE) | `fopen(nom, flags)` | `0x0100` + 4 o (handle/résultat) |
| `0x0101` | `handle` | `fclose` (→ état 9 « attente résultat ») | `0x0101` + s32 résultat |
| `0x0107` | `handle, taille, offset` (3 × 4 o) | `fseek` + `fread` dans `0xd2ac` | `0x0107` + **les données lues**, envoyées au tick de 250 ms suivant (ou s32 erreur) |
| `0x0108` | `handle, offset` | `fseek` | `0x0108` + s32 |
| `0x0109` | `handle` | `flength` | `0x0109` + s32 longueur |

### 3.5 Mise à jour

| Cmd | Sens | Données |
|---|---|---|
| `0x8003` | C→N | nom du fichier : **`"nav.bin"`** (lancement de la mise à jour) |
| `0x8003` | N→C | acquittement : « *Update started* » |
| `0x8004` | N→C | `iResult` s32 LE : `0` = succès (état 0xA), sinon erreur (état 5) |

Tout code inconnu est journalisé : « *[NAV] Unknown cmd:* » suivi d'un dump hexadécimal.

---

## 4. Les données IMU

### 4.1 Décodage (`NAV_ComRx`, cas `0x201`)

```c
// sub_19b7c(data, off, &cur, &min, &max)
cur = (int16)(data[off]<<8 | data[off+1]);   // rM2M_Pack type 0xa3 = lecture s16 BE
if (cur < min) min = cur;
if (cur > max) max = cur;
```

Il est appelé trois fois : offset 1 → X, offset 3 → Y, offset 5 → Z.

| Variable | X | Y | Z |
|---|---|---|---|
| courant | `0xd4b8` | `0xd4bc` | `0xd4c0` |
| min (initialisé à `0x7FFFFFFF`) | `0xd4c4` | `0xd4c8` | `0xd4cc` |
| max (initialisé à `0x80000000`) | `0xd4d0` | `0xd4d4` | `0xd4d8` |

La ligne de log `[NAV] IMU: %d, X=%d/%d/%d, Y=…, Z=…` affiche donc **`statut, X=courant/min/max, Y=…, Z=…`**.

> **Réponse à la question 3 :** ce sont les **min / max glissants et la valeur courante d'un seul capteur 3 axes**, et non trois capteurs différents.
> Le suivi du min/max par axe est exactement l'entrée d'une **calibration « hard-iron » de boussole** : l'offset vaut `(min+max)/2` par axe. Comme ces données remplacent le magnétomètre MAG3110 des anciens modules, le plus probable est que les valeurs X/Y/Z soient **magnétiques**, ou au moins exprimées dans la même convention.

> **Ce n'est pas le capteur du fil périphérique.** Le fil est parcouru par un courant **alternatif**
> de quelques kHz, codé par la station. Le détecter demande des **bobines** et une électronique
> analogique rapide, à l'avant de la tondeuse, dans la carte de puissance (NSR).
> - Le MAG3110 mesure des champs **quasi statiques** (champ terrestre ~50 µT) à **80 Hz au maximum**.
>   Il ne peut pas suivre un signal de plusieurs kHz.
> - Il n'existe que sur certains modules (MI4C), et ses données ne partent vers la tondeuse qu'à chaque
>   mise à jour GPS, sous forme de min/max.
> - Surtout, la tondeuse **suivait toujours son fil** avec la nappe débranchée.
>
> Usage le plus probable : **boussole** (cap à l'arrêt, en complément du cap GPS qui n'existe qu'en
> mouvement), éventuellement détection de soulèvement ou de vol.

### 4.2 Échelle

L'échelle n'est **pas déterminable** depuis ce firmware, qui ne fait que copier les valeurs brutes.

- Sur MI4C, le MAG3110 fournit des **int16 big-endian à 0,1 µT/LSB**. Puisque la tondeuse reçoit les deux sources sans conversion, on peut s'attendre à ce que le NAV respecte la même convention.
- À confirmer par capture : en champ terrestre (~25–65 µT), `|X,Y,Z|` devrait rester sous ~±650 à cette échelle.

### 4.3 Où partent ces valeurs : vers la tondeuse

`sub_09064` (déclenché par `iCmdUpdateGPS`, ou par un décompteur `0xdd78`) construit le message GPS pour la tondeuse. Ensuite, sur les modules MI4C, MI4C_L et CM19 (`0xfb0 & 0x4c`) :

- **CM19** : `sub_199fc` sérialise les 9 valeurs NAV ;
- **MI4C** : `sub_0e5cc` sérialise les 9 valeurs MAG3110 ;

puis `sub_03434(0xC1, buf)` écrit le tout dans la **ligne de table 0xC1**, soit le **paramètre tondeuse `idx16 = 0x01A8`, région 0x20, 18 octets, tableau** :

```
offset : 0    2    4    6    8    10   12   14   16
champ  : Xcur Ycur Zcur Xmin Ymin Zmin Xmax Ymax Zmax     (9 × int16 big-endian)
```

Quand l'écriture de la ligne 193 est traitée (`sub_08c1c`, cas 193, appelé en `0x0d59c`), les **min/max sont réinitialisés** : `sub_19b28` pour le NAV, `sub_0e6d4` pour le MAG3110. La tondeuse reçoit donc l'**enveloppe min/max depuis le dernier envoi**.

> **Observé sur le bus (capture du 2026-12-18)** : le module écrit bien `0x01A8` (18 octets) et
> `0x5FFF` (20 octets, la chaîne de version du NAV, §3.1), mais **tout à zéro**. Sur cet exemplaire,
> le module n'avait donc reçu ni mesure ni version d'un NAV pendant la capture. C'est un indice en
> faveur de l'hypothèse **C** (§1.2), pas une preuve : un NAV muet à ce moment-là donnerait le même
> résultat.

### 4.4 Cadence

| Élément | Valeur |
|---|---|
| Timer `NAV_Timer250ms` | `rM2M_TimerAddExt(…, 1, 250)` → **4 Hz** |
| Machine d'états (`sub_17110`) | 1 appel sur 5 ticks → **toutes les 1,25 s** |
| Réception `0x201` | à l'initiative du NAV, cadence inconnue (aucune requête active dans 3.2.047) |
| Envoi vers la tondeuse (`0x01A8`) | à chaque **mise à jour GPS** de la tondeuse, pas en continu |

---

## 5. Mise à jour du firmware NAV

### 5.1 Étape 1 : du cloud vers la flash du C-Modul (File Transfer rapidM2M)

1. Le cloud modifie **`NavUpdateTrigger`** (CFG8, registre `0x107`). Le handler (`@0x0510c`) appelle `sub_19378`, la fonction « StartUpdate » :
   - vérifie la feature `0xfb4 & 0x80` (CM19), sinon « *Feature NAV_UPDATE not available!* » ;
   - supprime l'ancien fichier (`fremove("nav.bin")`) ;
   - enregistre le fichier auprès du service de transfert : `FT_Register("nav.bin", 1, funcidx("NAV_ComNavUpdate_FileCmd"))` ;
   - force une connexion au serveur (`rM2M_TxStart`) ;
   - arme un délai global de 900 cycles (≈ 19 min) et passe à l'**état 6**.
2. Le serveur pilote ensuite le transfert par des appels à **`NAV_ComNavUpdate_FileCmd(id, cmd, data{}, len, ofs)`**. Le paramètre `cmd` est un code `FT_CMD_*` :

   | `FT_CMD_*` | Code | Action |
   |---|---|---|
   | `LIST` | 2 | `FT_SetProps` : annonce les propriétés du fichier local (horodatage, taille, CRC, flags) |
   | `STORE` | 4 | Lit l'en-tête (u32 LE @0, @8, @12, u16 @16, nom @18), `FT_Accept`, `fopen(nav.bin, écriture)` |
   | `WRITE` | 5 | Bloc **≤ 4096 octets** (sinon « *Error Size* » + `FT_Error`) → `fwrite` → `FT_Written` |
   | `UNLOCK` | 1 | `fclose`, `FT_Unregister`, **état 7** (« lancer la mise à jour ») |

### 5.2 Étape 2 : de la flash vers le NAV (« pull » par le NAV)

```
État 7 : attendre que la tondeuse soit à la station (0x3c28 ∈ {6,7})
         et que le modem n'émette pas (rM2M_TxGetStatus & 0xE == 0)
         pendant 2 cycles, en gardant le module éveillé (MI4C_KeepAlive)
   │  C→N 0x8003 "nav.bin"                            → état 8
   ▼
État 8 : le NAV lit le fichier lui-même :
         N→C 0x0100 fopen("nav.bin") / 0x0109 flength
         N→C 0x0107 fread(handle, taille, offset) ×N   (données renvoyées en 0x0107)
         N→C 0x0101 fclose                             → état 9
État 9 : attente du résultat (20 cycles ≈ 25 s ; le module surveille
         MI4C_GetSysValues.active et se réveille si besoin)
         N→C 0x8004 iResult = 0 → état 10 ; ≠ 0 → état 5 (relecture des versions)
État 10 : « Update finished, waiting %ds » (60 cycles ≈ 75 s) → état 5 → 0x8001 (nouvelle version FW)
```

C'est une architecture classique de **bootloader « pull »** : le bootloader du NAV demande les blocs à son rythme. Le C-Modul ne sert que de disque. On ne connaît ni la taille des blocs, ni le format de `nav.bin`, puisqu'aucun `nav.bin` n'est présent dans le dump.

### 5.3 Compte rendu au cloud

| Registre | Bloc | Contenu |
|---|---|---|
| `0x10f` | 9 | écho / acquittement de `NavUpdateTrigger` (comparé à `0x1120` dans l'état 0xB) |
| `0x110` | 9 | état courant de la machine NAV (0…11) |
| `0x111` | 9 | drapeaux d'erreur `0xb0cc` : bit0 NAV muet ou timeout COM pendant la mise à jour, bit1 timeout du résultat, bit2 timeout global |
| `0x112` | 9 | code de résultat / étape (s32) |
| `0x113` | 9 | horodatage |
| `0x78` / `0x79` / `0x7a` | 2 | FW major / minor / chaîne `whoami` |

---

## 6. Machine d'états complète (`sub_17110`, variable `0xd188`)

| État | Rôle | Sortie |
|---|---|---|
| 0 | init : envoie `0x0300 [00]` | → 1 |
| 1 | inactif | — |
| 2 | envoie `0x8000` (whoami) à chaque cycle | réponse → 4 ; 5 échecs → drapeau bit0, état 0xB (NAV absent) |
| 3 | *(mort)* `0x0201 [00 32]` | → 4 |
| 4 | envoie `0x8002` (HW) | réponse → 5 |
| 5 | envoie `0x8001` (FW) | réponse → **0xB** |
| 6 | mise à jour : attente de la fin du transfert cloud | `FT UNLOCK` → 7 |
| 7 | attente station + modem silencieux | → envoie `0x8003` → 8 |
| 8 | le NAV lit `nav.bin` | `0x0101` (fclose) → 9 |
| 9 | attente de `0x8004` | → 10 ou 5 |
| 10 | pause après mise à jour | → 5 |
| **0xB** | **fonctionnement normal** : proxy COM, IMU, surveillance du trigger | — |

**Timeout de communication.** Chaque trame reçue réarme un délai de 15 cycles (≈ 19 s). S'il expire, le port est fermé puis rouvert au tick suivant (`0xd4dc`), et le module retourne en état 2. S'il expire pendant une mise à jour, le module retourne en état 2 avec le drapeau bit0.

---

## 7. Verdict

### 7.1 Pour la passerelle MVP : rien à reprendre

- Le lien NAV est un **bus privé** entre le C-Modul et un coprocesseur. La tondeuse ne le voit pas directement.
- La NSR traite les requêtes du NAV comme si elles venaient du C-Modul, puisqu'elles passent par la même trame COM. **La passerelle reste donc le seul maître du bus**, sans complication.
- Le **paramètre `0x01A8`** n'est écrit qu'à chaque mise à jour GPS de la tondeuse. Les modules sans magnétomètre (`C-Module`, `MI6C`) ne l'écrivent pas du tout (`0xfb0 & 0x4c` = 0). **La tondeuse fonctionne donc sans lui.**

> **Observation terrain (nappe mal enfichée : ni GPS, ni réseau, ni lien module↔NAV)** : la
> tondeuse **tondait**, mais ne partait plus des points de départ et ne respectait plus le rayon
> d'action. Ces fonctions dépendent au minimum du **bloc GPS** que le module écrit dans la tondeuse
> (`0x6100–0x6106`, voir [`ANALYSE-STATIQUE.md`](ANALYSE-STATIQUE.md) §6).
>
> Si le NAV est dans la tondeuse (hypothèse B), il était **présent et alimenté**, mais
> **isolé** : son seul chemin vers la NSR passe par le proxy du module (§3.3), donc il ne pouvait
> plus écrire ses points de carte (`0x6709`). L'observation ne permet donc pas de séparer
> « perte du GPS » et « NAV privé de proxy ». Il faudra tester la passerelle + GPS seule.

### 7.2 Un point de vigilance (hypothèse B)

Si le NAV est dans la tondeuse, la liaison NAV à 230400 bauds **passe forcément par la nappe 20 points**.
Remplacer le module par la passerelle laisse alors le NAV sans :

- son proxy vers la NSR, donc sans écriture des **points de carte** `0x6709` ;
- le signal `0x0300` (session COM active) ;
- ses mises à jour de firmware (sans importance en pratique).

La tonte n'en dépend pas : c'est prouvé par l'observation terrain. En revanche, **si le GPS seul ne
suffit pas à rendre les points de départ**, le lien NAV redevient intéressant. La passerelle devrait
alors **réimplémenter le proxy** : répondre `0x0300 [01]` et relayer les `0x0301` entre le NAV et la
NSR. C'est techniquement faisable (§3.3 donne la logique complète), à une condition : connaître le
**framing physique**. On l'obtient en sniffant les broches à 230400 bauds de la nappe pendant que le
module d'origine est encore en place.

### 7.3 Piste optionnelle, plus tard : imiter un module MI4C

C'est la seule partie qui pourrait être « intéressante à répliquer ». Le banc `gps-test/` prévoit déjà un magnétomètre **QMC5883L** optionnel. La passerelle pourrait, à chaque mise à jour GPS, écrire dans `0x01A8` les **9 × int16 BE** (cur/min/max × X/Y/Z), comme le faisait un MI4C avec son MAG3110 :

- convertir à **0,1 µT/LSB** (échelle MAG3110), soit ×10 si le QMC5883L est lu en µT ;
- remettre min et max à zéro après chaque envoi.

On ne sait pas ce que la tondeuse en fait. Le plus plausible est le **cap ou la calibration de boussole**, utile pour les fonctions GPS (zones, retour), mais c'est **non vérifié**. À ne tenter que si une fonction GPS de la tondeuse se montre défaillante sans ces données.

### 7.4 Ce qui reste invérifiable sans matériel

1. Le **framing physique** du lien NAV (dans le natif C, hors du dump) : à obtenir par sniff à 230400 bauds, ou par lecture SWD de l'EFM32.
2. L'**emplacement physique** du NAV (hypothèse A ou B).
3. L'**échelle** et la nature exacte (magnétique ou accéléro) des valeurs X/Y/Z.
4. La **cadence** des messages `0x0201` spontanés.

---

## 8. Méthode et repères

### 8.1 Adresses clés

| Adresse | Nom / rôle |
|---|---|
| `0x00cbc` | identification du module (`rM2M_GetId`) → `0xfb0` |
| `0x00eb4…0x011d0` | calcul du masque de features `0xfb4` (bit `0x80` = NAV si CM19) |
| `0x16cfc` | init NAV : timer 250 ms, buffer de fichier, nom `nav.bin` |
| `0x16e20` / `0x16eb4` | `ComNav_Init` / `ComNav_Close` |
| `0x17034` | `NAV_Timer250ms` (envoi différé de `0x107`, diviseur /5) |
| `0x17110` | machine d'états (switch @0x17a70, cibles −4) |
| `0x17b70` | enveloppe de `ComNav_Write(cmd, data, len)` + statistiques d'erreur |
| `0x17c48…0x1857c` | serveur de fichiers distant (fopen, fclose, fread, fseek, flength, résultat) |
| `0x18740` | `NAV_ComRx` (switch @0x18dbc, cibles −4) |
| `0x18fe4` | `NAV_ComNavUpdate_FileCmd` (callback `FT_*`) |
| `0x19378` | StartUpdate (`NavUpdateTrigger`) |
| `0x194f0` / `0x1976c` | proxy COM : NAV → tondeuse / tondeuse → NAV |
| `0x198b0` / `0x197ac` | envoi de `0x0300` (session COM active) |
| `0x199fc` / `0x19b28` / `0x19b7c` | IMU : sérialisation 18 o / reset min-max / mise à jour d'un axe |
| `0x0e0c4` / `0x0e3e8` / `0x0e5cc` | équivalents MAG3110 (modules MI4C) |
| `0x167d0` / `0x16668` | capture des points de carte (`0x6709`) → config 7 |
| `0x09064` | mise à jour GPS → écriture des lignes `0xC1` (`0x01A8`) |

### 8.2 Lire une chaîne ou une table du segment DATA

Le segment DATA commence au fichier offset `0x1b8c4`. Les chaînes Pawn sont **packées** : 4 caractères par cellule, en **big-endian** dans une cellule little-endian.

```python
import struct, sys
d = open('re/imow.amx','rb').read()[0x1b8c4:]
def s(a):  # chaîne packée à l'adresse DATA a
    out = b''
    while True:
        c = struct.unpack_from('<I', d, a)[0].to_bytes(4, 'big'); a += 4
        if 0 in c: return (out + c[:c.index(0)]).decode('latin1')
        out += c
print(s(0xd844))   # '[NAV] IMU: %d, X=%d/%d/%d, Y=%d/%d/%d, Z=%d/%d/%d\r\n'
```

- Une recherche `grep` directe des chaînes Pawn dans le `.amx` ou dans le dump **échoue** à cause de cet ordre inversé. Exemple : `nav.bin` apparaît dans le fichier sous la forme `.van`.
- Les chaînes non commentées par `amxdis.py` (`0xd5a8`, `0xd5c8`, …) se lisent avec la fonction ci-dessus.
- Certains commentaires `; '…'` du listing sont des **faux positifs** : par exemple, `const.p.alt 0x80 ; '!recording in %ds'` est simplement la constante 0x80.
