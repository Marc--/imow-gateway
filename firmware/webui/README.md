# Interface web de la passerelle

Page unique, sombre, pensée pour le téléphone. Elle est embarquée dans le firmware (compressée, `../include/webui_page.h`, régénérée par `../scripts/embed_webui.py` à chaque compilation) et servie par l'ESP32 sur `http://<ip>/`.

À l'ouverture, le navigateur télécharge le fond de carte : Leaflet depuis `cdnjs.cloudflare.com` et les tuiles depuis `tile.openstreetmap.org`, qui voient son adresse IP et la zone affichée. Si ces services sont injoignables, la page dessine le tracé localement. La passerelle, elle, ne contacte rien d'externe.

## Aperçu sans matériel

Ouvrir `index.html` dans un navigateur : `/api/state` étant injoignable, le **simulateur intégré** anime toute l'interface (états, batterie, plan, carte, diagnostic). Sa tondeuse fictive accepte les modifications de réglages, du plan et des points de départ, et les conserve tant que la page reste ouverte : on peut donc essayer toute l'édition sans matériel.

## Onglets

| Onglet | Contenu |
|---|---|
| Pilotage | état, batterie, Wi-Fi, boutons « Démarrer la tonte » et « Retour à la base » (grisés si l'action n'est pas compilée ou si la session est fermée), bandeau du mode en cours |
| Réglages | réglages de la tondeuse par familles (Tonte, Plan de tonte, Points de départ, Installation, Sécurité), **modifiables** si le firmware est compilé avec `IMOW_ENABLE_SETTINGS_WRITE 1` ; chaque réglage affiche le résultat de sa dernière écriture ; les réglages sensibles demandent une confirmation |
| Programme | plan hebdomadaire lu sur la tondeuse et son éditeur (ajouter, modifier, supprimer, activer ou désactiver un temps actif par jour), horloge et prochain départ |
| Carte | position, trajet et rectangle GPS de la tondeuse, dessinés localement |
| Stats | démarrages de tonte, usure des lames ; météo et graphique seulement si l'API les fournit |
| Diag | état de la session, compteurs du lien, journal des trames, niveau du journal, réouverture |

## API

### `GET /api/state`

```jsonc
{
  "name": "iMOW", "version": "0.2.0", "ip": "192.168.1.50", "uptime": 3600,
  "wifi": true, "rssi": 3, "rssi_dbm": -62, "mqtt": true,

  "session": true,                 // la tondeuse répond (ou parle, en écoute seule)
  "session_state": "up",           // idle|backoff|wait_start1|wait_seed|wait_key|wait_start2|identity|up|listen
  "session_label": "Ouverte (cycle de lecture)",
  "listen_only": false,            // firmware compilé en écoute seule
  "actions": false,                // retour base compilé
  "start_mow": false,              // démarrage de tonte compilé
  "settings_write": false,         // écriture des réglages compilée (et pas en écoute seule)

  "state": "docked",               // offline|unknown|idle|stopped|mowing|docked
  "state_raw": 6,                  // valeur de l'index 0x6020 (null si pas encore lue)
  "state_label": "En station",
  "battery": 82,                   // % (null si pas encore lue)
  "error": null,                   // toujours null : aucun index de défaut connu

  "mower": {                       // chaque champ vaut null tant qu'il n'a pas été lu
    "clock": "2026-12-20 15:31:39", "next_start": "2026-12-21 08:00:00",
    "auto": true, "week_minutes": 600, "uptime_s": 1234, "mow_starts": 128, "blade_hours": 96.4,
    "rain": 3, "energy": "Standard", "plan_type": "Standard", "corridor": "OFF",
    "edge_per_week": 1, "gps_protection": true, "annex_zone": false,
    "security": { "level": "Moyenne", "raw": 1760, "keypad_locked": false,
                  "signal_alarm": true, "signal_menu": true, "signal_start": false },
    "start_points": [ { "distance": 12, "frequency": 30, "radius": 0 } ],   // 4 points
    "plan": [                      // 7 jours, lundi en premier
      [ { "start": "08:00", "end": "12:00", "s": 48, "e": 72,              // s, e : pas de 10 min depuis minuit
          "off": false, "skipped": false, "flags": 1,
          "i": 0 } ]               // i : emplacement du créneau dans le jour lu (« from » d'une modification)
    ]
  },

  "settings": {                    // réglages de la liste blanche (include/imow_settings.h)
    "write": false,                // vrai si la passerelle peut les écrire
    "busy": false,                 // une écriture est en cours (une seule à la fois)
    "plan_base": 2166136261,       // empreinte du plan lu, à renvoyer avec une modification du plan (null si pas lu)
    "items": {
      "rain": {
        "value": 3,                // valeur LOGIQUE lue (null si pas lue) ; absente pour start_points et plan
        "read": true,              // le réglage a été lu sur la tondeuse
        "writable": false,         // modifiable par cette passerelle
        "confirm": false,          // la demande doit porter "confirm": true
        "result": null             // dernière écriture, ou :
        // { "outcome": "verified", "label": "acquittée et relue identique", "index": "0x3100", "ago": 12 }
        // { "outcome": "refused", "label": "refusée par la tondeuse", "index": "0x3100",
        //   "nack": "7f 29 04", "nack_label": "InvalidParameter", "ago": 3 }
      }
      // auto, week_minutes, energy, edge_per_week, plan_type, corridor, annex_zone, gps_protection,
      // security_level, keypad_locked, signal_alarm, signal_menu, signal_start, start_points, plan
    }
  },

  "stats": { "cycles": 128, "blade": 96.4 },   // présent si au moins un compteur est lu
  "gps": { "enabled": true, "started": true, "baud": 38400, "fix": true, "sats": 14,
           "sentences": 512, "age_ms": 230,
           "lat": 48.0086, "lon": 2.0041, "alt": 120, "course": 12.5, "speed": 0.31, "hdop": 0.9 },
  "map": { "pos": [lat, lon], "track": [[lat, lon]], "zone": [[lat_min, lon_min], [lat_max, lon_max]] },
  "diag": { "tx": 0, "rx": 0, "checksum_errors": 0, "timeouts": 0, "nacks": 0, "unexpected": 0,
            "opens": 1, "sessions": 1, "cycles": 42, "up_for": 60, "last_rx_ago_ms": 120,
            "last_nack": "7f 21 04", "split_groups": 0, "bad_indexes": 0, "refused_writes": 0,
            "frame_log": 1,
            "action": { "index": 3, "outcome": "acquittée par la tondeuse", "code": 0, "ago": 12 },
            "module_frames": 0, "keys_checked": 0, "keys_ok": 0 }   // ces trois-là en écoute seule
}
```

