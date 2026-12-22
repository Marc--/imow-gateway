// ============================================================================
//  Tests hors cible de la logique pure (aucun matériel, aucun Arduino).
//  Vecteurs : ../../../PROTOCOLE-UART-IMOW.md §2, ../../../re/ANALYSE-SEEDKEY.md,
//  ../../../re/PARAM-TABLE.md. Lancer avec run.sh.
//
//  La « tondeuse » est simulée (SimMower) : elle applique ce que la
//  documentation décrit (seed-key, réponses service|0x80, refus 7F xx 04,
//  tailles de la table). Elle ne prouve donc pas le comportement de la vraie
//  tondeuse : elle prouve que la passerelle fait ce que la documentation dit.
// ============================================================================
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <map>

#include "imow_proto.h"
#include "imow_params.h"
#include "imow_decode.h"
#include "imow_session.h"
#include "imow_settings.h"
#include "gps_nmea.h"
#include "json_writer.h"
#include "log_ring.h"
#include "state_json.h"

using namespace imow;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; \
  printf("ÉCHEC %s:%d : %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { g_checks++; long long _a = (long long)(a), _b = (long long)(b); if (_a != _b) { g_fail++; \
  printf("ÉCHEC %s:%d : %s = %lld, attendu %lld\n", __FILE__, __LINE__, #a, _a, _b); } } while (0)

typedef std::vector<uint8_t> Bytes;

static Bytes hex(const char* s) {
  Bytes out;
  unsigned v;
  int n;
  while (sscanf(s, " %2x%n", &v, &n) == 1) { out.push_back((uint8_t)v); s += n; }
  return out;
}
static std::string toHex(const Bytes& b) {
  std::string s;
  char t[4];
  for (size_t i = 0; i < b.size(); i++) { snprintf(t, sizeof(t), i ? " %02x" : "%02x", b[i]); s += t; }
  return s;
}
static Bytes frameBytes(uint8_t dest, uint8_t src, uint8_t svc, const uint8_t* pl, size_t len) {
  uint8_t raw[MAX_FRAME];
  size_t n = buildFrame(dest, src, svc, pl, len, raw);
  return Bytes(raw, raw + n);
}
static bool parseAll(const Bytes& b, Frame& f) {
  FrameParser p;
  bool got = false;
  for (size_t i = 0; i < b.size(); i++)
    if (p.feed(b[i], f) == FrameParser::FRAME) got = true;
  return got;
}

// ---------------------------------------------------------------------------
static void testFrames() {
  // Exemples bruts de PROTOCOLE-UART-IMOW.md §2 et du déroulé d'ANALYSE-SEEDKEY.md §2.
  const char* valid[] = {
    "02 06 10 60 20 ff 02 66",
    "02 06 60 10 a0 00 01 e6",
    "02 05 60 10 a0 00 e8",
    "02 08 60 10 a0 12 34 56 78 d1",
    "02 05 10 60 00 01 87",
    "02 05 60 10 80 01 07",
    "02 05 10 60 03 00 85",
    "02 09 60 10 83 00 1e 2e 6f 0e 38",
    "02 09 10 60 03 01 02 3d 17 b3 77",
    "02 06 60 10 83 01 03 00",
    "02 05 10 60 00 02 86",
  };
  for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); i++) {
    Bytes b = hex(valid[i]);
    CHECK_EQ(checksum(b.data(), b.size() - 1), b.back());
    Frame f;
    CHECK(parseAll(b, f));
    CHECK_EQ(f.len, b.size() - 6);
    CHECK_EQ(f.dest, b[2]);
    CHECK_EQ(f.src, b[3]);
    CHECK_EQ(f.service, b[4]);
    // reconstruction à l'identique
    CHECK(frameBytes(f.dest, f.src, f.service, f.payload, f.len) == b);
  }
  // ReadParam 0xFF02 construit par la passerelle
  const uint8_t pl[2] = { 0xFF, 0x02 };
  CHECK(frameBytes(ADDR_MOWER, ADDR_MODULE, SVC_READ_PARAM, pl, 2) == hex("02 06 10 60 20 ff 02 66"));

  // Checksum faux, bruit avant la trame, resynchronisation
  FrameParser p;
  Frame f;
  Bytes bad = hex("02 05 60 10 a0 00 e9");
  FrameParser::Result last = FrameParser::NONE;
  for (uint8_t c : bad) last = p.feed(c, f);
  CHECK_EQ(last, FrameParser::BAD_CHECKSUM);
  Bytes noisy = hex("ff 00 13 02 05 60 10 a0 00 e8");
  int frames = 0;
  for (uint8_t c : noisy) if (p.feed(c, f) == FrameParser::FRAME) frames++;
  CHECK_EQ(frames, 1);
  // LEN invalide (< 4 ou > 0xFA) : rejetée, puis une trame valide passe
  Bytes badLen = hex("02 03 02 fb 02 05 60 10 a0 00 e8");
  frames = 0;
  for (uint8_t c : badLen) if (p.feed(c, f) == FrameParser::FRAME) frames++;
  CHECK_EQ(frames, 1);
  // Charge utile maximale (246) et dépassement
  uint8_t big[MAX_PAYLOAD + 1];
  memset(big, 0x5A, sizeof(big));
  uint8_t raw[MAX_FRAME + 8];
  CHECK_EQ(buildFrame(0x60, 0x10, 0xA8, big, MAX_PAYLOAD, raw), MAX_FRAME);
  CHECK_EQ(raw[1], 0xFA);
  CHECK_EQ(buildFrame(0x60, 0x10, 0xA8, big, MAX_PAYLOAD + 1, raw), 0);
  Frame fb;
  CHECK(parseAll(Bytes(raw, raw + MAX_FRAME), fb));
  CHECK_EQ(fb.len, MAX_PAYLOAD);
}

static void testSeedKey() {
  // Les 16 couples d'ANALYSE-SEEDKEY.md.
  static const uint32_t V[][2] = {
    {0x1e2e6f0e, 0x023d17b3}, {0x2f99eff7, 0x0d451326}, {0xaaf9e835, 0x3f45673e}, {0x1e33e903, 0x03e57863},
    {0x1de86900, 0x2e5d7893}, {0x1c206a0f, 0x22dd47a3}, {0x1c215aa0, 0x22ce3e93}, {0x3bb45a95, 0x4b9e4145},
    {0x3ec95a93, 0x004e4165}, {0x1e293b3b, 0x024856e3}, {0x1c251d9c, 0x228a30d3}, {0x62aee660, 0xba358a92},
    {0x7fe567d8, 0x0e8d9511}, {0x893ee7c3, 0x7335945c}, {0x8cfde7c1, 0x1f05947c}, {0x1e24e4ee, 0x0295a1b3},
  };
  for (size_t i = 0; i < 16; i++) CHECK_EQ(computeKey(V[i][0]), V[i][1]);
}

static void testTable() {
  // Tailles confirmées sur le bus (PROTOCOLE-UART-IMOW.md §2).
  CHECK_EQ(param::sizeOf(0x20, 0xFF01), 4);
  CHECK_EQ(param::sizeOf(0x20, 0xFF02), 2);
  CHECK_EQ(param::sizeOf(0x20, 0x6030), 1);
  CHECK_EQ(param::sizeOf(0x20, 0x6005), 2);
  CHECK_EQ(param::sizeOf(0x20, 0x6006), 2);
  CHECK_EQ(param::sizeOf(0x20, 0x6007), 2);
  CHECK_EQ(param::sizeOf(0x20, 0x600B), 1);
  CHECK_EQ(param::sizeOf(0x28, 0x6012), 1);
  // Bloc GPS : 1/4/4/2/2/1/2
  const int gps[7] = {1, 4, 4, 2, 2, 1, 2};
  for (int i = 0; i < 7; i++) CHECK_EQ(param::sizeOf(0x20, (uint16_t)(0x6100 + i)), gps[i]);
  // Quelques autres lignes de PARAM-TABLE.md
  CHECK_EQ(param::sizeOf(0x28, 0x4000), 112);
  CHECK_EQ(param::sizeOf(0x28, 0x4019), 28);
  CHECK_EQ(param::sizeOf(0x28, 0x4010), 8);
  CHECK_EQ(param::sizeOf(0x28, 0x3000), 2);
  CHECK_EQ(param::sizeOf(0x28, 0x0020), 1);
  CHECK_EQ(param::sizeOf(0x20, 0x6020), 2);
  CHECK_EQ(param::sizeOf(0x20, 0x010B), 2);
  CHECK_EQ(param::sizeOf(0x20, 0xF801), 4);
  CHECK_EQ(param::sizeOf(0x20, 0x6000), 20);
  CHECK_EQ(param::sizeOf(0x20, 0x6002), 9);
  CHECK_EQ(param::sizeOf(0x20, 0x600F), 16);
  CHECK_EQ(param::sizeOf(0x20, 0x01A8), 18);
  // Région respectée : 0x6020 n'existe qu'en 0x20, 0x3001 qu'en 0x28
  CHECK_EQ(param::sizeOf(0x28, 0x6020), 0);
  CHECK_EQ(param::sizeOf(0x20, 0x3001), 0);
  CHECK_EQ(param::sizeOf(0x20, 0x1234), 0);

  // Garde-fou des écritures
  CHECK(param::writeAllowed(SVC_WRITE_PARAM, 0x6000));
  CHECK(param::writeAllowed(SVC_WRITE_PARAM, 0x6005));
  CHECK(param::writeAllowed(SVC_WRITE_PARAM, 0x6013));
  CHECK(param::writeAllowed(SVC_WRITE_PARAM, 0x6031));
  CHECK(param::writeAllowed(SVC_WRITE_PARAM, 0x6100));
  CHECK(param::writeAllowed(SVC_WRITE_PARAM, 0x6106));
  // Jamais, par aucun service : écritures refusées par la tondeuse, PIN, blocage
  // de l'appareil, et tout ce qui n'est ni au module ni dans la liste des réglages.
  const uint16_t refused[] = {0x0830, 0x6023, 0x6400, 0x6401, 0x6500, 0x6534, 0x3000, 0x3201,
                              0x6227, 0x6014, 0x6107, 0x6020, 0x3200, 0x2005, 0x0280, 0x3240,
                              0x5000, 0x4100, 0x4102, 0x3012, 0x6210, 0x4013, 0x400F, 0x4019};
  for (uint16_t i : refused) {
    CHECK(!param::writeAllowed(SVC_WRITE_PARAM, i));
    CHECK(!param::writeAllowed(SVC_WRITE_BLOCK, i));
    CHECK_EQ(param::writeClass(SVC_WRITE_PARAM, i), param::WC_NONE);
    CHECK_EQ(param::writeClass(SVC_WRITE_BLOCK, i), param::WC_NONE);
  }
  CHECK(!param::writeAllowed(SVC_WRITE_BLOCK, 0x6005));
  CHECK_EQ(param::writeClass(SVC_WRITE_PARAM, 0x6005), param::WC_MODULE);
  CHECK_EQ(param::writeClass(SVC_WRITE_PARAM, 0x6106), param::WC_MODULE);
  // Réglages : chacun par SON service seulement
  const uint16_t by29[] = {0x0020, 0x3100, 0x5001, 0x400B, 0x2020, 0x3010, 0x6200, 0x3001, 0x4010, 0x4011, 0x4012, 0x4000};
  for (uint16_t i : by29) {
    CHECK_EQ(param::writeClass(SVC_WRITE_BLOCK, i), param::WC_SETTING);
    CHECK_EQ(param::writeClass(SVC_WRITE_PARAM, i), param::WC_NONE);
  }
  const uint16_t by21[] = {0x6021, 0x0811};
  for (uint16_t i : by21) {
    CHECK_EQ(param::writeClass(SVC_WRITE_PARAM, i), param::WC_SETTING);
    CHECK_EQ(param::writeClass(SVC_WRITE_BLOCK, i), param::WC_NONE);
  }
  // Aucun autre service n'écrit
  CHECK_EQ(param::writeClass(SVC_READ_BLOCK, 0x3100), param::WC_NONE);
  CHECK_EQ(param::writeClass(SVC_ACTION, 0x3100), param::WC_NONE);
  // Balayage complet : la liste blanche ne contient QUE ce qui est attendu
  int n21 = 0, n29 = 0;
  for (uint32_t i = 0; i <= 0xFFFF; i++) {
    if (param::writeClass(SVC_WRITE_PARAM, (uint16_t)i) == param::WC_SETTING) n21++;
    if (param::writeClass(SVC_WRITE_BLOCK, (uint16_t)i) != param::WC_NONE) n29++;
  }
  g_checks += 2;
  if (n21 != 2) { g_fail++; printf("ÉCHEC liste blanche 0x21 : %d réglages\n", n21); }
  if (n29 != 12) { g_fail++; printf("ÉCHEC liste blanche 0x29 : %d réglages\n", n29); }
}

