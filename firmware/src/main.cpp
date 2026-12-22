// ============================================================================
//  Passerelle iMOW — ESP32 (D1 mini ESP32 / WROOM-32 ; ESP32-S3 possible)
//  Remplace le C-Modul 2G : lien UART tondeuse <-> MQTT / Home Assistant + web
//
//  Ce fichier assemble les modules :
//    - la tâche « imow-com » fait vivre le bus COM : session (imow_session.cpp)
//      ou écoute seule, et lit le GPS. Elle n'est jamais bloquée par le réseau.
//    - la boucle Arduino sert le Wi-Fi, MQTT et l'interface web.
//
//  ⚠ Écrit d'après la documentation du reverse et testé hors cible seulement
//    (firmware/test/) : le premier essai sur la tondeuse se fait par étapes,
//    voir README.md (« Premier essai »).
// ============================================================================
#define IMOW_MAIN_TU 1
#include <Arduino.h>
#include <esp_system.h>           // esp_reset_reason()
#include "app.h"
#include "imow_com.h"
#include "imow_params.h"
#include "imow_identity.h"        // identifiants du module (non versionné) : inclus ici seulement

// ---------------------------------------------------------------------------
//  Verrou des données partagées entre la tâche du bus et la boucle Arduino
// ---------------------------------------------------------------------------
static SemaphoreHandle_t g_lock = nullptr;
struct Guard {
  Guard()  { xSemaphoreTake(g_lock, portMAX_DELAY); }
  ~Guard() { xSemaphoreGive(g_lock); }
};

// ---------------------------------------------------------------------------
//  Bus COM
// ---------------------------------------------------------------------------
static HardwareSerial ComSerial(IMOW_UART_NUM);
static imow::ImowCom  com;

// Ce que la logique de session demande à la plateforme : émettre, journaliser.
class Port : public imow::SessionPort {
public:
  void sendFrame(uint8_t service, const uint8_t* payload, size_t len) override {
    com.sendRaw(service, payload, len);
  }
  void logLine(const char* line) override { appLogLine(line); }
};
static Port port;

#if IMOW_LISTEN_ONLY
// --- écoute seule : aucune émission, on suit le dialogue du module d'origine ---
static imow::PassiveTracker tracker(port, IMOW_LOG_FRAMES_LISTEN);
  #if IMOW_LISTEN_MODULE_LINE
static HardwareSerial ModSerial(IMOW_LISTEN_UART_NUM);
static imow::ImowCom  comB;       // ligne du module d'origine, entendue sur la broche « TX »
  #endif
#else
// --- la passerelle mène la session ---
static imow::SessionConfig makeConfig() {
  imow::SessionConfig c;
  c.lostMs          = IMOW_SESSION_LOST_MS;
  c.pollMs          = IMOW_POLL_MS;
  c.gapMs           = IMOW_REQ_GAP_MS;
  c.settingsMs      = IMOW_SETTINGS_MS;
  c.planMs          = IMOW_PLAN_MS;
  c.gpsWriteMs      = IMOW_GPS_WRITE_MS;
  c.gpsEnabled      = (IMOW_GPS_ACTIVE != 0);
  c.actionsEnabled  = (IMOW_ENABLE_ACTIONS != 0);
  c.startMowEnabled = (IMOW_ENABLE_ACTIONS != 0) && (IMOW_ENABLE_START_MOW != 0);
  c.settingsWrite   = (IMOW_SETTINGS_WRITE_ACTIVE != 0);
  c.rtcEnabled      = (IMOW_SET_RTC_ACTIVE != 0);
  c.frameLog        = IMOW_LOG_FRAMES;
  return c;
}
static imow::Session    session(port, makeConfig());
static imow::IdentField identFields[32];
#endif

