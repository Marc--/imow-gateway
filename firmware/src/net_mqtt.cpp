// ============================================================================
//  Wi-Fi, MQTT et Home Assistant Discovery.
//
//  Tout tourne dans la boucle Arduino : une connexion MQTT qui traîne ne peut
//  pas retarder le bus COM (tâche séparée). Le seul destinataire réseau est le
//  broker configuré (MQTT_HOST) ; aucun service externe n'est contacté.
//
//  Topics (MQTT_BASE = « imow » par défaut) :
//    imow/availability   online | offline (testament)
//    imow/state          état à plat, lu par les value_template de HA
//    imow/plan           plan de tonte + points de départ (attributs)
//    imow/gps            position (attributs du device_tracker)
//    imow/cmd            commandes : go_home | start_mow | reopen
//    imow/set/<clé>      écriture d'un réglage simple (auto, energy, plan_type, corridor,
//                        rain, edge_per_week, week_minutes), si IMOW_ENABLE_SETTINGS_WRITE
//                        vaut 1. Les réglages de sécurité, qui exigent une confirmation,
//                        ne passent que par la page web.
//  Le code PIN n'est publié nulle part : il n'est ni lu ni stocké.
// ============================================================================
#include "app.h"
#include "json_writer.h"
#include <WiFi.h>

#define T_AVAIL   MQTT_BASE "/availability"
#define T_STATE   MQTT_BASE "/state"
#define T_PLAN    MQTT_BASE "/plan"
#define T_GPS     MQTT_BASE "/gps"
#define T_CMD     MQTT_BASE "/cmd"
#define T_SET     MQTT_BASE "/set/"

// ---------------------------------------------------------------------------
//  Wi-Fi (sans attente bloquante)
// ---------------------------------------------------------------------------
static uint32_t s_wifiT = 0;
static bool     s_wifiWasUp = false;

