// Décodage des index connus. Voir imow_decode.h et ../../re/PARAM-TABLE.md.
#include "imow_decode.h"
#include "imow_params.h"
#include "imow_proto.h"
#include <string.h>

namespace imow {

static void rd4x16(const uint8_t* v, uint16_t out[4]) {
  for (int i = 0; i < 4; i++) out[i] = rdU16(v + 2 * i);
}

bool applyValue(uint8_t region, uint16_t index, const uint8_t* v, size_t len, MowerData& m) {
  using namespace param;
  if (len == 0 || len != sizeOf(region, index)) return false;

  if (region == SVC_READ_PARAM) {
    switch (index) {
      case STATE:         m.state = rdU16(v);        m.seen |= MowerData::S_STATE;   return true;
      case BATTERY:       m.battery = rdU16(v);      m.seen |= MowerData::S_BATTERY; return true;
      case RTC:           m.rtc = rdU32(v);          m.seen |= MowerData::S_RTC;     return true;
      case NEXT_START:    m.nextStart = rdU32(v);    m.seen |= MowerData::S_NEXT;    return true;
      case AUTO_OFF:      m.autoOff = rdU16(v);      m.seen |= MowerData::S_AUTO;    return true;
      case WEEK_MINUTES:  m.weekMinutes = rdU16(v);  m.seen |= MowerData::S_WEEKMIN; return true;
      case UPTIME_MS:     m.uptimeMs = rdU32(v);     m.seen |= MowerData::S_UPTIME;  return true;
      case MOW_STARTS:    m.mowStarts = rdU32(v);    m.seen |= MowerData::S_STARTS;  return true;
      case BLADE_SECONDS: m.bladeSeconds = rdU32(v); m.seen |= MowerData::S_BLADE;   return true;
      default: return false;
    }
  }
  if (region == SVC_READ_BLOCK) {
    switch (index) {
      case AUTO_OFF_DUP:  m.autoOffDup = rdU16(v);   m.seen |= MowerData::S_AUTO_DUP; return true;
      case SECURITY:      m.security = rdU16(v);     m.seen |= MowerData::S_SECURITY; return true;
      case INSTALL_FLAGS: m.installFlags = rdU16(v); m.seen |= MowerData::S_INSTALL;  return true;
      case EDGE_PER_WEEK: m.edgePerWeek = rdU16(v);  m.seen |= MowerData::S_EDGE;     return true;
      case RAIN_SENSOR:   m.rain = rdU16(v);         m.seen |= MowerData::S_RAIN;     return true;
      case ENERGY_MODE:   m.energy = v[0];           m.seen |= MowerData::S_ENERGY;   return true;
      case PLAN_TYPE:     m.planType = rdU16(v);     m.seen |= MowerData::S_PLANTYPE; return true;
      case CORRIDOR:      m.corridor = rdU16(v);     m.seen |= MowerData::S_CORRIDOR; return true;
      case GPS_PROTECT:   m.gpsProtect = v[0];       m.seen |= MowerData::S_GPSPROT;  return true;
      case SP_DISTANCE:   rd4x16(v, m.spDistance);   m.seen |= MowerData::S_SPDIST;   return true;
      case SP_FREQUENCY:  rd4x16(v, m.spFrequency);  m.seen |= MowerData::S_SPFREQ;   return true;
      case SP_RADIUS:     rd4x16(v, m.spRadius);     m.seen |= MowerData::S_SPRAD;    return true;
      case ZONE_LON_MAX:  m.zoneLonMax = (int32_t)rdU32(v); m.seen |= MowerData::S_ZLONMAX; return true;
      case ZONE_LON_MIN:  m.zoneLonMin = (int32_t)rdU32(v); m.seen |= MowerData::S_ZLONMIN; return true;
      case ZONE_LAT_MAX:  m.zoneLatMax = (int32_t)rdU32(v); m.seen |= MowerData::S_ZLATMAX; return true;
      case ZONE_LAT_MIN:  m.zoneLatMin = (int32_t)rdU32(v); m.seen |= MowerData::S_ZLATMIN; return true;
      case WEEK_PLAN:     memcpy(m.plan, v, sizeof(m.plan)); m.seen |= MowerData::S_PLAN;   return true;
      // PIN_CODE (0x3000) : volontairement absent.
      default: return false;
    }
  }
  return false;
}

size_t expectedLength(uint8_t region, const uint16_t* idx, size_t n) {
  size_t total = 0;
  for (size_t i = 0; i < n; i++) {
    uint8_t s = param::sizeOf(region, idx[i]);
    if (s == 0) return 0;
    total += s;
  }
  return total;
}

int offsetInResponse(uint8_t region, const uint16_t* idx, size_t n, uint16_t target) {
  size_t off = 0;
  for (size_t i = 0; i < n; i++) {
    uint8_t s = param::sizeOf(region, idx[i]);
    if (s == 0) return -1;
    if (idx[i] == target) return (int)off;
    off += s;
  }
  return -1;
}

int splitResponse(uint8_t region, const uint16_t* idx, size_t n,
                  const uint8_t* payload, size_t len, MowerData& m) {
  size_t want = expectedLength(region, idx, n);
  if (want == 0 || want != len) return -1;
  size_t off = 0;
  int decoded = 0;
  for (size_t i = 0; i < n; i++) {
    uint8_t s = param::sizeOf(region, idx[i]);
    if (applyValue(region, idx[i], payload + off, s, m)) decoded++;
    off += s;
  }
  return decoded;
}

// --- libellés -------------------------------------------------------------

const char* stateKey(uint16_t raw) {
  switch (raw) {
    case 0: return "idle";
    case 1: return "stopped";
    case 5: return "mowing";
    case 6:
    case 7: return "docked";
    default: return "unknown";
  }
}

const char* stateLabel(uint16_t raw) {
  switch (raw) {
    case 0: return "Au repos hors station";
    case 1: return "Arrêtée (STOP ou blocage)";
    case 5: return "En tonte ou en déplacement";
    case 6:
    case 7: return "En station";
    default: return "État inconnu";
  }
}

const char* securityLevel(uint16_t v) {
  switch (v & SEC_LEVEL_MASK) {
    case 0x0000: return "Aucune";
    case 0x04D0: return "Faible";
    case 0x06E0: return "Moyenne";
    case 0x07F0: return "Élevée";
    default:     return "Personnalisé";
  }
}

const char* energyLabel(uint8_t v)    { return v == 0 ? "ECO" : v == 1 ? "Standard" : "?"; }
const char* planTypeLabel(uint16_t v) { return v == 0 ? "Standard" : v == 1 ? "Dynamique" : "?"; }
const char* corridorLabel(uint16_t v) { return v == 0 ? "OFF" : v == 1 ? "Étroit" : v == 2 ? "Large" : "?"; }

// --- horloge --------------------------------------------------------------

CivilTime civilFrom2000(uint32_t secs) {
  CivilTime t;
  uint32_t days = secs / 86400u;
  uint32_t rem  = secs % 86400u;
  t.hour   = (uint8_t)(rem / 3600u);
  t.minute = (uint8_t)((rem % 3600u) / 60u);
  t.second = (uint8_t)(rem % 60u);
  t.weekday = (uint8_t)((days + 5u) % 7u);        // le 2000-01-01 est un samedi (5 si lundi = 0)

  // Jours depuis 1970-01-01 -> date civile (algorithme de H. Hinnant, années >= 1970).
  uint32_t z   = days + 10957u + 719468u;         // 10957 jours entre 1970-01-01 et 2000-01-01
  uint32_t era = z / 146097u;
  uint32_t doe = z - era * 146097u;                                   // [0, 146096]
  uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u; // [0, 399]
  uint32_t y   = yoe + era * 400u;
  uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);          // [0, 365]
  uint32_t mp  = (5u * doy + 2u) / 153u;                              // [0, 11]
  t.day   = (uint8_t)(doy - (153u * mp + 2u) / 5u + 1u);
  t.month = (uint8_t)(mp < 10u ? mp + 3u : mp - 9u);
  t.year  = (uint16_t)(y + (t.month <= 2 ? 1u : 0u));
  return t;
}

