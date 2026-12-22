// ============================================================================
//  Récepteur GPS (u-blox NEO-M9N) : UART, détection du débit, configuration
//  UBX, trajet. Repris du banc ../../gps-test (essayé avec succès sur le M9N).
//  Le décodage NMEA et l'encodage du bloc 0x6100–0x6106 sont dans gps_nmea.cpp.
//
//  La position ne quitte la passerelle que vers la tondeuse (bus COM), le broker
//  MQTT local et la page web locale. Aucun service externe n'est contacté.
// ============================================================================
#include "app.h"
#include "gps_nmea.h"

#if IMOW_GPS_ACTIVE

static HardwareSerial      GpsSerial(GPS_UART_NUM);
static imow::NmeaAssembler s_asm;
static imow::GpsData       s_data;
static uint32_t            s_baud = GPS_BAUD;
static bool                s_started = false;
static imow::TrackPoint    s_track[APP_TRACK_MAX];
static size_t              s_trackCount = 0;
static uint32_t            s_trackT = 0;

// ---------------------------------------------------------------------------
//  Configuration u-blox (messages UBX-CFG en RAM, rejoués à chaque démarrage) :
//  sortie NMEA seule, GGA + RMC, cadence GPS_RATE_HZ, SBAS/EGNOS.
// ---------------------------------------------------------------------------
#if GPS_UBX_CONFIG
static void sendUBX(uint8_t cls, uint8_t id, const uint8_t* p, uint16_t len) {
  uint8_t h[6] = { 0xB5, 0x62, cls, id, (uint8_t)(len & 0xff), (uint8_t)(len >> 8) };
  uint8_t a = 0, b = 0;
  for (int i = 2; i < 6; i++) { a = (uint8_t)(a + h[i]); b = (uint8_t)(b + a); }
  for (uint16_t i = 0; i < len; i++) { a = (uint8_t)(a + p[i]); b = (uint8_t)(b + a); }
  GpsSerial.write(h, 6);
  if (len) GpsSerial.write(p, len);
  uint8_t ck[2] = { a, b };
  GpsSerial.write(ck, 2);
}
static void setNmeaRate(uint8_t nmeaId, uint8_t rate) {
  uint8_t p[3] = { 0xF0, nmeaId, rate };
  sendUBX(0x06, 0x01, p, 3);
}
// CFG-PRT : sur l'UART du récepteur, sortie NMEA seule (coupe un éventuel flot UBX).
static void setPortNmeaOut() {
  uint32_t br = s_baud;
  uint8_t p[20] = {
    0x01, 0x00, 0x00, 0x00,                 // portID = UART1, réservé, txReady
    0xD0, 0x08, 0x00, 0x00,                 // mode = 8N1
    (uint8_t)(br), (uint8_t)(br >> 8), (uint8_t)(br >> 16), (uint8_t)(br >> 24), // débit inchangé
    0x03, 0x00,                             // entrée : UBX + NMEA
    0x02, 0x00,                             // sortie : NMEA seul
    0x00, 0x00, 0x00, 0x00
  };
  sendUBX(0x06, 0x00, p, 20);
}
static void applyUbxConfig() {
  delay(600);                               // laisse le récepteur démarrer
  setPortNmeaOut(); delay(100);
  setNmeaRate(0x01, 0); setNmeaRate(0x02, 0);   // GLL, GSA coupées
  setNmeaRate(0x03, 0); setNmeaRate(0x05, 0);   // GSV, VTG coupées
  setNmeaRate(0x00, 1); setNmeaRate(0x04, 1);   // GGA, RMC actives
  uint16_t ms = (uint16_t)(1000 / (GPS_RATE_HZ > 0 ? GPS_RATE_HZ : 1));
  uint8_t rate[6] = { (uint8_t)(ms & 0xff), (uint8_t)(ms >> 8), 1, 0, 1, 0 };   // CFG-RATE
  sendUBX(0x06, 0x08, rate, 6);
  uint8_t sbas[8] = { 0x01, 0x03, 3, 0, 0, 0, 0, 0 };                           // CFG-SBAS
  sendUBX(0x06, 0x16, sbas, 8);
}
#endif

