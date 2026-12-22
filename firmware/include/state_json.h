#pragma once
#include <stdint.h>
#include <stddef.h>
#include "imow_decode.h"
#include "imow_session.h"
#include "gps_nmea.h"

// ============================================================================
//  state_json — documents JSON de l'API web et de MQTT (logique pure)
//
//  Le code PIN n'existe pas dans MowerData : il ne peut donc figurer dans
//  aucun de ces documents.
// ============================================================================

namespace imow {

struct NetInfo {
  bool        wifi = false;
  int         rssiDbm = 0;
  bool        mqtt = false;
  uint32_t    uptimeS = 0;
  const char* name = "Passerelle iMOW";
  const char* ip = "";
};

struct BuildInfo {
  const char* version = "";
  bool listenOnly = false;
  bool actions = false;        // retour base autorisé
  bool startMow = false;       // démarrage de tonte autorisé
  bool gps = false;
  bool settingsWrite = false;  // écriture des réglages compilée (IMOW_ENABLE_SETTINGS_WRITE, hors écoute seule)
  uint8_t frameLog = 1;
};

struct TrackPoint { int32_t latE7, lonE7; };

struct GpsView {
  bool     started = false;    // récepteur initialisé
  uint32_t baud = 0;
  GpsData  data;
  GpsBlock block;              // ce qui est écrit dans la tondeuse
  const TrackPoint* track = nullptr;
  size_t   trackCount = 0;
};

// Niveau de signal Wi-Fi 0..4 (même échelle que l'interface web).
int rssiLevel(int dbm);

// Document complet de GET /api/state. Renvoie la longueur, 0 si le tampon est trop petit.
// `st` : résultats des écritures de réglages (nullptr en écoute seule).
size_t buildStateJson(char* buf, size_t cap, const MowerData& m, const SessionDiag& d,
                      const GpsView& g, const NetInfo& net, const BuildInfo& b, uint32_t nowMs,
                      const SettingsState* st = nullptr);

// Documents MQTT (à plat, pour les value_template de Home Assistant).
size_t buildMqttState(char* buf, size_t cap, const MowerData& m, const SessionDiag& d,
                      const BuildInfo& b, uint32_t nowMs);
size_t buildMqttPlan(char* buf, size_t cap, const MowerData& m);
size_t buildMqttGps(char* buf, size_t cap, const GpsView& g);

} // namespace imow
