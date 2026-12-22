# Captures du bus COM

Ce dossier accueille vos captures locales. **Aucune capture n'est publiée dans ce dépôt**, et Git
ignore tout ce qui s'y trouve en dehors de ce fichier : une capture brute contient des données
propres à l'exemplaire et à son propriétaire.

Les analyses du dépôt s'appuient sur des captures privées, en particulier celle du 2026-12-18 :
environ 15 minutes d'écoute passive des deux sens du bus (38400 8N1), module C-Modul d'origine en
place, 8 ouvertures de session, 37 782 trames valides de la tondeuse et 35 639 du module, prise
avec l'espion [`../sniffer`](../sniffer) sur un D1 mini ESP32.

## Format

```
<ms depuis le démarrage de l'espion> <sens> <octets en hexadécimal>
<ms> M <marqueur saisi à la main pendant la capture>
```

- `A` = émis par la **tondeuse** (NSR), `B` = émis par le **module** (rôle que reprend la passerelle).
- Format de trame : voir [`../PROTOCOLE-UART-IMOW.md`](../PROTOCOLE-UART-IMOW.md).
- Outil d'analyse : [`../tools/extract_capture.py`](../tools/extract_capture.py).

Quelques pour cent des lignes sont incomplètes (octets perdus par l'espion, visibles comme des
espaces multiples) : leur checksum est donc faux, c'est normal.

## Ce qu'une capture brute contient

À ne pas partager telle quelle (issue, forum, dépôt) :

- le numéro de téléphone de la SIM, l'IMEI, l'IMSI, l'identifiant de puce et le numéro de série du
  module (`0x6004`, `0x600A`, `0x600D`, `0x600E`, `0x600F`) ;
- le numéro de série de la tondeuse (`0xFF01`) et le nom que vous lui avez donné (`0xFF15`) ;
- le **code PIN de la tondeuse en clair** (index `0x3000`, lu par `ReadBlock`) ;
- la **position GPS** : celle écrite par le module (`0x6101`, `0x6102`) et les coordonnées renvoyées
  par la tondeuse (`0x6210` à `0x6213`).

Pour partager un extrait, remplacer ces valeurs par des valeurs fictives de même longueur et
recalculer le checksum des trames touchées. Les couples seed/key ne sont pas sensibles.