static void put2(char* o, unsigned v) { o[0] = (char)('0' + (v / 10) % 10); o[1] = (char)('0' + v % 10); }

void formatClock(uint32_t secs, char* out) {
  CivilTime t = civilFrom2000(secs);
  out[0] = (char)('0' + (t.year / 1000) % 10);
  out[1] = (char)('0' + (t.year / 100) % 10);
  out[2] = (char)('0' + (t.year / 10) % 10);
  out[3] = (char)('0' + t.year % 10);
  out[4] = '-'; put2(out + 5, t.month);
  out[7] = '-'; put2(out + 8, t.day);
  out[10] = ' '; put2(out + 11, t.hour);
  out[13] = ':'; put2(out + 14, t.minute);
  out[16] = ':'; put2(out + 17, t.second);
  out[19] = 0;
}

// --- plan de tonte --------------------------------------------------------

PlanSlot planSlot(const MowerData& m, int day, int slot) {
  PlanSlot s = {0, 0, 0, 0};
  if (day < 0 || day >= PLAN_DAYS || slot < 0 || slot >= PLAN_SLOTS_PER_DAY) return s;
  const uint8_t* p = m.plan + day * 16 + slot * 4;
  s.start10 = p[0]; s.end10 = p[1]; s.flags = p[2]; s.reserved = p[3];
  return s;
}

void formatTime10(uint8_t t10, char* out) {
  unsigned minutes = (unsigned)t10 * 10u;
  put2(out, minutes / 60u);
  out[2] = ':';
  put2(out + 3, minutes % 60u);
  out[5] = 0;
}

} // namespace imow
