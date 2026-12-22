# Sniffer COM iMOW — ESP32-C3-Zero (dédié)

Sniffer **passif** des deux sens du bus COM (38400 8N1), pour libérer le D1 mini ESP32
(réservé à la passerelle finale COM+NAV+GPS). Log au format exact des captures existantes,
sorti par l'**USB natif** du C3 — ce qui libère ses 2 UART pour les 2 sens du bus.

## Pourquoi le C3-Zero convient (et ses limites)

| | UART matériels | Rôle |
|---|---|---|
| **C3-Zero** | 2 (UART0+UART1) + USB natif | **sniffer COM** (2 sens) ✅ |
| **D1 mini ESP32** | 3 (UART0/1/2) | **passerelle finale** (COM+NAV+GPS) |

Le C3 ne peut **pas** être la passerelle finale (3 UART requis). Pour sniffer COM, ses 2 UART
suffisent pile, car le journal part sur l'USB-CDC (pas sur un UART).
⚠️ Si un jour tu veux sniffer COM **+** NAV **+** GPS simultanément, repasse au D1 mini (3 UART) :
le C3 ne tiendra pas 3 liens, et le NAV à 230400 exclut tout software-serial.

## Brochage

Niveaux logiques du bus COM : **3,3 V CONFIRMÉ au multimètre (2026-12-18)** → les deux RX du
C3 (3,3 V) se câblent **en direct**, aucun diviseur. Masse commune obligatoire.

Le bus COM = lien UART entre DEUX cartes : la **tondeuse (NSR)** et le **module (C-Modul)**.
Un UART = 2 fils, un par sens. Le C3 tape les deux (broches 3 et 4 de la nappe) :

```
                 Nappe NSR (IDC 20 pts, pas 2,0 mm)         ESP32-C3-Zero
                 ───────────────────────────────           ─────────────
  broche 3 ── TX tondeuse (NSR)  ────────────────────────► GPIO3  (UART1 RX) = "A"  (SEED 83 00)
  broche 4 ── TX module (C-Modul)────────────────────────► GPIO4  (UART0 RX) = "B"  (KEY 03 01)
  broche 9/10/15/16 ── GND ──────────────────────────────► GND
  broche 19/20 ── +12 V ───────────────────────────  ✗ NE PAS CONNECTER à l'ESP (sauf via buck)

  (alim du C3 : USB du PC au banc ; buck 12V→5V en mode field, cf. plus bas)
```

> ⚠️ **Captures du 2026-12-19 : labels inversés.** Le `config.h` utilisé avait `LINE_A_RX_PIN 4` et
> `LINE_B_RX_PIN 3`, l'inverse du schéma ci-dessus : dans ces fichiers, « A » est le module et « B »
> la tondeuse. Le sens réel se lit toujours sur les octets d'adresse (`10 60` = module → tondeuse,
> `60 10` = tondeuse → module), jamais sur le label.

> Contrôle au banc : la ligne qui fait passer `… 83 00 <seed>` est la tondeuse et doit sortir en « A ».
> Si elle sort en « B », permuter `LINE_A_RX_PIN` / `LINE_B_RX_PIN` dans `config.h`.

- **RX seulement** : aucun fil TX de l'ESP vers le bus (écoute strictement passive).
- **GND commun obligatoire** entre la nappe et le C3.
- Sens **établi par la capture réelle** (cf. `../HARDWARE.md`) : broche 3 = TX tondeuse (c'est elle
  qui envoie `… 83 00 <seed>`), broche 4 = TX module.
- Si tu ne peux tapoter qu'un seul fil : mets `LINE_B_RX_PIN -1` dans `config.h`.

> Les broches 2, 8, 9, 18, 19 du C3 sont réservées (straps de boot / USB) : ne pas les
> utiliser comme RX. GPIO3 et GPIO4 sont sûrs. GPIO9 sert ici de **bouton marqueur** (BOOT).

## Capture

```bash
cd sniffer-c3
cp include/config.example.h include/config.h   # puis éditer (Wi-Fi, broches)
pio run -t upload                 # flash via l'USB natif du C3
pio device monitor -b 115200 \
    > ../captures/capture-c3-$(date +%F-%H%M).txt
```

- Appuie sur le **bouton BOOT** du C3 à chaque power-cycle de la tondeuse : ça insère
  une ligne `<ms> M marqueur-bouton` dans le log (repérage des reboots).
- Format de sortie identique aux captures existantes → le parseur et
  `re/ANALYSE-SEEDKEY.md` fonctionnent tels quels.

## Mode "field logger" : sniffer une tonte réelle

Le C3 soudé **à demeure** sur la carte d'origine, tondeuse remontée et en tonte. Le module
d'origine reste en place et **pilote** ; le C3 écoute passivement et pousse le flux en WiFi.
Activé par `STREAM_WIFI 1` dans `config.h` (mettre `0` pour revenir au log USB au banc).