static void testDecode() {
  MowerData m;
  // Plan de tonte : exemple de PARAM-TABLE.md (lundi 6 h 00–6 h 30, 10 h 00–18 h 30, 20 h 00–21 h 00)
  uint8_t plan[112];
  memset(plan, 0, sizeof(plan));
  Bytes monday = hex("24 27 01 00 3c 6f 41 00 78 7e 01 00 00 00 00 00");
  memcpy(plan, monday.data(), 16);
  Bytes tuesday = hex("3c 69 21 00 78 7e 11 00 00 00 00 00 00 00 00 00");   // 10 h 00–17 h 30 OFF, 20 h–21 h omis
  memcpy(plan + 16, tuesday.data(), 16);
  CHECK(applyValue(0x28, 0x4000, plan, 112, m));
  CHECK(m.has(MowerData::S_PLAN));
  char a[6], b[6];
  PlanSlot s = planSlot(m, 0, 0);
  formatTime10(s.start10, a); formatTime10(s.end10, b);
  CHECK(!strcmp(a, "06:00") && !strcmp(b, "06:30") && slotUsed(s));
  s = planSlot(m, 0, 1);
  formatTime10(s.start10, a); formatTime10(s.end10, b);
  CHECK(!strcmp(a, "10:00") && !strcmp(b, "18:30") && slotUsed(s));
  s = planSlot(m, 0, 2);
  formatTime10(s.start10, a); formatTime10(s.end10, b);
  CHECK(!strcmp(a, "20:00") && !strcmp(b, "21:00") && slotUsed(s));
  CHECK(!slotUsed(planSlot(m, 0, 3)));
  s = planSlot(m, 1, 0);
  formatTime10(s.end10, b);
  CHECK(!strcmp(b, "17:30") && (s.flags & SLOT_OFF));
  CHECK(planSlot(m, 1, 1).flags & SLOT_SKIPPED);
  CHECK(!slotUsed(planSlot(m, 2, 0)));

  // Sécurité
  CHECK(!strcmp(securityLevel(0x0000), "Aucune"));
  CHECK(!strcmp(securityLevel(0x04d0), "Faible"));
  CHECK(!strcmp(securityLevel(0x06e0), "Moyenne"));
  CHECK(!strcmp(securityLevel(0x07f0), "Élevée"));
  CHECK(!strcmp(securityLevel(0x07f0 | 0x0800 | 0x4000), "Élevée"));
  CHECK(!strcmp(securityLevel(0x0010), "Personnalisé"));

  // État
  CHECK(!strcmp(stateKey(0), "idle"));
  CHECK(!strcmp(stateKey(1), "stopped"));
  CHECK(!strcmp(stateKey(5), "mowing"));
  CHECK(!strcmp(stateKey(6), "docked"));
  CHECK(!strcmp(stateKey(7), "docked"));
  CHECK(!strcmp(stateKey(3), "unknown"));

  // Horloge : secondes depuis 2000-01-01 00:00:00
  char t[20];
  formatClock(0, t);                 CHECK(!strcmp(t, "2000-01-01 00:00:00"));
  formatClock(86399, t);             CHECK(!strcmp(t, "2000-01-01 23:59:59"));
  formatClock(5097600, t);           CHECK(!strcmp(t, "2000-02-29 00:00:00"));   // 59 jours
  formatClock(851090587u, t);        CHECK(!strcmp(t, "2026-12-20 14:03:07"));   // vérifié avec Python (datetime)
  CHECK_EQ(civilFrom2000(0).weekday, 5);            // samedi
  CHECK_EQ(civilFrom2000(851090587u).weekday, 6);   // dimanche 20 décembre 2026

  // Valeurs simples + taille fausse refusée
  const uint8_t v2[2] = {0x04, 0xB0};
  CHECK(applyValue(0x20, 0x0811, v2, 2, m));
  CHECK_EQ(m.weekMinutes, 1200);
  CHECK(!applyValue(0x20, 0x0811, v2, 1, m));
  CHECK(!applyValue(0x28, 0x0811, v2, 2, m));
  const uint8_t sp[8] = {0, 135, 0, 172, 0, 0, 0, 0};
  CHECK(applyValue(0x28, 0x4010, sp, 8, m));
  CHECK_EQ(m.spDistance[0], 135);
  CHECK_EQ(m.spDistance[1], 172);
  const uint8_t neg[4] = {0xFF, 0xFF, 0xFF, 0xFE};
  CHECK(applyValue(0x28, 0x6211, neg, 4, m));
  CHECK_EQ(m.zoneLonMin, -2);

  // Le PIN n'est jamais rangé
  const uint8_t pin[2] = {0x04, 0xD2};
  uint32_t before = m.seen;
  CHECK(!applyValue(0x28, 0x3000, pin, 2, m));
  CHECK_EQ(m.seen, before);

  // Découpage d'une lecture groupée
  const uint16_t idx[] = {0x6020, 0x010B, 0xF801, 0x6021};
  Bytes resp = hex("00 05  00 52  32 ba b1 5b  00 01");
  MowerData m2;
  CHECK_EQ(expectedLength(0x20, idx, 4), 10);
  CHECK_EQ(splitResponse(0x20, idx, 4, resp.data(), resp.size(), m2), 4);
  CHECK_EQ(m2.state, 5);
  CHECK_EQ(m2.battery, 82);
  CHECK_EQ(m2.rtc, 851095899u);
  CHECK_EQ(m2.autoOff, 1);
  MowerData m3;
  CHECK_EQ(splitResponse(0x20, idx, 4, resp.data(), resp.size() - 1, m3), -1);   // longueur fausse
  CHECK_EQ(m3.seen, 0);
  const uint16_t unk[] = {0x6020, 0x1234};
  CHECK_EQ(expectedLength(0x20, unk, 2), 0);
  CHECK_EQ(splitResponse(0x20, unk, 2, resp.data(), 4, m3), -1);
  const uint16_t withPin[] = {0x3001, 0x3000, 0x0020};
  CHECK_EQ(offsetInResponse(0x28, withPin, 3, 0x3000), 2);
  CHECK_EQ(offsetInResponse(0x28, withPin, 3, 0x0020), 4);
  CHECK_EQ(offsetInResponse(0x28, withPin, 3, 0x4000), -1);
}

static void testGps() {
  int32_t v = 0;
  CHECK(nmeaCoordE7("4807.038", 'N', v));   CHECK_EQ(v, 481173000);
  CHECK(nmeaCoordE7("01131.000", 'E', v));  CHECK_EQ(v, 115166667);
  CHECK(nmeaCoordE7("00200.2460", 'W', v)); CHECK_EQ(v, -20041000);
  CHECK(nmeaCoordE7("4800.51000", 'S', v)); CHECK_EQ(v, -480085000);
  CHECK(!nmeaCoordE7("", 'N', v));
  CHECK(!nmeaCoordE7("4807.038", 'X', v));
  CHECK(!nmeaCoordE7("4861.000", 'N', v));   // 61 minutes

  // Résolution d'une GGA à 4 décimales de minute : 0,0001 ' = 16,67 unités (ANALYSE-STATIQUE.md §6)
  int32_t a = 0, b = 0;
  nmeaCoordE7("4800.5100", 'N', a);
  nmeaCoordE7("4800.5101", 'N', b);
  CHECK(b - a == 16 || b - a == 17);

  GpsData g;
  // Phrases d'exemple classiques (checksums justes).
  CHECK(nmeaParseLine("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47", g, 1000));
  CHECK_EQ(g.fixQuality, 1);
  CHECK_EQ(g.sats, 8);
  CHECK_EQ(g.latE7, 481173000);
  CHECK_EQ(g.lonE7, 115166667);
  CHECK_EQ(g.altCm, 54540);
  CHECK_EQ(g.hdop100, 90);
  CHECK(nmeaParseLine("$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A", g, 1000));
  CHECK_EQ(g.course10, 844);
  CHECK_EQ(g.speedMmS, 11524);   // 22,4 nœuds
  CHECK(!nmeaParseLine("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48", g, 1000));
  CHECK_EQ(g.badChecksum, 1);

  GpsBlock blk = makeGpsBlock(g, 1500, 5000);
  CHECK(blk.fix);
  CHECK_EQ(blk.sats, 8);
  CHECK_EQ(blk.latE7, 481173000);
  CHECK_EQ(blk.lonE7, 115166667);
  CHECK_EQ(blk.course10, 844);
  CHECK_EQ(blk.speedQ12, 32767);   // 11,5 m/s sature le s16 (max 8 m/s)
  CHECK_EQ(blk.ok, 1);
  CHECK_EQ(blk.altM, 545);

  // Sérialisation big-endian, tailles 1/4/4/2/2/1/2
  uint8_t o[4];
  CHECK_EQ(gpsBlockValue(blk, 0x6100, o), 1); CHECK_EQ(o[0], 8);
  CHECK_EQ(gpsBlockValue(blk, 0x6101, o), 4); CHECK_EQ(rdU32(o), 481173000u);
  CHECK_EQ(gpsBlockValue(blk, 0x6103, o), 2); CHECK_EQ(rdU16(o), 844);
  CHECK_EQ(gpsBlockValue(blk, 0x6105, o), 1); CHECK_EQ(o[0], 1);
  CHECK_EQ(gpsBlockValue(blk, 0x6106, o), 2); CHECK_EQ(rdU16(o), 545);
  CHECK_EQ(gpsBlockValue(blk, 0x6107, o), 0);
  for (uint16_t i = 0x6100; i <= 0x6106; i++) CHECK_EQ(gpsBlockValue(blk, i, o), param::sizeOf(0x20, i));
  // Longitude ouest : négative, complément à deux sur le fil
  GpsBlock w; w.fix = true; w.lonE7 = -20041000;
  gpsBlockValue(w, 0x6102, o);
  CHECK_EQ((int32_t)rdU32(o), -20041000);
  CHECK_EQ(o[0], 0xFE);

  // Vitesse Q12 : 1,7 à 2,1 m/s doivent donner environ 6782 à 8761 (valeurs vues sur le bus)
  CHECK_EQ(speedToQ12(1000), 4096);
  CHECK(speedToQ12(1656) >= 6780 && speedToQ12(1656) <= 6785);
  CHECK(speedToQ12(2139) >= 8759 && speedToQ12(2139) <= 8763);
  CHECK_EQ(speedToQ12(0), 0);

  // Fix périmé : tout à 0, « ok » retombe à 0 quand le récepteur se tait
  GpsBlock stale = makeGpsBlock(g, 1000 + 6000, 5000);
  CHECK(!stale.fix);
  CHECK_EQ(stale.latE7, 0);
  CHECK_EQ(stale.sats, 0);
  CHECK_EQ(stale.ok, 0);

  // Sans fix (qualité 0) : zéros partout, ok = 1 (ce que le module d'origine écrit sans fix)
  GpsData n;
  CHECK(nmeaParseLine("$GNGGA,,,,,,0,00,99.99,,,,,,*56", n, 10));
  GpsBlock nb = makeGpsBlock(n, 20, 5000);
  CHECK(!nb.fix);
  CHECK_EQ(nb.ok, 1);
  CHECK_EQ(nb.sats, 0);
  CHECK_EQ(nb.latE7, 0);
  CHECK_EQ(nb.lonE7, 0);
  // RMC à l'arrêt, cap vide (NEO-M9N)
  CHECK(nmeaParseLine("$GNRMC,083559.00,A,4717.11437,N,00833.91522,E,0.004,,091202,,,A*60", n, 30));
  CHECK_EQ(n.course10, 0);
  CHECK_EQ(n.speedMmS, 2);
  // VTG (source du module d'origine) : km/h -> mm/s
  CHECK(nmeaParseLine("$GPVTG,054.7,T,034.4,M,005.5,N,010.2,K*48", n, 40));
  CHECK_EQ(n.course10, 547);
  CHECK_EQ(n.speedMmS, 2833);

  // Assembleur octet par octet, avec des octets UBX au milieu
  NmeaAssembler as;
  GpsData g2;
  const char* stream = "\xB5\x62\x01\x07garbage\r\n$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n";
  int ok = 0;
  for (const char* p = stream; *p; p++) if (as.feed(*p, g2, 5)) ok++;
  CHECK_EQ(ok, 1);
  CHECK_EQ(g2.sats, 8);
}

