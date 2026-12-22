# Capturer la table des index de paramètres

> **Note d'état (2026-12-18).** Ce document date du début du projet. Depuis, la table des index a été
> **extraite statiquement** ([`re/PARAM-TABLE.md`](re/PARAM-TABLE.md)) et le format de trame corrigé
> ([`PROTOCOLE-UART-IMOW.md`](PROTOCOLE-UART-IMOW.md) §2). Les méthodes ci-dessous restent utiles pour
> **valider** un index ou observer une commande sur son propre exemplaire.

Le reverse a tout donné **sauf** la correspondance numérique « commande ⇄ index 16 bits », parce que ces index ne sont pas codés en dur : le module les lit depuis ses blocs de configuration. On les récupère donc **en observant le bus COM réel**. Deux méthodes, de la plus simple à la plus autonome.

## Méthode A — Écoute passive (recommandée, tant que le 2G marche encore)

Pendant que le module d'origine est **toujours en place et fonctionnel**, on place un analyseur logique (ou un ESP32 en espion) sur la ligne TX de la tondeuse (broche 3 du connecteur, voir `HARDWARE.md`), et on déclenche des actions depuis l'app STIHL officielle.

1. **Matériel** : analyseur logique USB bas coût (type Saleae clone, 8 voies) + PulseView/sigrok, OU un second ESP32 qui logge tout l'UART.
2. Se brancher sur **TX tondeuse → module** et **TX module → tondeuse** (les deux sens), GND commun.
3. Régler le décodeur UART : 38400 8N1 (à ajuster si le débit réel diffère).
4. Déclencher une action à la fois depuis l'app (Démarrer, Retour base, Stop…) et noter la trame émise juste après. D'après le désassemblé, Démarrer et Retour base passent par le service `0x51` (index sur 1 octet) et non par `0x21` : relever toute trame qui sort du cycle habituel.
5. Reporter dans `firmware/include/imow_params.h`.

> Le firmware d'origine journalise déjà beaucoup : les chaînes `[CFG 6] iCmdStartMow changed to %d`, `[Evt_StartMow]`, etc. correspondent aux commandes. En corrélant l'horodatage d'une action et la trame `0x21` capturée, l'index se déduit sans ambiguïté.

## Méthode B — Interrogation active au banc

Une fois la passerelle ESP32 câblée à la place du module, on balaie les index en lecture :

1. Flasher le firmware avec `IMOW_LOG=1`.
2. Ajouter temporairement dans `loop()` un balayage : `for (uint16_t i = 0; i < 0x200; i++) com.readParam(i);` (espacés de ~50 ms).
3. Observer les réponses `0xA0` dans le monitor série : chaque index qui répond une valeur cohérente (batterie 0–100, état, etc.) est identifié.
4. Croiser avec les libellés connus (`iAreaSize`, `iRecItv`…) pour nommer les champs.

## Méthode C — Analyse statique complémentaire

Dans `re/imow.lst`, la file de jobs est remplie autour de `iMow_TimerCommunication` (`0x11be0`) et des handlers `Evt_*`. Les index transitent par `rM2M_GetPackedB(..., 0x1128, ...)` : la zone de données `0x1128` (et la config CFG) contient la table. On peut l'extraire du dump :

```bash
# zone de données AMX = fichier à partir de dat (0x80011 + 0x1b8c4)
# les enregistrements de job sont lisibles en clair dans le dump de config (0xC0000+)
xxd -s 0xC0000 -l 0x400 imow-cmodul-flash-original.bin   # votre propre dump (non publié ici)
```

Les trames réellement échangées (région logs `0xC0000`–`0xEE000`) peuvent contenir des trames COM historisées : une inspection de cette zone peut révéler des exemples de trames `0x20`/`0x21` déjà formées, index inclus.

## Format rappel (pour décoder une capture)

```
02 | LEN | DEST | SRC | SVC | PAYLOAD... | CKS      (module→tondeuse : 10 60 ; tondeuse→module : 60 10)
                       │                  └ ~(somme des octets précédents) & 0xFF
                       └ 20=read 21=write 00=start 03=seed/key ; réponse = SVC|0x80, 7F=nack
WriteParam : PAYLOAD = idx_hi idx_lo valeur...
```
