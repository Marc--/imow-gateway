// ============================================================================
//  Interface web : la page webui/index.html (embarquée, compressée) et l'API
//  décrite dans ../webui/README.md.
//
//    GET  /            la page
//    GET  /api/state   état complet (JSON)
//    GET  /api/log     journal depuis ?since=<position> (texte, en-tête X-Log-Next)
//    GET  /log.txt     tout le journal en mémoire (pour l'envoyer à quelqu'un)
//    POST /api/cmd       { "cmd": "go_home" | "start_mow" | "reopen" | "log" }
//    POST /api/settings  { "key": "rain", "value": 3 } : écriture d'un réglage de la liste
//                        blanche (imow_settings.h), si IMOW_ENABLE_SETTINGS_WRITE vaut 1
//    POST /api/config    refusé (ancien point d'entrée) : utiliser /api/settings
//
//  Réseau local uniquement, sans authentification. Le code PIN n'existe dans
//  aucune réponse (il n'est ni lu ni stocké) et il est masqué dans le journal.
// ============================================================================
#include "app.h"

#if IMOW_ENABLE_WEB
#include <WiFi.h>
#include <WebServer.h>
#include "webui_page.h"          // généré par scripts/embed_webui.py depuis webui/index.html

static WebServer   s_server(80);
static AppSnapshot s_snap;
static char        s_json[12288];
static char        s_chunk[4096];

static void noCache() { s_server.sendHeader("Cache-Control", "no-store"); }

static void sendJsonResult(int code, bool ok, const char* message) {
  char out[256];
  // message : texte fixe du firmware, sans guillemet ni antislash.
  snprintf(out, sizeof(out), "{\"ok\":%s,\"message\":\"%s\"}", ok ? "true" : "false", message);
  noCache();
  s_server.send(code, "application/json; charset=utf-8", out);
}

static void handleRoot() {
  s_server.sendHeader("Content-Encoding", "gzip");
  s_server.sendHeader("Cache-Control", "no-cache");
  s_server.send_P(200, "text/html; charset=utf-8", (PGM_P)WEBUI_PAGE_GZ, WEBUI_PAGE_GZ_LEN);
}

static void handleState() {
  appSnapshot(s_snap);
  imow::NetInfo net;
  static char ip[20];
  net.wifi = (WiFi.status() == WL_CONNECTED);
  net.rssiDbm = net.wifi ? (int)WiFi.RSSI() : -100;
  net.mqtt = netMqttConnected();
  net.uptimeS = (uint32_t)(millis() / 1000u);
  net.name = IMOW_DEVICE_NAME;
  strncpy(ip, WiFi.localIP().toString().c_str(), sizeof(ip) - 1);
  ip[sizeof(ip) - 1] = 0;
  net.ip = ip;
  size_t n = imow::buildStateJson(s_json, sizeof(s_json), s_snap.mower, s_snap.diag, s_snap.gps,
                                  net, appBuildInfo(s_snap.frameLog), millis(), &s_snap.settings);
  if (n == 0) { sendJsonResult(500, false, "document trop long"); return; }
  noCache();
  s_server.send(200, "application/json; charset=utf-8", s_json);
}

static void handleLog() {
  uint32_t since = 0;
  if (s_server.hasArg("since")) since = (uint32_t)strtoul(s_server.arg("since").c_str(), nullptr, 10);
  uint32_t next = since;
  appLogRead(since, s_chunk, sizeof(s_chunk), next);
  char t[16];
  snprintf(t, sizeof(t), "%lu", (unsigned long)next);
  s_server.sendHeader("X-Log-Next", t);
  noCache();
  s_server.send(200, "text/plain; charset=utf-8", s_chunk);
}

static void handleLogTxt() {
  noCache();
  s_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  s_server.send(200, "text/plain; charset=utf-8", "");
  uint32_t pos = 0, next = 0;
  for (int guard = 0; guard < 64; guard++) {         // 64 × 4 Ko couvrent largement le journal
    size_t n = appLogRead(pos, s_chunk, sizeof(s_chunk), next);
    if (n) s_server.sendContent(s_chunk, n);
    if (next == pos) break;
    pos = next;
    if (pos >= appLogHead()) break;
  }
  s_server.sendContent("");                          // fin du transfert par morceaux
}

