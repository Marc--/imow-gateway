# Passerelle iMOW — firmware ESP32

Remplace le C-Modul 2G (CM19) obsolète d'une STIHL iMOW RMI 632 C : lien série avec la tondeuse d'un côté, Wi-Fi (MQTT / Home Assistant et page web locale) de l'autre.

Carte visée : **D1 mini ESP32 (WROOM-32)**, environnement PlatformIO `d1_mini32` (par défaut). Un environnement `esp32s3` est conservé.

> **État réel de ce code.** Il n'a **jamais été compilé par PlatformIO** ni essayé sur une tondeuse. Il a subi un contrôle de syntaxe avec le compilateur ESP32 et les en-têtes Arduino-ESP32, et sa logique (trames, seed-key, session, décodage, GPS, JSON) passe des tests sur PC face à une tondeuse simulée. Le premier `pio run` peut donc demander des retouches (édition de liens, bibliothèque MQTT), et le premier branchement doit suivre la procédure par étapes ci-dessous.

## Ce que fait ce firmware

| Couche | État |
|---|---|
| Trame, somme de contrôle, seed-key | écrit d'après la capture réelle, testé sur PC (16 vecteurs seed-key) |
| Session COM (`StartSession 01` → seed → clé → `StartSession 02` → identité → cycle) | testé sur PC contre une tondeuse simulée, **jamais sur la vraie** |
| Lectures groupées + décodage (état, batterie, horloge, plan, réglages, sécurité…) | idem ; la composition des groupes est un choix de la passerelle (voir « Limites ») |
| Écritures du module d'origine (identité, `0x6005`–`0x6013`, bloc GPS `0x6100`–`0x6106`) | idem ; un garde-fou refuse toute écriture hors liste blanche |
| Réglages : lecture (plan de tonte, points de départ, sécurité, installation…) | décodage relevé sur le bus, testé sur PC |
| Réglages : **écriture** (`IMOW_ENABLE_SETTINGS_WRITE`, services `0x29` et `0x21`) | chemin déduit du **désassemblage** du module d'origine, testé sur PC contre une tondeuse simulée, **aucune écriture de réglage vue sur le bus ni essayée sur la tondeuse** : désactivée par défaut, à valider réglage par réglage (voir « Essai des écritures ») |
| Code PIN (`0x3000`), blocage de l'appareil (`0x3201`) | jamais écrits, quelle que soit la configuration |
| Actions `0x51` (retour base, démarrage de tonte) | **jamais vues sur le bus** (désassemblage seul) : désactivées par défaut |
| GPS u-blox NEO-M9N | repris du banc `../gps-test`, optionnel |
| MQTT + Home Assistant Discovery | conservé et étendu |
| Page web embarquée + API | servie par l'ESP32, avec journal des trames |
| Mode **écoute seule** | activé par défaut : l'ESP32 n'émet rien sur le bus |

Sécurité, en bref :

