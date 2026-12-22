// Décodage NMEA (GGA, RMC, VTG) et bloc GPS 0x6100–0x6106. Voir gps_nmea.h.
#include "gps_nmea.h"
#include "imow_params.h"
#include "imow_proto.h"
#include <string.h>

namespace imow {

static bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Lit un nombre décimal non signé « 123.456 » et le renvoie multiplié par
// 10^decimals (chiffres en trop tronqués). false si le champ est vide ou invalide.
static bool parseScaled(const char* s, int decimals, int64_t& out) {
  if (!s || !*s) return false;
  bool neg = false;
  if (*s == '-') { neg = true; s++; }
  else if (*s == '+') s++;
  if (!isDigit(*s) && *s != '.') return false;
  int64_t v = 0;
  int ndig = 0;
  while (isDigit(*s)) { v = v * 10 + (*s - '0'); s++; if (++ndig > 15) return false; }
  int frac = 0;
  if (*s == '.') {
    s++;
    while (isDigit(*s)) {
      if (frac < decimals) { v = v * 10 + (*s - '0'); frac++; }
      s++;
    }
  }
  if (*s != 0) return false;
  while (frac < decimals) { v *= 10; frac++; }
  out = neg ? -v : v;
  return true;
}

bool nmeaCoordE7(const char* field, char hemi, int32_t& out) {
  if (!field) return false;
  const char* dot = strchr(field, '.');
  size_t intLen = dot ? (size_t)(dot - field) : strlen(field);
  if (intLen < 3 || intLen > 5) return false;        // ddmm ou dddmm
  size_t degLen = intLen - 2;
  int32_t deg = 0;
  for (size_t i = 0; i < degLen; i++) {
    if (!isDigit(field[i])) return false;
    deg = deg * 10 + (field[i] - '0');
  }
  int64_t minE7 = 0;                                  // minutes × 1e7
  if (!parseScaled(field + degLen, 7, minE7) || minE7 < 0) return false;
  if (minE7 >= 60LL * 10000000LL || deg > 180) return false;
  int64_t e7 = (int64_t)deg * 10000000LL + (minE7 + 30) / 60;   // arrondi au plus proche
  if (hemi == 'S' || hemi == 'W') e7 = -e7;
  else if (hemi != 'N' && hemi != 'E') return false;
  out = (int32_t)e7;
  return true;
}

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool nmeaParseLine(const char* line, GpsData& g, uint32_t nowMs) {
  if (!line || line[0] != '$') return false;
  const char* star = strchr(line, '*');
  if (!star || hexVal(star[1]) < 0 || hexVal(star[2]) < 0) return false;
  uint8_t sum = 0;
  for (const char* p = line + 1; p < star; p++) sum ^= (uint8_t)*p;
  if (sum != (uint8_t)(hexVal(star[1]) * 16 + hexVal(star[2]))) { g.badChecksum++; return false; }

  // Copie du corps (entre '$' et '*') puis découpage sur les virgules (champs vides conservés).
  char buf[128];
  size_t n = (size_t)(star - (line + 1));
  if (n >= sizeof(buf)) return false;
  memcpy(buf, line + 1, n);
  buf[n] = 0;
  const char* f[24];
  int nf = 0;
  f[nf++] = buf;
  for (size_t i = 0; i < n && nf < 24; i++) {
    if (buf[i] == ',') { buf[i] = 0; f[nf++] = buf + i + 1; }
  }
  if (strlen(f[0]) != 5) return false;                // « GNGGA », « GPRMC »…
  const char* type = f[0] + 2;
  g.sentences++;

  if (strcmp(type, "GGA") == 0 && nf >= 10) {
    int64_t q = 0, sats = 0, alt = 0, hdop = 0;
    g.ggaSeen = true;
    g.lastGgaMs = nowMs;
    g.fixQuality = (parseScaled(f[6], 0, q) && q > 0 && q < 256) ? (uint8_t)q : 0;
    g.sats = (parseScaled(f[7], 0, sats) && sats >= 0 && sats < 256) ? (uint8_t)sats : 0;
    if (parseScaled(f[8], 2, hdop) && hdop >= 0 && hdop < 65536) g.hdop100 = (uint16_t)hdop;
    if (g.fixQuality != 0) {
      int32_t lat = 0, lon = 0;
      if (nmeaCoordE7(f[2], f[3][0], lat) && nmeaCoordE7(f[4], f[5][0], lon)) {
        g.latE7 = lat;
        g.lonE7 = lon;
      } else {
        g.fixQuality = 0;                             // position illisible : pas de fix
      }
      if (parseScaled(f[9], 2, alt) && alt > -100000000LL && alt < 100000000LL) g.altCm = (int32_t)alt;
    }
    return true;
  }

  if (strcmp(type, "RMC") == 0 && nf >= 9) {
    // champ 2 : A = valide ; 7 : vitesse en nœuds ; 8 : cap vrai en degrés (vide à l'arrêt)
    g.motionSeen = true;
    g.lastMotionMs = nowMs;
    int64_t mkn = 0, c10 = 0;
    if (f[2][0] == 'A' && parseScaled(f[7], 3, mkn) && mkn >= 0)
      g.speedMmS = (uint32_t)((mkn * 514444LL + 500000LL) / 1000000LL);   // 1 nœud = 0,514444 m/s
    else
      g.speedMmS = 0;
    g.course10 = (f[2][0] == 'A' && parseScaled(f[8], 1, c10) && c10 >= 0 && c10 < 3600) ? (uint16_t)c10 : 0;
    return true;
  }

  if (strcmp(type, "VTG") == 0 && nf >= 8) {
    // champ 1 : cap vrai en degrés ; champ 7 : vitesse en km/h (source du module d'origine)
    g.motionSeen = true;
    g.lastMotionMs = nowMs;
    int64_t mkmh = 0, c10 = 0;
    g.speedMmS = (parseScaled(f[7], 3, mkmh) && mkmh >= 0) ? (uint32_t)((mkmh * 10 + 18) / 36) : 0; // km/h -> mm/s
    g.course10 = (parseScaled(f[1], 1, c10) && c10 >= 0 && c10 < 3600) ? (uint16_t)c10 : 0;
    return true;
  }
  return true;                                        // autre phrase valide : ignorée
}

bool NmeaAssembler::feed(char c, GpsData& g, uint32_t nowMs) {
  if (c == '$') { _len = 0; _line[_len++] = c; return false; }   // début de phrase (resynchronise)
  if (_len == 0) return false;                                   // hors phrase (octets UBX, bruit)
  if (c == '\r' || c == '\n') {
    _line[_len] = 0;
    _len = 0;
    return nmeaParseLine(_line, g, nowMs);
  }
  if (_len >= sizeof(_line) - 1) { _len = 0; return false; }     // trop long : abandon
  _line[_len++] = c;
  return false;
}

int16_t speedToQ12(uint32_t mmPerS) {
  uint64_t q = ((uint64_t)mmPerS * 4096u + 500u) / 1000u;
  return q > 32767u ? (int16_t)32767 : (int16_t)q;
}

GpsBlock makeGpsBlock(const GpsData& g, uint32_t nowMs, uint32_t staleMs) {
  GpsBlock b;
  bool ggaFresh = g.ggaSeen && (uint32_t)(nowMs - g.lastGgaMs) <= staleMs;
  b.ok  = ggaFresh ? 1 : 0;
  b.fix = ggaFresh && g.fixQuality != 0;
  if (!b.fix) return b;                               // sans fix : tout à 0 (observé sur le bus)

  b.sats  = g.sats;
  b.latE7 = g.latE7;
  b.lonE7 = g.lonE7;
  int32_t m = g.altCm / 100;                          // tronqué, comme le module d'origine
  b.altM = m > 32767 ? (int16_t)32767 : m < -32768 ? (int16_t)-32768 : (int16_t)m;
  bool motionFresh = g.motionSeen && (uint32_t)(nowMs - g.lastMotionMs) <= staleMs;
  if (motionFresh) {
    b.course10 = (int16_t)g.course10;
    b.speedQ12 = speedToQ12(g.speedMmS);
  }
  return b;
}

size_t gpsBlockValue(const GpsBlock& b, uint16_t index, uint8_t out[4]) {
  switch (index) {
    case param::GPS_SATS:   out[0] = b.sats;                      return 1;
    case param::GPS_LAT:    wrU32(out, (uint32_t)b.latE7);        return 4;
    case param::GPS_LON:    wrU32(out, (uint32_t)b.lonE7);        return 4;
    case param::GPS_COURSE: wrU16(out, (uint16_t)b.course10);     return 2;
    case param::GPS_SPEED:  wrU16(out, (uint16_t)b.speedQ12);     return 2;
    case param::GPS_OK:     out[0] = b.ok;                        return 1;
    case param::GPS_ALT:    wrU16(out, (uint16_t)b.altM);         return 2;
    default: return 0;
  }
}

} // namespace imow
