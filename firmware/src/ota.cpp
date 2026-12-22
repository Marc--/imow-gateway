// Mise à jour du firmware par le Wi-Fi (ArduinoOTA), pour ne plus avoir à
// brancher l'USB une fois la passerelle montée dans la tondeuse.
//
//   pio run -e ota -t upload --upload-port <adresse IP>
//
// Activée par IMOW_ENABLE_OTA 1 ; un mot de passe (OTA_PASSWORD) est obligatoire :
// sans lui, n'importe quel appareil du réseau pourrait remplacer le firmware.
#include "app.h"

#if IMOW_ENABLE_OTA
#include <WiFi.h>
#include <ArduinoOTA.h>

static bool s_started = false;

void otaLoop() {
  if (!s_started) {
    if (WiFi.status() != WL_CONNECTED) return;      // ArduinoOTA a besoin du réseau pour démarrer
    ArduinoOTA.setHostname(IMOW_HOSTNAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.onStart([]() { appLog("OTA : mise à jour du firmware en cours, redémarrage à la fin"); });
    ArduinoOTA.onEnd([]()   { appLog("OTA : terminé, redémarrage"); });
    ArduinoOTA.onError([](ota_error_t e) {
      appLog("OTA : échec (code %d%s)", (int)e, e == OTA_AUTH_ERROR ? ", mot de passe refusé" : "");
    });
    ArduinoOTA.begin();
    s_started = true;
    appLog("OTA : mise à jour par Wi-Fi disponible (pio run -e ota -t upload --upload-port %s)",
           WiFi.localIP().toString().c_str());
    return;
  }
  ArduinoOTA.handle();
}
#else
void otaLoop() {}
#endif
