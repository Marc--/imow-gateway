#pragma once
// ============================================================================
//  Configuration de la passerelle iMOW
//
//  Copier ce fichier en config.h (ignoré par Git) et l'adapter.
//  Toute option absente de config.h prend la valeur par défaut de
//  config_defaults.h : un ancien config.h continue donc de compiler.
// ============================================================================

// ---- Wi-Fi ----
#define WIFI_SSID        "TON_SSID"
#define WIFI_PASSWORD    "TON_MOT_DE_PASSE"

// ---- MQTT (broker local, celui de Home Assistant) ----
#define MQTT_HOST        "192.168.1.10"   // IP du broker Mosquitto / HA
#define MQTT_PORT        1883
#define MQTT_USER        "imow"
#define MQTT_PASSWORD    "mqtt_password"
#define MQTT_CLIENT_ID   "imow-gateway"

// Préfixe des topics. L'auto-découverte HA utilise "homeassistant/".
#define MQTT_BASE        "imow"                 // imow/state, imow/cmd, imow/plan, imow/gps
#define HA_DISCOVERY_PREFIX "homeassistant"     // standard Home Assistant

// ============================================================================
//  SÉCURITÉ — à lire avant de changer quoi que ce soit ci-dessous
// ============================================================================

// ---- Mode écoute seule ----
//  1 = la passerelle N'ÉMET RIEN sur le bus : elle journalise ce qu'elle entend.
//      C'est le réglage du PREMIER branchement (module d'origine encore en place).
//      La broche « TX » reste une entrée : elle sert à écouter le module d'origine.
//  0 = la passerelle remplace le module : elle ouvre la session et lit la tondeuse.
//      Le module d'origine doit alors être DÉBRANCHÉ (deux émetteurs sur la même
//      ligne se court-circuitent).
#define IMOW_LISTEN_ONLY         1

// ---- Actions (service 0x51) ----
//  Décodées dans le firmware d'origine mais JAMAIS observées sur le bus.
//  À 0, la passerelle refuse la commande et n'envoie rien à la tondeuse.
#define IMOW_ENABLE_ACTIONS      0      // 1 = autorise « retour base » (51 02 puis 51 03)
#define IMOW_ENABLE_START_MOW    0      // 1 = autorise EN PLUS « démarrer la tonte » (51 01) : LES LAMES TOURNENT
#define IMOW_START_MOW_MINUTES   60     // durée demandée par le bouton « Démarrer la tonte »
#define IMOW_START_POINT         0      // point de départ 0..8 (0 = aucun)

// ---- Écriture des réglages (capteur de pluie, plan de tonte, points de départ, sécurité…) ----
//  ⚠️ Chemin d'écriture déduit du désassemblage (services 0x21 et 0x29), JAMAIS observé sur le
//  bus pour un réglage : à valider sur la tondeuse, voir README.md (« Essai des écritures »).
//  À 0 (défaut), les réglages restent en lecture seule. Ignorée en écoute seule.
//  Le code PIN n'est jamais lu ni écrit, quelle que soit cette option.
#define IMOW_ENABLE_SETTINGS_WRITE 0    // 1 = autorise la modification des réglages de la liste blanche

// ============================================================================
//  Lien COM vers la tondeuse (38400 8N1, logique 3,3 V)
// ============================================================================
//  Nappe (sens établi par la capture réelle, cf. ../../HARDWARE.md) :
//    broche 3 = TX de la TONDEUSE -> RX de la passerelle (on écoute la tondeuse)
//    broche 4 = TX du MODULE      -> TX de la passerelle (elle EST le module, elle émet là)
//  Valeurs ci-dessous : D1 mini ESP32 et carte pcb/. ESP32-S3 DevKit : 18 / 17.
#define IMOW_UART_NUM    1          // UART1 (l'UART0 est la console USB)
#define IMOW_UART_BAUD   38400
#define IMOW_UART_RX_PIN 16         // <- broche 3 de la nappe (TX tondeuse)
#define IMOW_UART_TX_PIN 17         // -> broche 4 de la nappe (ligne du module)

