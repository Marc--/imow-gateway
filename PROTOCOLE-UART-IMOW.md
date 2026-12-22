# Protocole UART tondeuse ↔ C-Modul iMOW (reverse du firmware CM19)

> Source : dump de la flash SPI 8 Mio du C-Modul (`imow-cmodul-flash-original.bin`, **non publié** : firmware propriétaire, voir `re/README.md`).
> Application Pawn/AMX `iMow Version 3.2.047 2022-12-16`, réf. SAP `6309-430-5219`, HW `CM19`.
> Désassemblé complet `imow.lst` (21 308 lignes, 0 octet non décodé), à régénérer avec `re/amxdis.py`.
>
> **État : format de trame, débit et contrôle d'accès validés sur le bus réel** (capture du 2026-12-18, non publiée : voir `captures/README.md`).

Ce document décrit le **lien série entre la carte principale de la tondeuse (le « NSR » / COM-Master) et le module de communication**. C'est l'interface que la passerelle ESP32 devra parler.

---

## 1. Couche physique

Le module initialise trois UART distincts (natif `rM2M_UartInit(port, baud, mode, callback)`) :

| Lien | Fonction | Débit | Format | Référence code |
|---|---|---|---|---|
| **COM** | Dialogue avec la tondeuse (NSR) | **38400 bauds** (`0x9600`) | 8N1 (mode `0x11`) | `iMow_* @ 0x10e30` |
| NAV | Module de navigation interne | 230400 (`0x38400`) | 8N1 | `ComNav_Init @ 0x16e20` |
| GPS | Récepteur u-blox (NMEA) | 9600 (`0x2580`) | 8N1 | `sub_017f0` |

> Les débits sont ceux lus dans le code. Le débit **COM (38400 8N1) est confirmé sur le bus réel**, en logique 3,3 V (brochage dans `HARDWARE.md`). NAV et GPS n'ont pas été mesurés.

Le lien COM est le seul nécessaire pour une passerelle de pilotage. Les liens NAV et GPS sont internes au module d'origine et n'ont pas à être repris.

---

## 2. Format de trame (lien COM)

Trame construite par `sub_11028` (émission) et décodée par `iMow_UartRx @ 0x112e8` (réception). Les deux concordent parfaitement, ce qui valide l'interprétation.

```
┌──────┬──────┬──────┬──────┬─────────┬───────────────────┬──────────┐
│ STX  │ LEN  │ DEST │ SRC  │ SERVICE │ PAYLOAD (0..246)   │ CHECKSUM │
│ 0x02 │ n+4  │  …   │  …   │   …     │   …                │   …      │
└──────┴──────┴──────┴──────┴─────────┴───────────────────┴──────────┘
  [0]    [1]    [2]    [3]      [4]       [5 .. 5+n-1]        [dernier]
```