- **Écoute seule par défaut** (`IMOW_LISTEN_ONLY 1`, y compris si la ligne est absente de `config.h`). Dans ce mode le code d'émission n'est même pas compilé et la broche TX reste une entrée.
- **Écritures sur liste blanche.** `param::writeClass()` (`src/imow_params.cpp`) ne connaît que deux familles : les écritures du module (`0x21` vers `0x6000`–`0x6013`, `0x6031`, `0x6100`–`0x6106`) et les réglages de la table de `src/imow_settings.cpp` (index, service, taille, bornes). Tout le reste est refusé avant émission, et les réglages ne partent que si `IMOW_ENABLE_SETTINGS_WRITE 1` (ignoré en écoute seule).
- **Écriture d'un réglage** : la valeur est contrôlée par le firmware (bornes, listes, cohérence du plan et des points de départ), le réglage est **relu juste avant** (les champs de bits et les tableaux repartent de la valeur relue, seuls les bits ou les créneaux demandés changent), écrit par **une** trame, puis **relu et comparé**. Résultats rapportés : « acquittée et relue identique », « acquittée mais valeur relue différente », « refusée (`7f xx code`) », « sans réponse ». Une écriture refusée ou sans réponse n'est jamais renvoyée ; une demande en attente est abandonnée si la session se ferme. Chaque écriture est journalisée (trame émise, réponse, relecture), quel que soit le niveau du journal.
- **Réglages sensibles** (niveau de sécurité, signaux, blocage du clavier, protection GPS, zone annexe) : confirmation explicite dans la page ; refusés par MQTT.
- **Actions** : il faut `IMOW_ENABLE_ACTIONS 1` pour le retour base, et en plus `IMOW_ENABLE_START_MOW 1` pour le démarrage de tonte (qui fait tourner les lames). Chaque action est journalisée avec la trame émise et la réponse brute (`d1…` ou `7f 51 xx`), n'est jamais réémise, et est abandonnée si la session se ferme.
- **Code PIN** (index `0x3000`) : jamais demandé, jamais stocké, absent de MQTT et de l'API ; masqué (`**`) dans le journal quand le module d'origine le lit en écoute seule.
- **Position GPS** : elle ne va que vers la tondeuse, le broker MQTT configuré et la page web locale. La passerelle elle-même ne contacte aucun service externe. En revanche, le navigateur qui ouvre la page télécharge le fond de carte chez `cdnjs.cloudflare.com` (Leaflet) et `tile.openstreetmap.org`, qui voient donc son adresse IP et la zone affichée ; sans accès Internet, la page dessine le tracé localement.

## Câblage (D1 mini ESP32)

```
   Connecteur du module (côté tondeuse)        D1 mini ESP32
   ────────────────────────────────────        ─────────────
   broche 3  (la tondeuse émet)   ──────────►  GPIO16  (RX)   IMOW_UART_RX_PIN
   broche 4  (le module émet)     ◄──────────  GPIO17  (TX)   IMOW_UART_TX_PIN
   GND (broches 9, 10, 15 ou 16)  ───────────  GND

   GPS NEO-M9N (optionnel)
   TX du GPS  ──────────►  GPIO19  (RX)   GPS_RX_PIN
   RX du GPS  ◄──────────  GPIO18  (TX)   GPS_TX_PIN
   VCC / GND  ───────────  3V3 / GND
```

