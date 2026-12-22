#pragma once
#include <Arduino.h>
#include "app_config.h"
#include "imow_session.h"
#include "state_json.h"

// ============================================================================
//  app — ce que les modules Arduino du firmware se partagent
//
//    main.cpp        tâche du bus COM (session ou écoute seule), verrou, commandes
//    app_log.cpp     journal (console série + tampon lu par la page web)
//    gps_port.cpp    récepteur GPS (UART, détection du débit, configuration u-blox)
//    net_mqtt.cpp    Wi-Fi, MQTT, Home Assistant Discovery
//    web_server.cpp  page web et API HTTP
//
//  Deux tâches tournent : la tâche « imow-com » (bus COM + GPS, prioritaire,
//  jamais bloquée par le réseau) et la boucle Arduino (Wi-Fi, MQTT, web).
//  Elles ne partagent des données qu'au travers des fonctions ci-dessous.
// ============================================================================

// --- journal ---------------------------------------------------------------
void     appLogBegin();
void     appLogLine(const char* line);                       // ajoute l'horodatage
void     appLog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
// Lit les lignes écrites depuis la position `since` ; `next` = position suivante.
size_t   appLogRead(uint32_t since, char* out, size_t cap, uint32_t& next);
uint32_t appLogHead();

// --- état partagé ----------------------------------------------------------
static constexpr size_t APP_TRACK_MAX = 120;                 // points du trajet GPS gardés en mémoire

struct AppSnapshot {
  imow::MowerData   mower;
  imow::SessionDiag diag;
  imow::GpsView     gps;                                     // gps.track pointe sur `track`
  imow::TrackPoint  track[APP_TRACK_MAX];
  uint8_t           frameLog = 0;
  imow::SettingsState settings;                              // résultats des écritures de réglages
};
// Copie cohérente de l'état (prise sous verrou). Appelable depuis la boucle Arduino.
void            appSnapshot(AppSnapshot& out);
imow::BuildInfo appBuildInfo(uint8_t frameLog);

// --- commandes (web et MQTT) -------------------------------------------------
struct CmdResult { int http; bool ok; const char* message; };
// cmd : go_home | start_mow | reopen | log. minutes/point/level < 0 = valeur par défaut.
CmdResult appCommand(const char* cmd, long minutes, long point, long level);
// Écriture d'un réglage de la liste blanche (imow_settings.h). `json` : corps de
// POST /api/settings. La demande est mise en file ; son résultat se lit dans l'état.
CmdResult appSettingJson(const char* json);
// Forme simple (MQTT) : clé + texte, réglages scalaires sans confirmation seulement.
CmdResult appSettingText(const char* key, const char* text);

// --- GPS (gps_port.cpp) ; à appeler depuis la tâche du bus, sous verrou ------
void           gpsBegin();                                   // bloquant quelques secondes (détection du débit)
void           gpsPoll(uint32_t nowMs);
imow::GpsBlock gpsCurrentBlock(uint32_t nowMs);
void           gpsFillView(imow::GpsView& view, imow::TrackPoint* track, size_t cap, uint32_t nowMs);

// --- réseau (net_mqtt.cpp) et web (web_server.cpp) ; boucle Arduino ----------
void netBegin();
void netLoop();
bool netMqttConnected();
void webBegin();
void webLoop();
void logUdpLoop();                                           // log_udp.cpp : copie du journal en UDP
void rtcLoop();                                              // main.cpp : mise à l'heure de la tondeuse par NTP
void otaLoop();                                              // ota.cpp : mise à jour par Wi-Fi
