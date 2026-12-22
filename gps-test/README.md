# Banc de test GPS (+ boussole) — testable sans la tondeuse

But : valider **dès maintenant**, sur l'établi, la chaîne GPS + carte OpenStreetMap
de la future passerelle, sans attendre d'avoir accès à la tondeuse.

L'ESP32 lit un module GPS, sert une page web avec **fond OSM + position live +
cap + satellites + vitesse**. Tu flashes, tu sors avec ton téléphone, ça marche.

## Pourquoi c'est utile maintenant

- Le GPS (NEO-7N) du module d'origine sert à la position sur la carte et à
  l'antivol, mais pas seulement : le module **écrit la position dans la tondeuse**
  (`0x6100–0x6106`, vu dans la capture). Sans lui la tondeuse tond, mais perd les
  points de départ et le rayon d'action (`../re/ANALYSE-STATIQUE.md` §6).
- Pour la passerelle, on les **ré-ajoute à l'ESP32** avec des modules externes.
  C'est totalement indépendant de la tondeuse → développable/ testable seul.

## Le point clé sur le « cap » (gyro)

La trame GPS **$..RMC fournit le cap** (course over ground) **dès que ça bouge**
(> ~2 km/h). Donc pour une tondeuse qui roule, **le GPS seul donne position ET
cap** — pas besoin de boussole. La boussole (magnétomètre) ne sert qu'à l'arrêt,
et elle sera **perturbée par les moteurs** sur la tondeuse. Elle est donc en
**option** ici (`-DUSE_COMPASS=1`).

## Matériel

| Rôle | Module | Branchement |
|---|---|---|
| GPS (obligatoire) | u-blox NEO-M8N / NEO-6M / ATGM336H | UART : TX GPS → GPIO16, RX GPS → GPIO17, 3V3, GND |
| Boussole (option) | QMC5883L | I2C : SDA GPIO21, SCL GPIO22, 3V3, GND |

Broches par défaut du D1 mini ESP32 (ESP32-S3 : 18/17 et 8/9 ; C3 Zero : 4/5 et 6/7), modifiables
dans `include/config.h`. Le débit du GPS est détecté au démarrage (`GPS_AUTOBAUD`).

### À retenir (retours de terrain)

- **Alimentation : 3V3 par défaut.** Choix sûr (ne grille rien) et niveaux logiques adaptés :
  le TX du GPS sort alors à 3,3 V, compatible direct avec l'ESP32 (qui **n'est pas tolérant 5 V**).
  Réserver le **5 V** aux modules qui l'exigent **et** ont un régulateur visible (ex. BN-220, HGLRC M80).
  En cas de doute (pas de régulateur repérable), **3V3**.
- **Câbler par la SÉRIGRAPHIE du module (`TX`/`RX`/`VCC`/`GND`), jamais par la couleur des fils** —
  sur beaucoup de modules GPS les couleurs sont non standard. Réflexe si rien ne rentre : inverser TX/RX.
- **Débit par module** (l'autobaud s'en charge) : HGLRC M80 = **115200** (sortait en **UBX** seul →
  l'init NMEA le fait parler NMEA) ; GY-GPSV3 **NEO-M9N** = **38400** (NMEA d'origine) ;
  NEO-6M/M8N = 9600. Modules validés avec fix : **HGLRC M80** (4 sats, carte OK).

## Utilisation

1. copier `include/config.example.h` en `include/config.h` puis l'éditer (Wi-Fi, éventuellement les broches).
2. `pio run -t upload` puis `pio device monitor` → l'IP s'affiche.
3. Ouvrir `http://<ip-esp>/`. En extérieur, le fix prend 30 s à 2 min.
4. Marche un peu : le cap (GPS) et le trajet s'affichent sur le fond OSM.

Pour activer la boussole : `pio run -t upload` avec `-DUSE_COMPASS=1` dans
`platformio.ini`, puis bouton **Calibrer** dans la page (tourne le capteur sur 360°).

## Init u-blox (précision / réactivité)

Si `UBX_CONFIG=1` (par défaut), au démarrage l'ESP configure le module u-blox
(M8N comme le BN-220, ou M9N) :
- **5 Hz** de rafraîchissement (`GPS_RATE_HZ`),
- **NMEA réduit à GGA + RMC** (le reste coupé, pour tenir même à 9600 bauds à 5 Hz),
- **SBAS/EGNOS activé** (~1–2 m gagnés en Europe).

Réglages envoyés en RAM → ré-appliqués à chaque boot. Pour un module **non u-blox**
(ATGM336H…), mettre `UBX_CONFIG=0` : il garde ses réglages d'usine.

## Ensuite

Ce code se fond dans la passerelle : le parseur NMEA alimente le bloc `map`
(`pos`, et `course`→cap) de `/api/state` attendu par `../firmware/webui`.
Coordonnées = lat/lon réelles, exactement ce que la carte Leaflet consomme.

> Note carte : le fond OSM nécessite qu'Internet soit joignable depuis le
> navigateur. Hors-ligne, la position/trace restent affichées sans tuiles.