static void testJsonAndLog() {
  char buf[256];
  JsonW j(buf, sizeof(buf));
  j.beginObj();
  j.str("a", "é\"x\\\n");
  j.num("n", -5);
  j.beginArr("l"); j.num(nullptr, 1); j.beginObj(); j.boolean("b", true); j.endObj(); j.null(nullptr); j.endArr();
  j.fixed("lat", 481173000, 7);
  j.fixed("neg", -20041000, 7);
  j.fixed("small", -5, 1);
  j.endObj();
  CHECK(j.ok());
  CHECK(!strcmp(buf, "{\"a\":\"é\\\"x\\\\\\n\",\"n\":-5,\"l\":[1,{\"b\":true},null],"
                     "\"lat\":48.1173000,\"neg\":-2.0041000,\"small\":-0.5}"));
  char tiny[8];
  JsonW k(tiny, sizeof(tiny));
  k.beginObj(); k.str("clef", "valeur trop longue"); k.endObj();
  CHECK(!k.ok());

  static char store[64];
  LogRing r;
  r.init(store, sizeof(store));
  char out[64];
  uint32_t next = 0;
  r.append("un");
  r.append("deux");
  CHECK_EQ(r.read(0, out, sizeof(out), next), 8);
  CHECK(!strcmp(out, "un\ndeux\n"));
  CHECK_EQ(next, 8);
  CHECK_EQ(r.read(next, out, sizeof(out), next), 0);
  r.append("trois");
  r.read(next, out, sizeof(out), next);
  CHECK(!strcmp(out, "trois\n"));
  for (int i = 0; i < 20; i++) r.append("0123456789");     // déborde : les plus anciennes sont écrasées
  size_t n = r.read(0, out, sizeof(out), next);
  CHECK(n > 0 && out[0] == '0' && out[n - 1] == '\n');     // commence sur un début de ligne
  CHECK_EQ(next, r.head());
  char small[16];
  uint32_t nx = 0;
  n = r.read(r.head() - 33, small, sizeof(small), nx);     // tampon trop petit : s'arrête sur une fin de ligne
  CHECK_EQ(n, 11);
  CHECK_EQ(small[10], '\n');
}

// ---------------------------------------------------------------------------
//  Tondeuse simulée
// ---------------------------------------------------------------------------
struct SimMower : public SessionPort {
  // configuration
  bool     silent = false;          // ne répond plus du tout
  bool     refuseGroups = false;    // refuse toute lecture de plus d'un index
  bool     shortGroups = false;     // répond un octet de moins aux lectures groupées
  uint8_t  actionNack = 0;          // != 0 : refuse les actions avec ce code
  uint16_t writeNackIdx = 0;        // != 0 : refuse l'écriture de cet index...
  uint8_t  writeNackCode = 0x04;    // ... avec ce code
  uint16_t ackNoStoreIdx = 0;       // != 0 : acquitte l'écriture de cet index sans la prendre en compte
  uint16_t muteWriteIdx = 0;        // != 0 : ne répond pas à l'écriture de cet index (elle est prise en compte)
  uint16_t readNackIdx = 0;         // != 0 : refuse la lecture SEULE de cet index
  uint32_t seed = 0x1e2e6f0e;
  uint32_t delayMs = 3;
  std::map<uint32_t, Bytes> values; // (région << 16 | index) -> valeur
  std::vector<uint16_t> unsupported;

  // état
  bool open1 = false, authed = false, session = false;
  struct Tx { uint32_t t; uint8_t service; Bytes payload; Bytes raw; };
  std::vector<Tx> tx;
  std::vector<std::string> log;
  uint32_t now = 0;
  bool     havePendingResp = false;
  uint32_t respAt = 0;
  Frame    resp;
  int      violations = 0;          // deux requêtes sans réponse entre les deux

  void set(uint8_t region, uint16_t idx, const Bytes& v) { values[((uint32_t)region << 16) | idx] = v; }

  void respond(uint8_t svc, const Bytes& pl) {
    resp.dest = ADDR_MODULE; resp.src = ADDR_MOWER; resp.service = svc; resp.len = pl.size();
    if (!pl.empty()) memcpy(resp.payload, pl.data(), pl.size());
    havePendingResp = true;
    respAt = now + delayMs;
  }
  void nack(uint8_t svc, uint8_t code = 0x04) { respond(SVC_NACK, Bytes{svc, code}); }

  void sendFrame(uint8_t service, const uint8_t* payload, size_t len) override {
    Tx t;
    t.t = now; t.service = service; t.payload.assign(payload, payload + len);
    t.raw = frameBytes(ADDR_MOWER, ADDR_MODULE, service, payload, len);
    tx.push_back(t);
    if (havePendingResp) violations++;          // la passerelle a émis avant d'avoir reçu la réponse
    if (silent) return;
    const Bytes& p = t.payload;
    switch (service) {
      case SVC_START_SESSION:
        if (p.size() == 1 && p[0] == 1) { open1 = true; authed = false; session = false; respond(0x80, Bytes{1}); }
        else if (p.size() == 1 && p[0] == 2 && authed) { session = true; respond(0x80, Bytes{2}); }
        else nack(service);
        break;
      case SVC_SECURITY_ACCESS:
        if (p.size() == 1 && p[0] == 0 && open1) {
          Bytes r{0, 0, 0, 0, 0};
          wrU32(&r[1], seed);
          respond(0x83, r);
        } else if (p.size() == 5 && p[0] == 1 && rdU32(&p[1]) == computeKey(seed)) {
          authed = true;
          respond(0x83, Bytes{1, 3});
        } else nack(service);
        break;
      case SVC_READ_PARAM:
      case SVC_READ_BLOCK: {
        if (!session || p.size() < 2 || p.size() % 2) { nack(service); break; }
        size_t n = p.size() / 2;
        if (n > 1 && refuseGroups) { nack(service); break; }
        Bytes out;
        bool bad = false;
        for (size_t i = 0; i < n; i++) {
          uint16_t idx = rdU16(&p[2 * i]);
          uint8_t sz = param::sizeOf(service, idx);
          for (uint16_t u : unsupported) if (u == idx) bad = true;
          if (sz == 0) bad = true;
          if (n == 1 && readNackIdx && idx == readNackIdx) bad = true;
          auto it = values.find(((uint32_t)service << 16) | idx);
          Bytes v = (it != values.end()) ? it->second : Bytes(sz, 0);
          v.resize(sz);
          out.insert(out.end(), v.begin(), v.end());
        }
        if (bad) { nack(service); break; }
        if (n > 1 && shortGroups) out.pop_back();
        respond(service | 0x80, out);
        break;
      }
      case SVC_WRITE_PARAM: {
        if (!session || p.size() < 3) { nack(service); break; }
        uint16_t idx = rdU16(&p[0]);
        // « Écritures refusées par la tondeuse » de PARAM-TABLE.md
        bool refused = idx == 0x0830 || idx == 0x6023 || idx == 0x6400 || idx == 0x6401 || (idx >> 8) == 0x65;
        if (refused) { nack(service); break; }
        if (idx == 0x6021 || idx == 0x0811) { storeWrite(service, 0x20, idx, p); break; }   // réglages de la région 0x20
        respond(0xA1, Bytes{});
        break;
      }
      case SVC_WRITE_BLOCK: {
        if (!session || p.size() < 3) { nack(service); break; }
        storeWrite(service, 0x28, rdU16(&p[0]), p);
        break;
      }
      case SVC_ACTION:
        if (!session || actionNack) nack(service, actionNack ? actionNack : 0x04);
        else respond(0xD1, Bytes{});
        break;
      case SVC_READ_58:                                  // SleepCtrl : 58 00 -> d8 00 01, comme sur le bus réel
        if (!session || p.size() != 1 || p[0] != 0) nack(service);
        else respond(0xD8, Bytes{0x00, 0x01});
        break;
      default:
        nack(service);
    }
  }
  // Écriture d'un réglage : taille contrôlée (7f xx 02 sinon), valeur mémorisée, acquittement.
  void storeWrite(uint8_t service, uint8_t region, uint16_t idx, const Bytes& p) {
    if (p.size() - 2 != param::sizeOf(region, idx)) { nack(service, 0x02); return; }
    if (idx == writeNackIdx) { nack(service, writeNackCode); return; }
    if (idx != ackNoStoreIdx) set(region, idx, Bytes(p.begin() + 2, p.end()));
    if (idx == muteWriteIdx) return;
    respond(service | 0x80, Bytes{});
  }
  void logLine(const char* line) override { log.push_back(line); }

  void reboot() { open1 = authed = session = false; havePendingResp = false; }
};

static void run(Session& s, SimMower& m, uint32_t untilMs) {
  for (; m.now < untilMs; m.now++) {
    if (m.havePendingResp && m.now >= m.respAt) {
      m.havePendingResp = false;
      s.onFrame(m.resp, m.now);
    }
    s.tick(m.now);
  }
}

// Fichier d'identité de test : valeurs FICTIVES (jamais celles d'un vrai module).
static const uint8_t T_6002[9]  = {'3', '.', '2', '.', '0', '4', '7', 0, 0};
static const uint8_t T_6001[6]  = {'0', '1', '.', '0', '2', '2'};
static const uint8_t T_6005[2]  = {0, 0};
static const uint8_t T_600B[1]  = {0x04};
static const uint8_t T_6013[1]  = {0x07};
static const uint8_t T_BAD[2]   = {0, 1};
static const IdentField T_IDENT[] = {
  {0x6002, T_6002, 9}, {0x6001, T_6001, 6}, {0x6005, T_6005, 2}, {0x600B, T_600B, 1}, {0x6013, T_6013, 1},
};
static const IdentField T_IDENT_BAD[] = {
  {0x6002, T_6002, 9},
  {0x3001, T_BAD, 2},      // réglage de sécurité : doit être bloqué
  {0x6021, T_BAD, 2},      // commande automatique : doit être bloqué
  {0x6005, T_6002, 9},     // bonne adresse, mauvaise taille : doit être bloqué
  {0x6013, T_6013, 1},
};

static void fillMower(SimMower& m) {
  m.set(0x20, 0x6020, hex("00 06"));
  m.set(0x20, 0x010B, hex("00 52"));                 // 82 %
  m.set(0x20, 0xF801, hex("32 ba b1 5b"));
  m.set(0x20, 0x0804, hex("32 bb 12 80"));
  m.set(0x20, 0x6021, hex("00 00"));
  m.set(0x20, 0x0811, hex("04 b0"));                 // 1200 min
  m.set(0x20, 0x040A, hex("00 00 01 2c"));
  m.set(0x20, 0x042D, hex("00 00 8c a0"));           // 36000 s = 10 h
  m.set(0x20, 0xF800, hex("00 0f 42 40"));
  m.set(0x28, 0x3001, hex("44 d0"));                 // Faible + signal de démarrage
  m.set(0x28, 0x3000, hex("04 d2"));                 // PIN 1234 : ne doit JAMAIS être demandé
  m.set(0x28, 0x3100, hex("00 02"));
  m.set(0x28, 0x0020, hex("01"));
  m.set(0x28, 0x400B, hex("00 01"));
  m.set(0x28, 0x2020, hex("00 02"));
  m.set(0x28, 0x5001, hex("00 02"));
  m.set(0x28, 0x6200, hex("01"));
  m.set(0x28, 0x4010, hex("00 87 00 ac 00 00 00 00"));
  m.set(0x28, 0x4011, hex("00 1e 00 14 00 00 00 00"));
  m.set(0x28, 0x4012, hex("00 14 00 14 00 00 00 00"));
  m.set(0x28, 0x6210, hex("01 32 0b 40"));
  Bytes plan(112, 0);
  Bytes monday = hex("24 27 01 00 3c 6f 41 00 78 7e 01 00");
  memcpy(plan.data(), monday.data(), monday.size());
  m.set(0x28, 0x4000, plan);
}

// Invariants de sécurité sur tout ce que la passerelle a émis.
static void checkTxSafety(const SimMower& m, bool actionsAllowed, bool settingsAllowed = false) {
  for (const SimMower::Tx& t : m.tx) {
    bool okSvc = t.service == SVC_START_SESSION || t.service == SVC_SECURITY_ACCESS ||
                 t.service == SVC_READ_PARAM || t.service == SVC_READ_BLOCK ||
                 t.service == SVC_WRITE_PARAM || (actionsAllowed && t.service == SVC_ACTION) ||
                 (settingsAllowed && t.service == SVC_WRITE_BLOCK) ||
                 (t.service == SVC_READ_58 && t.payload.size() == 1 && t.payload[0] == 0x00);   // lecture de SleepCtrl, sans effet
    CHECK(okSvc);                                              // ni TesterPresent, ni StopSession ; WriteBlock seulement si l'option est active
    if (t.service == SVC_WRITE_PARAM) {
      uint16_t idx = rdU16(t.payload.data());
      CHECK(param::writeAllowed(SVC_WRITE_PARAM, idx));
      CHECK_EQ(t.payload.size() - 2, param::sizeOf(0x20, idx));
      if (!settingsAllowed) CHECK_EQ(param::writeClass(SVC_WRITE_PARAM, idx), param::WC_MODULE);
    }
    if (t.service == SVC_WRITE_BLOCK) {
      uint16_t idx = rdU16(t.payload.data());
      CHECK_EQ(param::writeClass(SVC_WRITE_BLOCK, idx), param::WC_SETTING);
      CHECK_EQ(t.payload.size() - 2, param::sizeOf(0x28, idx));
      CHECK(idx != param::PIN_CODE && idx != 0x3201);          // ni PIN ni blocage de l'appareil
    }
    if (t.service == SVC_READ_BLOCK || t.service == SVC_READ_PARAM) {
      for (size_t i = 0; i + 1 < t.payload.size(); i += 2)
        CHECK(rdU16(&t.payload[i]) != param::PIN_CODE);        // le PIN n'est jamais demandé
      CHECK(t.payload.size() / 2 <= MAX_GROUP);
    }
  }
  CHECK_EQ(m.violations, 0);                                   // jamais deux requêtes d'affilée
}

