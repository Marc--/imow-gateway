# Seed-key COM standard — reversé et vérifié

> Contrôle d'accès challenge-réponse observé à **chaque démarrage** sur le bus COM
> (service `03`/`83`), juste avant la télémétrie. Reversé depuis `imow.lst` et
> **validé sur 6 couples seed→key** capturés (capture du 2026-12-18, non publiée).

## 1. Deux seed-key distincts dans le firmware (ne pas confondre)

| Mécanisme | Où | Rôle | Chaîne de log |
|---|---|---|---|
| **COM standard** | `sub_0f028` (Request Seed), handler @`0x12764`, SendKey `sub_0f0b8` | handshake de **chaque session** avant pilotage | `![COM] Request Seed` |
| **COM_BOOT** | `0x12530`–`0x12964`, `CMD_SECURITYACCESS` | protège le **flashage de la NSR** | `![COM_BOOT] SUBCMD_REQUESTSEED/SENDKEY` |

> Ce constat a corrigé la première version de `ANALYSE-STATIQUE.md §4` : il existe bien un seed-key **en session standard**
> (celui-ci), distinct de celui du bootloader. La passerelle **doit** le satisfaire pour que
> la tondeuse accepte la suite de la session.

## 2. Déroulé du handshake (capture réelle)

```
B 02 05 10 60 00 01 87          StartComm (svc 00)
A 02 05 60 10 80 01 07          Ack (svc 80)
B 02 05 10 60 03 00 85          RequestSeed (svc 03, subcmd 00)
A 02 09 60 10 83 00 1e 2e 6f 0e 38   Seed = 1e2e6f0e
B 02 09 10 60 03 01 02 3d 17 b3 77   SendKey (svc 03, subcmd 01) = 023d17b3
A 02 06 60 10 83 01 03 00       83 01 03 = accès accordé (le 00 final est le checksum)
B 02 05 10 60 00 02 86          StartComm 02, puis écritures d'identité
```

- `A` = tondeuse (NSR, fournit la seed) · `B` = C-Modul (demande la seed, répond la clé) = **rôle de l'ESP32**.
- Toute la séquence est à l'initiative du module : la tondeuse ne fait que répondre.
- Seed/key = 4 octets **big-endian** de charge utile.
- Checksum : `CKS = ~(somme des octets précédents) & 0xFF`.
  Ex. `02 09 10 60 03 01 02 3d 17 b3` → somme `0x188` → `~0x88 = 0x77`. ✓

## 3. L'algorithme (handler @0x12764 + helpers)

```
seed = (p[1]<<24)|(p[2]<<16)|(p[3]<<8)|p[4]      ; 4 octets reçus, big-endian
v = seed XOR 0xDEADBEAF                           ; 0x12834
v = ROL(v, 11)                                    ; sub_12cfc(v, 0x0b)
v = (v + 0xFFFECB7D) & 0xFFFFFFFF                 ; 0x12870  (= v - 0x13483)
v = ROR(v, 7)                                     ; sub_12d40(v, 7)
key = v
```

`sub_12cfc(x,n)` = `(x<<n)|(x>>(32-n))` = **ROL** · `sub_12d40(x,n)` = **ROR** (shifts logiques).

### Vérification (6/6)
| seed | key attendu | key calculé |
|---|---|---|
| 1e2e6f0e | 023d17b3 | 023d17b3 ✓ |
| 2f99eff7 | 0d451326 | 0d451326 ✓ |
| aaf9e835 | 3f45673e | 3f45673e ✓ |
| 1e33e903 | 03e57863 | 03e57863 ✓ |
| 1de86900 | 2e5d7893 | 2e5d7893 ✓ |
| 1c206a0f | 22dd47a3 | 22dd47a3 ✓ |

Dix couples supplémentaires relevés les 2026-12-19 et 2026-12-20 (sniffer C3, 100 % de checksums
justes), soit **16/16** :