- Bus en **logique 3,3 V**, 38400 bauds 8N1 : liaison directe, sans adaptateur de niveau (voir `../HARDWARE.md`). Vérifier au multimètre sur son exemplaire avant de souder.
- Les broches 19-20 de la nappe portent du **12 V** : **jamais vers l'ESP32**. Pour les essais, alimenter le D1 mini par son port USB (la masse reste commune avec la tondeuse).
- **Écoute seule** : le module d'origine reste en place, les deux fils sont piqués en dérivation. GPIO16 écoute la tondeuse, GPIO17 (configuré en entrée) écoute le module. Si les deux fils sont inversés, le journal l'annonce (« broches 3 et 4 inversées ? »).
- **Mode actif** : le module d'origine est **retiré** (deux émetteurs sur la broche 4 se court-circuiteraient).
- Toutes les broches se règlent dans `include/config.h`. Si un ancien `config.h` contient encore `IMOW_UART_RX_PIN 18` (valeur de l'ESP32-S3), la compilation affiche un avertissement, et une erreur si le GPS est activé sur la même broche : mettre **16** et **17**.

## Compilation et flash

```bash
cd firmware
cp include/config.example.h include/config.h                  # puis éditer : Wi-Fi, MQTT, broches, options
cp include/imow_identity.example.h include/imow_identity.h    # puis y reporter les identifiants de SON module
pio run                  # compile (environnement d1_mini32)
pio run -t upload        # flashe par USB
pio device monitor       # console série 115200 bauds (l'adresse IP s'y affiche)
# ESP32-S3 :  pio run -e esp32s3 -t upload   (broches à adapter dans config.h)
```

Un `config.h` plus ancien continue de compiler : toute option absente prend la valeur par défaut de `include/config_defaults.h`.

Options principales de `config.h` :

| Option | Défaut | Effet |
|---|---|---|
| `IMOW_LISTEN_ONLY` | `1` | `1` : n'émet rien, journalise le bus. `0` : la passerelle ouvre la session |
| `IMOW_ENABLE_GPS` | `0` | lit le NEO-M9N et écrit le bloc `0x6100`–`0x6106` (sans effet en écoute seule) |
| `IMOW_ENABLE_ACTIONS` | `0` | autorise le retour base (`0x51`) |
| `IMOW_ENABLE_START_MOW` | `0` | autorise en plus le démarrage de tonte ; durée `IMOW_START_MOW_MINUTES`, point `IMOW_START_POINT` |
| `IMOW_ENABLE_SETTINGS_WRITE` | `0` | autorise l'écriture des réglages de la liste blanche (onglet *Réglages*, plan de tonte, `POST /api/settings`, `imow/set/<clé>`) ; sans effet en écoute seule |
| `IMOW_SESSION_LOST_MS` | `1000` | délai sans réponse avant de rouvrir la session |
| `IMOW_POLL_MS` | `1000` | période du cycle de lecture |
| `IMOW_LOG_FRAMES` / `IMOW_LOG_FRAMES_LISTEN` | `1` / `2` | détail du journal : 0 événements, 1 ouverture + premier cycle + anomalies, 2 toutes les trames |
| `IMOW_ENABLE_MQTT`, `IMOW_ENABLE_WEB` | `1` | couper l'un ou l'autre |

## Premier essai, par étapes

Passer à l'étape suivante seulement quand la précédente est propre. À chaque étape, récupérer le journal complet par `http://<ip>/log.txt` (ou la console série) avant de débrancher : il vit en mémoire.

1. **Écoute seule** (`IMOW_LISTEN_ONLY 1`, réglage d'origine). Module d'origine en place, trois fils en dérivation (broche 3 → GPIO16, broche 4 → GPIO17, GND). Allumer la tondeuse. Attendu dans l'onglet *Diag* : des trames `A` (tondeuse) et `B` (module), zéro erreur de somme de contrôle, « clés seed-key vérifiées : N justes sur N », puis l'état et la batterie affichés. Ce journal indique aussi quelles listes d'index le module d'origine lit réellement (voir « Limites »).
2. **Session + lectures** (`IMOW_LISTEN_ONLY 0`, tout le reste à `0`). Tondeuse éteinte, **retirer le module d'origine**, relier broche 4 → GPIO17, reflasher, rallumer. Attendu : session « Ouverte (cycle de lecture) », compteur de cycles qui monte, pas de refus `7f`, pas d'« erreur module radio » à l'écran de la tondeuse, valeurs cohérentes avec l'écran (heure, plan, batterie).
3. **GPS** (`IMOW_ENABLE_GPS 1`). Câbler le NEO-M9N, essayer dehors. Attendu : fix dans l'onglet *Carte*, écritures `0x6100`–`0x6106` acquittées, pas d'alarme de protection GPS sur la tondeuse.
4. **Retour base** (`IMOW_ENABLE_ACTIONS 1`). Tondeuse posée dans le jardin hors station, à l'arrêt, quelqu'un à côté. Appuyer sur « Retour à la base ». Relever dans le journal la trame émise et la réponse brute (`d1…` = acceptée, `7f 51 xx` = refusée), et ce que fait réellement la machine.
5. **Démarrage de tonte** (`IMOW_ENABLE_START_MOW 1`). **Lames démontées** pour le premier essai, zone dégagée, bouton STOP de la tondeuse à portée de main : la passerelle ne connaît **aucun ordre d'arrêt**. Même relevé qu'à l'étape 4.

## Essai des écritures de réglages

Aucune écriture de réglage n'a été vue sur le bus (le modem du module d'origine étant mort, l'application n'a jamais pu en envoyer) : le service, la taille et le codage viennent du désassemblage et des valeurs **lues**. Chaque réglage est donc à valider une fois sur la tondeuse. Prérequis : étape 2 ci-dessus propre, puis `#define IMOW_ENABLE_SETTINGS_WRITE 1` dans `config.h`. Tondeuse en station, quelqu'un devant l'écran, onglet *Diag* au niveau « Tout » pour le premier essai, et `log.txt` sauvegardé après chaque étape.

Pour chaque réglage, relever trois choses : le résultat affiché sous le réglage, les lignes `RÉGLAGE` et les trames `TX`/`RX` du journal, et la valeur **au menu de la tondeuse**.

1. **Réécrire la valeur déjà en place** du capteur de pluie (cliquer sur la position affichée). Attendu : `TX … 29 31 00 00 0x`, `RX … a9`, « acquittée et relue identique ». C'est l'essai le plus sûr : il valide le service `0x29` sans rien changer.
2. **Changer** le capteur de pluie d'un cran, vérifier au menu de la tondeuse, puis remettre la valeur d'origine.
3. Les autres réglages simples par `0x29` : tonte du bord, corridor, type de plan, mode énergie. Même contrôle à l'écran, un par un.
4. Les réglages par `0x21` : durée de tonte hebdomadaire, puis tonte automatique. Pour cette dernière, tondeuse **en station** : le module d'origine nomme l'ordre « AutoDisableGoHome », il peut faire rentrer une tondeuse en train de tondre.
5. **Points de départ** : changer un seul champ d'un seul point (trois écritures `0x4010`, `0x4011`, `0x4012`), contrôler au menu, remettre.
6. **Plan de tonte** : d'abord désactiver puis réactiver un temps actif existant, ensuite en déplacer un, enfin en ajouter et en supprimer un. Contrôler chaque fois le plan à l'écran. Les drapeaux non compris des créneaux (`0x40`, `0x10`) sont conservés tels que lus.
7. **Protection GPS** puis **niveau de sécurité** (code PIN à portée de main) : changer d'un niveau, contrôler au menu Sécurité, remettre.
8. En dernier, les champs **supposés** (signaux, blocage du clavier, zone annexe) : le module d'origine écrit bien ces index, mais ne modifie jamais ces bits.

Si une écriture est **refusée** (`7f 29 xx` ou `7f 21 xx`), noter le code : 04 = paramètre invalide, 05 = accès refusé, 06 = conditions non remplies (noms relevés dans le module d'origine). Ne pas insister : la passerelle ne renvoie rien d'elle-même, et un refus répété n'apprend rien de plus. « Acquittée mais valeur relue différente » veut dire que la tondeuse a répondu oui sans garder la valeur : le codage supposé est sans doute faux pour ce réglage.

## Interface web et MQTT

- Page : `http://<ip>/` (l'adresse s'affiche sur la console série au démarrage ; le nom d'hôte DHCP est `IMOW_HOSTNAME`, il n'y a pas de mDNS). Onglets Pilotage, Réglages (modifiables si l'option est compilée), Programme (plan de tonte et son éditeur), Carte, Stats, Diag. L'onglet « Manuel » est retiré : aucun ordre de déplacement n'existe sur le bus. Contrat d'API : `webui/README.md`.
- Pas d'authentification : à garder sur le réseau local.
- MQTT : `imow/state` (état à plat), `imow/plan`, `imow/gps`, `imow/availability`, commandes sur `imow/cmd` (`go_home`, `start_mow`, `reopen`), réglages simples sur `imow/set/<clé>` quand leur écriture est compilée (entités Home Assistant de configuration : interrupteur, listes, nombres). Les entités Home Assistant se déclarent seules (capteurs d'état, batterie, horloge, prochain départ, plan, réglages, sécurité, diagnostic du lien ; `device_tracker` si le GPS est compilé ; boutons seulement pour les actions compilées). L'ancien bouton « Arrêt » est retiré de Home Assistant : aucun ordre d'arrêt n'est connu.

## Tests sur PC

```bash
sh test/host/run.sh      # g++ requis ; aucun matériel
```

Ils couvrent la trame et sa somme de contrôle, le seed-key, la table des tailles, le découpage des lectures groupées, le décodage, le GPS (NMEA → bloc `0x6100`), les documents JSON, le masquage du PIN, la machine de session face à une tondeuse simulée (pertes de réponse, refus, redémarrage) et l'écriture des réglages : liste blanche balayée sur tous les index, validation, reconstruction du plan, trames exactes, relecture, refus sans réémission, abandon à la fermeture de session, option non compilée.

## Limites connues

- La documentation ne donne pas la **liste des index** que le module d'origine lit en groupe (seulement « 33 index → 97 octets », « 40 index → 148 octets »). Les groupes de la passerelle sont donc un choix, plus petits. Si la tondeuse refuse un groupe ou répond avec une longueur inattendue, la passerelle repasse en lectures unitaires et abandonne l'index refusé. L'étape 1 permet de relever les vraies listes.
- La signification des codes d'état `0x6020` est déduite et incomplète (0, 1, 5, 6, 7 connus) ; le code brut est toujours affiché.
- La réponse à une écriture (`a1` sans donnée) et l'ordre d'écriture du bloc GPS (`0x6100` à `0x6106`, croissant) sont ceux du module d'origine, relevés sur le bus le 2026-12-20.
- Aucun index de défaut ni d'ordre d'arrêt n'est connu.
- Réglages non proposés à l'écriture, faute de codage établi : blocage de l'appareil (`0x3201`, la valeur vient telle quelle du serveur dans le module d'origine), `0x2005`, `0x0280`, `0x3240`, `0x5000`, `0x4100`, `0x4102`, zone GPS `0x6210`–`0x6213`. Le code PIN est exclu par principe.
- Les bornes de la durée hebdomadaire (1 h à 168 h par pas de 30 min), de la tonte du bord (0 à 2), de la distance (2000 m) et du rayon (100 m) des points de départ sont des choix de la passerelle : la tondeuse peut en avoir de plus strictes et répondre `7f xx 04`.

## Fichiers

| Fichier | Rôle |
|---|---|
| `platformio.ini` | environnements `d1_mini32` (défaut) et `esp32s3`, dépendance PubSubClient |
| `include/config.example.h` | modèle de `config.h` (Wi-Fi, MQTT, broches, options) |
| `include/config_defaults.h`, `include/app_config.h` | valeurs par défaut et contrôles de cohérence |
| `include/imow_identity.example.h` | modèle de `imow_identity.h` (identifiants du module, non versionné) |
| `imow_proto` | trame, somme de contrôle, seed-key, analyseur de flux |
| `imow_params` | index connus, table des tailles, garde-fou d'écriture |
| `imow_settings` | liste blanche des réglages modifiables, validation, reconstruction du plan, lecture des demandes |
| `imow_decode` | décodage des valeurs, découpage des lectures groupées |
| `imow_session` | machine de session, cycle, actions, écriture des réglages (lecture, écriture, relecture), suivi passif (écoute seule), masquage du PIN |
| `gps_nmea`, `src/gps_port.cpp` | décodage NMEA et bloc GPS ; UART et configuration du récepteur |
| `state_json`, `include/json_writer.h` | documents JSON de l'API et de MQTT |
| `imow_com` | accès à l'UART du bus COM |
| `src/app_log.cpp`, `include/log_ring.h` | journal (console série + tampon lu par le web) |
| `src/net_mqtt.cpp`, `src/web_server.cpp` | Wi-Fi, MQTT, Home Assistant ; serveur web et API |
| `src/main.cpp` | assemblage, tâche du bus, commandes |
| `scripts/embed_webui.py`, `include/webui_page.h` | page web compressée embarquée (régénérée à la compilation) |
| `webui/` | la page et son contrat d'API |
| `test/host/` | tests sur PC |

## Journal sur le réseau

Le journal interne ne vit qu'en mémoire : il disparaît au redémarrage. Avec `IMOW_LOG_UDP_HOST`
(et `IMOW_LOG_UDP_PORT`, 5514 par défaut) dans `config.h`, chaque ligne est aussi envoyée en UDP
au format syslog. Le journal contient le bloc d'identité : ne viser qu'une machine du réseau local.

Réception avec rsyslog (présent sur Debian et openmediavault), dans `/etc/rsyslog.d/imow.conf` :

```
module(load="imudp")
input(type="imudp" port="5514" ruleset="imow")
ruleset(name="imow") {
  action(type="omfile" file="/var/log/imow-passerelle.log")
}
```

puis `systemctl restart rsyslog`. rsyslog démarre avec la machine et ajoute l'heure de réception à
chaque ligne. Graylog convient aussi : créer une entrée « Syslog UDP » sur le même port.
