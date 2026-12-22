# Analyse statique du firmware iMOW CM19 (sans la tondeuse)

> Reverse du firmware applicatif `imow 3.2.047 (2022-12-16)`, VM Pawn/AMX hébergée
> par le module rapidM2M (EFM32). Objectif : reconstituer le protocole COM pour la
> passerelle ESP32, **sans sniffer** autant que possible.
> Fichiers liés : [`PARAM-TABLE.md`](PARAM-TABLE.md), [`COMMAND-MAP.md`](COMMAND-MAP.md),
> [`../PROTOCOLE-UART-IMOW.md`](../PROTOCOLE-UART-IMOW.md).

## 1. Les trois liens UART (confirmés dans le code)

| Lien | Fonction init | Débit | Mode | Callback RX | Remarque |
|---|---|---|---|---|---|
| **COM** (tondeuse NSR) | `rM2M_UartInit` @0x10e74 | `0x9600` = **38400** | `0x11` = 8N1 | `iMow_UartRx` | interface rapidM2M **#4** (`[COM] ReInit NSR-COM`) |
| **NAV** (navigation/IMU) | `ComNav_Init` @0x16e78 | `0x38400` = **230400** | `0x11` = 8N1 | `NAV_ComRx` | port dédié (natif `ComNav_*`) |
| **GPS** | `rM2M_UartInit` @0x01970 | `0x2580` = **9600** | `0x11` = 8N1 | `GPS_UartRx` | u-blox NEO-7N |

→ Ça valide les débits de `PROTOCOLE-UART-IMOW.md` par le code lui-même.

## 2. Le modèle de données : registres app → table → index COM

Chaîne complète reconstituée :

```
App/cloud  ──>  registres CFG6 (iCmd*, Trigger*)  ──>  handlers Evt_*  ──>
     ──>  ligne de table (0..0xD2)  ──>  index 16 bits + région  ──>  trame COM vers la NSR
```

- Les **commandes de l'app** sont des registres **CFG6** : `iCmdStartMow`, `iCmdGoHome`,
  `iCmdLiveNow`, `iCmdSetRtc`, `iCmdUpdateGPS`, `iCmdMowWishzone`, `iCmdStartHibernation`,
  `iCmdDeviceDisabledTrigger`, `iEntryPointsTrigger1..4`, `iReadMapPointsTrigger`,
  `iWeatherUpdateTrigger`, `iWeekPlanModeTrigger`, `iChildProtectionActiveTrigger`,
  `iBorderMow`, `iAreaSize`, `FactoryDefaultsTrigger`… (liste complète dans les chaînes `[CFG 6]`).
- Un **validateur** `Validate_iMowParameter` (`sub_03550`) borne l'index à **[0, 0xD3[ = 211**
  et vérifie `offset+taille ≤ 0x400`.