| Champ | Taille | Description |
|---|---|---|
| **STX** | 1 | Toujours `0x02`. Marque le début de trame (état d'attente dans le parser). |
| **LEN** | 1 | `payload_len + 4`. Nombre d'octets à suivre après LEN (DEST+SRC+SERVICE+… +CHECKSUM). Plafonné : si LEN > `0xFA` (250) → erreur « Length too high », soit 246 octets de charge utile au plus. |
| **DEST** | 1 | Adresse du destinataire : `0x10` = tondeuse, `0x60` = module. |
| **SRC** | 1 | Adresse de l'émetteur. On observe donc `10 60` dans le sens module → tondeuse et `60 10` dans le sens tondeuse → module. (L'analyse statique lisait ces deux octets comme `ADDR=0x10` + un compteur `SEQ` : la capture montre que l'octet [3] ne change jamais dans un sens donné.) |
| **SERVICE** | 1 | Identifiant du service (voir §4). Dans une **réponse** : `service requêté \| 0x80` (`0x20`→`0xA0`, `0x21`→`0xA1`…), ou `0x7F` suivi du service refusé et d'un code d'erreur pour un NACK (observés : `7f 20 04`, `7f 21 04`, `7f 28 04` ; seul le code `04` a été vu). |
| **PAYLOAD** | n | Données du service, big-endian. Longueur totale de trame = `n + 6`. |
| **CHECKSUM** | 1 | `(~(somme de tous les octets précédents)) & 0xFF`. Couvre STX → dernier octet de payload. |

### ✅ Validation sur le bus réel (capture du 2026-12-18, module d'origine en place)

Sur les 15 minutes de la capture de référence, 37 782 trames de la tondeuse et 35 639 trames du module ont un checksum juste à **38400 8N1** (environ 5 % de lignes sont tronquées par l'espion) : STX, LEN et checksum sont **confirmés**.
La capture a **corrigé trois points** de l'analyse statique initiale (déjà reportés dans le tableau ci-dessus) :

| Point | Analyse statique | Observé sur le bus |
|---|---|---|
| Octets [2] et [3] | `ADDR=0x10` puis `SEQ` incrémenté | **module → tondeuse : `10 60`** ; **tondeuse → module : `60 10`**. L'octet [3] reste à `0x60` sur toute la capture : ce n'est **pas** un compteur. Lecture la plus simple : deux adresses (module et tondeuse) qui s'échangent selon le sens. |
| Service d'une réponse | identique au service demandé | **service demandé \| `0x80`** : `0x20`→`0xA0`, `0x21`→`0xA1`, `0x28`→`0xA8` ; NACK = `0x7F` + service refusé + code |
| Charge utile d'une réponse | index + valeur | **valeur seule**, sans rappel de l'index : il faut apparier réponse et requête **par l'ordre** |

Le dialogue est strictement alterné : le module n'émet jamais deux requêtes d'affilée, et la tondeuse
répond en 3 ms (médiane).

Exemples bruts relevés :

```
module   → tondeuse : 02 06 10 60 20 ff 02 66        ReadParam  idx 0xFF02
tondeuse → module   : 02 06 60 10 a0 00 01 e6        réponse    valeur 0x0001
tondeuse → module   : 02 05 60 10 a0 00 e8           réponse 1 octet : 0x00
tondeuse → module   : 02 08 60 10 a0 12 34 56 78 d1  réponse 4 octets (valeur réelle remplacée par 0x12345678)
```

Les tailles des valeurs correspondent **exactement** à `re/PARAM-TABLE.md` (0xFF01 = 4 octets,
0xFF02 = 2, 0x6030 = 1, 0x6005/06/07 = 2, 0x600B = 1, 0x6012 = 1 en région `0x28` lue par `ReadBlock`).
Sur toute la capture, **129 index** apparaissent, et leurs tailles concordent toutes avec la table
extraite statiquement.

Une requête de lecture peut porter **plusieurs index à la suite** : la réponse aligne alors les
valeurs dans le même ordre, sans séparateur (vu : `ReadParam` de 33 index → 97 octets,
`ReadBlock` de 40 index → 148 octets). Il faut donc connaître la taille de chaque index pour
découper la réponse.

Cycle observé, répété en boucle par le module :
`ReadParam 0xFF01` (n° de série, journalisé `[INIT] Serial:%s`), `0xFF02` (`SerialCtrl`),
`0x6030` (`NonSigCtrl`) → `ReadBlock 0x6012` →
`WriteParam 0x6005, 0x6006, 0x6007, 0x600B` (état modem/GSM, à 0 sans réseau).

### Calcul du checksum (identique TX et RX)

```c
uint8_t cks = 0;
for (int i = 0; i < frame_len - 1; i++)   // tout sauf l'octet checksum
    cks += buf[i];
cks = (uint8_t)(~cks);                     // complément à un, tronqué 8 bits
```

Le firmware initialise l'accumulateur à `SEQ + 0x12 + 4 + LEN_payload + SERVICE`, ce qui équivaut exactement à la somme des 5 octets d'en-tête (`0x02 + (n+4) + 0x10 + SEQ + SERVICE`) — d'où l'équivalence avec « somme de tous les octets ».

### Machine à états du récepteur (`iMow_UartRx`)

```
état 0  : attend 0x02 (STX)                → stocke, passe état 1
état 1  : 1er octet = LEN (→ 0x6044)
          octets suivants accumulés dans buffer 0x5f40,
          checksum additionné dans 0x6840
          quand (octets reçus == LEN) :
              checksum finalisé (~ & 0xff) comparé à l'octet reçu
              match   → état 2 : trame complète, traitement
              échec   → log « CRC not OK », retry (3 essais max)
```

---

## 3. Sessions (style diagnostic KWP2000)

Le dialogue s'ouvre comme une session de diagnostic automobile. Services de contrôle de session :

| Service | Nom | Payload | Constructeur |
|---|---|---|---|
| `0x00` | **StartSession** | 1 octet : type de session | `sub_0ef20` |
| `0x01` | **StopSession** | — | `sub_0efb4` |
| `0x02` | **TesterPresent** (keep-alive) | — | `sub_0f20c` |
| `0x03` | **SecurityAccess** | sous-cmd (seed/key) | `sub_0f028`, `sub_0f0b8` |

**Le service `0x03` (seed/key) est obligatoire à chaque ouverture de session** : le module demande une graine (`03 00`), la tondeuse lui envoie 4 octets et attend la clé correspondante avant d'accepter la suite. L'analyse statique initiale concluait le contraire ; la capture l'a démenti. Algorithme, déroulé et vecteurs de test : [`re/ANALYSE-SEEDKEY.md`](re/ANALYSE-SEEDKEY.md). Un second seed/key, distinct, protège le flashage de la tondeuse (`[COM_BOOT]`) : la passerelle n'y touche pas.

Séquence observée, identique sur les 8 ouvertures de la capture, **toujours à l'initiative du module** :
`StartSession 01` → `RequestSeed` (`03 00`) → `SendKey` (`03 01 <clé>`) → `StartSession 02` → écritures d'identification (`0x6002`, `0x6001`, `0x6003`…) → cycle de lecture/écriture. Aucun `TesterPresent` n'apparaît dans la capture : c'est le module qui constate que la tondeuse ne répond plus et rouvre la session.

---

## 4. Services applicatifs (lecture/écriture de paramètres)

C'est le cœur utile. Chaque paramètre de la tondeuse est adressé par un **index 16 bits (big-endian)**.
La colonne « région » de `re/PARAM-TABLE.md` est l'octet de service à employer pour lire l'index
(`0x20`, `0x28`, `0x30`, `0x58`) : c'est vérifié sur la capture.

Services **vus sur le bus** : `0x00`, `0x03`, `0x20`, `0x21`, `0x28`, `0x29`, `0x30`, `0x58`. Les
autres lignes du tableau viennent du désassemblé seul.

| Service | Nom déduit | Payload (requête) | Constructeur |
|---|---|---|---|
| `0x20` | **ReadParam** | `index[2]` (BE) | `sub_0f51c` |
| `0x21` | **WriteParam** | `index[2]` + valeur packée | `sub_0f5f8` (via `rM2M_SetPackedB`) |
| `0x22` | ReadParam (variante) | — | `sub_0fa78` |
| `0x28` / `0x29` | Lecture/écriture bloc étendu (`ReadBlock` / `WriteBlock`) | `index[2]` + données | `sub_0f334` / `sub_0f410` |
| `0x30` / `0x38` | Statistiques (debug) | `0x30` : index sur **1 octet** (vu : `30 02` → 64 octets) | `sub_0f704` / `sub_0f79c` |
| `0x40`/`0x41`/`0x42` | Blocs multi-valeurs | 1–6 octets | `sub_0f84c` … |
| `0x51` | **Action** (StartMow, GoHome ; jamais vu sur le bus, voir la note sous le tableau) | index sur **1 octet** + données | `sub_0fb40` |
| `0x58` | Lecture | index sur **1 octet** (vu : `58 00` → 2 octets) | `sub_0f29c` |
| `0xFF` | Réservé / sentinelle | — | `sub_0fc1c` |

> **Pourquoi `0x51` n'apparaît dans aucune capture.** C'est une requête du **module vers la
> tondeuse**, émise seulement quand un ordre arrive de l'application via le cloud. Une tonte ou un
> retour base lancés **au panneau** de la tondeuse ne passent pas par le bus COM : quatre captures
> (2026-12-18 et 2026-12-19, dont des tontes et retours base réels) n'en contiennent aucune. Avec un
> modem sans réseau, l'écoute passive ne la montrera donc jamais ; la validation se fera en
> l'émettant depuis la passerelle (commencer par GoHome, sans danger en station).

> **Écritures refusées.** `WriteParam` sur `0x0830`, `0x6023`, `0x6400`, `0x6401` et `0x65xx` est
> systématiquement rejeté par `7f 21 04` ; le module d'origine réessaie pourtant à chaque cycle.
> Détail et signification des index identifiés : `re/PARAM-TABLE.md`, section « Signification
> observée sur le bus ».

### Service 0x20 — ReadParam
```
PAYLOAD = index_hi, index_lo          (index sur 2 octets, big-endian)
```
La réponse porte le service `0xA0` et **la valeur seule** (sans rappel de l'index).

### Service 0x21 — WriteParam
```
PAYLOAD = index_hi, index_lo, <valeur sérialisée par rM2M_SetPackedB>
```

---

## 5. Commandes de pilotage (ce que tu veux exposer)

Ces commandes arrivent du serveur et sont traduites en requêtes vers la tondeuse. Noms et handlers extraits du désassemblé ; les numéros de ligne renvoient à `re/PARAM-TABLE.md` :

| Commande | Handler | Requête émise |
|---|---|---|
| **Démarrer tonte** | `Evt_StartMow` (`sub_09d64`) | ligne `0xC4` : service `0x51`, index `01`, 4 octets `(point de départ << 16) \| minutes` |
| **Retour base** | `Evt_GoHome` (`sub_09d28`) | lignes `0xC5` puis `0xC6` : service `0x51`, index `02` puis `03`, sans donnée |
| **Live / position maintenant** | `Evt_LiveNow` (`sub_09af0`) | — |
| **Régler l'heure (RTC)** | `Evt_SetRtc` (`sub_09b1c`) | date/heure |
| **Hibernation** | `Evt_StartHibernation` | — |
| Désactivation auto / go home | `Evt_AutoDisableGoHome` | — |

Autres champs de configuration lisibles (bloc CFG6, via `rM2M_GetPacked`) : `iCmdStartMow`, `iCmdGoHome`, `iCmdLiveNow`, `iCmdSetRtc`, `iCmdStartHibernation`, `iBorderMow`, `iWeekPlanMode`, `iChildProtectionActive`, `iPinControl`, `iAreaSize`, `iRecItv`, `iTxMode`…

> La **correspondance index ↔ commande** a depuis été extraite statiquement : voir [`re/PARAM-TABLE.md`](re/PARAM-TABLE.md) (211 paramètres) et [`re/COMMAND-MAP.md`](re/COMMAND-MAP.md). Les tailles sont validées sur le bus pour 129 index ; les commandes d'action (StartMow, GoHome) n'apparaissent dans aucune capture et restent **à valider sur une tondeuse réelle**. Les captures du 2026-12-19 portent à 149 le nombre d'index observés (tailles toutes concordantes) et donnent le sens d'une quinzaine d'entre eux (réglages, horloge, plan de tonte).

---

## 6. Conséquence pour la passerelle

**Pilotage de base (start / stop / retour base / état / batterie / erreurs) :**
→ `StartSession 01` → **seed/key (`0x03`)** → `StartSession 02` → bloc d'identité → `ReadParam`/`WriteParam` (services `0x20`/`0x21`). C'est la passerelle qui mène : quand la tondeuse ne répond plus (redémarrage), elle doit rouvrir la session elle-même, depuis `StartSession 01`.

**Pas nécessaire pour une passerelle :** le seed/key du bootloader (`[COM_BOOT]`), les routines de flashage (`STM32_BSL_*` dans le firmware, bien qu'il n'y ait pas de STM32 dans la tondeuse), le module NAV, le GPS interne, et tout le dialogue avec le cloud Microtronics/STIHL (`rM2M_Tx*`, pile AT modem). On remplace entièrement la partie « remontée cloud » par notre propre transport (MQTT / Home Assistant / interface web).

---

## 7. Fichiers du reverse

| Fichier | Contenu |
|---|---|
| `imow-cmodul-flash-original.bin` | Dump flash original — **non publié** (à faire sur son propre module) |
| `imow.amx` | Blob Pawn/AMX extrait (offset `0x80011`) — **non publié** |
| `imow.lst` | Désassemblé complet — **non publié**, se régénère (voir `re/README.md`) |
| `re/amxdis.py` + `re/opcodes.txt` | Désassembleur AMX (réutilisable) |
