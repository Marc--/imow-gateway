# Carte passerelle iMOW v0.1 — remplacement du C-Modul

Carte 2 couches, 109,2 × 72 mm, même contour que le C-Modul `UBF2642` (décroché 37,2 × 18 mm).
Tous les composants sont côté dessus. Elle porte un D1 mini ESP32 (passerelle), un ESP32-C3 Zero
(analyseur de trames), un module GPS NEO-M9N et l'embase SMB de l'antenne GPS d'origine.

> **État : première version, non fabriquée, non testée.** Le contrôle KiCad (DRC) passe sans
> erreur, mais plusieurs cotes et brochages reposent sur des estimations : voir
> « À vérifier avant de commander ».

## Fichiers

| Fichier | Rôle |
|---|---|
| `gen_board.py` | **Source de la carte** : placement, nets et pistes décrits en Python. |
| `imow-passerelle.kicad_pcb` / `.kicad_pro` / `.kicad_dru` | Projet KiCad 10 généré (ouvrable et modifiable dans KiCad). |
| `fab/imow-passerelle-gerber.zip` | Gerber + perçage, à déposer chez PCBWay. |
| `fab/implantation.pdf` | Plan d'implantation (repères des composants). |
| `fab/positions.csv`, `nomenclature.csv` | Positions et nomenclature. |
| `rendu-dessus.png`, `rendu-dessous.png` | Rendus de contrôle. |

Il n'y a **pas de schéma KiCad** (`.kicad_sch`) : la carte est générée directement par le script.
Le « schéma » est la section Connexions ci-dessous. Une modification faite à la main dans KiCad
sera écrasée si on relance le script.

### Régénérer

Le script doit tourner avec le Python livré dans KiCad (module `pcbnew`), pas avec le Python du
système. Avec l'AppImage :

```bash
KICAD=~/Applications/kicad-10.0.9-x86_64.AppImage
$KICAD python3.11 gen_board.py                                # réécrit imow-passerelle.kicad_pcb
$KICAD kicad-cli pcb drc --severity-all imow-passerelle.kicad_pcb   # contrôle des règles
```

Sans argument, le script trouve seul les empreintes de KiCad et écrit le `.kicad_pcb` à côté de lui.
Si l'AppImage ne peut pas se monter (pas de FUSE), l'extraire avec `--appimage-extract` et lancer
`./sharun python3.11 …` / `./sharun kicad-cli …` depuis `squashfs-root/`.

Les cotes mécaniques sont regroupées en tête de `gen_board.py`.

## Connexions

### Nappe 20 points (J1)

Vue de dessus, décroché en haut : broche 1 en bas à gauche (côté détrompeur), broches paires sur
la rangée côté bord, broches 19-20 à droite.

| Broche | Net | Destination |
|---|---|---|
| 19, 20 | `+12V_IN` | fusible F1 → TVS D4 → ferrite FB1 → abaisseur |
| 9, 10, 15, 16 | `GND` | plan de masse |
| 3 | `COM_RX_M` (TX tondeuse) | R7 100 Ω → D1 mini GPIO16 (RX) ; R9 1 kΩ → C3 GP0 |
| 4 | `COM_TX_M` (vers tondeuse) | R8 470 Ω ← D1 mini GPIO17 (TX) ; R10 1 kΩ → C3 GP1 |
| 6, 7, 8 | `NAPPE_6/7/8` | 100 kΩ à la masse (R12-R14) ; R15/R16/R17 **non montées** → C3 GP3/GP4/GP5 |
| 17, 18 | `NAPPE_3V3` | point de test TP5 ; cavalier JP4 (ouvert) vers le 3V3 |
| 1, 2, 5, 11-14 | — | reportées sur J2 uniquement |

J2 reporte les 20 broches au pas 2,54 mm (pastilles de sondage, embase CMS optionnelle).

Le sens des broches 3 et 4 est celui établi par la capture réelle (`../HARDWARE.md`). Réglages
logiciels correspondants :

- passerelle (`../firmware`, `pio run -e d1_mini32`) : `IMOW_UART_RX_PIN 16`, `IMOW_UART_TX_PIN 17` ;
- analyseur C3 (`../sniffer-c3`) : `LINE_A_RX_PIN 0` (tondeuse), `LINE_B_RX_PIN 1` (module) ;
- GPS : RX de l'ESP sur GPIO19, TX sur GPIO18 (le banc `../gps-test` utilise 16/17 par défaut).

La numérotation des broches de J1 doit être la même que celle du relevé de `../HARDWARE.md`
(point 1 de la liste ci-dessous).

### Alimentation

- 12 V → F1 (PTC 0,75 A) → D4 (TVS 15 V) → FB1 → C1/C2 → U1 TPS54302 → L1 10 µH → **5 V**.
  Pont de contre-réaction R1 100 kΩ / R2 13,3 kΩ (5,08 V).
- 5 V → D2 → D1 mini ; 5 V → D3 → C3 Zero ; 5 V direct → module GPS.
  Les diodes empêchent un câble USB de réalimenter l'abaisseur ou l'autre module.