| seed | key attendu | key calculé |
|---|---|---|
| 1c215aa0 | 22ce3e93 | 22ce3e93 ✓ |
| 3bb45a95 | 4b9e4145 | 4b9e4145 ✓ |
| 3ec95a93 | 004e4165 | 004e4165 ✓ |
| 1e293b3b | 024856e3 | 024856e3 ✓ |
| 1c251d9c | 228a30d3 | 228a30d3 ✓ |
| 62aee660 | ba358a92 | ba358a92 ✓ |
| 7fe567d8 | 0e8d9511 | 0e8d9511 ✓ |
| 893ee7c3 | 7335945c | 7335945c ✓ |
| 8cfde7c1 | 1f05947c | 1f05947c ✓ |
| 1e24e4ee | 0295a1b3 | 0295a1b3 ✓ |

Les quatre derniers ont été rejoués **sans coupure d'alimentation** : au lancement d'une tonte et
à d'autres changements d'état, la tondeuse cesse de répondre ; au bout d'environ 1 s sans réponse
le module rouvre la session depuis `StartSession 01`. La passerelle doit faire de même.

## 3bis. Comportement de session (vérifié sur la capture)

- **Pas de re-challenge périodique** : une session authentifiée tourne jusqu'à **305 s**
  observées sans nouveau handshake. La clé n'a pas de TTL court.
- **Pas de TesterPresent** (`02`/`82`) bien formé dans la capture : le keepalive ne gouverne
  pas l'auth en session standard.
- Le handshake se rejoue **à chaque (ré)ouverture de session** (`StartComm 00`), pilotage par
  événement, pas par horloge. 8 handshakes observés sur ~15 min (power-cycles + ré-inits lien) ;
  l'espion a perdu la clé de deux d'entre eux, d'où 6 couples complets.

→ **La passerelle mène la session** : c'est elle qui émet `00 01`, `03 00`, puis `03 01 <key>` et
  `00 02`. Elle doit surveiller que la tondeuse répond et tout rejouer quand celle-ci redémarre,
  sans émettre de TesterPresent.

## 3ter. Faux pistes écartées

- **Ack StartComm `80`** : payload = **numéro de séquence uniquement** (`01`/`02`), rien d'autre.
- La réponse à `ReadParam 0xFF01` (identifiant propre à l'exemplaire, remplacé par `12 34 56 78`
  dans les exemples de ce dépôt) est **constante** sur des centaines de trames. Fixe, lu en début de session, **sans lien avec la clé**.
- Le `0xDEADBEAF` est un **littéral du firmware** (pas lu en mémoire) et l'algo donne 6/6 sur des
  sessions distinctes → **la clé ne dépend que de la seed**. Aucun inconnu résiduel.

## 4. Implémentation ESP32 (C)

```c
#include <stdint.h>

static inline uint32_t rol32(uint32_t v, uint8_t n){ n&=31; return (v<<n)|(v>>(32-n)); }
static inline uint32_t ror32(uint32_t v, uint8_t n){ n&=31; return (v>>n)|(v<<(32-n)); }

// seed[] = 4 octets de charge utile (big-endian) de la trame 83 00 ...
uint32_t imow_seedkey(const uint8_t seed[4]) {
    uint32_t v = ((uint32_t)seed[0]<<24)|((uint32_t)seed[1]<<16)
               | ((uint32_t)seed[2]<<8) | seed[3];
    v ^= 0xDEADBEAFu;
    v  = rol32(v, 11);
    v  = v + 0xFFFECB7Du;      // = v - 0x13483
    v  = ror32(v, 7);
    return v;                  // à sérialiser big-endian dans 03 01 <key>
}

// Construit la trame complète B->tondeuse : 02 09 10 60 03 01 <key4> <cks>
int imow_build_sendkey(const uint8_t seed[4], uint8_t out[11]) {
    uint32_t k = imow_seedkey(seed);
    const uint8_t hdr[6] = {0x02,0x09,0x10,0x60,0x03,0x01};
    for (int i=0;i<6;i++) out[i]=hdr[i];
    out[6]=k>>24; out[7]=k>>16; out[8]=k>>8; out[9]=k;
    uint32_t s=0; for (int i=0;i<10;i++) s+=out[i];
    out[10] = (uint8_t)(~s);   // checksum
    return 11;
}
```