- La **table de définition** est en DATA `0x1634` (lue par `sub_00554`) : 211 entrées de
  3 cellules 32 bits. Décodage par entrée :
  - `cell0` = étiquette de type, le plus souvent `0x0201` (une douzaine d'autres valeurs existent : `0x0202`, `0x0203`, `0x020A`, `0x0701`…), non décodée
  - `cell1` : **idx16 = `cell1 & 0xFFFF`** (index sur le fil, cf. NACK `0x%04X`) ;
    **région = `(cell1>>16)&0xFF`**
  - `cell2` : **taille = `cell2 & 0xFFF`** octets ; bits hauts = flags (0x8=signé probable, 0x4=chaîne/tableau)
- Accès (helpers) : `sub_02fa0`=**READ**, `sub_030a4`=**WRITE**, `sub_0329c`=**TRIG** (déclenche l'envoi).
  Le buffer de valeurs est en DATA `0x1128`.

### Interprétation de la « région » (octet de poids fort)

C'est l'**octet de service** à employer pour lire l'index. **Confirmé par la capture** pour `0x20`,
`0x28`, `0x30` et `0x58` ; les autres régions n'ont pas été vues sur le bus.

| Région | Rôle | Exemples |
|---|---|---|
| `0x20` | ReadParam/WriteParam (service 0x20/0x21 de notre doc) | télémétrie, config |
| `0x28` | 2e bloc de données (groupes statistiques) | 0x30xx, 0x40xx, 0x62xx, 0x82xx |
| `0x51` | **action/commande** (index sur 1 octet) | StartMow, GoHome |
| `0x22/0x30/0x38/0x40/0x41/0x42` | services spéciaux | lecture carte, fault memory… |
| `0xFE/0xFF` | lignes spéciales/terminateur | idx16=0x0000 |

## 3. Commandes décodées (les plus utiles pour la passerelle)

| Commande | Ligne | idx16 | région | Charge utile |
|---|---|---|---|---|
| **StartMow** (`Evt_StartMow`, `sub_09d64`) | 0xC4 | 0x0001 | 0x51 | 4 octets = `StartingPoint<<16 \| minutes` (point 0 à 8) ; puis TRIG |
| **GoHome** (`Evt_GoHome`, `sub_09d28`) | 0xC5, 0xC6 | 0x0002, 0x0003 | 0x51 | TRIG (sans charge) |

Sur le fil, `sub_0fb40` émet le service `0x51` suivi de l'index sur **un** octet (`01`, `02`, `03`),
puis des données. Aucune de ces trames n'apparaît dans la capture : à valider sur la tondeuse.

Les autres handlers (`Evt_SetRtc`, `Evt_DelayMow`, `Evt_ReadMapPoints`, `Evt_ReadFaultLogMemory`,
groupes 0x7E–0x92, 0xA2–0xA7…) sont listés dans [`COMMAND-MAP.md`](COMMAND-MAP.md) avec leurs index.
Les lignes 0xB8–0xBE (`0x6100–0x6106`) ne sont **pas** de la télémétrie : c'est le **bloc GPS
écrit vers la tondeuse** (§6).

## 4. Sécurité (seed-key)

> **Corrigé par la capture du 2026-12-18.** La première lecture du code concluait que le seed-key
> ne concernait que le bootloader. C'est faux : il en existe **deux**.

- Un seed-key **de session standard**, exigé par la tondeuse à chaque ouverture de session, avant
  toute lecture ou écriture de paramètre. **La passerelle doit le satisfaire.**
  Voir [`ANALYSE-SEEDKEY.md`](ANALYSE-SEEDKEY.md) (algorithme vérifié sur 6 couples capturés).
- Un seed-key **`[COM_BOOT]`** (`SUBCMD_REQUESTSEED` / `SUBCMD_SENDKEY`), qui protège le
  **flashage de la NSR**. La passerelle n'en a pas besoin et n'y touche pas.

## 5. Conséquence sur le plan

- La **table index↔paramètre n'a plus besoin d'être sniffée** : elle est extraite ici (211 entrées).
- Le sniff devient une **étape de validation**, pas de découverte. Elle est faite pour 129 index
  (tailles concordantes sur la capture du 2026-12-18) ; restent les commandes d'action.
- Les index utiles à la passerelle sont dans `firmware/include/imow_params.h` ; ceux encore à
  `0xFFFF` (arrêt, état, batterie) ne sont pas identifiés.

## 6. Le bloc GPS écrit vers la tondeuse (lignes 0xB8–0xBE)

> **Confirmé par la capture du 2026-12-18** : le module émet bien des `WriteParam` (service `0x21`)
> sur `0x6100` à `0x6106`, acquittés par la tondeuse, avec les tailles 1/4/4/2/2/1/2. Le module
> n'avait pas de fix pendant la capture : les valeurs écrites sont `0` (et `0x6105` = 1), y compris
> pour la latitude et la longitude, là où le code laissait attendre `0x7FFFFFFF`.
>
> **Codage d'une position réelle validé le 2026-12-19** (module avec fix, 4 à 6 satellites) :
> - latitude et longitude en **1e-7 °**, longitude **négative à l'ouest**. Les valeurs successives
>   diffèrent par multiples de 16,67 unités, soit 0,0001 minute d'arc : c'est la résolution d'une
>   trame NMEA GGA convertie. La position recoupe à quelques mètres près celle affichée par la
>   tondeuse dans Informations › État module radio, qui montre aussi le même nombre de satellites ;
> - `0x6100` = nombre de satellites (4 à 6 observés, 0 à la perte du fix) ;
> - `0x6103` = cap × 10 : 0 à l'arrêt, 2612 à 3293 pendant un déplacement ;
> - `0x6104` = vitesse Q12 : moins de 0,5 m/s à l'arrêt (bruit), 1,7 à 2,1 m/s tondeuse portée
>   au pas (valeurs 6782 à 8761) ;
> - `0x6105` = 1 en permanence ; `0x6106` = altitude en mètres (15 à 47 observés).

### Ce que fait le module

`sub_09064` est appelé quand l'app change `iCmdUpdateGPS` (CFG6), ou à l'échéance d'un décompteur
(`0xdd78`). Il recopie le dernier fix GPS (bloc DATA `0x2cc4`, 40 octets, rempli par le parseur
NMEA `sub_02828` à partir des trames **GGA** et **VTG** du NEO-7N) vers la table des paramètres.
Pour chaque ligne, il appelle :

- `sub_031d0(ligne, valeur)` : lit la valeur en cache (`sub_02fa0`) et, **si elle a changé**,
  l'écrit (`sub_030a4`) et la marque « à envoyer » ;
- puis `sub_0329c(ligne)` = **TRIG**, qui déclenche l'envoi vers la NSR.

| Ligne | idx16 | Taille | Contenu | Source NMEA / calcul |
|---|---|---|---|---|
| 0xB8 | `0x6100` | u8 | **nombre de satellites** si fix, sinon 0 | GGA champ 7 (si qualité de fix ≠ 0) |
| 0xB9 | `0x6101` | s32 | **latitude** (~1e-7 °, négative au sud) | GGA ; `0x7FFFFFFF` si pas de fix |
| 0xBA | `0x6102` | s32 | **longitude** (~1e-7 °, négative à l'ouest) | GGA ; idem |
| 0xBB | `0x6103` | s16 | **cap vrai × 10** (0…3599) | VTG champ 1 × 10 |
| 0xBC | `0x6104` | s16 | **vitesse en m/s, virgule fixe ×4096** (Q12) | VTG km/h → mm/s (×1000/3,6), puis ×4096/1000 |
| 0xBD | `0x6105` | u8 | **GPS sain** : 1 si seul le bit « GGA reçu » est levé, sinon 0 | drapeaux `0x2cc4+0x10` (bit0 GGA reçu ; bits 1-2 = alarmes GPIO, probablement antenne) |
| 0xBE | `0x6106` | s16 | **altitude en mètres** | GGA champ 9 (×10 puis /10) |

Dans la même séquence, sur CM19/MI4C, la ligne **0xC1** (`0x01A8`, 18 octets) reçoit les données
X/Y/Z courant/min/max du magnétomètre ou de l'IMU NAV
(voir [`ANALYSE-NAV-IMU.md`](ANALYSE-NAV-IMU.md) §4.3). Le HDOP est décodé mais **pas** transmis.

> Les tailles « 4 » affichées pour ces lignes dans `COMMAND-MAP.md` sont celles du générateur, pas
> les tailles réelles : se fier à [`PARAM-TABLE.md`](PARAM-TABLE.md) (1/4/4/2/2/1/2).
> L'échelle de la latitude et de la longitude (1e-7 °) est **validée sur le bus** (voir l'encadré
> en tête de section).

### Pourquoi c'est important : observation terrain

Avec la nappe 20 points mal enfichée (donc ni GPS ni réseau), la tondeuse **tondait toujours**, mais :

- elle ne pouvait plus partir **des points de départ définis** (seulement depuis la base) ;
- le **rayon d'action** n'était plus respecté.

C'est exactement ce qu'on attend si la tondeuse ne reçoit plus ce bloc de position.

**Conséquence pour la passerelle :** un ESP32 équipé d'un module GPS (banc `gps-test/`) qui écrit ce
bloc après chaque fix devrait **rendre ces deux fonctions**. Une réserve : la nappe débranchée
coupait aussi le **lien** entre le module et le NAV. Même si le NAV est ailleurs dans la tondeuse (hypothèse B de `ANALYSE-NAV-IMU.md`), et
donc toujours présent, il n'avait plus de proxy pour écrire ses points de carte (`0x6709`) dans la
tondeuse (voir [`ANALYSE-NAV-IMU.md`](ANALYSE-NAV-IMU.md) §7). Il faudra donc vérifier au premier
essai si le GPS seul suffit.

## Méthode (reproductible)

```
# table : offset fichier = DAT(0x1b8c4) + 0x1634, 211 × 3 cellules LE 32 bits
# (les scripts jetables d'extraction n'ont pas été conservés ; la méthode ci-dessus suffit à les réécrire)
```