### Câblage additionnel (alimentation)

```
  nappe 12 V (broches 19/20) ──► [buck 12V→5V] ──► 5V du C3
  GND (9/10/15/16) ───────────────────────────────► GND du C3  (commun avec les RX)
  TX tondeuse (br. 3) ► GPIO3   |   TX module (br. 4) ► GPIO4   (3,3 V, direct)
```

- Brancher le buck sur du **12 V commuté** (présent seulement tondeuse allumée), sinon le C3
  tire sur la batterie au repos.
- **RX uniquement**, aucune soudure TX de l'ESP vers le bus : le module d'origine doit piloter
  sans être perturbé.
- Reste RX haute impédance → ne charge pas le bus.

### Récepteur (PC/NAS allumé)

Régler `LOG_HOST` / `LOG_PORT` dans `config.h` sur ton écouteur, puis :

```bash
# sur le PC/NAS (reste allumé pendant la tonte) — écouteur PERSISTANT :
#   un simple `nc -l` se ferme à la 1re déconnexion ; on boucle pour réaccepter.
f=captures/capture-tonte-$(date +%F-%H%M).txt
while true; do nc -l 9000 >> "$f"; echo ">>> reconnexion $(date)" >> "$f"; done
#   (variante ncat/nmap : ncat -lk 9000 >> "$f")
```

> ⚠️ **Le bouton BOOT est inaccessible robot refermé.** On ne compte donc PAS sur le
> marqueur manuel. Deux repères suffisent, sans rien toucher :
> - les **handshakes seed-key** (un par mise sous tension) = frontières de session,
>   découpées par `extract_capture.py --split-on-session` ;
> - l'**heure murale** côté PC, pour recaler avec tes notes papier ("14h32 lancé la tonte").
>
> Pour l'heure murale, estampille chaque ligne à la réception (`ts` de moreutils, sinon awk) :
> ```bash
> f=captures/capture-tonte-$(date +%F-%H%M).txt
> # avec moreutils :
> while true; do nc -l 9000 | ts '[%Y-%m-%d %H:%M:%S]' >> "$f"; done
> # sans moreutils (fallback awk, même rendu) :
> while true; do nc -l 9000 | awk '{ "date +\"%Y-%m-%d %H:%M:%S\"" | getline t; close("date +\"%Y-%m-%d %H:%M:%S\""); print "["t"] "$0; fflush() }' >> "$f"; done
> ```
> Le préfixe `[date heure]` est ignoré par `extract_capture.py` (il lit le `<ms> A|B …`
> qui suit), mais te permet de localiser un évènement à l'œil dans le fichier.

Le C3 se connecte en TCP et déverse le flux. À chaque reconnexion WiFi il rouvre la socket ;
la boucle `nc` ci-dessus la réaccepte et poursuit le même fichier. À la (re)connexion il insère `M tcp-up` ; si le
WiFi décroche assez longtemps pour saturer le tampon RAM (`RING_SIZE`), il insère
`M GAP <n> octets perdus` à la reprise — tu sais exactement où il manque des trames.

### Limites à accepter

- **Lancer l'écouteur AVANT de mettre la tondeuse sous tension**, et rester près de la borne WiFi.
  Le `connect()` TCP de `pumpNet()` est bloquant : tant que l'écouteur ne répond pas, les UART ne
  sont pas vidés et des trames se perdent **sans marqueur `GAP`** (silences de 3 s ou 10 s pile,
  vus le 2026-12-19 à 17h58 : 380 s perdues sur 563). Écouteur prêt d'avance : zéro perte sur
  25 minutes le même soir.
- Contrôle en direct : le module émet en continu, donc **tout silence de plus de 1,5 s est une
  perte**. `tail -f fichier | awk '{ if (p && $1-p>1500) print "SILENCE"; p=$1 }'`.

- **Portée WiFi** : au fond du jardin le flux peut décrocher → trous (signalés). Les événements
  clés (session, seed-key, commande "démarrer") se font **près de la base** = bon WiFi.
- **Pas de stockage local long** : la flash du C3 (4 Mo) ne tiendrait ~10 min ; d'où le streaming.
  Le tampon RAM (`RING_SIZE`, 64 Ko par défaut ≈ 9 s) n'encaisse que les décrochages courts.
- `WiFi.setSleep(false)` est activé pour une latence/portée plus stables en roulant.

## Vérifier le seed-key sur la nouvelle capture

Le handshake attendu (cf. `re/ANALYSE-SEEDKEY.md`) :

```
B … 03 00            RequestSeed
A … 83 00 <seed4>    Seed
B … 03 01 <key4>     SendKey   avec  key = ROR(ROL(seed^0xDEADBEAF,11) - 0x13483, 7)
A … 83 01 03 00      Accès accordé
```