// ---------------------------------------------------------------------------
//  Détection du débit : on essaie chaque vitesse et on garde celle qui donne
//  de vraies trames (synchros UBX ou « $ » NMEA).
// ---------------------------------------------------------------------------
#if GPS_AUTOBAUD
static uint32_t autoBaud() {
  static const uint32_t BAUDS[] = { 38400, 9600, 115200, 57600, 230400 };
  uint32_t best = 0;
  int bestScore = 0;
  for (uint8_t i = 0; i < sizeof(BAUDS) / sizeof(BAUDS[0]); i++) {
    uint32_t b = BAUDS[i];
    GpsSerial.begin(b, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
    delay(120);
    while (GpsSerial.available()) GpsSerial.read();          // purge
    uint32_t t0 = millis();
    int ubx = 0, nmea = 0, prev = -1, n = 0;
    while (millis() - t0 < 1200) {                           // > 1 s : au moins une salve à 1 Hz
      while (GpsSerial.available()) {
        int c = GpsSerial.read();
        n++;
        if (prev == 0xB5 && c == 0x62) ubx++;
        if (prev == '$' && (c == 'G' || c == 'B')) nmea++;   // début de phrase « $G… »
        prev = c;
      }
      delay(2);
    }
    appLog("GPS : %6lu bauds -> %d octets, %d UBX, %d NMEA", (unsigned long)b, n, ubx, nmea);
    GpsSerial.end();
    int score = ubx * 4 + nmea * 4;
    if (score > bestScore) { bestScore = score; best = b; }
    if (score >= 8) break;                                   // trouvé : inutile d'essayer les autres
  }
  return bestScore > 0 ? best : 0;
}
#endif

void gpsBegin() {
  uint32_t baud = GPS_BAUD;
#if GPS_AUTOBAUD
  appLog("GPS : détection du débit (RX = GPIO%d, TX = GPIO%d)...", (int)GPS_RX_PIN, (int)GPS_TX_PIN);
  uint32_t d = autoBaud();
  if (d) { baud = d; appLog("GPS : récepteur détecté à %lu bauds", (unsigned long)baud); }
  else   appLog("GPS : AUCUN signal reconnu, repli sur %lu bauds (vérifier le câblage et l'alimentation)", (unsigned long)baud);
#endif
  s_baud = baud;
  GpsSerial.setRxBufferSize(1024);
  GpsSerial.begin(baud, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
#if GPS_UBX_CONFIG
  if (GPS_TX_PIN >= 0) applyUbxConfig();
#endif
  s_started = true;
}

void gpsPoll(uint32_t nowMs) {
  if (!s_started) return;
  int budget = 512;
  while (budget-- > 0 && GpsSerial.available() > 0) {
    int c = GpsSerial.read();
    if (c < 0) break;
    s_asm.feed((char)c, s_data, nowMs);
  }
  // Trajet : un point toutes les 5 s si la tondeuse a bougé de plus de ~2 m.
  if ((uint32_t)(nowMs - s_trackT) >= 5000u) {
    s_trackT = nowMs;
    imow::GpsBlock b = imow::makeGpsBlock(s_data, nowMs, IMOW_GPS_STALE_MS);
    if (b.fix) {
      bool moved = true;
      if (s_trackCount > 0) {
        long dLat = (long)b.latE7 - (long)s_track[s_trackCount - 1].latE7;
        long dLon = (long)b.lonE7 - (long)s_track[s_trackCount - 1].lonE7;
        if (dLat < 0) dLat = -dLat;
        if (dLon < 0) dLon = -dLon;
        moved = (dLat > 180 || dLon > 270);                  // 1e-7 ° : ~2 m en latitude, ~2 m en longitude aux latitudes moyennes
      }
      if (moved) {
        if (s_trackCount == APP_TRACK_MAX) {
          for (size_t i = 1; i < APP_TRACK_MAX; i++) s_track[i - 1] = s_track[i];
          s_trackCount--;
        }
        s_track[s_trackCount].latE7 = b.latE7;
        s_track[s_trackCount].lonE7 = b.lonE7;
        s_trackCount++;
      }
    }
  }
}

imow::GpsBlock gpsCurrentBlock(uint32_t nowMs) {
  return imow::makeGpsBlock(s_data, nowMs, IMOW_GPS_STALE_MS);
}

void gpsFillView(imow::GpsView& view, imow::TrackPoint* track, size_t cap, uint32_t nowMs) {
  view.started = s_started;
  view.baud = s_baud;
  view.data = s_data;
  view.block = imow::makeGpsBlock(s_data, nowMs, IMOW_GPS_STALE_MS);
  size_t n = s_trackCount < cap ? s_trackCount : cap;
  for (size_t i = 0; i < n; i++) track[i] = s_track[s_trackCount - n + i];
  view.track = track;
  view.trackCount = n;
}

#else  // --- firmware sans GPS (ou écoute seule) : rien n'est lu, rien n'est écrit ---

void gpsBegin() {}
void gpsPoll(uint32_t) {}
imow::GpsBlock gpsCurrentBlock(uint32_t) { return imow::GpsBlock(); }
void gpsFillView(imow::GpsView& view, imow::TrackPoint* track, size_t, uint32_t) {
  view = imow::GpsView();
  view.track = track;
  view.trackCount = 0;
}

#endif
