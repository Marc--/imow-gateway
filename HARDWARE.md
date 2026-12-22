# Identification matérielle du C-Modul (photos 2026-12-15, dossier `photos/c-modul/`)

Carte : `UBF2642-A/02 LPI-IMOW C-MODUL M6` (base Microtronics rapidM2M M6).
Étiquette STIHL : `6309-430-5211-B`, PSN `2051xxxxx` (masqué), HW `02v000`, SW-RT `01v017`, SW-ST `3.2.020`.
(Le dump flash est en appli `3.2.047` — une MàJ OTA postérieure à l'étiquette d'usine.)

## Composants

| Composant | Référence | Rôle | Concordance dump |
|---|---|---|---|
| CPU principal | **EFM32 GG390F1024G** (Silabs Giant Gecko, Cortex-M3, 1 Mo flash interne) | exécute le firmware rapidM2M + VM Pawn/AMX | ✅ VM désassemblée |
| Flash externe | **Spansion/Cypress FL064LIF01** = S25FL064L, 64 Mbit = **8 Mo** | stockage appli AMX + config + logs | ✅ = dump 8 388 608 o |
| Modem | **SimCom SIM800C** (IMEI masqué) | **2G / GPRS** | ✅ obsolescence 2G |
| GPS | **u-blox NEO-7N** | position + AGPS | ✅ NMEA/mgaonline.ubx |
| (BLE) | **empreinte QFN non peuplée** près de `SWD BLE` (macro 2026-12-17) | Bluetooth prévu mais **absent** sur cet exemplaire | — |
| SIM | **puce SIM soudée** (format MFF2, 8 pastilles), à côté du SIM800C | carte SIM intégrée ; numéro commençant par `8943` = indicatif Autriche (Microtronics est autrichien) | — |

> ⚠️ Le CPU est en **3,3 V** et les lignes UART COM aussi (mesuré, voir plus bas) : un ESP32 s'y branche sans adaptateur de niveau. L'alimentation de la nappe est en **12 V** : ne jamais la relier directement à l'ESP32.

## En-têtes sérigraphiés = DEBUG/TEST d'usine (PAS le lien tondeuse)

| Marquage | Emplacement | Usage |
|---|---|---|
| `SWD µC` / `DBG µC` | près de l'EFM32 (haut droite) | programmation + debug CPU ; `DBG µC` crache probablement les logs texte `[COM]...` |
| `SWD BLE` | haut gauche | debug module BLE |
| `DBG Modem` | 8 trous sous le SIM800C | debug UART modem |
| `Status`, `Test` | centre / bas droite (pads dorés) | points de test |

> Les empreintes `SWD BLE`, `DBG Modem` (et `SWD µC` / `DBG µC`, même dessin) sont au format
> **Tag-Connect** : 6 pastilles en 2×3 + trous de guidage et de clips. Il n'y a pas de connecteur à
> souder : il faut un câble Tag-Connect (TC2030) ou des pointes à ressort, ou souder des fils sur les pastilles.

## Connecteur vers la tondeuse (NSR) = la nappe