static void wifiLoop() {
  bool up = (WiFi.status() == WL_CONNECTED);
  if (up && !s_wifiWasUp)
    appLog("Wi-Fi connecté : http://%s/ (%d dBm)", WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
  if (!up && s_wifiWasUp) appLog("Wi-Fi perdu");
  s_wifiWasUp = up;
  if (!up && (uint32_t)(millis() - s_wifiT) > 15000u) {      // nouvel essai toutes les 15 s
    s_wifiT = millis();
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

#if IMOW_ENABLE_MQTT
#include <PubSubClient.h>

static WiFiClient   s_wifiClient;
static PubSubClient s_mqtt(s_wifiClient);
static uint32_t     s_mqttT = 0;          // dernier essai de connexion
static uint32_t     s_pubT = 0;           // dernière publication périodique
static bool         s_forcePub = true;
static char         s_json[2048];         // document en cours de publication
static AppSnapshot  s_snap;
static uint32_t     s_planHash = 0;
static char         s_lastKey[16] = "";
static int          s_lastBattery = -2;
static int          s_lastOnline = -1;

static uint32_t fnv1a(const char* s, size_t n) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
  return h;
}

// Publication « au fil de l'eau » : pas de limite liée au tampon de PubSubClient.
static bool pub(const char* topic, const char* payload, size_t len, bool retained) {
  if (!s_mqtt.beginPublish(topic, (unsigned int)len, retained)) return false;
  size_t off = 0;
  while (off < len) {
    size_t n = len - off;
    if (n > 256) n = 256;
    s_mqtt.write((const uint8_t*)payload + off, n);
    off += n;
  }
  return s_mqtt.endPublish() != 0;
}

// ---------------------------------------------------------------------------
//  Home Assistant MQTT Discovery
// ---------------------------------------------------------------------------
struct HaEntity {
  const char* component;     // sensor | binary_sensor
  const char* id;            // identifiant d'objet (et suffixe de unique_id)
  const char* name;
  const char* key;           // champ de imow/state
  const char* unit;          // ou nullptr
  const char* deviceClass;   // ou nullptr
  const char* stateClass;    // ou nullptr
  const char* icon;          // ou nullptr
  bool        diagnostic;
};

static const HaEntity ENTITIES[] = {
  // --- existants (identifiants conservés) ---
  { "sensor", "state",          "État",                         "state",          nullptr, nullptr,    nullptr,            "mdi:robot-mower",        false },
  { "sensor", "battery",        "Batterie",                     "battery",        "%",     "battery",  "measurement",      nullptr,                  false },
  // --- valeurs décodées (re/PARAM-TABLE.md, « Signification observée sur le bus ») ---
  { "sensor", "state_raw",      "Code d'état (0x6020)",         "state_raw",      nullptr, nullptr,    nullptr,            "mdi:numeric",            true  },
  { "sensor", "clock",          "Horloge de la tondeuse",       "clock",          nullptr, nullptr,    nullptr,            "mdi:clock-outline",      false },
  { "sensor", "next_start",     "Prochain départ",              "next_start",     nullptr, nullptr,    nullptr,            "mdi:clock-start",        false },
  { "sensor", "week_minutes",   "Durée de tonte hebdomadaire",  "week_minutes",   "min",   "duration", nullptr,            nullptr,                  false },
  { "sensor", "rain",           "Capteur de pluie (0 à 4)",     "rain",           nullptr, nullptr,    nullptr,            "mdi:weather-rainy",      false },
  { "sensor", "energy",         "Mode énergie",                 "energy",         nullptr, nullptr,    nullptr,            "mdi:leaf",               false },
  { "sensor", "plan_type",      "Type de plan de tonte",        "plan_type",      nullptr, nullptr,    nullptr,            "mdi:calendar-clock",     false },
  { "sensor", "corridor",       "Corridor",                     "corridor",       nullptr, nullptr,    nullptr,            "mdi:arrow-split-vertical", false },
  { "sensor", "edge_per_week",  "Tonte du bord (par semaine)",  "edge_per_week",  nullptr, nullptr,    nullptr,            "mdi:border-outside",     false },
  { "sensor", "blade_hours",    "Usure des lames",              "blade_hours",    "h",     "duration", nullptr,            nullptr,                  false },
  { "sensor", "mow_starts",     "Départs de tonte",             "mow_starts",     nullptr, nullptr,    "total_increasing", "mdi:counter",            false },
  { "sensor", "security_level", "Niveau de sécurité",           "security_level", nullptr, nullptr,    nullptr,            "mdi:shield-lock",        false },
  { "sensor", "plan_slots",     "Plan de tonte (temps actifs)", "plan_slots",     nullptr, nullptr,    nullptr,            "mdi:calendar-week",      false },
  { "binary_sensor", "auto",           "Commande automatique", "auto",           nullptr, nullptr,        nullptr, "mdi:autorenew",     false },
  { "binary_sensor", "gps_protection", "Protection GPS",       "gps_protection", nullptr, nullptr,        nullptr, "mdi:map-marker-radius", false },
  { "binary_sensor", "annex_zone",     "Zone annexe active",   "annex_zone",     nullptr, nullptr,        nullptr, "mdi:vector-square", false },
  { "binary_sensor", "keypad_locked",  "Clavier bloqué",       "keypad_locked",  nullptr, nullptr,        nullptr, "mdi:keyboard-off",  false },
  { "binary_sensor", "signal_alarm",   "Signal alarme",        "signal_alarm",   nullptr, nullptr,        nullptr, "mdi:alarm-light",   false },
  { "binary_sensor", "signal_menu",    "Signal menu",          "signal_menu",    nullptr, nullptr,        nullptr, "mdi:volume-high",   false },
  { "binary_sensor", "signal_start",   "Signal de démarrage",  "signal_start",   nullptr, nullptr,        nullptr, "mdi:bell-ring",     false },
  // --- diagnostic du lien ---
  { "binary_sensor", "session", "Session COM",            "session",       nullptr, "connectivity", nullptr, nullptr,              true },
  { "sensor", "session_state",  "État de la session COM", "session_state", nullptr, nullptr,        nullptr, "mdi:lan-connect",    true },
  { "sensor", "crc_err",        "Erreurs de checksum",    "crc_err",       nullptr, nullptr,        nullptr, "mdi:alert-circle-outline", true },
  { "sensor", "timeouts",       "Requêtes sans réponse",  "timeouts",      nullptr, nullptr,        nullptr, "mdi:timer-off-outline",    true },
  { "sensor", "nacks",          "Refus de la tondeuse",   "nacks",         nullptr, nullptr,        nullptr, "mdi:close-octagon-outline", true },
};

static void haDevice(imow::JsonW& j) {
  j.beginObj("device");
  j.str("identifiers", "imow_gateway");
  j.str("name", "Tondeuse iMOW");
  j.str("manufacturer", "Passerelle ESP32 (remplacement C-Modul CM19)");
  j.str("model", "iMOW gateway");
  j.str("sw_version", IMOW_FW_VERSION);
  j.endObj();
}

static void haPublish(const char* component, const char* id, const imow::JsonW& j) {
  char topic[160];
  snprintf(topic, sizeof(topic), HA_DISCOVERY_PREFIX "/%s/imow/%s/config", component, id);
  if (j.ok()) pub(topic, j.c_str(), j.length(), true);
  else appLog("MQTT : document de découverte trop long (%s)", id);
}

static void haRemove(const char* component, const char* id) {
  char topic[160];
  snprintf(topic, sizeof(topic), HA_DISCOVERY_PREFIX "/%s/imow/%s/config", component, id);
  s_mqtt.publish(topic, "", true);                 // message vide retenu = entité supprimée
}

static void haButton(const char* id, const char* name, const char* payload, const char* icon, bool enabled) {
  if (!enabled) { haRemove("button", id); return; } // action non compilée : pas de bouton trompeur
  imow::JsonW j(s_json, sizeof(s_json));
  char uid[48];
  snprintf(uid, sizeof(uid), "imow_%s", id);
  j.beginObj();
  j.str("name", name);
  j.str("unique_id", uid);
  j.str("command_topic", T_CMD);
  j.str("payload_press", payload);
  j.str("availability_topic", T_AVAIL);
  j.str("icon", icon);
  haDevice(j);
  j.endObj();
  haPublish("button", id, j);
}

// Réglages modifiables exposés à Home Assistant (switch / select / number).
struct HaSetting {
  const char* component;     // switch | select | number
  const char* key;           // clé du réglage (imow_settings.h) = champ de imow/state = fin du topic imow/set/
  const char* name;
  const char* options[3];    // select : libellés, dans l'ordre des valeurs
  const char* unit;
  const char* icon;
};
static const HaSetting HA_SETTINGS[] = {
  { "switch", "auto",          "Commande automatique (réglage)", { nullptr, nullptr, nullptr },  nullptr, "mdi:autorenew" },
  { "select", "energy",        "Mode énergie (réglage)",         { "ECO", "Standard", nullptr }, nullptr, "mdi:leaf" },
  { "select", "plan_type",     "Type de plan (réglage)",         { "Standard", "Dynamique", nullptr }, nullptr, "mdi:calendar-clock" },
  { "select", "corridor",      "Corridor (réglage)",             { "OFF", "Étroit", "Large" },   nullptr, "mdi:arrow-split-vertical" },
  { "number", "rain",          "Capteur de pluie (réglage)",     { nullptr, nullptr, nullptr },  nullptr, "mdi:weather-rainy" },
  { "number", "edge_per_week", "Tonte du bord (réglage)",        { nullptr, nullptr, nullptr },  nullptr, "mdi:border-outside" },
  { "number", "week_minutes",  "Durée de tonte hebdomadaire (réglage)", { nullptr, nullptr, nullptr }, "min", "mdi:timer-outline" },
};

static void publishSettingsDiscovery() {
  char uid[48], tpl[200], topic[96];
  for (size_t i = 0; i < sizeof(HA_SETTINGS) / sizeof(HA_SETTINGS[0]); i++) {
    const HaSetting& e = HA_SETTINGS[i];
    snprintf(uid, sizeof(uid), "set_%s", e.key);
#if IMOW_SETTINGS_WRITE_ACTIVE
    const imow::setting::Def* d = imow::setting::findByKey(e.key);
    if (!d) continue;
    imow::JsonW j(s_json, sizeof(s_json));
    j.beginObj();
    j.str("name", e.name);
    char full[56];
    snprintf(full, sizeof(full), "imow_%s", uid);
    j.str("unique_id", full);
    snprintf(topic, sizeof(topic), T_SET "%s", e.key);
    j.str("command_topic", topic);
    j.str("state_topic", T_STATE);
    j.str("availability_topic", T_AVAIL);
    j.str("entity_category", "config");
    if (e.icon) j.str("icon", e.icon);
    if (strcmp(e.component, "switch") == 0) {
      snprintf(tpl, sizeof(tpl),
               "{%% set v = value_json.%s %%}{{ 'None' if v is none else ('1' if v else '0') }}", e.key);
      j.str("value_template", tpl);
      j.str("payload_on", "1");
      j.str("payload_off", "0");
      j.str("state_on", "1");
      j.str("state_off", "0");
    } else {
      snprintf(tpl, sizeof(tpl), "{{ value_json.%s }}", e.key);
      j.str("value_template", tpl);
      if (strcmp(e.component, "select") == 0) {
        j.beginArr("options");
        for (int k = 0; k < 3 && e.options[k]; k++) j.str(nullptr, e.options[k]);
        j.endArr();
      } else {
        j.num("min", d->minV);
        j.num("max", d->maxV);
        j.num("step", d->step);
        j.str("mode", "box");
        if (e.unit) j.str("unit_of_measurement", e.unit);
      }
    }
    haDevice(j);
    j.endObj();
    haPublish(e.component, uid, j);
#else
    (void)tpl; (void)topic;
    haRemove(e.component, uid);                      // option désactivée : pas d'entité trompeuse
#endif
  }
}

static void publishDiscovery() {
  char uid[48], tpl[160];

  haButton("start_mow", "Démarrer la tonte", "start_mow", "mdi:play",
           IMOW_ENABLE_ACTIONS && IMOW_ENABLE_START_MOW && !IMOW_LISTEN_ONLY);
  haButton("go_home", "Retour à la base", "go_home", "mdi:home-import-outline",
           IMOW_ENABLE_ACTIONS && !IMOW_LISTEN_ONLY);
  haRemove("button", "stop");                      // l'arrêt n'existe pas dans le protocole connu
  publishSettingsDiscovery();

  for (size_t i = 0; i < sizeof(ENTITIES) / sizeof(ENTITIES[0]); i++) {
    const HaEntity& e = ENTITIES[i];
    const bool binary = (strcmp(e.component, "binary_sensor") == 0);
    imow::JsonW j(s_json, sizeof(s_json));
    snprintf(uid, sizeof(uid), "imow_%s", e.id);
    // Une valeur pas encore lue est « null » dans imow/state : HA affiche alors « inconnu ».
    if (binary)
      snprintf(tpl, sizeof(tpl),
               "{%% set v = value_json.%s %%}{{ 'None' if v is none else ('ON' if v else 'OFF') }}", e.key);
    else
      snprintf(tpl, sizeof(tpl), "{{ value_json.%s }}", e.key);
    j.beginObj();
    j.str("name", e.name);
    j.str("unique_id", uid);
    j.str("state_topic", T_STATE);
    j.str("value_template", tpl);
    j.str("availability_topic", T_AVAIL);
    if (e.unit) j.str("unit_of_measurement", e.unit);
    if (e.deviceClass) j.str("device_class", e.deviceClass);
    if (e.stateClass) j.str("state_class", e.stateClass);
    if (e.icon) j.str("icon", e.icon);
    if (e.diagnostic) j.str("entity_category", "diagnostic");
    if (strcmp(e.id, "plan_slots") == 0) j.str("json_attributes_topic", T_PLAN);
    haDevice(j);
    j.endObj();
    haPublish(e.component, e.id, j);
  }

#if IMOW_GPS_ACTIVE
  {
    imow::JsonW j(s_json, sizeof(s_json));
    j.beginObj();
    j.str("name", "Position");
    j.str("unique_id", "imow_position");
    j.str("json_attributes_topic", T_GPS);         // latitude, longitude, gps_accuracy
    j.str("source_type", "gps");
    j.str("availability_topic", T_AVAIL);
    j.str("icon", "mdi:robot-mower");
    haDevice(j);
    j.endObj();
    haPublish("device_tracker", "position", j);
  }
  {
    imow::JsonW j(s_json, sizeof(s_json));
    j.beginObj();
    j.str("name", "Satellites GPS");
    j.str("unique_id", "imow_gps_sats");
    j.str("state_topic", T_GPS);
    j.str("value_template", "{{ value_json.sats }}");
    j.str("availability_topic", T_AVAIL);
    j.str("icon", "mdi:satellite-variant");
    j.str("entity_category", "diagnostic");
    haDevice(j);
    j.endObj();
    haPublish("sensor", "gps_sats", j);
  }
#else
  haRemove("device_tracker", "position");
  haRemove("sensor", "gps_sats");
#endif
  appLog("MQTT : découverte Home Assistant publiée");
}

// ---------------------------------------------------------------------------
//  Publication de l'état
// ---------------------------------------------------------------------------
static void publishAll(bool force) {
  appSnapshot(s_snap);
  const imow::BuildInfo b = appBuildInfo(s_snap.frameLog);
  const uint32_t now = millis();

  size_t n = imow::buildMqttState(s_json, sizeof(s_json), s_snap.mower, s_snap.diag, b, now);
  if (n) pub(T_STATE, s_json, n, true);

  // Plan de tonte et points de départ : seulement quand ils changent.
  n = imow::buildMqttPlan(s_json, sizeof(s_json), s_snap.mower);
  if (n) {
    uint32_t h = fnv1a(s_json, n);
    if (force || h != s_planHash) { pub(T_PLAN, s_json, n, true); s_planHash = h; }
  }
#if IMOW_GPS_ACTIVE
  n = imow::buildMqttGps(s_json, sizeof(s_json), s_snap.gps);
  if (n) pub(T_GPS, s_json, n, false);
#endif
}

// Vrai si l'état, la batterie ou la présence de la tondeuse ont changé.
static bool importantChange() {
  appSnapshot(s_snap);
  const uint32_t now = millis();
  bool online = s_snap.diag.state == imow::SS_UP ||
                (s_snap.diag.state == imow::SS_LISTEN && s_snap.diag.everRx &&
                 (uint32_t)(now - s_snap.diag.lastRxMs) < 3000u);
  const char* key = s_snap.mower.has(imow::MowerData::S_STATE) ? imow::stateKey(s_snap.mower.state) : "?";
  int batt = s_snap.mower.has(imow::MowerData::S_BATTERY) ? (int)s_snap.mower.battery : -1;
  bool changed = (int)online != s_lastOnline || batt != s_lastBattery || strcmp(key, s_lastKey) != 0;
  s_lastOnline = (int)online;
  s_lastBattery = batt;
  strncpy(s_lastKey, key, sizeof(s_lastKey) - 1);
  s_lastKey[sizeof(s_lastKey) - 1] = 0;
  return changed;
}

// ---------------------------------------------------------------------------
//  Commandes reçues (imow/cmd)
// ---------------------------------------------------------------------------
static void onMqttMessage(char* topic, uint8_t* data, unsigned int len) {
  char cmd[24];
  size_t n = len < sizeof(cmd) - 1 ? len : sizeof(cmd) - 1;
  memcpy(cmd, data, n);
  cmd[n] = 0;
  if (topic && strncmp(topic, T_SET, sizeof(T_SET) - 1) == 0) {     // imow/set/<clé> : réglage simple
    char key[24];
    strncpy(key, topic + sizeof(T_SET) - 1, sizeof(key) - 1);
    key[sizeof(key) - 1] = 0;
    CmdResult r = appSettingText(key, cmd);
    appLog("MQTT : réglage « %s » = « %s » -> %s", key, cmd, r.message);
    s_forcePub = true;
    return;
  }
  CmdResult r = appCommand(cmd, -1, -1, -1);
  appLog("MQTT : commande « %s » -> %s", cmd, r.message);
  s_forcePub = true;
}

static void mqttLoop() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (!s_mqtt.connected()) {
    if (s_mqttT != 0 && (uint32_t)(millis() - s_mqttT) < 10000u) return;   // un essai toutes les 10 s
    s_mqttT = millis() | 1u;
    const char* user = strlen(MQTT_USER) ? MQTT_USER : nullptr;
    const char* pass = strlen(MQTT_USER) ? MQTT_PASSWORD : nullptr;
    if (s_mqtt.connect(MQTT_CLIENT_ID, user, pass, T_AVAIL, 0, true, "offline")) {
      appLog("MQTT : connecté à %s:%d", MQTT_HOST, (int)MQTT_PORT);
      s_mqtt.publish(T_AVAIL, "online", true);
      s_mqtt.subscribe(T_CMD);
#if IMOW_SETTINGS_WRITE_ACTIVE
      s_mqtt.subscribe(T_SET "+");
#endif
      publishDiscovery();
      publishAll(true);
      s_pubT = millis();
      s_forcePub = false;
    } else {
      appLog("MQTT : échec de connexion à %s:%d (code %d)", MQTT_HOST, (int)MQTT_PORT, s_mqtt.state());
    }
    return;
  }
  s_mqtt.loop();
  static uint32_t checkT = 0;
  uint32_t now = millis();
  bool due = (uint32_t)(now - s_pubT) >= (uint32_t)IMOW_MQTT_PUBLISH_MS;
  if (!due && (uint32_t)(now - checkT) >= 500u) {            // changements d'état : publiés sans attendre
    checkT = now;
    if (importantChange()) s_forcePub = true;
  }
  if (due || s_forcePub) {
    s_forcePub = false;
    s_pubT = now;
    publishAll(false);
  }
}
#endif  // IMOW_ENABLE_MQTT

bool netMqttConnected() {
#if IMOW_ENABLE_MQTT
  return s_mqtt.connected();
#else
  return false;
#endif
}

void netBegin() {
  WiFi.persistent(false);
  WiFi.setHostname(IMOW_HOSTNAME);         // avant WiFi.mode() : sinon le nom par défaut « esp32-xxxxxx » est annoncé au DHCP
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);                    // interface web réactive
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  s_wifiT = millis();
  appLog("Wi-Fi : connexion à « %s »...", WIFI_SSID);
#if IMOW_ENABLE_MQTT
  s_mqtt.setServer(MQTT_HOST, MQTT_PORT);
  s_mqtt.setBufferSize(512);               // les publications passent au fil de l'eau, ce tampon ne sert qu'aux en-têtes et aux commandes
  s_mqtt.setSocketTimeout(3);
  s_mqtt.setCallback(onMqttMessage);
#endif
}

void netLoop() {
  wifiLoop();
#if IMOW_ENABLE_MQTT
  mqttLoop();
#endif
}
