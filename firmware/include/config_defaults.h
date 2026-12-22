#pragma once
// ============================================================================
//  Valeurs par défaut et contrôles de cohérence de la configuration.
//
//  À inclure APRÈS config.h. Chaque option absente de config.h reçoit ici sa
//  valeur par défaut : un config.h écrit pour une version précédente continue
//  de compiler. Les défauts sont les réglages SÛRS (écoute seule, pas d'action,
//  pas de GPS). La description de chaque option est dans config.example.h.
// ============================================================================

#define IMOW_FW_VERSION "0.2.0"

// ---- sécurité ----
#ifndef IMOW_LISTEN_ONLY
  #define IMOW_LISTEN_ONLY 1            // sans réglage explicite : on n'émet rien
#endif
#ifndef IMOW_ENABLE_ACTIONS
  #define IMOW_ENABLE_ACTIONS 0
#endif
#ifndef IMOW_ENABLE_START_MOW
  #define IMOW_ENABLE_START_MOW 0
#endif
#ifndef IMOW_START_MOW_MINUTES
  #define IMOW_START_MOW_MINUTES 60
#endif
#ifndef IMOW_START_POINT
  #define IMOW_START_POINT 0
#endif
// Écriture des réglages de la tondeuse (liste blanche de imow_settings.h).
#ifndef IMOW_ENABLE_SETTINGS_WRITE
  #define IMOW_ENABLE_SETTINGS_WRITE 0  // sans réglage explicite : réglages en lecture seule
#endif

// ---- lien COM ----
#ifndef IMOW_UART_NUM
  #define IMOW_UART_NUM 1
#endif
#ifndef IMOW_UART_BAUD
  #define IMOW_UART_BAUD 38400
#endif
#ifndef IMOW_UART_RX_PIN
  #define IMOW_UART_RX_PIN 16
#endif
#ifndef IMOW_UART_TX_PIN
  #define IMOW_UART_TX_PIN 17
#endif
#ifndef IMOW_SESSION_LOST_MS
  #define IMOW_SESSION_LOST_MS 1000
#endif
#ifndef IMOW_POLL_MS
  #define IMOW_POLL_MS 1000
#endif
#ifndef IMOW_REQ_GAP_MS
  #define IMOW_REQ_GAP_MS 15
#endif
#ifndef IMOW_SETTINGS_MS
  #define IMOW_SETTINGS_MS 30000
#endif
#ifndef IMOW_PLAN_MS
  #define IMOW_PLAN_MS 60000
#endif
// En écoute seule : 1 = écouter aussi la ligne du module d'origine sur la broche
// « TX » (laissée en entrée), avec un second UART.
#ifndef IMOW_LISTEN_MODULE_LINE
  #define IMOW_LISTEN_MODULE_LINE 1
#endif
#ifndef IMOW_LISTEN_UART_NUM
  #define IMOW_LISTEN_UART_NUM 2
#endif

// ---- GPS ----
#ifndef IMOW_ENABLE_GPS
  #define IMOW_ENABLE_GPS 0
#endif
#ifndef GPS_UART_NUM
  #define GPS_UART_NUM 2
#endif
#ifndef GPS_RX_PIN
  #define GPS_RX_PIN 19
#endif
#ifndef GPS_TX_PIN
  #define GPS_TX_PIN 18
#endif
#ifndef GPS_BAUD
  #define GPS_BAUD 38400
#endif
#ifndef GPS_AUTOBAUD
  #define GPS_AUTOBAUD 1
#endif
#ifndef GPS_UBX_CONFIG
  #define GPS_UBX_CONFIG 1
#endif
#ifndef GPS_RATE_HZ
  #define GPS_RATE_HZ 1
#endif
#ifndef IMOW_GPS_WRITE_MS
  #define IMOW_GPS_WRITE_MS 1000
#endif
#ifndef IMOW_GPS_STALE_MS
  #define IMOW_GPS_STALE_MS 5000
#endif

// ---- journal et interface ----
#ifndef IMOW_LOG
  #define IMOW_LOG 1                    // 1 = le journal est recopié sur la console série
#endif
#ifndef IMOW_LOG_FRAMES
  #define IMOW_LOG_FRAMES 1
#endif
#ifndef IMOW_LOG_FRAMES_LISTEN
  #define IMOW_LOG_FRAMES_LISTEN 2
#endif
#ifndef IMOW_LOG_RING_BYTES
  #define IMOW_LOG_RING_BYTES 32768
#endif
#ifndef IMOW_ENABLE_MQTT
  #define IMOW_ENABLE_MQTT 1
#endif
#ifndef IMOW_MQTT_PUBLISH_MS
  #define IMOW_MQTT_PUBLISH_MS 10000
#endif
#ifndef IMOW_ENABLE_WEB
  #define IMOW_ENABLE_WEB 1
#endif
// Mise à l'heure de la tondeuse depuis un serveur NTP (heure locale, IMOW_TZ).
#ifndef IMOW_ENABLE_SET_RTC
  #define IMOW_ENABLE_SET_RTC 0
#endif
#ifndef IMOW_NTP_SERVER
  #define IMOW_NTP_SERVER "pool.ntp.org"