- **Nappe ruban type IDC 20 contacts** ("20P F"), style connecteur de disque dur ancien, sous un clip ferrite ("20R").
- Porte : alimentation + masses + **UART COM** (le lien à 38400 8N1) + réserve. (L'hypothèse de lignes « BSL STM32 » est abandonnée : il n'y a pas de STM32 dans la tondeuse, voir plus bas.)
- **Pas (pitch) = 2,0 mm** (mesuré : 18,5 mm pour 10 broches d'une rangée → 18,5/9 ≈ 2,05 mm). 2×10 au pas 2,0 mm, PAS le 2,54 mm standard. → câbles Dupont 2,54 mm incompatibles.
- **Seules 4 broches utiles pour la passerelle** : VCC, GND, COM-TX, COM-RX.

### Brochage relevé hors tension (côté C-Modul, 2026-12-18)

Mesures au multimètre, carte hors tension. Mode diode : pointe rouge sur GND, noire sur la broche.
Relevé confirmé ensuite sous tension et au sniffer (tableau suivant).

| Broches | Ohms vers GND | Mode diode | Rôle probable |
|---|---|---|---|
| 9, 10, 15, 16 | continuité | — | **GND** |
| 19, 20 | monte jusqu'à « 1. » (charge de condensateurs) | 680 mV | **VCC** |
| 17, 18 | « 1. » (pas de charge) | 720 mV | **paire distincte de 19-20** (pas de continuité entre les deux paires ; 2000 en mode diode de 20 vers 18). 2ᵉ alimentation ou ligne de puissance ? **À mesurer sous tension, jamais vers l'ESP** |
| 3, 4 | « 1. » (pas de tirage) | 750 / 790 mV | **signaux sans tirage : les deux lignes de l'UART COM** |
| 5 | « 1. » | rien | **non connectée** probable |
| 6, 7, 8 | **100 kΩ** chacune (non reliées entre elles) | 790 / 810 / 810 mV | signaux avec tirage vers la masse (commande/détection ?) |
| 1, 2, 11, 12, 13, 14 | « 1. » | rien, dans les deux sens | **non connectées** |

**Sous tension (tondeuse allumée, module branché, voltmètre continu vers GND) :**

| Broches | Tension | Lecture |
|---|---|---|
| 19, 20 | **12 V** | alimentation principale du module (fournie par la tondeuse) |
| 17, 18 | **3,3 V** | 2ᵉ rail, capacité en courant inconnue : ne pas s'en servir pour alimenter |
| 3 | 2,3 à 2,8 V, fluctue | **UART en activité** (repos à 3,3 V, la moyenne baisse pendant les octets) |
| 4 | 2,6 à 3 V, fluctue | **UART en activité** |
| 6, 7, 8 | 0 V | au repos, tirées à la masse ; aucune activité visible |

→ **Logique 3,3 V : l'ESP32 se branche directement sur 3 et 4, sans adaptateur de niveau.**
→ **Sens (établi par la capture du 2026-12-18)** : broche **3 = TX de la tondeuse** (→ module),
broche **4 = TX du module** (→ tondeuse). COM à 38400 8N1 validé.
> Preuves, toutes issues d'essais réels :
> - **Câblage de la capture** (espion `sniffer/` sur D1 mini ESP32) : broche 3 → GPIO18 (ligne A),
>   broche 4 → GPIO16 (ligne B). La **seed `83 00`** et toutes les réponses `60 10 …` sortent sur la
>   ligne **A** : la broche 3 porte donc ce qu'émet la tondeuse. Le bloc identité (`0x6000="…SIM800C…"`,
>   IMEI) et la clé `03 01` sortent sur la ligne **B** : la broche 4 porte ce qu'émet le module.
> - **Multimètre** : la ligne de la tondeuse est la plus chargée (≈ 20 % du temps à l'état bas contre
>   ≈ 15 % pour le module, calculé sur la capture), soit ≈ 2,6 V moyens contre ≈ 2,8 V. C'est bien la
>   broche 3 qui a été mesurée la plus basse (2,3 à 2,8 V contre 2,6 à 3 V).
>
> ⚠️ Une version antérieure de ce document affirmait l'inverse (broche 3 = TX module) : c'était une
> erreur de report. Vérifiez sur votre exemplaire avant de câbler un émetteur : la broche qui fait
> passer `… 83 00 <seed>` au démarrage est le TX de la tondeuse.
>
> La **passerelle finale** (qui remplace le module) **écoute la broche 3** et **émet sur la broche 4**.
→ Alimentation d'une passerelle définitive : **12 V (19-20) via un abaisseur réglé sur 5 V**.

### Résumé du brochage utile (confirmé)

| Broche | Rôle |
|---|---|
| 3 | **TX tondeuse** → RX de la passerelle (3,3 V) |
| 4 | **TX module** → c'est la ligne sur laquelle la passerelle **émet** (3,3 V) |
| 9, 10, 15, 16 | GND |
| 19, 20 | +12 V (à abaisser à 5 V pour alimenter la passerelle) |
| 17, 18 | 3,3 V (ne pas utiliser comme alimentation) |

Restent inconnues : les broches 6, 7 et 8 (tirage 100 kΩ vers la masse, aucune activité observée).

### Repères issus des photos carte (2026-12-16)
- Connecteur **détrompé** (encoche plastique) → broche 1 repérable.
- **Lignes de signal = celles qui passent par les résistances série CMS** juste sous la rangée de broches. VCC/GND vont directement au cuivre plein → heuristique pour trier signal vs alim.
- **Dos de la carte : test points étiquetés TP1..~TP97** (pastilles étamées) → points de sondage/tap bien plus commodes que le connecteur 2,0 mm.
- Antenne GPS du robot = connecteur **SMB** (rond, snap, coudé). Pour réutilisation avec un module u-blox : pigtail **SMB → u.FL**.
- Méthode d'ID : GND au multimètre (continuité avec fixations/masse, carte nue) ; VCC + TX/RX tondeuse allumée (VCC = tension stable ; TX/RX = ~3,3 V au repos avec activité).