Le code PIN n'apparaît nulle part : la passerelle ne le lit pas. La page accepte aussi les blocs facultatifs `weather`, `stats.area`, `stats.time`, `stats.week`, `map.border`, `map.dock` (utilisés par le simulateur), que le firmware ne fournit pas.

### `GET /api/log?since=<position>`

Texte brut : les lignes du journal depuis la position donnée (0 la première fois). L'en-tête de réponse `X-Log-Next` donne la position à passer à l'appel suivant. `GET /log.txt` renvoie tout le journal en mémoire.

### `POST /api/cmd`

En-tête `Content-Type: application/json` obligatoire (sinon 415). Réponse : `{ "ok": true|false, "message": "..." }`.

| Corps | Effet |
|---|---|
| `{ "cmd": "go_home" }` | retour base ; 403 si l'action n'est pas compilée ou en écoute seule |
| `{ "cmd": "start_mow", "minutes": 60, "point": 0 }` | démarrage de tonte (`minutes` 1 à 1440, `point` 0 à 8, facultatifs) ; 403 si non compilé |
| `{ "cmd": "reopen" }` | referme et rouvre la session COM |
| `{ "cmd": "log", "level": 0 }` | niveau du journal des trames : 0, 1 ou 2 |

Les anciens ordres `stop`, `drive_*` et `turn_*` (onglet « Manuel », retiré) n'existent plus : aucun ordre de déplacement ni d'arrêt n'a été trouvé sur le bus COM. Ils reçoivent 400 comme toute commande inconnue.

### `POST /api/settings`

Écrit **un** réglage de la tondeuse. En-tête `Content-Type: application/json` obligatoire. Réponse : `{ "ok": true|false, "message": "..." }`. Un 200 veut dire « demande valide, mise en file » : le résultat de l'écriture arrive ensuite dans `settings.items.<clé>.result` de `/api/state`.

| Corps | Réglage |
|---|---|
| `{ "key": "rain", "value": 3 }` | valeur simple (nombre, booléen, ou libellé : `"ECO"`, `"Large"`, `"Moyenne"`…) |
| `{ "key": "security_level", "value": 2, "confirm": true }` | réglage sensible : `confirm` exigé (428 sinon) |
| `{ "key": "start_points", "points": [ { "distance": 12, "frequency": 30, "radius": 0 }, … ] }` | les **quatre** points, tous les champs |
| `{ "key": "plan", "base": <plan_base>, "days": [ [ { "s": 48, "e": 72, "off": false, "from": 0 } ], [], … ] }` | le plan **entier** : sept jours, lundi en premier |