static size_t countTx(const SimMower& m, uint8_t svc, size_t from = 0) {
  size_t n = 0;
  for (size_t i = from; i < m.tx.size(); i++) if (m.tx[i].service == svc) n++;
  return n;
}

static void testSessionNominal() {
  SimMower m;
  fillMower(m);
  SessionConfig cfg;
  cfg.frameLog = 2;
  Session s(m, cfg);
  s.setIdentity(T_IDENT, sizeof(T_IDENT) / sizeof(T_IDENT[0]));
  run(s, m, 400);

  // Ouverture : octet pour octet le déroulé d'ANALYSE-SEEDKEY.md §2
  CHECK(m.tx.size() > 12);
  CHECK(m.tx[0].raw == hex("02 05 10 60 00 01 87"));
  CHECK(m.tx[1].raw == hex("02 05 10 60 03 00 85"));
  CHECK(m.tx[2].raw == hex("02 09 10 60 03 01 02 3d 17 b3 77"));
  CHECK(m.tx[3].raw == hex("02 05 10 60 00 02 86"));
  // Bloc d'identité, dans l'ordre du fichier, par WriteParam
  for (size_t i = 0; i < 5; i++) {
    CHECK_EQ(m.tx[4 + i].service, SVC_WRITE_PARAM);
    CHECK_EQ(rdU16(m.tx[4 + i].payload.data()), T_IDENT[i].index);
    CHECK_EQ(m.tx[4 + i].payload.size(), (size_t)T_IDENT[i].len + 2);
  }
  CHECK(m.tx[4].raw == hex("02 0f 10 60 21 60 02 33 2e 32 2e 30 34 37 00 00 9f"));
  // Cycle : surveillance du module d'origine, dans l'ordre observé
  CHECK(m.tx[9].raw  == hex("02 06 10 60 20 ff 01 67"));
  CHECK(m.tx[10].raw == hex("02 06 10 60 20 ff 02 66"));
  CHECK(m.tx[11].payload == hex("60 30") && m.tx[11].service == SVC_READ_PARAM);
  CHECK(m.tx[12].payload == hex("60 12") && m.tx[12].service == SVC_READ_BLOCK);
  CHECK(m.tx[13].payload == hex("60 05 00 00"));
  CHECK(m.tx[14].payload == hex("60 06 00 00"));
  CHECK(m.tx[15].payload == hex("60 07 00 00"));
  CHECK(m.tx[16].payload == hex("60 0b 04"));
  // Puis les lectures groupées
  CHECK_EQ(m.tx[17].service, SVC_READ_PARAM);
  CHECK_EQ(m.tx[17].payload.size(), 18u);
  CHECK_EQ(m.tx[18].service, SVC_READ_BLOCK);
  CHECK_EQ(m.tx[18].payload.size(), 32u);
  CHECK(m.tx[19].payload == hex("40 00"));

  CHECK(s.up());
  const MowerData& d = s.data();
  CHECK_EQ(d.state, 6);
  CHECK_EQ(d.battery, 82);
  CHECK_EQ(d.weekMinutes, 1200);
  CHECK_EQ(d.bladeSeconds, 36000);
  CHECK_EQ(d.mowStarts, 300);
  CHECK_EQ(d.security, 0x44d0);
  CHECK_EQ(d.rain, 2);
  CHECK_EQ(d.energy, 1);
  CHECK_EQ(d.planType, 1);
  CHECK_EQ(d.corridor, 2);
  CHECK_EQ(d.gpsProtect, 1);
  CHECK_EQ(d.spDistance[1], 172);
  CHECK_EQ(d.spFrequency[0], 30);
  CHECK_EQ(d.zoneLonMax, 20056896);
  CHECK(d.has(MowerData::S_PLAN));
  CHECK_EQ(planSlot(d, 0, 1).end10, 0x6f);
  CHECK_EQ(s.diag().sessions, 1);
  CHECK_EQ(s.diag().nacks, 0);
  CHECK_EQ(s.diag().timeouts, 0);
  CHECK_EQ(s.diag().splitGroups, 0);

  // Régime établi : un cycle par seconde, réglages toutes les 30 s, pas de GPS (désactivé)
  size_t before = m.tx.size();
  run(s, m, 10400);
  size_t perCycle = (m.tx.size() - before) / 10;
  CHECK_EQ(perCycle, 10);                     // 8 trames de surveillance + 1 lecture groupée + SleepCtrl
  CHECK_EQ(s.diag().sessions, 1);
  CHECK_EQ(countTx(m, SVC_START_SESSION), 2); // aucune réouverture
  for (const SimMower::Tx& t : m.tx)
    if (t.service == SVC_WRITE_PARAM) CHECK((rdU16(t.payload.data()) >> 8) == 0x60);   // pas de bloc GPS
  checkTxSafety(m, false);

  // Les actions sont refusées quand elles ne sont pas compilées
  CHECK_EQ(s.cmdGoHome(), CMD_DISABLED);
  CHECK_EQ(s.cmdStartMow(60, 0), CMD_DISABLED);
  run(s, m, 12000);
  CHECK_EQ(countTx(m, SVC_ACTION), 0);

  // Le journal ne contient jamais le PIN (il n'a même pas été lu)
  CHECK(m.log.size() > 20);
  bool sawTx = false, sawRx = false;
  for (const std::string& l : m.log) {
    if (l.compare(0, 3, "TX ") == 0) sawTx = true;
    if (l.compare(0, 3, "RX ") == 0) sawRx = true;
  }
  CHECK(sawTx && sawRx);
  CHECK(m.log[0] == "TX 02 05 10 60 00 01 87  StartSession 01");
  CHECK(m.log[1] == "RX 02 05 60 10 80 01 07");
}

static void testSessionSilenceAndReboot() {
  SimMower m;
  fillMower(m);
  SessionConfig cfg;
  Session s(m, cfg);
  s.setIdentity(T_IDENT, 5);

  // Tondeuse éteinte : StartSession 01 toutes les secondes, rien d'autre
  m.silent = true;
  run(s, m, 5500);
  CHECK_EQ(m.tx.size(), 6u);
  for (size_t i = 0; i < m.tx.size(); i++) {
    CHECK(m.tx[i].raw == hex("02 05 10 60 00 01 87"));
    CHECK_EQ(m.tx[i].t, (uint32_t)(i * 1000));
  }
  CHECK(!s.up());
  m.violations = 0;                // (les réémissions après 1 s de silence ne sont pas des violations)

  // Elle s'allume : la session s'ouvre
  m.silent = false;
  run(s, m, 7000);
  CHECK(s.up());
  CHECK_EQ(s.data().battery, 82);

  // Elle cesse de répondre (lancement d'une tonte) : réouverture au bout d'environ 1 s
  uint32_t tSilent = m.now;
  m.silent = true;
  size_t n0 = m.tx.size();
  run(s, m, tSilent + 2500);
  CHECK(!s.up());
  size_t firstReopen = 0;
  for (size_t i = n0; i < m.tx.size(); i++)
    if (m.tx[i].service == SVC_START_SESSION) { firstReopen = i; break; }
  CHECK(firstReopen != 0);
  // dernière requête restée sans réponse -> StartSession 01 exactement lostMs plus tard
  CHECK_EQ(m.tx[firstReopen].t - m.tx[firstReopen - 1].t, 1000);
  CHECK(m.tx[firstReopen].t - tSilent <= 2000);
  CHECK(m.tx[firstReopen].raw == hex("02 05 10 60 00 01 87"));

  // Elle revient avec une AUTRE seed : nouvelle clé, session rétablie
  m.silent = false;
  m.reboot();
  m.seed = 0x1c206a0f;
  size_t n1 = m.tx.size();
  run(s, m, m.now + 2500);
  CHECK(s.up());
  bool keyOk = false;
  for (size_t i = n1; i < m.tx.size(); i++)
    if (m.tx[i].service == SVC_SECURITY_ACCESS && m.tx[i].payload == hex("01 22 dd 47 a3")) keyOk = true;
  CHECK(keyOk);

  // Redémarrage ÉCLAIR : la tondeuse répond toujours, mais refuse tout (session perdue chez elle)
  m.reboot();
  uint32_t t0 = m.now;
  uint32_t sessions = s.diag().sessions;
  run(s, m, t0 + 4000);
  CHECK(s.up());
  CHECK_EQ(s.diag().sessions, sessions + 1);
  CHECK_EQ(s.diag().splitGroups, 0);          // les refus dus à la session perdue ne dégradent pas les groupes
  CHECK_EQ(s.diag().badIndexCount, 0);
}

static void testSessionFallbacks() {
  // 1) La tondeuse refuse les lectures groupées : repli sur des lectures une par une
  {
    SimMower m;
    fillMower(m);
    m.refuseGroups = true;
    SessionConfig cfg;
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    run(s, m, 3000);
    CHECK(s.up());
    CHECK_EQ(s.diag().splitGroups, 0x03);     // télémétrie et réglages (le plan n'a qu'un index)
    CHECK_EQ(s.data().battery, 82);
    CHECK_EQ(s.data().rain, 2);
    CHECK(s.data().has(MowerData::S_PLAN));
    CHECK_EQ(s.diag().sessions, 1);           // pas de réouverture en boucle
    checkTxSafety(m, false);
  }
  // 2) Réponse groupée de longueur inattendue : rien n'est décodé de travers, puis repli
  {
    SimMower m;
    fillMower(m);
    m.shortGroups = true;
    SessionConfig cfg;
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    run(s, m, 3000);
    CHECK(s.up());
    CHECK_EQ(s.diag().splitGroups, 0x03);
    CHECK_EQ(s.data().battery, 82);
    CHECK_EQ(s.data().security, 0x44d0);
  }
  // 3) Un index précis est refusé : il est abandonné, les autres sont lus
  {
    SimMower m;
    fillMower(m);
    m.unsupported.push_back(0x040A);
    SessionConfig cfg;
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    run(s, m, 5000);
    CHECK(s.up());
    CHECK_EQ(s.diag().badIndexCount, 1);
    CHECK(!s.data().has(MowerData::S_STARTS));
    CHECK_EQ(s.data().battery, 82);
    size_t asked = 0;
    for (size_t i = 0; i < m.tx.size(); i++)
      if (m.tx[i].t > 3000 && m.tx[i].service == SVC_READ_PARAM && m.tx[i].payload == hex("04 0a")) asked++;
    CHECK_EQ(asked, 0);                       // plus demandé après le refus
  }
  // 4) Fichier d'identité fautif : les écritures hors liste blanche ne partent pas
  {
    SimMower m;
    fillMower(m);
    SessionConfig cfg;
    Session s(m, cfg);
    s.setIdentity(T_IDENT_BAD, 5);
    run(s, m, 2000);
    CHECK(s.up());
    CHECK_EQ(s.diag().refusedWrites, 3);
    checkTxSafety(m, false);
  }
  // 5) Clé refusée (seed-key qui aurait changé) : nouvel essai, jamais d'écriture
  {
    struct BadKeyMower : SimMower {
      void sendFrame(uint8_t service, const uint8_t* payload, size_t len) override {
        if (service == SVC_SECURITY_ACCESS && len == 5) {
          tx.push_back(Tx{now, service, Bytes(payload, payload + len), Bytes()});
          nack(service, 0x35);
          return;
        }
        SimMower::sendFrame(service, payload, len);
      }
    } m;
    SessionConfig cfg;
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    run(s, m, 5000);
    CHECK(!s.up());
    CHECK_EQ(countTx(m, SVC_WRITE_PARAM), 0);
    CHECK_EQ(countTx(m, SVC_READ_PARAM), 0);
    CHECK(countTx(m, SVC_START_SESSION) >= 4 && countTx(m, SVC_START_SESSION) <= 6);  // un essai par seconde environ, pas plus
  }
  // 6) Checksum faux pendant le cycle : la requête est réémise, la session tient
  {
    SimMower m;
    fillMower(m);
    SessionConfig cfg;
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    run(s, m, 1500);
    CHECK(s.up());
    // attendre une requête en vol, jeter sa réponse et signaler un checksum faux
    while (!m.havePendingResp) { s.tick(m.now); m.now++; }
    m.havePendingResp = false;
    size_t n = m.tx.size();
    s.onChecksumError(m.now);
    CHECK_EQ(m.tx.size(), n + 1);
    CHECK(m.tx[n].raw == m.tx[n - 1].raw);
    run(s, m, m.now + 1500);
    CHECK(s.up());
    CHECK_EQ(s.diag().sessions, 1);
    CHECK_EQ(s.diag().checksumErrors, 1);
  }
}