// ---- Rythme du dialogue ----
#define IMOW_SESSION_LOST_MS     1000   // sans réponse pendant ce délai : réouverture de la session (≈ 1 s observé)
#define IMOW_POLL_MS             1000   // période du cycle (surveillance + télémétrie)
#define IMOW_REQ_GAP_MS          15     // pause entre une réponse et la requête suivante
#define IMOW_SETTINGS_MS         30000  // relecture des réglages
#define IMOW_PLAN_MS             60000  // relecture du plan de tonte

// ============================================================================
//  GPS (u-blox NEO-M9N) : écrit le bloc 0x6100–0x6106 dans la tondeuse
// ============================================================================
#define IMOW_ENABLE_GPS  0          // 0 = firmware sans GPS (rien n'est écrit dans 0x61xx)
#define GPS_UART_NUM     2          // UART2
#define GPS_RX_PIN       19         // RX de l'ESP <- TX du GPS
#define GPS_TX_PIN       18         // TX de l'ESP -> RX du GPS (-1 si non câblé)
#define GPS_BAUD         38400      // débit si la détection automatique échoue (M9N : 38400)
#define GPS_AUTOBAUD     1          // 1 = détecte le débit au démarrage
#define GPS_UBX_CONFIG   1          // 1 = configure le u-blox (NMEA seul, GGA + RMC) ; 0 pour un module non u-blox
#define GPS_RATE_HZ      1          // cadence de mesure demandée au récepteur
#define IMOW_GPS_WRITE_MS 1000      // période d'écriture du bloc GPS dans la tondeuse
#define IMOW_GPS_STALE_MS 5000      // au-delà, le fix est considéré perdu (bloc à zéro)

// ============================================================================
//  Journal et interface
// ============================================================================
//  Journal des trames (console série + page web, onglet Diag) :
//    0 = événements seuls ; 1 = ouverture de session, premier cycle et anomalies ;
//    2 = toutes les trames. Les actions 0x51 sont toujours journalisées.
//  Réglable aussi à chaud depuis la page web. Le code PIN est toujours masqué.
#define IMOW_LOG_FRAMES          1
#define IMOW_LOG_FRAMES_LISTEN   2      // niveau utilisé en mode écoute seule
#define IMOW_LOG_RING_BYTES      32768  // taille du journal consultable par le web (puissance de deux)

#define IMOW_ENABLE_MQTT         1
#define IMOW_MQTT_PUBLISH_MS     10000  // période de publication de l'état (plus les changements d'état)
#define IMOW_ENABLE_WEB          1      // interface web sur le port 80 (réseau local, sans mot de passe)
#define IMOW_DEVICE_NAME         "iMOW" // nom affiché par l'interface et Home Assistant
#define IMOW_HOSTNAME            "imow" // nom d'hôte Wi-Fi

// ---- Mise à jour du firmware par le Wi-Fi (facultatif) ----
// Après un premier flash par USB :  pio run -e ota -t upload --upload-port <adresse IP>
// Le mot de passe est obligatoire ; le choisir long, il n'est jamais saisi à la main.
// #define IMOW_ENABLE_OTA 1
// #define OTA_PASSWORD    "à-choisir"

// ---- Copie du journal vers le réseau local, en UDP (facultatif, pour le débogage) ----
// Format syslog UDP (rsyslog, Graylog...) : voir README.md, « Journal sur le réseau ».
// Le journal contient le bloc d'identité : réseau local uniquement.
// #define IMOW_LOG_UDP_HOST "192.168.1.20"
// #define IMOW_LOG_UDP_PORT 5514

// ---- Mise à l'heure de la tondeuse (facultatif) ----
// La passerelle prend l'heure sur un serveur NTP et l'écrit dans la tondeuse quand son
// horloge s'écarte de plus d'une minute (elle la perd à chaque arrêt complet).
// Le serveur NTP peut être celui du réseau local (routeur, NAS).
// #define IMOW_ENABLE_SET_RTC 1
// #define IMOW_NTP_SERVER "pool.ntp.org"
// #define IMOW_TZ "CET-1CEST,M3.5.0,M10.5.0/3"
