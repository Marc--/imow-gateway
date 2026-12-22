// Documents JSON de l'API web et de MQTT. Voir state_json.h.
#include "state_json.h"
#include "json_writer.h"
#include <stdio.h>

namespace imow {

int rssiLevel(int dbm) {
  return dbm >= -55 ? 4 : dbm >= -65 ? 3 : dbm >= -75 ? 2 : dbm >= -85 ? 1 : 0;
}

namespace {

bool mowerOnline(const SessionDiag& d, uint32_t nowMs) {
  if (d.state == SS_UP) return true;
  // En écoute seule : « en ligne » si la tondeuse a parlé dans les 3 dernières secondes.
  return d.state == SS_LISTEN && d.everRx && (uint32_t)(nowMs - d.lastRxMs) < 3000u;
}

const char* stateKeyFor(const MowerData& m, bool online) {
  if (!online) return "offline";
  if (!m.has(MowerData::S_STATE)) return "unknown";
  return stateKey(m.state);
}

void clockField(JsonW& j, const char* key, bool have, uint32_t secs) {
  if (!have || secs == 0) { j.null(key); return; }
  char t[20];
  formatClock(secs, t);
  j.str(key, t);
}

void boolOrNull(JsonW& j, const char* key, bool have, bool v) {
  if (have) j.boolean(key, v); else j.null(key);
}
void numOrNull(JsonW& j, const char* key, bool have, unsigned long v) {
  if (have) j.unum(key, v); else j.null(key);
}
void strOrNull(JsonW& j, const char* key, bool have, const char* v) {
  if (have) j.str(key, v); else j.null(key);
}

int planSlotCount(const MowerData& m) {
  int n = 0;
  for (int d = 0; d < PLAN_DAYS; d++)
    for (int s = 0; s < PLAN_SLOTS_PER_DAY; s++)
      if (slotUsed(planSlot(m, d, s))) n++;
  return n;
}

// Tableau de 7 jours (lundi en premier), chacun une liste de temps actifs.
void planArray(JsonW& j, const char* key, const MowerData& m) {
  j.beginArr(key);
  for (int d = 0; d < PLAN_DAYS; d++) {
    j.beginArr();
    for (int s = 0; s < PLAN_SLOTS_PER_DAY; s++) {
      PlanSlot sl = planSlot(m, d, s);
      if (!slotUsed(sl)) continue;
      char a[6], b[6];
      formatTime10(sl.start10, a);
      formatTime10(sl.end10, b);
      j.beginObj();
      j.str("start", a);
      j.str("end", b);
      j.unum("s", sl.start10);                 // pas de 10 minutes depuis minuit
      j.unum("e", sl.end10);
      j.boolean("off", (sl.flags & SLOT_OFF) != 0);
      j.boolean("skipped", (sl.flags & SLOT_SKIPPED) != 0);
      j.unum("flags", sl.flags);
      j.num("i", s);                           // emplacement dans le jour (« from » d'une modification)
      j.endObj();
    }
    j.endArr();
  }
  j.endArr();
}

void startPoints(JsonW& j, const char* key, const MowerData& m) {
  j.beginArr(key);
  for (int i = 0; i < 4; i++) {
    j.beginObj();
    numOrNull(j, "distance", m.has(MowerData::S_SPDIST), m.spDistance[i]);
    numOrNull(j, "frequency", m.has(MowerData::S_SPFREQ), m.spFrequency[i]);
    numOrNull(j, "radius", m.has(MowerData::S_SPRAD), m.spRadius[i]);
    j.endObj();
  }
  j.endArr();
}

// Bloc « settings » : pour chaque réglage de la liste blanche, sa valeur lue
// (valeur logique, voir imow_settings.h), s'il est modifiable et le résultat de
// la dernière écriture. Points de départ et plan : la valeur est dans « mower ».
void settingsBlock(JsonW& j, const MowerData& m, const BuildInfo& b, const SettingsState* st, uint32_t nowMs) {
  const bool canWrite = b.settingsWrite && !b.listenOnly && st != nullptr;
  j.beginObj("settings");
  j.boolean("write", canWrite);
  j.boolean("busy", st ? st->busy : false);
  if (m.has(MowerData::S_PLAN)) j.unum("plan_base", setting::planHash(m.plan)); else j.null("plan_base");
  j.beginObj("items");
  for (int i = 0; i < setting::COUNT; i++) {
    const setting::Def* d = setting::find((setting::Id)i);
    if (!d) continue;
    j.beginObj(d->key);
    long v = 0;
    if (d->kind == setting::K_VALUE || d->kind == setting::K_BITS) {
      if (setting::currentValue(*d, m, v)) j.num("value", v); else j.null("value");
    }
    j.boolean("read", m.has(d->seenBits));
    j.boolean("writable", canWrite);
    j.boolean("confirm", d->confirm);
    const SettingResult* r = st ? &st->result[i] : nullptr;
    if (r && r->outcome != SET_NONE) {
      char t[24];
      j.beginObj("result");
      j.str("outcome", setOutcomeKey(r->outcome));
      j.str("label", setOutcomeLabel(r->outcome));
      if (r->abort != AB_NONE) j.str("why", setAbortLabel(r->abort));
      snprintf(t, sizeof(t), "0x%04X", r->index);
      j.str("index", t);
      if (r->outcome == SET_REFUSED || r->code) {
        snprintf(t, sizeof(t), "7f %02x %02x", r->service, r->code);
        j.str("nack", t);
        j.str("nack_label", nackLabel(r->code));
      }
      j.unum("ago", (uint32_t)(nowMs - r->ms) / 1000u);
      j.endObj();
    } else {
      j.null("result");
    }
    j.endObj();
  }
  j.endObj();
  j.endObj();
}

void latLon(JsonW& j, int32_t latE7, int32_t lonE7) {
  j.beginArr();
  j.fixed(nullptr, latE7, 7);
  j.fixed(nullptr, lonE7, 7);
  j.endArr();
}

} // namespace

size_t buildStateJson(char* buf, size_t cap, const MowerData& m, const SessionDiag& d,
                      const GpsView& g, const NetInfo& net, const BuildInfo& b, uint32_t nowMs,
                      const SettingsState* st) {
  JsonW j(buf, cap);
  const bool online = mowerOnline(d, nowMs);

  j.beginObj();
  j.str("name", net.name);
  j.str("version", b.version);
  j.boolean("wifi", net.wifi);
  j.num("rssi", rssiLevel(net.rssiDbm));
  j.num("rssi_dbm", net.rssiDbm);
  j.str("ip", net.ip);
  j.boolean("mqtt", net.mqtt);
  j.unum("uptime", net.uptimeS);

  j.boolean("session", online);
  j.str("session_state", sessStateKey(d.state));
  j.str("session_label", sessStateLabel(d.state));
  j.boolean("listen_only", b.listenOnly);
  j.boolean("actions", b.actions && !b.listenOnly);
  j.boolean("start_mow", b.actions && b.startMow && !b.listenOnly);
  j.boolean("settings_write", b.settingsWrite && !b.listenOnly);

  j.str("state", stateKeyFor(m, online));
  numOrNull(j, "state_raw", m.has(MowerData::S_STATE), m.state);
  strOrNull(j, "state_label", m.has(MowerData::S_STATE), stateLabel(m.state));
  numOrNull(j, "battery", m.has(MowerData::S_BATTERY), m.battery);
  j.null("error");                               // aucun index de défaut identifié à ce jour

  // --- valeurs lues sur la tondeuse ---
  j.beginObj("mower");
  clockField(j, "clock", m.has(MowerData::S_RTC), m.rtc);
  clockField(j, "next_start", m.has(MowerData::S_NEXT), m.nextStart);
  boolOrNull(j, "auto", m.has(MowerData::S_AUTO), m.autoOff == 0);
  numOrNull(j, "week_minutes", m.has(MowerData::S_WEEKMIN), m.weekMinutes);
  numOrNull(j, "uptime_s", m.has(MowerData::S_UPTIME), m.uptimeMs / 1000u);
  numOrNull(j, "mow_starts", m.has(MowerData::S_STARTS), m.mowStarts);
  if (m.has(MowerData::S_BLADE)) j.fixed("blade_hours", (long)(m.bladeSeconds / 360u), 1);
  else j.null("blade_hours");
  numOrNull(j, "rain", m.has(MowerData::S_RAIN), m.rain);
  strOrNull(j, "energy", m.has(MowerData::S_ENERGY), energyLabel(m.energy));
  strOrNull(j, "plan_type", m.has(MowerData::S_PLANTYPE), planTypeLabel(m.planType));
  strOrNull(j, "corridor", m.has(MowerData::S_CORRIDOR), corridorLabel(m.corridor));
  numOrNull(j, "edge_per_week", m.has(MowerData::S_EDGE), m.edgePerWeek);
  boolOrNull(j, "gps_protection", m.has(MowerData::S_GPSPROT), m.gpsProtect != 0);
  boolOrNull(j, "annex_zone", m.has(MowerData::S_INSTALL), (m.installFlags & INSTALL_ANNEX) != 0);
  if (m.has(MowerData::S_SECURITY)) {
    j.beginObj("security");
    j.str("level", securityLevel(m.security));
    j.unum("raw", m.security);
    j.boolean("keypad_locked", (m.security & SEC_KEYPAD) != 0);
    j.boolean("signal_alarm", (m.security & SEC_SIG_ALARM) != 0);
    j.boolean("signal_menu", (m.security & SEC_SIG_MENU) != 0);
    j.boolean("signal_start", (m.security & SEC_SIG_START) != 0);
    j.endObj();
  } else {
    j.null("security");
  }
  if (m.has(MowerData::S_SPDIST) || m.has(MowerData::S_SPFREQ) || m.has(MowerData::S_SPRAD))
    startPoints(j, "start_points", m);
  else j.null("start_points");
  if (m.has(MowerData::S_PLAN)) planArray(j, "plan", m);
  else j.null("plan");
  j.endObj();

  settingsBlock(j, m, b, st, nowMs);

  // --- bloc « stats » du contrat d'origine (seuls deux compteurs sont connus) ---
  if (m.has(MowerData::S_STARTS) || m.has(MowerData::S_BLADE)) {
    j.beginObj("stats");
    if (m.has(MowerData::S_STARTS)) j.unum("cycles", m.mowStarts);
    if (m.has(MowerData::S_BLADE)) j.fixed("blade", (long)(m.bladeSeconds / 360u), 1);
    j.endObj();
  }

  // --- GPS de la passerelle ---
  j.beginObj("gps");
  j.boolean("enabled", b.gps);
  j.boolean("started", g.started);
  j.unum("baud", g.baud);
  j.boolean("fix", g.block.fix);
  j.unum("sats", g.data.sats);
  j.unum("sentences", g.data.sentences);
  if (g.data.ggaSeen) j.unum("age_ms", (uint32_t)(nowMs - g.data.lastGgaMs)); else j.null("age_ms");
  if (g.block.fix) {
    j.fixed("lat", g.block.latE7, 7);
    j.fixed("lon", g.block.lonE7, 7);
    j.num("alt", g.block.altM);
    j.fixed("course", g.block.course10, 1);
    j.fixed("speed", (long)g.data.speedMmS, 3);          // m/s
    j.fixed("hdop", g.data.hdop100, 2);
  }
  j.endObj();

  // --- carte : position, trajet, rectangle GPS de la tondeuse ---
  if (g.block.fix || g.trackCount > 0 || m.has(MowerData::S_ZONE)) {
    j.beginObj("map");
    if (g.block.fix) { j.beginArr("pos"); j.fixed(nullptr, g.block.latE7, 7); j.fixed(nullptr, g.block.lonE7, 7); j.endArr(); }
    if (g.trackCount > 0 && g.track) {
      j.beginArr("track");
      for (size_t i = 0; i < g.trackCount; i++) latLon(j, g.track[i].latE7, g.track[i].lonE7);
      j.endArr();
    }
    if (m.has(MowerData::S_ZONE) && (m.zoneLatMax != 0 || m.zoneLonMax != 0)) {
      j.beginArr("zone");                                // [[lat min, lon min], [lat max, lon max]]
      latLon(j, m.zoneLatMin, m.zoneLonMin);
      latLon(j, m.zoneLatMax, m.zoneLonMax);
      j.endArr();
    }
    j.endObj();
  }

  // --- diagnostic du lien COM ---
  j.beginObj("diag");
  j.unum("tx", d.txFrames);
  j.unum("rx", d.rxFrames);
  j.unum("checksum_errors", d.checksumErrors);
  j.unum("timeouts", d.timeouts);
  j.unum("nacks", d.nacks);
  j.unum("unexpected", d.unexpected);
  j.unum("opens", d.opens);
  j.unum("sessions", d.sessions);
  j.unum("cycles", d.cycles);
  if (d.state == SS_UP) j.unum("up_for", (uint32_t)(nowMs - d.upSinceMs) / 1000u); else j.null("up_for");
  if (d.everRx) j.unum("last_rx_ago_ms", (uint32_t)(nowMs - d.lastRxMs)); else j.null("last_rx_ago_ms");
  if (d.nacks) {
    char t[16];
    snprintf(t, sizeof(t), "7f %02x %02x", d.lastNackService, d.lastNackCode);
    j.str("last_nack", t);
  } else {
    j.null("last_nack");
  }
  j.unum("split_groups", d.splitGroups);
  j.unum("bad_indexes", d.badIndexCount);
  j.unum("refused_writes", d.refusedWrites);
  j.unum("frame_log", b.frameLog);
  if (d.actionOutcome != ACT_NONE) {
    j.beginObj("action");
    j.unum("index", d.actionIndex);
    j.str("outcome", actionOutcomeLabel(d.actionOutcome));
    j.unum("code", d.actionCode);
    j.unum("ago", (uint32_t)(nowMs - d.actionMs) / 1000u);
    j.endObj();
  } else {
    j.null("action");
  }
  if (b.listenOnly) {
    j.unum("module_frames", d.moduleFrames);
    j.unum("keys_checked", d.keysChecked);
    j.unum("keys_ok", d.keysOk);
  }
  j.endObj();

  j.endObj();
  return j.ok() ? j.length() : 0;
}

size_t buildMqttState(char* buf, size_t cap, const MowerData& m, const SessionDiag& d,
                      const BuildInfo& b, uint32_t nowMs) {
  JsonW j(buf, cap);
  const bool online = mowerOnline(d, nowMs);
  j.beginObj();
  j.str("state", !online ? "Hors ligne" : m.has(MowerData::S_STATE) ? stateLabel(m.state) : "Inconnu");
  j.str("state_key", stateKeyFor(m, online));
  numOrNull(j, "state_raw", m.has(MowerData::S_STATE), m.state);
  numOrNull(j, "battery", m.has(MowerData::S_BATTERY), m.battery);
  j.boolean("session", online);
  j.str("session_state", sessStateKey(d.state));
  j.boolean("listen_only", b.listenOnly);
  j.boolean("settings_write", b.settingsWrite && !b.listenOnly);
  clockField(j, "clock", m.has(MowerData::S_RTC), m.rtc);
  clockField(j, "next_start", m.has(MowerData::S_NEXT), m.nextStart);
  boolOrNull(j, "auto", m.has(MowerData::S_AUTO), m.autoOff == 0);
  numOrNull(j, "week_minutes", m.has(MowerData::S_WEEKMIN), m.weekMinutes);
  numOrNull(j, "mow_starts", m.has(MowerData::S_STARTS), m.mowStarts);
  if (m.has(MowerData::S_BLADE)) j.fixed("blade_hours", (long)(m.bladeSeconds / 360u), 1);
  else j.null("blade_hours");
  numOrNull(j, "rain", m.has(MowerData::S_RAIN), m.rain);
  strOrNull(j, "energy", m.has(MowerData::S_ENERGY), energyLabel(m.energy));
  strOrNull(j, "plan_type", m.has(MowerData::S_PLANTYPE), planTypeLabel(m.planType));
  strOrNull(j, "corridor", m.has(MowerData::S_CORRIDOR), corridorLabel(m.corridor));
  numOrNull(j, "edge_per_week", m.has(MowerData::S_EDGE), m.edgePerWeek);
  boolOrNull(j, "gps_protection", m.has(MowerData::S_GPSPROT), m.gpsProtect != 0);
  boolOrNull(j, "annex_zone", m.has(MowerData::S_INSTALL), (m.installFlags & INSTALL_ANNEX) != 0);
  const bool sec = m.has(MowerData::S_SECURITY);
  strOrNull(j, "security_level", sec, securityLevel(m.security));
  boolOrNull(j, "keypad_locked", sec, (m.security & SEC_KEYPAD) != 0);
  boolOrNull(j, "signal_alarm", sec, (m.security & SEC_SIG_ALARM) != 0);
  boolOrNull(j, "signal_menu", sec, (m.security & SEC_SIG_MENU) != 0);
  boolOrNull(j, "signal_start", sec, (m.security & SEC_SIG_START) != 0);
  if (m.has(MowerData::S_PLAN)) j.num("plan_slots", planSlotCount(m)); else j.null("plan_slots");
  j.unum("crc_err", d.checksumErrors);
  j.unum("timeouts", d.timeouts);
  j.unum("nacks", d.nacks);
  j.unum("sessions", d.sessions);
  j.endObj();
  return j.ok() ? j.length() : 0;
}

size_t buildMqttPlan(char* buf, size_t cap, const MowerData& m) {
  JsonW j(buf, cap);
  j.beginObj();
  if (m.has(MowerData::S_PLAN)) planArray(j, "days", m); else j.null("days");
  if (m.has(MowerData::S_SPDIST) || m.has(MowerData::S_SPFREQ) || m.has(MowerData::S_SPRAD))
    startPoints(j, "start_points", m);
  else j.null("start_points");
  j.endObj();
  return j.ok() ? j.length() : 0;
}

size_t buildMqttGps(char* buf, size_t cap, const GpsView& g) {
  JsonW j(buf, cap);
  j.beginObj();
  j.boolean("fix", g.block.fix);
  j.unum("sats", g.block.fix ? g.block.sats : 0);
  if (g.block.fix) {
    // Noms attendus par le device_tracker MQTT de Home Assistant.
    j.fixed("latitude", g.block.latE7, 7);
    j.fixed("longitude", g.block.lonE7, 7);
    j.num("altitude", g.block.altM);
    j.fixed("course", g.block.course10, 1);
    j.fixed("speed", (long)g.data.speedMmS, 3);
    // Précision horizontale grossière : HDOP × 5 m.
    j.unum("gps_accuracy", (unsigned long)(g.data.hdop100 ? (g.data.hdop100 * 5u + 99u) / 100u : 10u));
  }
  j.endObj();
  return j.ok() ? j.length() : 0;
}

} // namespace imow