static void testGpsWrites() {
  SimMower m;
  fillMower(m);
  SessionConfig cfg;
  cfg.gpsEnabled = true;
  Session s(m, cfg);
  s.setIdentity(T_IDENT, 5);
  GpsData g;
  nmeaParseLine("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47", g, 0);
  s.setGpsBlock(makeGpsBlock(g, 100, 5000));
  run(s, m, 1000);
  CHECK(s.up());
  std::map<uint16_t, Bytes> w;
  std::vector<uint16_t> order;
  for (const SimMower::Tx& t : m.tx)
    if (t.service == SVC_WRITE_PARAM && (rdU16(t.payload.data()) >> 8) == 0x61) {
      uint16_t idx = rdU16(t.payload.data());
      if (!w.count(idx)) order.push_back(idx);
      w[idx] = Bytes(t.payload.begin() + 2, t.payload.end());
    }
  CHECK_EQ(w.size(), 7u);
  CHECK(w[0x6100] == hex("08"));
  CHECK(w[0x6101] == hex("1c ae 1e 08"));     // 481173000
  CHECK(w[0x6102] == hex("06 dd 4d cb"));     // 115166667
  CHECK(w[0x6103] == hex("00 00"));           // pas de RMC/VTG reçue : cap 0
  CHECK(w[0x6104] == hex("00 00"));
  CHECK(w[0x6105] == hex("01"));
  CHECK(w[0x6106] == hex("02 21"));           // 545 m
  checkTxSafety(m, false);
  CHECK_EQ(s.diag().nacks, 0);
}

static void testActions() {
  // Retour base seul autorisé : StartMow reste refusé
  {
    SimMower m;
    fillMower(m);
    SessionConfig cfg;
    cfg.actionsEnabled = true;
    cfg.frameLog = 0;                          // même au niveau 0, les actions sont journalisées
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    CHECK_EQ(s.cmdGoHome(), CMD_NO_SESSION);   // session pas encore ouverte
    run(s, m, 1500);
    CHECK(s.up());
    CHECK_EQ(s.cmdStartMow(60, 0), CMD_DISABLED);
    CHECK_EQ(s.cmdGoHome(), CMD_OK);
    CHECK_EQ(s.cmdGoHome(), CMD_BUSY);
    run(s, m, 3000);
    std::vector<Bytes> acts;
    for (const SimMower::Tx& t : m.tx) if (t.service == SVC_ACTION) acts.push_back(t.raw);
    CHECK_EQ(acts.size(), 2u);
    if (acts.size() == 2) {
      CHECK(acts[0] == hex("02 05 10 60 51 02 35"));
      CHECK(acts[1] == hex("02 05 10 60 51 03 34"));
    }
    CHECK_EQ(s.diag().actionOutcome, ACT_ACCEPTED);
    int txLog = 0, rawLog = 0;
    for (const std::string& l : m.log) {
      if (l.find("TX 02 05 10 60 51 0") == 0) txLog++;
      if (l.find("réponse brute « d1 »") != std::string::npos) rawLog++;
    }
    CHECK_EQ(txLog, 2);
    CHECK_EQ(rawLog, 2);
    checkTxSafety(m, true);
  }
  // Tonte autorisée : trame conforme au désassemblé, refus journalisé tel quel
  {
    SimMower m;
    fillMower(m);
    m.actionNack = 0x22;
    SessionConfig cfg;
    cfg.actionsEnabled = true;
    cfg.startMowEnabled = true;
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    run(s, m, 1500);
    CHECK_EQ(s.cmdStartMow(0, 0), CMD_BAD_ARG);
    CHECK_EQ(s.cmdStartMow(60, 9), CMD_BAD_ARG);
    CHECK_EQ(s.cmdStartMow(60, 2), CMD_OK);
    run(s, m, 2500);
    Bytes act;
    size_t count = 0;
    for (const SimMower::Tx& t : m.tx) if (t.service == SVC_ACTION) { act = t.payload; count++; }
    CHECK_EQ(count, 1u);                        // une action n'est JAMAIS réémise
    CHECK(act == hex("01 00 02 00 3c"));        // (2 << 16) | 60
    CHECK_EQ(s.diag().actionOutcome, ACT_REFUSED);
    CHECK_EQ(s.diag().actionCode, 0x22);
    bool raw = false;
    for (const std::string& l : m.log) if (l.find("réponse brute « 7f 51 22 »") != std::string::npos) raw = true;
    CHECK(raw);
  }
  // Action en file au moment où la tondeuse se tait : abandonnée, jamais émise en retard
  {
    SimMower m;
    fillMower(m);
    SessionConfig cfg;
    cfg.actionsEnabled = true;
    cfg.startMowEnabled = true;
    Session s(m, cfg);
    s.setIdentity(T_IDENT, 5);
    run(s, m, 1500);
    while (!m.havePendingResp) { s.tick(m.now); m.now++; }   // une requête du cycle est en vol
    m.havePendingResp = false;
    m.silent = true;                                          // sa réponse n'arrivera jamais
    CHECK_EQ(s.cmdStartMow(60, 0), CMD_OK);
    run(s, m, m.now + 3000);
    m.silent = false;
    m.reboot();
    run(s, m, m.now + 3000);
    CHECK(s.up());
    CHECK_EQ(countTx(m, SVC_ACTION), 0);
  }
}

static void testPassive() {
  SimMower port;                    // sert seulement de journal
  PassiveTracker p(port, 2);
  auto mod = [&](const char* h) { Frame f; CHECK(parseAll(hex(h), f)); p.onModuleFrame(f, 10); };
  auto mow = [&](const char* h) { Frame f; CHECK(parseAll(hex(h), f)); p.onMowerFrame(f, 12); };
  auto mk = [](uint8_t dest, uint8_t src, uint8_t svc, const char* pl) {
    Bytes b = hex(pl);
    return toHex(frameBytes(dest, src, svc, b.data(), b.size()));
  };

  // Ouverture réelle d'ANALYSE-SEEDKEY.md §2 : la clé observée doit être reconnue conforme
  mod("02 05 10 60 00 01 87");
  mow("02 05 60 10 80 01 07");
  mod("02 05 10 60 03 00 85");
  mow("02 09 60 10 83 00 1e 2e 6f 0e 38");
  mod("02 09 10 60 03 01 02 3d 17 b3 77");
  mow("02 06 60 10 83 01 03 00");
  CHECK_EQ(p.diag().keysChecked, 1);
  CHECK_EQ(p.diag().keysOk, 1);
  CHECK_EQ(p.diag().sessions, 1);

  // Lecture groupée contenant le PIN : valeurs décodées, PIN masqué dans le journal
  mod(mk(0x10, 0x60, 0x28, "30 01 30 00 00 20").c_str());
  mow(mk(0x60, 0x10, 0xA8, "06 e0 04 d2 01").c_str());
  CHECK_EQ(p.data().security, 0x06e0);
  CHECK_EQ(p.data().energy, 1);
  // Réponse A8 sans requête entendue : entièrement masquée
  mow(mk(0x60, 0x10, 0xA8, "04 d2").c_str());
  // Écriture du PIN par le module d'origine : valeur masquée
  mod(mk(0x10, 0x60, 0x29, "30 00 04 d2").c_str());
  mow(mk(0x60, 0x10, 0xA9, "").c_str());
  // Lecture simple région 0x20 : décodée
  mod(mk(0x10, 0x60, 0x20, "01 0b").c_str());
  mow(mk(0x60, 0x10, 0xA0, "00 4b").c_str());
  CHECK_EQ(p.data().battery, 75);

  for (const std::string& l : port.log) {
    CHECK(l.find("04 d2") == std::string::npos);      // le PIN n'apparaît nulle part
  }
  bool maskedGroup = false, maskedAll = false, maskedWrite = false;
  for (const std::string& l : port.log) {
    if (l.find("A  02 09 60 10 a8 06 e0 ** ** 01 **") == 0) maskedGroup = true;
    if (l.find("A  02 06 60 10 a8 ** ** **") == 0) maskedAll = true;
    if (l.find("B  02 08 10 60 29 30 00 ** ** **") == 0) maskedWrite = true;
  }
  CHECK(maskedGroup);
  CHECK(maskedAll);
  CHECK(maskedWrite);

  // Même garantie côté session active, si une réponse A8 arrive sans requête correspondante
  SimMower m;
  SessionConfig cfg;
  Session s(m, cfg);
  Frame f;
  CHECK(parseAll(hex(mk(0x60, 0x10, 0xA8, "04 d2").c_str()), f));
  s.onFrame(f, 5);
  for (const std::string& l : m.log) CHECK(l.find("04 d2") == std::string::npos);
  CHECK(!m.log.empty());

  // Fonctions de masquage
  int off; size_t ml;
  const uint16_t idx[] = {0x3001, 0x3000, 0x0020};
  CHECK(pinMaskResponse(0x28, idx, 3, 5, off, ml));  CHECK_EQ(off, 2); CHECK_EQ(ml, 2);
  CHECK(pinMaskResponse(0x28, idx, 3, 4, off, ml));  CHECK_EQ(off, 0); CHECK_EQ(ml, 4);   // longueur fausse : tout
  CHECK(!pinMaskResponse(0x28, idx, 1, 2, off, ml));                                      // pas de PIN demandé
  CHECK(!pinMaskResponse(0x20, idx, 3, 5, off, ml));
}

static void testStateJson(const char* dumpDir) {
  SimMower m;
  fillMower(m);
  SessionConfig cfg;
  cfg.gpsEnabled = true;
  Session s(m, cfg);
  s.setIdentity(T_IDENT, 5);
  GpsData g;
  nmeaParseLine("$GPGGA,123519,4807.038,N,00131.000,W,1,08,0.9,545.4,M,46.9,M,,*54", g, 0);
  s.setGpsBlock(makeGpsBlock(g, 100, 5000));
  run(s, m, 2000);

  static char buf[8192];
  NetInfo net; net.wifi = true; net.rssiDbm = -62; net.uptimeS = 3600; net.ip = "192.0.2.10"; net.mqtt = true;
  BuildInfo b; b.version = "test"; b.gps = true;
  TrackPoint tr[2] = {{481173000, -15166667}, {481173100, -15166700}};
  GpsView gv; gv.started = true; gv.baud = 38400; gv.data = g; gv.block = makeGpsBlock(g, 100, 5000);
  gv.track = tr; gv.trackCount = 2;

  size_t n = buildStateJson(buf, sizeof(buf), s.data(), s.diag(), gv, net, b, m.now);
  CHECK(n > 500);
  std::string js(buf);
  CHECK(js.find("\"state\":\"docked\"") != std::string::npos);
  CHECK(js.find("\"battery\":82") != std::string::npos);
  CHECK(js.find("\"session\":true") != std::string::npos);
  CHECK(js.find("\"rssi\":3") != std::string::npos);
  CHECK(js.find("\"clock\":\"2026-12-20 15:31:39\"") != std::string::npos);
  CHECK(js.find("\"level\":\"Faible\"") != std::string::npos);
  CHECK(js.find("\"signal_start\":true") != std::string::npos);
  CHECK(js.find("\"blade_hours\":10.0") != std::string::npos);
  CHECK(js.find("{\"start\":\"10:00\",\"end\":\"18:30\"") != std::string::npos);
  CHECK(js.find("\"pos\":[48.1173000,-1.5166667]") != std::string::npos);
  CHECK(js.find("\"actions\":false") != std::string::npos);
  CHECK(js.find("1234") == std::string::npos);        // PIN en décimal
  CHECK(js.find("04d2") == std::string::npos);
  CHECK(js.find("pin") == std::string::npos);
  if (dumpDir) { std::string p = std::string(dumpDir) + "/state.json"; FILE* f = fopen(p.c_str(), "w"); if (f) { fputs(buf, f); fclose(f); } }

  n = buildMqttState(buf, sizeof(buf), s.data(), s.diag(), b, m.now);
  CHECK(n > 100 && n < 1024);
  js = buf;
  CHECK(js.find("\"state\":\"En station\"") != std::string::npos);
  CHECK(js.find("\"security_level\":\"Faible\"") != std::string::npos);
  CHECK(js.find("\"plan_slots\":3") != std::string::npos);
  if (dumpDir) { std::string p = std::string(dumpDir) + "/mqtt_state.json"; FILE* f = fopen(p.c_str(), "w"); if (f) { fputs(buf, f); fclose(f); } }

  n = buildMqttPlan(buf, sizeof(buf), s.data());
  CHECK(n > 50);
  if (dumpDir) { std::string p = std::string(dumpDir) + "/mqtt_plan.json"; FILE* f = fopen(p.c_str(), "w"); if (f) { fputs(buf, f); fclose(f); } }
  n = buildMqttGps(buf, sizeof(buf), gv);
  CHECK(std::string(buf).find("\"latitude\":48.1173000") != std::string::npos);
  CHECK(std::string(buf).find("\"gps_accuracy\":5") != std::string::npos);
  if (dumpDir) { std::string p = std::string(dumpDir) + "/mqtt_gps.json"; FILE* f = fopen(p.c_str(), "w"); if (f) { fputs(buf, f); fclose(f); } }

  // Tondeuse jamais vue : document valide, état « offline », valeurs nulles
  SimMower off;
  off.silent = true;
  Session s2(off, cfg);
  run(s2, off, 1500);
  GpsView none;
  n = buildStateJson(buf, sizeof(buf), s2.data(), s2.diag(), none, net, b, off.now);
  CHECK(n > 200);
  js = buf;
  CHECK(js.find("\"state\":\"offline\"") != std::string::npos);
  CHECK(js.find("\"battery\":null") != std::string::npos);
  CHECK(js.find("\"session\":false") != std::string::npos);
  if (dumpDir) { std::string p = std::string(dumpDir) + "/state_offline.json"; FILE* f = fopen(p.c_str(), "w"); if (f) { fputs(buf, f); fclose(f); } }
  // Tampon trop petit : 0, pas de débordement
  char tiny[64];
  CHECK_EQ(buildStateJson(tiny, sizeof(tiny), s.data(), s.diag(), gv, net, b, m.now), 0);
}