---

# Électronique de la tondeuse (photos 2026-12-17, démontage complet)

> Photos : `photos/tondeuse-en-place/` (carte en place) et `photos/tondeuse-cartes/` (démontée, macros).
> Les numéros de série et codes Datamatrix sont masqués sur les photos publiées.
> Seuls les éléments **lus avec certitude** sont notés ici. Les interprétations (qui est la NSR,
> où est le NAV) sont dans `re/ANALYSE-NAV-IMU.md` §1.2.

## Identification

| Champ | Valeur |
|---|---|
| Référence STIHL | `6309-430-5279-A` |
| SN | `2012xxxxx` (masqué) |
| HW | `V06.01.01` |
| SW-NSR | `V12.03.008` |
| SW-SR | `V12.00.002` |
| Étiquette PCB | `UBF3295-A03` / `MAIN 632 C` (lu « B32 » sur la 1ʳᵉ photo, la macro donne « 632 ») |

L'étiquette indique **deux firmwares distincts** (NSR et SR). « NSR » est aussi le nom que le
firmware du C-Modul donne à son interlocuteur sur le lien COM (`[COM] ReInit NSR-COM`).

## Deux cartes

| Carte | Sérigraphie | Remarque |
|---|---|---|
| **Carte principale** | `iMow-Main` / `P10-VIK0001-2` / `V6.xx.01`, logo **Wildmoser electronic**, PCB `UBL3293-A/00` | porte l'étiquette STIHL ; bord à contacts dorés (card-edge) ; en-tête **2×10 détrompé** = départ de la nappe 20 points |
| **Carte de puissance** | `iMow-Power` / `P10-VIK0001-6` / `V04.xx.01` | montée sur dissipateur alu |

Le marquage `STM-5 … E207844 94V-0` est celui du **fabricant du circuit imprimé** (homologation UL),
pas un microcontrôleur STM32.

## Carte principale : composants identifiés

| Composant | Référence | Rôle (d'après la fiche constructeur) |
|---|---|---|
| FPGA / CPLD | **Lattice MachXO2 `LCMXO2-1200HC-6TG100I`** (TQFP-100) | logique programmable. C'est le QFP qui était **sous l'étiquette** : ce n'est donc **pas** un microcontrôleur |
| DSP | **TI `TMS320C55…`**, lecture `C5505AZCH15` quasi complète (BGA) | DSP basse consommation, sans flash interne |
| Flash SPI | **Adesto `25SF041`** (AT25SF041, 4 Mbit = 512 Ko) | à côté du DSP ; le C5505 démarre habituellement depuis une flash SPI |
| Microcontrôleur | **Microchip `PIC24HJ256GP206A-I/PT`** (TQFP-64, 256 Ko flash) | MCU 16 bits |
| EEPROM | **Microchip `24LC08BE`** (8 Kbit, I²C) | stockage non volatil |
| EEPROM | **Microchip `24LC128E`** (probable lecture, 128 Kbit, I²C), au dos | stockage non volatil |
| Multiplexeurs analogiques | **TI `HC4851`** (74HC4851, 8 voies), au moins ×5 | aiguillage d'entrées analogiques |
| Inductances | **Würth `WE 470`** (47 µH), ×2 | alimentations à découpage |

## Carte de puissance : composants identifiés

| Composant | Référence | Rôle (d'après la fiche constructeur) |
|---|---|---|
| DSP de commande moteur | **TI TMS320F28027** (`S320 980 F28027PTT`, C2000 Piccolo) | commande moteur |
| Pilote de pont triphasé | **onsemi FAN7888** | étage de puissance d'un moteur triphasé |
| Contrôleur de charge | **TI BQ24747** | charge de la batterie |
| MOSFET canal P | **IRFR5305** (`FR5305 IOR`), ×2 | commutation de puissance |
| Ampli-op | **LM2904**, ×2 | conditionnement analogique |
| Relais | **TE Axicom IM06**, 12 V DC | commutation |

## Pas trouvé

- **Aucune IMU** (boîtier LGA/QFN ~3×3 mm d'accéléromètre/gyroscope) sur les deux cartes.
- **Une empreinte QFN 16 pastilles non peuplée** au dos de la carte principale, à côté de
  l'EEPROM 128 Kbit. Rôle inconnu.
- **Aucun STM32** dans la tondeuse.