- 3V3 : fourni par le régulateur du D1 mini (I²C, polarisation d'antenne, JP4).
- Mesure du 12 V : R5 100 kΩ / R6 10 kΩ / C7 → D1 mini GPIO36 (rapport 1/11, 12 V → 1,09 V).

### Modules

| Module | Montage | Broches câblées |
|---|---|---|
| D1 mini ESP32 | 2 barrettes mâles CMS 1×8 (rangées intérieures, entraxe 22,86 mm), antenne vers le bord haut | GPIO16/17 = lien COM, GPIO19 ← TX GPS, GPIO18 → RX GPS, GPIO36 = mesure 12 V, GPIO21/22 = SDA/SCL, 5V, 3V3, GND |
| ESP32-C3 Zero | 2 barrettes mâles CMS 1×9 (entraxe 15,24 mm), USB vers le bord haut | rangée gauche : 5V, GND, GP0 = nappe 3, GP1 = nappe 4, GP2 = TP6, GP3/4/5 = nappe 6/7/8 |
| GPS (36 × 25 mm) | barrette mâle CMS 1×4 (J7) centrée sur le petit côté droit + 4 entretoises CMS M3 de 2,5 mm (entraxe 30,8 × 21 mm) | de haut en bas : GND, TX, RX, VCC (5 V) |

Les barrettes CMS à une rangée ont des pattes alternées gauche/droite : c'est normal, les broches
elles-mêmes sont bien alignées au pas de 2,54 mm.

J3 : I²C pour un magnétomètre, embase **JST XH 4 points CMS coudée** (S4B-XH-SM4-TB), câble vers le
bas. Ordre 3V3, GND, SCL, SDA (celui des modules GY-271). Pas de résistances de tirage sur la carte
(les modules QMC5883L en ont).

### Antenne GPS

SMB (J4) → piste coplanaire 1,2 mm → C8 → U.FL (J5) → cordon U.FL-U.FL vers le module GPS.

| Mesure sur l'U.FL du module GPS (alimenté) | À monter |
|---|---|
| ≈ 3,3 V : le module alimente l'antenne | C8 = 0 Ω. Ne pas monter L2, C9, C10, R20. JP5 ouvert. |
| 0 V : il faut alimenter l'antenne depuis la carte | C8 = 100 pF, L2 = 27 nH, C9 = 100 nF, C10 = 100 pF, R20 = 10 Ω, JP5 fermé. |

J6 est une embase SMB non reliée, pour clipser le câble GSM de l'antenne double.

## À vérifier avant de commander

1. **Embase J1** : l'empreinte est générique (pastilles 1,0 × 3,6 mm, rangées à ±2,9 mm de l'axe).
   La comparer à la fiche technique de l'embase CMS achetée. Sa position (centre à 21,7 / 24,3 mm)
   est estimée sur photo à ±1,5 mm.
   **Numérotation** : la carte place la broche 1 en bas à gauche, côté détrompeur, impaires côté
   détrompeur. Avant de commander, poser le C-Modul d'origine à côté du rendu et vérifier au
   multimètre que les masses (9, 10, 15, 16) et le 12 V (19, 20) tombent aux mêmes endroits : une
   numérotation en miroir enverrait le 12 V sur d'autres broches.
2. **Embases SMB J4/J6** : l'empreinte KiCad est **traversante** (5 broches qui dépassent au dos).
   Si le dos de la carte doit rester plat, couper les broches à ras ou choisir une référence CMS et
   adapter l'empreinte. J4 est 2 mm plus bas que l'original pour dégager J2.
3. **C3 Zero** : vérifier l'entraxe des rangées (15,24 mm) et l'ordre de la rangée gauche
   (5V, GND, 3V3, GP0…GP5 en partant de l'USB).
4. **D1 mini ESP32** : vérifier sur la sérigraphie que les rangées intérieures sont bien
   RST/SVP/26/18/19/23/5/3V3 et TXD/RXD/22/21/17/16/GND/5V en partant de l'antenne.
5. **Module GPS** : l'axe des 4 broches est placé à 1,5 mm du petit côté du module (bord des trous mesuré à 1 mm, trous supposés de 1 mm)
   (`GPS_HDR_EDGE` dans le script). Les pastilles de J7 sont allongées dans ce sens et acceptent
   ±0,5 mm : enficher la barrette dans le module, visser le module sur ses entretoises, **puis**
   souder la barrette sur la carte. Vérifier l'ordre GND/TX/RX/VCC sur la sérigraphie avant de souder.
6. **Trous** : seuls les 2 trous mesurés (3,4 mm, bord bas) sont percés. Les 2 autres trous de la
   carte d'origine (près de J1 et au milieu du bord droit) ne le sont pas ; si le support porte un
   pion à ces endroits, il faut les mesurer et les ajouter.
7. **Broches 17-18** : mesurer nappe débranchée du module. Si la tondeuse attend ce 3,3 V, fermer JP4.
8. **Hauteur** : C1 fait 7,7 mm, L1 4,5 mm ; modules soudés sur barrettes ≈ 8 mm. Limite : 13 mm côté nappe.

## Mise en service

1. Souder l'alimentation seule (F1, D4, FB1, C1, C2, U1, C4, L1, C5, C6, R1, R2), injecter 12 V
   sur TP1 et contrôler **5 V sur TP2** avant de souder un module.
2. Souder le reste, puis les modules. Flasher par USB carte hors tondeuse.
3. Vernis de tropicalisation après essais (masquer les connecteurs et les cavaliers).

## Commande PCBWay

2 couches, FR-4 1,6 mm, cuivre 35 µm (1 oz), finition ENIG conseillée, piste/isolement mini
0,2 mm, perçage mini 0,3 mm.