Valeurs logiques des réglages simples :

| Clé | Index | Valeurs | Confirmation |
|---|---|---|---|
| `auto` | 0x6021 | 1 = tonte automatique activée, 0 = désactivée (inversé sur le fil) | non |
| `week_minutes` | 0x0811 | 60 à 10080 minutes, par pas de 30 | non |
| `energy` | 0x0020 | 0 ECO, 1 Standard | non |
| `rain` | 0x3100 | 0 à 4 (curseur du menu) | non |
| `edge_per_week` | 0x5001 | 0 à 2 | non |
| `plan_type` | 0x400B | 0 Standard, 1 Dynamique | non |
| `corridor` | 0x2020 | 0 OFF, 1 Étroit, 2 Large | non |
| `annex_zone` | 0x3010, bit 0x1000 | 0 ou 1 (supposé) | oui |
| `gps_protection` | 0x6200 | 0 ou 1 | oui |
| `security_level` | 0x3001, bits 0x07F0 | 0 Aucune, 1 Faible, 2 Moyenne, 3 Élevée | oui |
| `keypad_locked`, `signal_alarm`, `signal_menu`, `signal_start` | 0x3001, un bit chacun | 0 ou 1 (supposés) | oui |

Règles contrôlées par la passerelle (la page fait les mêmes contrôles, mais c'est le firmware qui fait foi) :

- **points de départ** : distance 0 à 2000 m, fréquence 0 à 100 % par pas de 10, somme des fréquences ≤ 100, rayon 0 à 100 m ;
- **plan** : trois temps actifs par jour au plus, `s` < `e` ≤ 144 (pas de 10 minutes), triés, sans chevauchement ; `from` désigne le créneau d'origine (champ `i` du plan lu) dont les drapeaux non compris sont conservés, `-1` ou absent pour un nouveau créneau ; `base` doit être le `plan_base` du plan sur lequel la modification a été construite, sinon rien n'est écrit ;
- le code PIN (0x3000) et le blocage de l'appareil (0x3201) ne sont **pas** des clés : ils ne peuvent pas être écrits.

| Code | Cas |
|---|---|
| 200 | demande valide, écriture mise en file |
| 400 | JSON illisible, clé inconnue, valeur hors bornes, plan ou points incohérents (le message dit quoi) |
| 403 | écriture des réglages non compilée, ou écoute seule |
| 409 | une écriture est déjà en cours, ou le réglage n'a pas encore été lu sur la tondeuse |
| 413 | corps de plus de 4096 octets |
| 415 | `Content-Type` absent ou différent de `application/json` |
| 428 | réglage sensible sans `"confirm": true` |
| 503 | session COM fermée |

Résultats possibles (`result.outcome`) :

| `outcome` | Libellé | Sens |
|---|---|---|
| `pending` | en cours | lecture préalable, écriture ou relecture en cours |
| `verified` | acquittée et relue identique | la tondeuse a pris la valeur |
| `mismatch` | acquittée mais valeur relue différente | acquittée, mais la tondeuse n'a pas gardé la valeur demandée |
| `unverified` | acquittée, relecture impossible | acquittée ; la relecture a échoué (session fermée, refus) |
| `refused` | refusée par la tondeuse | réponse `7f xx code` (champ `nack`) ; jamais renvoyée automatiquement |
| `timeout` | sans réponse | l'écriture est partie, aucune réponse : effet inconnu, à comparer avec la valeur relue |
| `aborted` | abandonnée, rien n'a été écrit à cet index | session fermée avant l'écriture, lecture préalable refusée, plan changé entre-temps (`why` dit lequel) |

Pour les points de départ (trois écritures successives), `index` désigne le tableau où l'opération s'est arrêtée.

### MQTT

Quand l'écriture des réglages est compilée, la passerelle s'abonne à `imow/set/<clé>` (charge utile : la valeur en texte, par exemple `3`, `ON`, `Large`) pour les réglages simples **sans confirmation**, et annonce à Home Assistant un interrupteur (`auto`), des listes (`energy`, `plan_type`, `corridor`) et des nombres (`rain`, `edge_per_week`, `week_minutes`). Les réglages sensibles, le plan et les points de départ ne passent que par la page web. Option non compilée : ces entités sont retirées de Home Assistant.

### `POST /api/config`

Toujours 403 : point d'entrée abandonné, remplacé par `POST /api/settings`.

## Modifier la page

Éditer `index.html`, vérifier dans un navigateur (simulateur), puis recompiler : `pio run` régénère `../include/webui_page.h`. À la main : `python3 scripts/embed_webui.py` depuis `firmware/`. Contrôle rapide du script de la page : l'extraire puis `node --check`.