// Extraction minimale dans le corps JSON : "clef":"texte" et "clef":nombre.
static bool jsonString(const String& body, const char* key, char* out, size_t cap) {
  String pat = String("\"") + key + "\"";
  int k = body.indexOf(pat);
  if (k < 0) return false;
  int colon = body.indexOf(':', k + (int)pat.length());
  if (colon < 0) return false;
  int q1 = body.indexOf('"', colon + 1);
  if (q1 < 0) return false;
  int q2 = body.indexOf('"', q1 + 1);
  if (q2 < 0) return false;
  size_t n = (size_t)(q2 - q1 - 1);
  if (n >= cap) n = cap - 1;
  memcpy(out, body.c_str() + q1 + 1, n);
  out[n] = 0;
  return true;
}
static long jsonNumber(const String& body, const char* key, long dflt) {
  String pat = String("\"") + key + "\"";
  int k = body.indexOf(pat);
  if (k < 0) return dflt;
  int colon = body.indexOf(':', k + (int)pat.length());
  if (colon < 0) return dflt;
  const char* p = body.c_str() + colon + 1;
  while (*p == ' ') p++;
  if (!((*p >= '0' && *p <= '9') || *p == '-')) return dflt;
  return strtol(p, nullptr, 10);
}

static void handleCmd() {
  // Exiger du JSON : une page web tierce ne peut pas poster ce type de contenu
  // vers la passerelle sans que le navigateur demande d'abord la permission.
  if (s_server.header("Content-Type").indexOf("application/json") < 0) {
    sendJsonResult(415, false, "Content-Type application/json requis");
    return;
  }
  String body = s_server.arg("plain");
  char cmd[24];
  if (!jsonString(body, "cmd", cmd, sizeof(cmd))) { sendJsonResult(400, false, "champ cmd absent"); return; }
  CmdResult r = appCommand(cmd, jsonNumber(body, "minutes", -1), jsonNumber(body, "point", -1),
                           jsonNumber(body, "level", -1));
  appLog("web : commande « %s » -> %s", cmd, r.message);
  sendJsonResult(r.http, r.ok, r.message);
}

// Écriture d'un réglage. Même exigence que /api/cmd : du JSON, pour qu'une page
// tierce ne puisse pas poster vers la passerelle à l'insu de l'utilisateur.
static void handleSettings() {
  if (s_server.header("Content-Type").indexOf("application/json") < 0) {
    sendJsonResult(415, false, "Content-Type application/json requis");
    return;
  }
  String body = s_server.arg("plain");
  if (body.length() > 4096) { sendJsonResult(413, false, "demande trop longue"); return; }
  CmdResult r = appSettingJson(body.c_str());
  char key[24] = "?";
  jsonString(body, "key", key, sizeof(key));
  appLog("web : réglage « %s » -> %s", key, r.message);
  sendJsonResult(r.http, r.ok, r.message);
}

static void handleConfig() {
  sendJsonResult(403, false, "point d'entrée abandonné : les réglages s'écrivent par POST /api/settings");
}

void webBegin() {
  static const char* HEADERS[] = { "Content-Type" };
  s_server.collectHeaders(HEADERS, 1);
  s_server.on("/", HTTP_GET, handleRoot);
  s_server.on("/index.html", HTTP_GET, handleRoot);
  s_server.on("/api/state", HTTP_GET, handleState);
  s_server.on("/api/log", HTTP_GET, handleLog);
  s_server.on("/log.txt", HTTP_GET, handleLogTxt);
  s_server.on("/api/cmd", HTTP_POST, handleCmd);
  s_server.on("/api/settings", HTTP_POST, handleSettings);
  s_server.on("/api/config", HTTP_POST, handleConfig);
  s_server.onNotFound([]() { s_server.send(404, "text/plain; charset=utf-8", "introuvable"); });
  s_server.begin();
}

void webLoop() { s_server.handleClient(); }

#else
void webBegin() {}
void webLoop() {}
#endif