#endif
#ifndef IMOW_TZ
  #define IMOW_TZ "CET-1CEST,M3.5.0,M10.5.0/3"   // France métropolitaine, heure d'été comprise
#endif
#ifndef IMOW_RTC_MAX_DRIFT_S
  #define IMOW_RTC_MAX_DRIFT_S 60                // écart toléré avant une remise à l'heure automatique
#endif
#define IMOW_SET_RTC_ACTIVE (IMOW_ENABLE_SET_RTC && !IMOW_LISTEN_ONLY)
// Copie du journal en UDP vers une machine du réseau local (log_udp.cpp).
#ifdef IMOW_LOG_UDP_HOST
  #define IMOW_LOG_UDP 1
#else
  #define IMOW_LOG_UDP 0
#endif
#ifndef IMOW_LOG_UDP_PORT
  #define IMOW_LOG_UDP_PORT 5514
#endif
// Mise à jour du firmware par le Wi-Fi. Exige OTA_PASSWORD dans config.h.
#ifndef IMOW_ENABLE_OTA
  #define IMOW_ENABLE_OTA 0
#endif
#if IMOW_ENABLE_OTA && !defined(OTA_PASSWORD)
  #error "IMOW_ENABLE_OTA 1 exige un mot de passe : ajouter  #define OTA_PASSWORD \"...\"  dans config.h."
#endif
#ifndef IMOW_DEVICE_NAME
  #define IMOW_DEVICE_NAME "iMOW"
#endif
#ifndef IMOW_HOSTNAME
  #define IMOW_HOSTNAME "imow"
#endif
#ifndef MQTT_BASE
  #define MQTT_BASE "imow"
#endif
#ifndef HA_DISCOVERY_PREFIX
  #define HA_DISCOVERY_PREFIX "homeassistant"
#endif
#ifndef MQTT_PORT
  #define MQTT_PORT 1883
#endif
#ifndef MQTT_CLIENT_ID
  #define MQTT_CLIENT_ID "imow-gateway"
#endif

// Le GPS n'est lu que lorsque la passerelle mène la session (en écoute seule,
// il n'y a rien à écrire dans la tondeuse et l'UART sert à écouter le module).
#define IMOW_GPS_ACTIVE (IMOW_ENABLE_GPS && !IMOW_LISTEN_ONLY)
// De même, aucun réglage n'est écrit en écoute seule : l'option y est ignorée.
#define IMOW_SETTINGS_WRITE_ACTIVE (IMOW_ENABLE_SETTINGS_WRITE && !IMOW_LISTEN_ONLY)

// ============================================================================
//  Contrôles de cohérence (erreurs de compilation volontaires)
// ============================================================================
#if IMOW_UART_NUM == 0
  #error "IMOW_UART_NUM vaut 0 : l'UART0 est la console USB. Utiliser 1."
#endif
#if IMOW_UART_RX_PIN == IMOW_UART_TX_PIN
  #error "IMOW_UART_RX_PIN et IMOW_UART_TX_PIN désignent la même broche."
#endif
#if IMOW_ENABLE_START_MOW && !IMOW_ENABLE_ACTIONS
  #error "IMOW_ENABLE_START_MOW exige IMOW_ENABLE_ACTIONS 1 (valider d'abord le retour base)."
#endif
#if IMOW_LISTEN_ONLY && IMOW_LISTEN_MODULE_LINE && (IMOW_LISTEN_UART_NUM == IMOW_UART_NUM || IMOW_LISTEN_UART_NUM == 0)
  #error "IMOW_LISTEN_UART_NUM doit être un UART libre, différent de la console (0) et de IMOW_UART_NUM."
#endif
#if IMOW_GPS_ACTIVE
  #if GPS_UART_NUM == IMOW_UART_NUM || GPS_UART_NUM == 0
    #error "GPS_UART_NUM doit être un UART libre, différent de la console (0) et de IMOW_UART_NUM."
  #endif
  #if GPS_RX_PIN == IMOW_UART_RX_PIN || GPS_RX_PIN == IMOW_UART_TX_PIN || GPS_TX_PIN == IMOW_UART_RX_PIN || GPS_TX_PIN == IMOW_UART_TX_PIN
    #error "Conflit de broches entre le GPS et le lien COM. Carte pcb/ et D1 mini : IMOW_UART_RX_PIN 16, IMOW_UART_TX_PIN 17, GPS_RX_PIN 19, GPS_TX_PIN 18. Corriger config.h."
  #endif
  #if GPS_RX_PIN == GPS_TX_PIN
    #error "GPS_RX_PIN et GPS_TX_PIN désignent la même broche."
  #endif
#endif
// Un ancien config.h peut encore porter les broches de l'ESP32-S3 (RX = 18).
// (Avertissement émis une seule fois, depuis main.cpp.)
#if defined(IMOW_MAIN_TU) && defined(ARDUINO_D1_MINI32) && (IMOW_UART_RX_PIN != 16 || IMOW_UART_TX_PIN != 17)
  #warning "D1 mini ESP32 : la carte pcb/ câble le lien COM sur RX = GPIO16 et TX = GPIO17 ; config.h indique autre chose. Vérifier IMOW_UART_RX_PIN / IMOW_UART_TX_PIN."
#endif