// ---------------------------------------------------------------------------
//  Réglages modifiables (imow_settings) : logique pure
// ---------------------------------------------------------------------------
static setting::Request reqValue(setting::Id id, long v, bool confirm = false) {
  setting::Request r;
  r.id = id; r.value = v; r.confirm = confirm;
  return r;
}

static void testSettingsPure() {
  using namespace setting;
  // Table : chaque réglage a une clé unique, une taille égale à celle de la table des paramètres
  for (int i = 0; i < COUNT; i++) {
    const Def* d = find((Id)i);
    CHECK(d != nullptr);
    if (!d) continue;
    CHECK(findByKey(d->key) == d);
    CHECK(d->writeService == (d->readService | 0x01));          // 0x20 -> 0x21, 0x28 -> 0x29
    for (uint8_t st = 0; st < stepCount(*d); st++) {
      CHECK_EQ(param::sizeOf(d->readService, stepIndex(*d, st)), d->size);
      CHECK(isWritable(d->writeService, stepIndex(*d, st)));
    }
    CHECK(d->index != param::PIN_CODE && d->index != 0x3201);
  }
  CHECK(findByKey("pin") == nullptr);
  CHECK(findByKey("device_blocked") == nullptr);
  CHECK(!isWritable(0x29, 0x3000));
  CHECK(!isWritable(0x21, 0x3000));
  // Tout ce qui touche à la sécurité ou à l'installation exige une confirmation
  const Id conf[] = {SEC_LEVEL, KEYPAD_LOCK, SIG_ALARM, SIG_MENU, SIG_START, GPS_PROTECT, ANNEX_ZONE};
  for (Id id : conf) CHECK(find(id)->confirm);
  CHECK(!find(RAIN)->confirm);

  // Codage
  uint16_t w = 0xFFFF;
  CHECK(encodeValue(*find(AUTO_MODE), 1, w) && w == 0);         // activée = 0 sur le fil
  CHECK(encodeValue(*find(AUTO_MODE), 0, w) && w == 1);
  CHECK(encodeValue(*find(SEC_LEVEL), 0, w) && w == 0x0000);
  CHECK(encodeValue(*find(SEC_LEVEL), 1, w) && w == 0x04D0);
  CHECK(encodeValue(*find(SEC_LEVEL), 2, w) && w == 0x06E0);
  CHECK(encodeValue(*find(SEC_LEVEL), 3, w) && w == 0x07F0);
  CHECK(!encodeValue(*find(SEC_LEVEL), 4, w));
  CHECK(encodeValue(*find(KEYPAD_LOCK), 1, w) && w == 0x0800);
  CHECK(encodeValue(*find(SIG_START), 1, w) && w == 0x4000);
  CHECK(encodeValue(*find(SIG_START), 0, w) && w == 0);
  CHECK(encodeValue(*find(ANNEX_ZONE), 1, w) && w == 0x1000);
  CHECK(encodeValue(*find(RAIN), 4, w) && w == 4);
  CHECK(!encodeValue(*find(RAIN), 5, w));
  CHECK(!encodeValue(*find(RAIN), -1, w));
  CHECK(!encodeValue(*find(CORRIDOR), 3, w));
  CHECK(!encodeValue(*find(ENERGY), 2, w));
  CHECK(encodeValue(*find(WEEK_MINUTES), 1230, w) && w == 1230);
  CHECK(!encodeValue(*find(WEEK_MINUTES), 1215, w));            // pas de 30 minutes
  CHECK(!encodeValue(*find(WEEK_MINUTES), 30, w));
  CHECK(!encodeValue(*find(WEEK_MINUTES), 10110, w));
  CHECK(!encodeValue(*find(START_POINTS), 1, w));               // pas une valeur simple
  CHECK(validate(reqValue(RAIN, 3)) == nullptr);
  CHECK(validate(reqValue(RAIN, 9)) != nullptr);
  CHECK(validate(reqValue(COUNT, 0)) != nullptr);

  // Valeur lue
  MowerData m;
  long v = 99;
  CHECK(!currentValue(*find(RAIN), m, v));                      // pas encore lue
  const uint8_t sec[2] = {0x44, 0xD0};
  applyValue(0x28, 0x3001, sec, 2, m);
  CHECK(currentValue(*find(SEC_LEVEL), m, v) && v == 1);
  CHECK(currentValue(*find(SIG_START), m, v) && v == 1);
  CHECK(currentValue(*find(KEYPAD_LOCK), m, v) && v == 0);
  const uint8_t odd[2] = {0x00, 0x10};
  applyValue(0x28, 0x3001, odd, 2, m);
  CHECK(currentValue(*find(SEC_LEVEL), m, v) && v == -1);       // niveau inconnu
  const uint8_t on[2] = {0, 0};
  applyValue(0x20, 0x6021, on, 2, m);
  CHECK(currentValue(*find(AUTO_MODE), m, v) && v == 1);

  // Points de départ
  setting::Request p;
  p.id = START_POINTS;
  const uint16_t okPts[3][4] = {{135, 172, 50, 0}, {30, 20, 10, 0}, {20, 20, 5, 0}};
  memcpy(p.points, okPts, sizeof(okPts));
  CHECK(validate(p) == nullptr);
  p.points[1][3] = 50;                                          // somme 110 %
  CHECK(validate(p) != nullptr);
  p.points[1][3] = 5;                                           // pas de 10
  CHECK(validate(p) != nullptr);
  p.points[1][3] = 0; p.points[0][2] = 2001;
  CHECK(validate(p) != nullptr);
  p.points[0][2] = 50; p.points[2][0] = 101;
  CHECK(validate(p) != nullptr);

  // Plan : reconstruction à partir du bloc lu
  uint8_t plan[112];
  memset(plan, 0, sizeof(plan));
  Bytes monday = hex("24 27 01 00 3c 6f 41 09 78 7e 11 00 00 00 00 07");   // drapeaux 0x40 et 0x10, octets non compris
  memcpy(plan, monday.data(), 16);
  Bytes sunday = hex("30 48 21 00");
  memcpy(plan + 96, sunday.data(), 4);
  DayReq days[PLAN_DAYS] = {};
  days[0].n = 2;
  days[0].slot[0] = SlotReq{0x3c, 0x6c, true, 1};                          // 2e créneau raccourci et désactivé
  days[0].slot[1] = SlotReq{0x78, 0x7e, false, 2};                         // 3e conservé ; le 1er est supprimé
  days[1].n = 1;
  days[1].slot[0] = SlotReq{48, 72, false, -1};                            // nouveau
  days[6].n = 1;
  days[6].slot[0] = SlotReq{0x30, 0x48, false, 0};                         // réactivé
  uint8_t out[112];
  CHECK(buildPlan(plan, days, out) == nullptr);
  CHECK(Bytes(out, out + 16) == hex("3c 6c 61 09 78 7e 11 00 00 00 00 00 00 00 00 07"));
  CHECK(Bytes(out + 16, out + 32) == hex("30 48 01 00 00 00 00 00 00 00 00 00 00 00 00 00"));
  CHECK(Bytes(out + 96, out + 100) == hex("30 48 01 00"));
  for (int i = 32; i < 96; i++) CHECK_EQ(out[i], 0);
  // Demande « à l'identique » : bloc inchangé octet pour octet
  DayReq same[PLAN_DAYS] = {};
  same[0].n = 3;
  same[0].slot[0] = SlotReq{0x24, 0x27, false, 0};
  same[0].slot[1] = SlotReq{0x3c, 0x6f, false, 1};
  same[0].slot[2] = SlotReq{0x78, 0x7e, false, 2};
  same[6].n = 1;
  same[6].slot[0] = SlotReq{0x30, 0x48, true, 0};
  CHECK(buildPlan(plan, same, out) == nullptr);
  CHECK(memcmp(out, plan, 112) == 0);
  // Origine absente du bloc lu, ou 4e temps actif présent : refus
  DayReq ghost[PLAN_DAYS] = {};
  ghost[2].n = 1;
  ghost[2].slot[0] = SlotReq{10, 20, false, 0};
  CHECK(buildPlan(plan, ghost, out) != nullptr);
  uint8_t four[112];
  memcpy(four, plan, 112);
  four[14] = 0x01;
  CHECK(buildPlan(four, same, out) != nullptr);
  CHECK(planHash(plan) != planHash(four));
  CHECK_EQ(planHash(plan), planHash(plan));

  // Validation du plan
  setting::Request pr;
  pr.id = WEEK_PLAN;
  memcpy(pr.days, days, sizeof(days));
  CHECK(validate(pr) != nullptr);                               // empreinte absente
  pr.hasBase = true;
  CHECK(validate(pr) == nullptr);
  pr.days[0].slot[1].s = 0x6b;                                  // chevauche le précédent (fin 0x6c)
  CHECK(validate(pr) != nullptr);
  pr.days[0].slot[1].s = 0x6c;                                  // contigu : admis
  CHECK(validate(pr) == nullptr);
  pr.days[0].slot[1].e = 0x6c;                                  // fin = début
  CHECK(validate(pr) != nullptr);
  pr.days[0].slot[1].e = 145;
  CHECK(validate(pr) != nullptr);
  pr.days[0].slot[1].e = 144;                                   // minuit : admis
  CHECK(validate(pr) == nullptr);
  pr.days[0].slot[1].from = 1;                                  // même origine deux fois
  CHECK(validate(pr) != nullptr);

  // Lecture des demandes JSON
  setting::Request q;
  CHECK(parseRequest("{\"key\":\"rain\",\"value\":3}", q) == nullptr);
  CHECK(q.id == RAIN && q.value == 3 && !q.confirm);
  CHECK(parseRequest(" { \"value\" : true , \"key\" : \"auto\" } ", q) == nullptr);
  CHECK(q.id == AUTO_MODE && q.value == 1);
  CHECK(parseRequest("{\"key\":\"energy\",\"value\":\"ECO\"}", q) == nullptr);
  CHECK(q.id == ENERGY && q.value == 0);
  CHECK(parseRequest("{\"key\":\"security_level\",\"value\":\"Moyenne\",\"confirm\":true,\"x\":[1,{\"y\":null}]}", q) == nullptr);
  CHECK(q.id == SEC_LEVEL && q.value == 2 && q.confirm);
  CHECK(parseRequest("{\"key\":\"pin\",\"value\":1234}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"rain\"}", q) != nullptr);
  CHECK(parseRequest("{\"value\":3}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"rain\",\"value\":3.5}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"rain\",\"value\":3} x", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"rain\",\"value\":3", q) != nullptr);
  CHECK(parseRequest("", q) != nullptr);
  CHECK(parseRequest(nullptr, q) != nullptr);
  CHECK(parseRequest("{\"key\":\"rain\",\"value\":99999999999999}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"rain\",\"value\":7}", q) == nullptr && validate(q) != nullptr);   // bien formée mais hors bornes
  CHECK(parseRequest("{\"key\":\"start_points\",\"points\":[{\"distance\":135,\"frequency\":30,\"radius\":20},"
                     "{\"distance\":172,\"frequency\":20,\"radius\":20},{\"distance\":50,\"frequency\":10,\"radius\":5},"
                     "{\"distance\":0,\"frequency\":0,\"radius\":0}]}", q) == nullptr);
  CHECK(q.id == START_POINTS && memcmp(q.points, okPts, sizeof(okPts)) == 0 && validate(q) == nullptr);
  CHECK(parseRequest("{\"key\":\"start_points\",\"points\":[{\"distance\":1,\"frequency\":0,\"radius\":0}]}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"start_points\",\"points\":[{\"distance\":1},{},{},{}]}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"start_points\",\"value\":1}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"plan\",\"base\":123456,\"days\":[[{\"s\":60,\"e\":108,\"off\":true,\"from\":1},"
                     "{\"s\":120,\"e\":126,\"off\":false,\"from\":2}],[{\"s\":48,\"e\":72}],[],[],[],[],[]]}", q) == nullptr);
  CHECK(q.id == WEEK_PLAN && q.hasBase && q.planBase == 123456u);
  CHECK(q.days[0].n == 2 && q.days[0].slot[0].off && q.days[0].slot[0].from == 1 && q.days[0].slot[1].s == 120);
  CHECK(q.days[1].n == 1 && q.days[1].slot[0].from == -1 && !q.days[1].slot[0].off && q.days[6].n == 0);
  CHECK(validate(q) == nullptr);
  CHECK(parseRequest("{\"key\":\"plan\",\"base\":1,\"days\":[[],[],[],[],[],[]]}", q) != nullptr);           // six jours
  CHECK(parseRequest("{\"key\":\"plan\",\"base\":1,\"days\":[[{\"s\":1,\"e\":2},{\"s\":3,\"e\":4},{\"s\":5,\"e\":6},"
                     "{\"s\":7,\"e\":8}],[],[],[],[],[],[]]}", q) != nullptr);                              // quatre créneaux
  CHECK(parseRequest("{\"key\":\"plan\",\"base\":1,\"days\":[[{\"s\":1}],[],[],[],[],[],[]]}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"plan\",\"base\":1,\"days\":[[{\"s\":1,\"e\":200}],[],[],[],[],[],[]]}", q) != nullptr);
  CHECK(parseRequest("{\"key\":\"plan\",\"days\":[[],[],[],[],[],[],[]]}", q) == nullptr && validate(q) != nullptr);  // sans empreinte

  // Forme simple (MQTT)
  CHECK(parseSimple("auto", "ON", q) == nullptr && q.id == AUTO_MODE && q.value == 1);
  CHECK(parseSimple("auto", "OFF", q) == nullptr && q.value == 0);
  CHECK(parseSimple("corridor", "Large", q) == nullptr && q.id == CORRIDOR && q.value == 2);
  CHECK(parseSimple("plan_type", "Dynamique", q) == nullptr && q.value == 1);
  CHECK(parseSimple("week_minutes", "1230", q) == nullptr && q.value == 1230);
  CHECK(parseSimple("rain", "abc", q) != nullptr);
  CHECK(parseSimple("rain", "", q) != nullptr);
  CHECK(parseSimple("plan", "1", q) != nullptr);
  CHECK(parseSimple("pin", "1234", q) != nullptr);
}

