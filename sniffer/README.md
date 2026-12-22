# Espion UART iMOW — analyseur logique logiciel (sans matériel dédié)

Un simple ESP32-S3 remplace l'analyseur logique : il écoute le bus COM, décode les trames en direct et les affiche dans **une page web**. Il sert à deux choses :

1. **Trouver le débit réel** du bus (sélecteur dans la page — le bon débit est celui qui produit des checksums valides).
2. **Capturer la table des index** de paramètres (pour remplir `../firmware/include/imow_params.h`).

## Principe

Le bus COM a deux fils de données (un par sens). On branche chacun sur une entrée RX de l'ESP32. L'ESP ne fait qu'**écouter** (aucune émission en mode espion) : il ne perturbe rien. C'est totalement passif et sans risque.

```
  Tondeuse (NSR) TX (broche 3) ──────────► GPIO18  (Ligne A, sens tondeuse→module)
  Module         TX (broche 4) ──────────► GPIO16  (Ligne B, sens module→tondeuse)
  GND (broche 9, 10, 15 ou 16) ──────────────── GND
```

> Le bus est en **3,3 V** (mesuré, voir `../HARDWARE.md`) : liaison directe, sans adaptateur de niveau.
> Ne jamais toucher aux broches 19-20 (12 V).
>
> Les lettres A et B sont celles de la capture de référence et de l'espion C3 :
> **A = ce qu'émet la tondeuse** (réponses `60 10 …`, seed `83 00`), **B = ce qu'émet le module**
> (requêtes `10 60 …`, clé `03 01`). Si vous voyez l'inverse, vos deux fils sont croisés.
>
> Si tu ne peux tapoter qu'un seul fil, branche-le sur la Ligne A (GPIO18) et mets `LINE_B_RX_PIN` à `-1` dans `config.h`.

## Deux scénarios d'usage

### Scénario 1 — Le module d'origine est encore en place et alimenté
Même si la 2G est coupée, le module continue à interroger la tondeuse en local (il est maître du bus). Tu branches l'espion **en parallèle** sur les deux fils, sans rien débrancher. Tu verras :
- l'ouverture de session au démarrage (`StartSession`, seed/key),
- les `ReadParam (0x20)` / `ReadBlock (0x28)` du module et les **réponses** de la tondeuse (`0xA0` / `0xA8`) → tu récupères les **index de télémétrie** et leurs valeurs en clair. Une réponse ne rappelle pas l'index : elle se lit avec la requête qui la précède.

### Scénario 2 — Tu veux voir les commandes (Démarrer, Retour base…)
Ces commandes (`WriteParam 0x21`) ne circulent que lorsqu'une commande arrive. Deux options :
- Si l'app officielle fonctionne encore via un autre canal, déclenche une action et repère la trame `0x21` : son index = la commande. Utilise le champ **« Marqueur »** de la page pour horodater « j'ai cliqué Retour base » juste avant — les deux se retrouvent côte à côte dans la table.
- Sinon, mode **sonde active** (voir plus bas) : l'ESP interroge lui-même la tondeuse.

## Utilisation

1. copier `include/config.example.h` en `include/config.h` puis l'éditer (Wi-Fi, broches).
2. `pio run -t upload` puis `pio device monitor` → l'IP s'affiche.
3. Ouvrir `http://<ip-esp>/` dans un navigateur.
4. **Trouver le débit** : clique successivement 9600 → 115200. Le bon est celui où les compteurs **CK valides** montent (et pas les invalides). Les trames décodées apparaissent alors proprement.
5. **Capturer** : laisse tourner, utilise « Insérer » pour annoter tes actions. La colonne `index` décode automatiquement les services `0x20`/`0x21`.
6. Reporter les index trouvés dans `../firmware/include/imow_params.h`.

## Page web

| Colonne | Sens |
|---|---|
| t(ms) | horodatage ESP |
| sens | `A ←` (tondeuse→module) / `B →` (module→tondeuse) |
| adr | les deux octets d'adresse (`60 10` venant de la tondeuse, `10 60` venant du module) |
| service | nom décodé (ReadParam, WriteParam, SecurityAccess…) |
| index | index 16 bits (pour 0x20/0x21) |
| payload | octets bruts |
| ck | checksum valide |

Compteurs **CK valides / invalides** par ligne : l'indicateur clé pour valider le débit.

## Mode sonde active (optionnel)

Pour découvrir les index **sans** le module et sans l'app, l'ESP peut devenir maître et balayer les lectures (non destructif : `ReadParam` ne modifie rien).

1. Dans `config.h` : `PROBE_ENABLED 1`, et câbler `PROBE_TX_PIN` (GPIO17) vers le **RX de la tondeuse** (broche 4), module d'origine débranché.
2. Flasher, ouvrir la page.
3. Appeler `http://<ip-esp>/scan?from=0&to=512` : l'ESP balaie les index 0→511.

> ⚠️ **Limite connue.** La sonde n'ouvre pas de session et ne fait pas le seed/key, alors que la
> tondeuse l'exige avant toute lecture (voir `../re/ANALYSE-SEEDKEY.md`). En l'état, le balayage ne
> recevra donc pas de réponse utile. La table des index a de toute façon été extraite du firmware
> (`../re/PARAM-TABLE.md`) : ce mode est conservé pour mémoire.

> La sonde n'émet que des **lectures**. Aucune écriture (`0x21`) n'est jamais envoyée automatiquement — pas de risque de déclencher une action non voulue sur la tondeuse.

## Test du lien NAV (230400 bauds, format inconnu)

Le décodeur ne reconnaît que les trames COM. Pour le lien NAV, dont le format est inconnu, la page
affiche aussi, par ligne, le **nombre d'octets bruts reçus** et les **32 derniers en hexadécimal**,
quel que soit le format. Voir `../re/ANALYSE-NAV-IMU.md` §1.2.

1. Repérer d'abord les fils COM à 38400 (les compteurs « CK valides » montent).
2. Cliquer **230400**, puis placer la ligne A sur chacune des **autres** broches de signal de la nappe
   (au repos vers 3,3 V au multimètre, **jamais** sur une broche d'alimentation).
3. Lecture :
   - des octets bruts qui montent sur une broche **qui n'est pas COM** = trafic NAV sur la nappe ;
   - rien nulle part = le lien NAV ne passe pas par la nappe, ou il est inactif (hypothèse C).

> À 230400, les fils COM (38400) produisent aussi des octets parasites : c'est normal, ignore-les.
