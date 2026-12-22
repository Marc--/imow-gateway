# Passerelle iMOW — remplacer le C-Modul 2G par un ESP32

🇬🇧 [English summary](README.md)

Le C-Modul (module de communication « CM19 » des tondeuses robots STIHL iMOW, carte
`UBF2642 LPI-IMOW C-MODUL M6`) repose sur un modem **2G**. Avec l'arrêt des réseaux 2G, la tondeuse
perd l'application, et affiche une erreur de module radio. Ce projet documente le protocole série
entre la tondeuse et ce module, et le remplace par une **passerelle ESP32** qui expose la tondeuse
en local (**Home Assistant via MQTT**, interface web), sans aucun cloud.

> ⚠️ **À vos risques.** Une tondeuse robot est une machine à lames. Ce projet est expérimental,
> incomplet, et n'a aucun lien avec STIHL ni Microtronics. Ouvrir la tondeuse annule la garantie.
> Rien ici ne contourne les sécurités de la tondeuse (capot, levage, arrêt) : elles restent gérées
> par la tondeuse elle-même. Testez lames démontées.

## Où en est le projet

| Élément | État |
|---|---|
| Protocole du bus COM (trame, checksum, adresses, services) | ✅ décodé et **validé sur le bus réel** |
| Contrôle d'accès de session (seed/key) | ✅ algorithme reversé, vérifié sur 6 couples capturés |
| Brochage de la nappe 20 points, niveaux, débit (38400 8N1, 3,3 V) | ✅ mesuré |
| Table des 211 paramètres | ✅ extraite du firmware ; tailles validées sur le bus pour 129 index |
| Espion de bus (ESP32 / ESP32-C3) | ✅ celui sur ESP32 a produit la capture de référence |
| Firmware passerelle (session, seed/key, MQTT, HA Discovery) | 🚧 écrit, **pas encore validé sur la tondeuse** |
| Commandes StartMow / GoHome | 🚧 décodées statiquement, jamais vues sur le bus, désactivées par défaut |
| GPS (points de départ, rayon d'action) | 🚧 écriture du bloc GPS par le module vue sur le bus ; effet à démontrer, banc GPS fonctionnel |
| Carte électronique de remplacement (`pcb/`) | 🚧 v0.1, **non fabriquée, non testée** |

## Contenu du dépôt

| Chemin | Description |
|---|---|
| [`PROTOCOLE-UART-IMOW.md`](PROTOCOLE-UART-IMOW.md) | **Le protocole** : format de trame, checksum, sessions, services |
| [`HARDWARE.md`](HARDWARE.md) | Composants du C-Modul et de la tondeuse, **brochage de la nappe** |
| [`re/`](re/) | Analyses du firmware, table des paramètres, désassembleur Pawn/AMX |
| [`captures/`](captures/) | Format des captures et précautions ; les captures elles-mêmes ne sont pas publiées |
| [`sniffer/`](sniffer/), [`sniffer-c3/`](sniffer-c3/) | Espions UART passifs (ESP32 avec page web, ESP32-C3 par USB ou Wi-Fi) |
| [`firmware/`](firmware/) | Firmware de la passerelle (PlatformIO) et interface web |
| [`gps-test/`](gps-test/) | Banc de test GPS + carte OpenStreetMap, indépendant de la tondeuse |
| [`pcb/`](pcb/) | Carte de remplacement au format du C-Modul (KiCad, Gerber) |
| [`photos/`](photos/) | Photos des cartes (numéros de série masqués) |
| [`SNIFFING-INDEX.md`](SNIFFING-INDEX.md) | Méthodes pour valider un index sur son propre exemplaire |

Le firmware d'origine (dump de la flash, blob AMX, désassemblé) n'est **pas** publié : c'est du code
propriétaire. [`re/README.md`](re/README.md) explique comment le reproduire depuis son propre module.

## Architecture

```
   ┌───────────┐   UART 38400 8N1   ┌───────────┐   Wi-Fi / MQTT   ┌───────────────┐
   │ Tondeuse  │◄──────────────────►│   ESP32   │◄────────────────►│ Home Assistant│
   │  (NSR)    │    3,3 V, nappe    │ passerelle│   HA Discovery   │   (broker)    │
   └───────────┘                    └───────────┘                  └───────────────┘
```

On remplace **uniquement** la brique communication. Tonte, navigation et sécurité restent dans la
tondeuse ; la passerelle se fait passer pour le module et relaie.

## Ce qu'on a appris, en bref

- La tondeuse **tond sans le module**, mais perd les **points de départ** et le **rayon d'action** :
  ces fonctions dépendent de la position GPS que le module écrit dans la tondeuse
  (`0x6100–0x6106`, voir [`re/ANALYSE-STATIQUE.md`](re/ANALYSE-STATIQUE.md) §6).
- À chaque ouverture de session (que le module initie), la tondeuse exige un **seed/key** avant d'accepter quoi que ce soit
  ([`re/ANALYSE-SEEDKEY.md`](re/ANALYSE-SEEDKEY.md)).
- Le module **écrit son identité** dans la tondeuse au démarrage (type de modem, IMEI, état du
  réseau). La passerelle rejoue ce bloc ; le champ qui déclenche précisément l'erreur « module
  radio » n'est pas encore isolé.
- La nappe fournit du **12 V** : il faut un abaisseur pour alimenter un ESP32.

## Démarrer

1. Lire [`HARDWARE.md`](HARDWARE.md) (brochage) et vérifier les tensions **sur votre exemplaire**.
2. Flasher un espion (`sniffer/` ou `sniffer-c3/`) et capturer le démarrage de votre tondeuse, module d'origine
   en place : vous y relèverez les identifiants de votre module.
3. Dans chaque sous-projet, copier `include/config.example.h` en `include/config.h` (et, pour
   `firmware/`, `imow_identity.example.h` en `imow_identity.h`). Ces fichiers locaux sont ignorés
   par Git : n'y publiez pas vos identifiants.
4. `pio run -t upload` (PlatformIO).

## Contribuer

Retours bienvenus, surtout : captures sur d'autres modèles ou versions de firmware, validation des
commandes, essais de la carte. Avant de partager une capture, **anonymisez-la** : elle contient le
numéro de téléphone de la SIM, l'IMEI, l'IMSI et les coordonnées GPS de votre jardin
(voir [`captures/README.md`](captures/README.md)).

## Licences

- Code (firmware, espions, outils) : **MIT**, voir [`LICENSE`](LICENSE).
- Documentation et photos : **CC BY 4.0** (https://creativecommons.org/licenses/by/4.0/).
- Carte électronique (`pcb/`) : **CERN-OHL-P v2** (https://ohwr.org/cern_ohl_p_v2.txt).

STIHL et iMOW sont des marques de leurs propriétaires. Ce projet est indépendant, mené à des fins
d'interopérabilité sur du matériel dont le service d'origine s'arrête.