// ---------------------------------------------------------------------------
//  Réglages modifiables : déroulé sur le bus (lecture préalable, écriture, relecture)
// ---------------------------------------------------------------------------
struct SetRig {
  SimMower m;
  SessionConfig cfg;
  Session* s = nullptr;
  SetRig(bool enabled = true, uint8_t frameLog = 1) {
    fillMower(m);
    cfg.settingsWrite = enabled;
    cfg.frameLog = frameLog;
  }
  ~SetRig() { delete s; }
  void start(uint32_t ms = 1500) {
    s = new Session(m, cfg);
    s->setIdentity(T_IDENT, 5);
    run(*s, m, ms);
  }
  // Trames émises depuis `from`, hors cycle : celles d'un service donné
  std::vector<Bytes> sent(uint8_t svc, size_t from = 0) const {
    std::vector<Bytes> v;
    for (size_t i = from; i < m.tx.size(); i++) if (m.tx[i].service == svc) v.push_back(m.tx[i].payload);
    return v;
  }
  const SettingResult& res(setting::Id id) const { return s->settings().result[id]; }
};

static void testSettingsSession() {
  using namespace setting;
  // 1) Scalaire par 0x29 : lecture préalable, UNE écriture, relecture, résultat « relue identique »
  {
    SetRig r(true, 0);                                 // même au niveau 0, tout est journalisé
    CHECK_EQ(Session(r.m, r.cfg).cmdSetting(reqValue(RAIN, 3), 0), CMD_NO_SESSION);
    r.start();
    CHECK(r.s->up());
    CHECK(r.s->settings().enabled);
    CHECK_EQ(r.res(RAIN).outcome, SET_NONE);
    size_t n0 = r.m.tx.size();
    size_t l0 = r.m.log.size();
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 9), r.m.now), CMD_BAD_ARG);
    CHECK(r.s->lastSettingError()[0] != 0);
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 3), r.m.now), CMD_OK);
    CHECK_EQ(r.res(RAIN).outcome, SET_PENDING);
    CHECK(r.s->settings().busy);
    CHECK_EQ(r.s->cmdSetting(reqValue(EDGE, 1), r.m.now), CMD_BUSY);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK(!r.s->settings().busy);
    CHECK_EQ(r.res(RAIN).outcome, SET_VERIFIED);
    CHECK_EQ(r.res(RAIN).index, 0x3100);
    CHECK_EQ(r.res(EDGE).outcome, SET_NONE);
    std::vector<Bytes> w = r.sent(SVC_WRITE_BLOCK, n0);
    CHECK_EQ(w.size(), 1u);
    if (w.size() == 1) CHECK(w[0] == hex("31 00 00 03"));
    // ordre : lecture seule de 0x3100, écriture, relecture seule de 0x3100
    int state = 0;
    for (size_t i = n0; i < r.m.tx.size(); i++) {
      const SimMower::Tx& t = r.m.tx[i];
      if (state == 0 && t.service == SVC_READ_BLOCK && t.payload == hex("31 00")) state = 1;
      else if (state == 1 && t.service == SVC_WRITE_BLOCK) state = 2;
      else if (state == 2 && t.service == SVC_READ_BLOCK && t.payload == hex("31 00")) state = 3;
    }
    CHECK_EQ(state, 3);
    CHECK_EQ(r.s->data().rain, 3);                     // l'état publié suit la relecture
    // journal : trame émise, réponse, résultat
    bool txLog = false, rxLog = false, askLog = false, resLog = false;
    for (size_t i = l0; i < r.m.log.size(); i++) {
      const std::string& l = r.m.log[i];
      if (l.find("TX 02 08 10 60 29 31 00 00 03") == 0) txLog = true;
      if (l.find("RX 02 04 60 10 a9") == 0) rxLog = true;
      if (l.find("RÉGLAGE demandé") == 0) askLog = true;
      if (l.find("RÉGLAGE « rain » 0x3100 : acquittée et relue identique") == 0) resLog = true;
    }
    CHECK(txLog); CHECK(rxLog); CHECK(askLog); CHECK(resLog);
    // Réécrire la valeur déjà en place est permis (premier essai conseillé sur la tondeuse)
    n0 = r.m.tx.size();
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 3), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(RAIN).outcome, SET_VERIFIED);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK, n0).size(), 1u);
    // Taille 1 (mode énergie) et les autres scalaires
    struct { Id id; long v; const char* frame; } cases[] = {
      {ENERGY, 0, "00 20 00"}, {EDGE, 1, "50 01 00 01"}, {PLAN_TYPE, 0, "40 0b 00 00"}, {CORRIDOR, 1, "20 20 00 01"},
    };
    for (auto& c : cases) {
      n0 = r.m.tx.size();
      CHECK_EQ(r.s->cmdSetting(reqValue(c.id, c.v), r.m.now), CMD_OK);
      run(*r.s, r.m, r.m.now + 1500);
      CHECK_EQ(r.res(c.id).outcome, SET_VERIFIED);
      w = r.sent(SVC_WRITE_BLOCK, n0);
      CHECK_EQ(w.size(), 1u);
      if (w.size() == 1) CHECK(w[0] == hex(c.frame));
    }
    CHECK_EQ(r.s->data().energy, 0);
    CHECK_EQ(r.s->data().corridor, 1);
    CHECK_EQ(r.s->diag().nacks, 0);
    CHECK_EQ(r.s->diag().sessions, 1);
    checkTxSafety(r.m, false, true);
    for (const std::string& l : r.m.log) CHECK(l.find("04 d2") == std::string::npos);
  }
  // 2) Région 0x20 : commande automatique et durée hebdomadaire par 0x21
  {
    SetRig r;
    r.start();
    size_t n0 = r.m.tx.size();
    CHECK_EQ(r.s->cmdSetting(reqValue(AUTO_MODE, 0), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(AUTO_MODE).outcome, SET_VERIFIED);
    CHECK_EQ(r.s->cmdSetting(reqValue(WEEK_MINUTES, 1215), r.m.now), CMD_BAD_ARG);
    CHECK_EQ(r.s->cmdSetting(reqValue(WEEK_MINUTES, 1230), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(WEEK_MINUTES).outcome, SET_VERIFIED);
    std::vector<Bytes> w;
    for (size_t i = n0; i < r.m.tx.size(); i++)
      if (r.m.tx[i].service == SVC_WRITE_PARAM && param::writeClass(SVC_WRITE_PARAM, rdU16(r.m.tx[i].payload.data())) == param::WC_SETTING)
        w.push_back(r.m.tx[i].payload);
    CHECK_EQ(w.size(), 2u);
    if (w.size() == 2) { CHECK(w[0] == hex("60 21 00 01")); CHECK(w[1] == hex("08 11 04 ce")); }
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 0u);
    CHECK_EQ(r.s->data().autoOff, 1);
    CHECK_EQ(r.s->data().weekMinutes, 1230);
    checkTxSafety(r.m, false, true);
  }
  // 3) Champ de bits 0x3001 : repart de la valeur RELUE, ne touche que les bits du réglage
  {
    SetRig r;
    r.start();
    CHECK_EQ(r.s->cmdSetting(reqValue(SEC_LEVEL, 2), r.m.now), CMD_NEED_CONFIRM);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 0u);
    // La valeur change sur la tondeuse (au clavier) sans que la passerelle l'ait encore relue
    r.m.set(0x28, 0x3001, hex("54 d0"));               // + signal alarme
    CHECK_EQ(r.s->data().security, 0x44d0);
    CHECK_EQ(r.s->cmdSetting(reqValue(SEC_LEVEL, 2, true), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(SEC_LEVEL).outcome, SET_VERIFIED);
    std::vector<Bytes> w = r.sent(SVC_WRITE_BLOCK);
    CHECK_EQ(w.size(), 1u);
    if (w.size() == 1) CHECK(w[0] == hex("30 01 56 e0"));     // niveau Moyenne, signaux conservés
    CHECK_EQ(r.s->cmdSetting(reqValue(KEYPAD_LOCK, 1, true), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.s->cmdSetting(reqValue(SIG_START, 0, true), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.s->cmdSetting(reqValue(SEC_LEVEL, 0, true), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    w = r.sent(SVC_WRITE_BLOCK);
    CHECK_EQ(w.size(), 4u);
    if (w.size() == 4) {
      CHECK(w[1] == hex("30 01 5e e0"));
      CHECK(w[2] == hex("30 01 1e e0"));
      CHECK(w[3] == hex("30 01 18 00"));
    }
    CHECK_EQ(r.res(KEYPAD_LOCK).outcome, SET_VERIFIED);
    CHECK_EQ(r.res(SIG_START).outcome, SET_VERIFIED);
    CHECK_EQ(r.s->data().security, 0x1800);
    // Zone annexe (0x3010) : mêmes règles, les autres bits du champ sont conservés
    r.m.set(0x28, 0x3010, hex("00 a5"));
    run(*r.s, r.m, r.m.now + 31000);                   // relecture périodique des réglages
    CHECK_EQ(r.s->cmdSetting(reqValue(ANNEX_ZONE, 1), r.m.now), CMD_NEED_CONFIRM);
    CHECK_EQ(r.s->cmdSetting(reqValue(ANNEX_ZONE, 1, true), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(ANNEX_ZONE).outcome, SET_VERIFIED);
    w = r.sent(SVC_WRITE_BLOCK);
    CHECK(w.back() == hex("30 10 10 a5"));
    checkTxSafety(r.m, false, true);
  }
  // 4) Points de départ : trois tableaux, chacun lu, écrit puis relu
  {
    SetRig r;
    r.start();
    setting::Request p;
    p.id = START_POINTS;
    const uint16_t pts[3][4] = {{135, 172, 50, 0}, {30, 20, 10, 0}, {20, 20, 5, 0}};
    memcpy(p.points, pts, sizeof(pts));
    CHECK_EQ(r.s->cmdSetting(p, r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 2000);
    CHECK_EQ(r.res(START_POINTS).outcome, SET_VERIFIED);
    std::vector<Bytes> w = r.sent(SVC_WRITE_BLOCK);
    CHECK_EQ(w.size(), 3u);
    if (w.size() == 3) {
      CHECK(w[0] == hex("40 10 00 87 00 ac 00 32 00 00"));
      CHECK(w[1] == hex("40 11 00 1e 00 14 00 0a 00 00"));
      CHECK(w[2] == hex("40 12 00 14 00 14 00 05 00 00"));
    }
    CHECK_EQ(r.s->data().spDistance[2], 50);
    CHECK_EQ(r.s->data().spFrequency[2], 10);
    CHECK_EQ(r.s->data().spRadius[2], 5);
    // Refus au 2e tableau : on s'arrête là, le 3e n'est pas écrit
    r.m.writeNackIdx = 0x4011;
    r.m.writeNackCode = 0x06;
    p.points[1][2] = 20;
    p.points[2][2] = 9;
    size_t n0 = r.m.tx.size();
    CHECK_EQ(r.s->cmdSetting(p, r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 2000);
    CHECK_EQ(r.res(START_POINTS).outcome, SET_REFUSED);
    CHECK_EQ(r.res(START_POINTS).index, 0x4011);
    CHECK_EQ(r.res(START_POINTS).code, 0x06);
    w = r.sent(SVC_WRITE_BLOCK, n0);
    CHECK_EQ(w.size(), 2u);
    if (w.size() == 2) CHECK(rdU16(w[1].data()) == 0x4011);
    checkTxSafety(r.m, false, true);
  }
  // 5) Plan de tonte : bloc entier reconstruit à partir du bloc relu, empreinte contrôlée
  {
    SetRig r;
    Bytes plan(112, 0);
    Bytes monday = hex("24 27 01 00 3c 6f 41 00 78 7e 01 00 00 00 00 00");
    memcpy(plan.data(), monday.data(), 16);
    r.m.set(0x28, 0x4000, plan);
    r.start();
    setting::Request p;
    p.id = WEEK_PLAN;
    p.days[0].n = 2;
    p.days[0].slot[0] = SlotReq{0x24, 0x27, false, 0};
    p.days[0].slot[1] = SlotReq{0x3c, 0x6c, true, 1};
    p.days[1].n = 1;
    p.days[1].slot[0] = SlotReq{48, 72, false, -1};
    CHECK_EQ(r.s->cmdSetting(p, r.m.now), CMD_BAD_ARG);        // sans empreinte
    p.hasBase = true;
    p.planBase = planHash(plan.data()) ^ 1u;                   // plan affiché périmé
    CHECK_EQ(r.s->cmdSetting(p, r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(WEEK_PLAN).outcome, SET_ABORTED);
    CHECK_EQ(r.res(WEEK_PLAN).abort, AB_CHANGED);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 0u);
    p.planBase = planHash(plan.data());
    CHECK_EQ(r.s->cmdSetting(p, r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(WEEK_PLAN).outcome, SET_VERIFIED);
    std::vector<Bytes> w = r.sent(SVC_WRITE_BLOCK);
    CHECK_EQ(w.size(), 1u);
    if (w.size() == 1) {
      CHECK_EQ(w[0].size(), 114u);
      CHECK(Bytes(w[0].begin(), w[0].begin() + 2) == hex("40 00"));
      CHECK(Bytes(w[0].begin() + 2, w[0].begin() + 18) == hex("24 27 01 00 3c 6c 61 00 00 00 00 00 00 00 00 00"));
      CHECK(Bytes(w[0].begin() + 18, w[0].begin() + 22) == hex("30 48 01 00"));
    }
    CHECK_EQ(planSlot(r.s->data(), 0, 1).end10, 0x6c);
    CHECK(planSlot(r.s->data(), 0, 1).flags & SLOT_OFF);
    CHECK(!slotUsed(planSlot(r.s->data(), 0, 2)));
    CHECK(slotUsed(planSlot(r.s->data(), 1, 0)));
    // La même demande rejouée : l'empreinte ne correspond plus -> rien n'est écrit
    CHECK_EQ(r.s->cmdSetting(p, r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.res(WEEK_PLAN).outcome, SET_ABORTED);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 1u);
    checkTxSafety(r.m, false, true);
  }
  // 6) Refus : rapporté tel quel, JAMAIS réémis
  {
    SetRig r;
    r.m.writeNackIdx = 0x3100;
    r.m.writeNackCode = 0x04;
    r.start();
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 4), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 8000);
    CHECK_EQ(r.res(RAIN).outcome, SET_REFUSED);
    CHECK_EQ(r.res(RAIN).service, SVC_WRITE_BLOCK);
    CHECK_EQ(r.res(RAIN).code, 0x04);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 1u);
    CHECK_EQ(r.s->data().rain, 2);
    CHECK(r.s->up());
    CHECK_EQ(r.s->diag().sessions, 1);                 // un refus d'écriture ne fait pas rouvrir la session
    bool raw = false;
    for (const std::string& l : r.m.log) if (l.find("7f 29 04") != std::string::npos) raw = true;
    CHECK(raw);
  }
  // 7) Acquittée mais valeur relue différente
  {
    SetRig r;
    r.m.ackNoStoreIdx = 0x2020;
    r.start();
    CHECK_EQ(r.s->cmdSetting(reqValue(CORRIDOR, 0), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 5000);
    CHECK_EQ(r.res(CORRIDOR).outcome, SET_MISMATCH);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 1u);      // pas de nouvel essai
    CHECK_EQ(r.s->data().corridor, 2);
  }
  // 8) Écriture sans réponse : « sans réponse », pas de réémission même après réouverture
  {
    SetRig r;
    r.m.muteWriteIdx = 0x5001;
    r.start();
    CHECK_EQ(r.s->cmdSetting(reqValue(EDGE, 0), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 8000);
    CHECK_EQ(r.res(EDGE).outcome, SET_TIMEOUT);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 1u);
    CHECK(!r.s->settings().busy);
    CHECK(r.s->up());
    CHECK_EQ(r.s->data().edgePerWeek, 0);              // la relecture périodique dit ce qu'il en est vraiment
  }
  // 9) Lecture préalable refusée : rien n'est écrit
  {
    SetRig r;
    r.start();
    r.m.readNackIdx = 0x3100;
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 4), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 3000);
    CHECK_EQ(r.res(RAIN).outcome, SET_ABORTED);
    CHECK_EQ(r.res(RAIN).abort, AB_PREREAD);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 0u);
  }
  // 10) La session se ferme avant l'écriture : demande abandonnée, jamais émise en retard
  {
    SetRig r;
    r.start();
    while (!r.m.havePendingResp) { r.s->tick(r.m.now); r.m.now++; }   // une requête du cycle est en vol
    r.m.havePendingResp = false;
    r.m.silent = true;
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 4), r.m.now), CMD_OK);
    run(*r.s, r.m, r.m.now + 3000);
    CHECK_EQ(r.res(RAIN).outcome, SET_ABORTED);
    CHECK_EQ(r.res(RAIN).abort, AB_SESSION);
    CHECK(!r.s->settings().busy);
    r.m.silent = false;
    r.m.reboot();
    run(*r.s, r.m, r.m.now + 4000);
    CHECK(r.s->up());
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 0u);
    CHECK_EQ(r.s->data().rain, 2);
  }
  // 11) Réglage jamais lu : refusé d'emblée
  {
    SetRig r;
    r.m.unsupported.push_back(0x3100);
    r.start(5000);
    CHECK(r.s->up());
    CHECK(!r.s->data().has(MowerData::S_RAIN));
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 3), r.m.now), CMD_NO_READ);
    run(*r.s, r.m, r.m.now + 1500);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 0u);
  }
  // 12) Option non compilée : tout est refusé, aucune trame 0x29, aucune écriture de réglage par 0x21
  {
    SetRig r(false);
    r.start();
    CHECK(!r.s->settings().enabled);
    CHECK_EQ(r.s->cmdSetting(reqValue(RAIN, 3), r.m.now), CMD_DISABLED);
    CHECK_EQ(r.s->cmdSetting(reqValue(AUTO_MODE, 0), r.m.now), CMD_DISABLED);
    CHECK_EQ(r.s->cmdSetting(reqValue(SEC_LEVEL, 0, true), r.m.now), CMD_DISABLED);
    run(*r.s, r.m, r.m.now + 3000);
    CHECK_EQ(r.sent(SVC_WRITE_BLOCK).size(), 0u);
    checkTxSafety(r.m, false, false);
  }
  // 13) Option active : le fichier d'identité ne peut toujours pas écrire un réglage
  {
    SimMower m;
    fillMower(m);
    SessionConfig cfg;
    cfg.settingsWrite = true;
    Session s(m, cfg);
    s.setIdentity(T_IDENT_BAD, 5);
    run(s, m, 2000);
    CHECK(s.up());
    CHECK_EQ(s.diag().refusedWrites, 3);
    CHECK_EQ(countTx(m, SVC_WRITE_BLOCK), 0);
    checkTxSafety(m, false, false);
  }
}