// ---------------------------------------------------------------------------
//  Tâche du bus COM (et du GPS)
// ---------------------------------------------------------------------------
static void comTask(void*) {
  uint32_t gpsT = 0;
  (void)gpsT;
  for (;;) {
    {
      Guard g;
      uint32_t now = millis();
#if IMOW_LISTEN_ONLY
  #if IMOW_LISTEN_MODULE_LINE
      comB.loop();                 // d'abord les requêtes du module, puis les réponses de la tondeuse
  #endif
      com.loop();
      (void)now;
#else
      com.loop();
      session.tick(now);
  #if IMOW_GPS_ACTIVE
      gpsPoll(now);
      if ((uint32_t)(now - gpsT) >= 200u) {
        gpsT = now;
        session.setGpsBlock(gpsCurrentBlock(now));
      }
  #endif
#endif
    }
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

// ---------------------------------------------------------------------------
//  Fonctions partagées (voir app.h)
// ---------------------------------------------------------------------------
void appSnapshot(AppSnapshot& out) {
  Guard g;
  uint32_t now = millis();
#if IMOW_LISTEN_ONLY
  out.mower = tracker.data();
  out.diag = tracker.diag();
  out.frameLog = tracker.frameLog();
#else
  out.mower = session.data();
  out.diag = session.diag();
  out.frameLog = session.frameLog();
  out.settings = session.settings();
#endif
  gpsFillView(out.gps, out.track, APP_TRACK_MAX, now);
}

imow::BuildInfo appBuildInfo(uint8_t frameLog) {
  imow::BuildInfo b;
  b.version    = IMOW_FW_VERSION;
  b.listenOnly = (IMOW_LISTEN_ONLY != 0);
  b.actions    = (IMOW_ENABLE_ACTIONS != 0);
  b.startMow   = (IMOW_ENABLE_ACTIONS != 0) && (IMOW_ENABLE_START_MOW != 0);
  b.gps        = (IMOW_GPS_ACTIVE != 0);
  b.settingsWrite = (IMOW_SETTINGS_WRITE_ACTIVE != 0);
  b.frameLog   = frameLog;
  return b;
}

// ---------------------------------------------------------------------------
//  Mise à l'heure de la tondeuse (heure NTP, convertie en heure locale)
// ---------------------------------------------------------------------------
#if IMOW_SET_RTC_ACTIVE
#include <WiFi.h>
#include <time.h>

// Émet l'heure locale courante. À appeler sous verrou (Guard).
static imow::CmdStatus rtcSendNow() {
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  if (lt.tm_year < 124) return imow::CMD_BAD_ARG;          // horloge pas encore synchronisée par NTP
  return session.cmdSetRtc((uint8_t)(lt.tm_year - 100), (uint8_t)(lt.tm_mon + 1), (uint8_t)lt.tm_mday,
                           (uint8_t)lt.tm_hour, (uint8_t)lt.tm_min, (uint8_t)lt.tm_sec);
}

// Secondes écoulées depuis le 2000-01-01 00:00 en heure LOCALE : l'unité de 0xF801.
static uint32_t localSeconds2000(const struct tm& lt) {
  int y = lt.tm_year + 1900, m = lt.tm_mon + 1, d = lt.tm_mday;
  y -= m <= 2;
  long era = y / 400, yoe = y - era * 400;
  long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097 + doe - 730425;                  // jours depuis le 2000-01-01
  return (uint32_t)(days * 86400L + lt.tm_hour * 3600L + lt.tm_min * 60L + lt.tm_sec);
}

// Boucle Arduino : compare l'horloge de la tondeuse à l'heure NTP et la corrige
// si l'écart dépasse IMOW_RTC_MAX_DRIFT_S. Au plus un essai par session et par
// tranche de 10 minutes : si le codage était faux, on ne s'acharne pas.
void rtcLoop() {
  static bool     ntpStarted = false;
  static uint32_t checkT = 0, lastTryT = 0, lastTrySession = 0;
  static bool     tried = false;
  if (!ntpStarted) {
    if (WiFi.status() != WL_CONNECTED) return;
    configTzTime(IMOW_TZ, IMOW_NTP_SERVER);
    ntpStarted = true;
    appLog("heure : synchronisation NTP sur %s", IMOW_NTP_SERVER);
  }
  uint32_t now = millis();
  if ((uint32_t)(now - checkT) < 5000u) return;
  checkT = now;
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  if (lt.tm_year < 124) return;                             // NTP pas encore répondu
  Guard g;
  if (session.diag().state != imow::SS_UP || !session.data().has(imow::MowerData::S_RTC)) return;
  long diff = (long)localSeconds2000(lt) - (long)session.data().rtc;
  long absd = diff < 0 ? -diff : diff;
  if (absd <= (long)IMOW_RTC_MAX_DRIFT_S) {
    if (tried) { appLog("heure : la tondeuse est à l'heure (écart %ld s)", diff); tried = false; }
    return;
  }
  uint32_t sess = session.diag().sessions;
  if (lastTryT != 0 && sess == lastTrySession) return;                       // déjà essayé dans cette session
  if (lastTryT != 0 && (uint32_t)(now - lastTryT) < 600000u) return;         // et pas plus d'une fois par 10 min
  appLog("heure : l'horloge de la tondeuse s'écarte de %ld s de l'heure NTP, mise à l'heure", diff);
  if (rtcSendNow() == imow::CMD_OK) { lastTryT = now | 1u; lastTrySession = sess; tried = true; }
}
#else
void rtcLoop() {}
#endif

#if !IMOW_LISTEN_ONLY
static CmdResult fromStatus(imow::CmdStatus s) {
  CmdResult r;
  r.ok = (s == imow::CMD_OK);
  r.message = imow::cmdStatusLabel(s);
  switch (s) {
    case imow::CMD_OK:         r.http = 200; break;
    case imow::CMD_DISABLED:   r.http = 403; break;
    case imow::CMD_NO_SESSION: r.http = 503; break;
    case imow::CMD_BUSY:       r.http = 409; break;
    case imow::CMD_NO_READ:    r.http = 409; break;
    case imow::CMD_NEED_CONFIRM: r.http = 428; break;
    default:                   r.http = 400; break;
  }
  return r;
}
#endif

CmdResult appCommand(const char* cmd, long minutes, long point, long level) {
  CmdResult r = { 400, false, "commande inconnue" };
  if (!cmd) return r;

  if (strcmp(cmd, "log") == 0) {                       // niveau du journal des trames, à chaud
    if (level < 0 || level > 2) { r.message = "niveau de journal invalide (0 à 2)"; return r; }
    Guard g;
#if IMOW_LISTEN_ONLY
    tracker.setFrameLog((uint8_t)level);
#else
    session.setFrameLog((uint8_t)level);
#endif
    r.http = 200; r.ok = true; r.message = "niveau du journal modifié";
    return r;
  }

#if IMOW_LISTEN_ONLY
  (void)minutes; (void)point;
  if (strcmp(cmd, "go_home") == 0 || strcmp(cmd, "start_mow") == 0 || strcmp(cmd, "reopen") == 0) {
    r.http = 403; r.message = "mode écoute seule : la passerelle n'émet rien";
  }
  return r;
#else
  Guard g;
  if (strcmp(cmd, "go_home") == 0) return fromStatus(session.cmdGoHome());
  if (strcmp(cmd, "start_mow") == 0) {
    long m = minutes < 0 ? (long)IMOW_START_MOW_MINUTES : minutes;
    long p = point < 0 ? (long)IMOW_START_POINT : point;
    if (m <= 0 || m > 1440 || p < 0 || p > 8) return fromStatus(imow::CMD_BAD_ARG);
    return fromStatus(session.cmdStartMow((uint16_t)m, (uint8_t)p));
  }
  if (strcmp(cmd, "set_rtc") == 0) {
#if IMOW_SET_RTC_ACTIVE
    return fromStatus(rtcSendNow());
#else
    return fromStatus(imow::CMD_DISABLED);
#endif
  }
  if (strcmp(cmd, "reopen") == 0) {
    session.reopen(millis(), "commande");
    r.http = 200; r.ok = true; r.message = "réouverture de la session demandée";
  }
  return r;
#endif
}

// ---------------------------------------------------------------------------
//  Réglages (liste blanche de imow_settings.h)
// ---------------------------------------------------------------------------
static CmdResult submitSetting(const char* parseError, const imow::setting::Request& req) {
  CmdResult r = { 400, false, "demande invalide" };
  if (parseError) { r.message = parseError; return r; }
#if IMOW_LISTEN_ONLY
  (void)req;
  r.http = 403; r.message = "mode écoute seule : la passerelle n'émet rien";
  return r;
#else
  Guard g;
  imow::CmdStatus s = session.cmdSetting(req, millis());
  r = fromStatus(s);
  if (s == imow::CMD_OK) r.message = "écriture mise en file : résultat dans l'état du réglage";
  else if (s == imow::CMD_DISABLED) r.message = "écriture des réglages désactivée à la compilation (IMOW_ENABLE_SETTINGS_WRITE 0)";
  else if (s == imow::CMD_BUSY) r.message = "une écriture de réglage est déjà en cours";
  else if (s == imow::CMD_BAD_ARG) r.message = session.lastSettingError();
  return r;
#endif
}

CmdResult appSettingJson(const char* json) {
  static imow::setting::Request req;                 // boucle Arduino seulement : pas de concurrence
  const char* err = imow::setting::parseRequest(json, req);
  return submitSetting(err, req);
}

CmdResult appSettingText(const char* key, const char* text) {
  static imow::setting::Request req;
  const char* err = imow::setting::parseSimple(key, text, req);
  if (!err) {
    const imow::setting::Def* d = imow::setting::find(req.id);
    if (d && d->confirm) err = "réglage sensible : modifiable depuis la page web seulement";
  }
  return submitSetting(err, req);
}

// ---------------------------------------------------------------------------
//  Setup / Loop
// ---------------------------------------------------------------------------
void setup() {
  Serial.setTxBufferSize(4096);    // le journal ne doit pas ralentir la tâche du bus
  Serial.begin(115200);
  delay(300);
  g_lock = xSemaphoreCreateMutex();
  appLogBegin();

  appLog("=== Passerelle iMOW %s === (cause du démarrage : %d)", IMOW_FW_VERSION, (int)esp_reset_reason());
  appLog("lien COM : UART%d, %d bauds 8N1, RX = GPIO%d (broche 3 de la nappe), TX = GPIO%d (broche 4)",
         (int)IMOW_UART_NUM, (int)IMOW_UART_BAUD, (int)IMOW_UART_RX_PIN, (int)IMOW_UART_TX_PIN);

#if IMOW_LISTEN_ONLY
  appLog("MODE ÉCOUTE SEULE : la passerelle n'émet RIEN sur le bus (IMOW_LISTEN_ONLY 1)");
  com.onFrame([](const imow::Frame& f) {
    // La ligne RX entend normalement la tondeuse (60 10). Si elle entend le
    // module (10 60), les deux fils sont croisés : on le signale tel quel.
    if (f.dest == imow::ADDR_MOWER && f.src == imow::ADDR_MODULE) {
      static bool warned = false;
      if (!warned) {
        warned = true;
        appLog("ATTENTION : GPIO%d (RX) entend le MODULE (trames 10 60) et non la tondeuse : broches 3 et 4 inversées ?",
               (int)IMOW_UART_RX_PIN);
      }
      tracker.onModuleFrame(f, millis());
    } else {
      tracker.onMowerFrame(f, millis());
    }
  });
  com.onChecksumError([]() { tracker.onChecksumError(false); });
  com.begin(ComSerial, IMOW_UART_BAUD, IMOW_UART_RX_PIN, -1);
  #if IMOW_LISTEN_MODULE_LINE
  appLog("écoute aussi la ligne du module d'origine sur GPIO%d (en entrée), UART%d",
         (int)IMOW_UART_TX_PIN, (int)IMOW_LISTEN_UART_NUM);
  comB.onFrame([](const imow::Frame& f) {
    if (f.dest == imow::ADDR_MODULE && f.src == imow::ADDR_MOWER) {
      static bool warned = false;
      if (!warned) {
        warned = true;
        appLog("ATTENTION : GPIO%d (TX) entend la TONDEUSE (trames 60 10) et non le module : broches 3 et 4 inversées ?",
               (int)IMOW_UART_TX_PIN);
      }
      tracker.onMowerFrame(f, millis());
    } else {
      tracker.onModuleFrame(f, millis());
    }
  });
  comB.onChecksumError([]() { tracker.onChecksumError(true); });
  comB.begin(ModSerial, IMOW_UART_BAUD, IMOW_UART_TX_PIN, -1);
  #endif
#else
  appLog("mode actif : la passerelle mène la session (module d'origine DÉBRANCHÉ)");
  appLog("actions 0x51 : retour base %s, démarrage de tonte %s",
         IMOW_ENABLE_ACTIONS ? "AUTORISÉ" : "désactivé",
         (IMOW_ENABLE_ACTIONS && IMOW_ENABLE_START_MOW) ? "AUTORISÉ (LAMES)" : "désactivé");
  appLog("écriture des réglages (0x21 / 0x29, liste blanche) : %s",
         IMOW_SETTINGS_WRITE_ACTIVE ? "AUTORISÉE" : "désactivée (lecture seule)");
  // Bloc d'identité : repris de imow_identity.h, dans l'ordre du fichier.
  size_t n = imow::identity::BLOCK_COUNT;
  if (n > sizeof(identFields) / sizeof(identFields[0])) n = sizeof(identFields) / sizeof(identFields[0]);
  for (size_t i = 0; i < n; i++) {
    identFields[i].index = imow::identity::BLOCK[i].index;
    identFields[i].data  = imow::identity::BLOCK[i].data;
    identFields[i].len   = imow::identity::BLOCK[i].len;
  }
  session.setIdentity(identFields, n);
  com.onFrame([](const imow::Frame& f) { session.onFrame(f, millis()); });
  com.onChecksumError([]() { session.onChecksumError(millis()); });
  com.begin(ComSerial, IMOW_UART_BAUD, IMOW_UART_RX_PIN, IMOW_UART_TX_PIN);
  #if IMOW_GPS_ACTIVE
  gpsBegin();                      // quelques secondes : la session ne démarre qu'ensuite
  #else
  appLog("GPS : désactivé (IMOW_ENABLE_GPS 0), le bloc 0x6100-0x6106 n'est pas écrit");
  #endif
#endif

  netBegin();
  webBegin();

  // Priorité au-dessus de la boucle Arduino (1) : le bus passe avant le réseau.
  xTaskCreate(comTask, "imow-com", 8192, nullptr, 3, nullptr);
}

void loop() {
  netLoop();
  webLoop();
  otaLoop();
  logUdpLoop();
  rtcLoop();
  delay(2);
}
