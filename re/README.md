# Rétro-ingénierie du firmware du C-Modul

Ce dossier contient les **analyses** et les **outils**, pas le firmware. Le dump de la flash, le
blob AMX extrait et le désassemblé complet sont du code propriétaire : ils ne sont **pas publiés**.
Chacun peut les reproduire à partir de son propre module.

| Fichier | Contenu |
|---|---|
| `ANALYSE-STATIQUE.md` | Les trois liens UART, le modèle de données, les commandes décodées, le bloc GPS |
| `ANALYSE-SEEDKEY.md` | Contrôle d'accès de session : algorithme, déroulé, vecteurs de test |
| `ANALYSE-NAV-IMU.md` | Le lien « NAV » (hors périmètre de la passerelle) |
| `PARAM-TABLE.md` | Table des 211 paramètres (index 16 bits, région, taille) |
| `COMMAND-MAP.md` | Quelle fonction du firmware lit, écrit ou déclenche quel index |
| `amxdis.py`, `opcodes.txt` | Désassembleur Pawn/AMX (file_version 11, cellules 32 bits) |

## Refaire le désassemblage

1. Lire la flash SPI externe du C-Modul (S25FL064L, 8 Mo). Elle contient l'application Pawn/AMX
   à l'offset `0x80011` (pour la version `3.2.047` ; l'en-tête AMX se reconnaît à son magic `0xF1E0`
   à l'offset +4).
2. Extraire le blob. Sa taille est le premier mot de 32 bits (little-endian) de l'en-tête AMX,
   169 700 octets pour cette version :

   ```bash
   dd if=votre-dump.bin of=imow.amx bs=1 skip=$((0x80011)) count=169700
   ```
3. Désassembler :

   ```bash
   python3 amxdis.py imow.amx opcodes.txt > imow.lst
   ```

Les adresses citées dans les analyses (`sub_0f028`, `@0x12764`…) sont celles de ce listing.
Attention au piège signalé dans `ANALYSE-NAV-IMU.md` §3 : les cibles des `casetbl` sont affichées
avec 4 octets de décalage.