static void testSettingsJson() {
  using namespace setting;
  SetRig r;
  r.m.writeNackIdx = 0x5001;
  r.m.writeNackCode = 0x06;
  r.start(2000);
  r.s->cmdSetting(reqValue(RAIN, 3), r.m.now);
  run(*r.s, r.m, r.m.now + 1500);
  r.s->cmdSetting(reqValue(EDGE, 1), r.m.now);
  run(*r.s, r.m, r.m.now + 1500);

  static char buf[12288];
  NetInfo net; net.wifi = true; net.ip = "192.0.2.10";
  BuildInfo b; b.version = "test"; b.settingsWrite = true;
  GpsView gv;
  size_t n = buildStateJson(buf, sizeof(buf), r.s->data(), r.s->diag(), gv, net, b, r.m.now, &r.s->settings());
  CHECK(n > 1000 && n < 8192);
  std::string js(buf);
  CHECK(js.find("\"settings_write\":true") != std::string::npos);
  CHECK(js.find("\"settings\":{\"write\":true,\"busy\":false,\"plan_base\":") != std::string::npos);
  CHECK(js.find("\"rain\":{\"value\":3,\"read\":true,\"writable\":true,\"confirm\":false,\"result\":{\"outcome\":\"verified\","
                "\"label\":\"acquittée et relue identique\",\"index\":\"0x3100\"") != std::string::npos);
  CHECK(js.find("\"edge_per_week\":{\"value\":2,\"read\":true,\"writable\":true,\"confirm\":false,\"result\":{\"outcome\":\"refused\","
                "\"label\":\"refusée par la tondeuse\",\"index\":\"0x5001\",\"nack\":\"7f 29 06\",\"nack_label\":\"ConditionsNotCorrect\"") != std::string::npos);
  CHECK(js.find("\"security_level\":{\"value\":1,\"read\":true,\"writable\":true,\"confirm\":true,\"result\":null}") != std::string::npos);
  CHECK(js.find("\"auto\":{\"value\":1,") != std::string::npos);
  CHECK(js.find("\"start_points\":{\"read\":true,\"writable\":true,\"confirm\":false,\"result\":null}") != std::string::npos);
  CHECK(js.find("\"plan\":{\"read\":true,") != std::string::npos);
  CHECK(js.find("\"s\":60,\"e\":111,\"off\":false,\"skipped\":false,\"flags\":65,\"i\":1}") != std::string::npos);
  CHECK(js.find("1234") == std::string::npos);
  CHECK(js.find("04d2") == std::string::npos);
  CHECK(js.find("pin") == std::string::npos);
  char want[40];
  snprintf(want, sizeof(want), "\"plan_base\":%lu,", (unsigned long)planHash(r.s->data().plan));
  CHECK(js.find(want) != std::string::npos);

  // Option non compilée, ou écoute seule : rien n'est annoncé modifiable
  BuildInfo off; off.version = "test";
  n = buildStateJson(buf, sizeof(buf), r.s->data(), r.s->diag(), gv, net, off, r.m.now, &r.s->settings());
  js = buf;
  CHECK(n > 0 && js.find("\"settings_write\":false") != std::string::npos);
  CHECK(js.find("\"writable\":true") == std::string::npos);
  BuildInfo lo; lo.version = "test"; lo.settingsWrite = true; lo.listenOnly = true;
  n = buildStateJson(buf, sizeof(buf), r.s->data(), r.s->diag(), gv, net, lo, r.m.now, &r.s->settings());
  js = buf;
  CHECK(n > 0 && js.find("\"writable\":true") == std::string::npos);
  CHECK(js.find("\"settings\":{\"write\":false") != std::string::npos);
  // Sans état d'écriture (appel historique) : bloc présent, lecture seule
  n = buildStateJson(buf, sizeof(buf), r.s->data(), r.s->diag(), gv, net, b, r.m.now);
  js = buf;
  CHECK(n > 0 && js.find("\"settings\":{\"write\":false") != std::string::npos);
}

int main(int argc, char** argv) {
  const char* dumpDir = argc > 1 ? argv[1] : nullptr;
  testFrames();
  testSeedKey();
  testTable();
  testDecode();
  testGps();
  testJsonAndLog();
  testSessionNominal();
  testSessionSilenceAndReboot();
  testSessionFallbacks();
  testGpsWrites();
  testActions();
  testPassive();
  testStateJson(dumpDir);
  testSettingsPure();
  testSettingsSession();
  testSettingsJson();
  printf("%d vérifications, %d échec(s)\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
