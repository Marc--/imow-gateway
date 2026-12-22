// Session COM, cycle de lecture, actions, mode écoute seule. Voir imow_session.h.
#include "imow_session.h"
#include "imow_params.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace imow {

namespace {
using namespace param;

// ---------------------------------------------------------------------------
//  Lectures groupées du cycle.
//  ⚠ La COMPOSITION de ces groupes est un choix de la passerelle : la
//  documentation dit que le module d'origine groupe ses lectures (33 index
//  par ReadParam, 40 par ReadBlock) mais pas lesquels. On reste en dessous de
//  ces tailles. Si la tondeuse refuse un groupe (7F) ou répond une longueur
//  inattendue, ses index sont relus un par un (voir handleRead).
//  Le code PIN (0x3000) n'est dans AUCUN groupe : il n'est jamais demandé.
// ---------------------------------------------------------------------------
const uint16_t G_LIVE[] = {          // service 0x20 — 9 index, 28 octets
  STATE, BATTERY, RTC, NEXT_START, AUTO_OFF, WEEK_MINUTES, MOW_STARTS, BLADE_SECONDS, UPTIME_MS,
};
const uint16_t G_SETTINGS[] = {      // service 0x28 — 16 index, 56 octets
  AUTO_OFF_DUP, SECURITY, INSTALL_FLAGS, EDGE_PER_WEEK, RAIN_SENSOR, ENERGY_MODE, PLAN_TYPE,
  CORRIDOR, GPS_PROTECT, SP_DISTANCE, SP_FREQUENCY, SP_RADIUS,
  ZONE_LON_MAX, ZONE_LON_MIN, ZONE_LAT_MAX, ZONE_LAT_MIN,
};
const uint16_t G_PLAN[] = { WEEK_PLAN };   // service 0x28 — 112 octets

struct ReadGroup { uint8_t service; const uint16_t* idx; uint8_t n; const char* name; };
const ReadGroup GROUP[] = {
  { SVC_READ_PARAM, G_LIVE,     (uint8_t)(sizeof(G_LIVE) / sizeof(G_LIVE[0])),         "télémétrie" },
  { SVC_READ_BLOCK, G_SETTINGS, (uint8_t)(sizeof(G_SETTINGS) / sizeof(G_SETTINGS[0])), "réglages" },
  { SVC_READ_BLOCK, G_PLAN,     1,                                                     "plan de tonte" },
};
const int GROUP_COUNT = (int)(sizeof(GROUP) / sizeof(GROUP[0]));

// Ordre des écritures du bloc GPS : celui du module d'origine, relevé sur le bus
// le 2026-12-20 (0x6100 à 0x6106 dans l'ordre croissant, chaque écriture acquittée a1).
const uint16_t GPS_ORDER[] = { GPS_SATS, GPS_LAT, GPS_LON, GPS_COURSE, GPS_SPEED, GPS_OK, GPS_ALT };

const uint8_t DEFAULT_ZERO2[2] = { 0x00, 0x00 };   // 0x6005..0x6007 : état modem, 0 sans réseau
const uint8_t DEFAULT_600B[1]  = { 0x04 };         // valeur vue au démarrage et dans le cycle

const char HEX_DIGITS[] = "0123456789abcdef";

// « 00 02 » ; au-delà de maxBytes octets, la suite est remplacée par « … (n octets) ».
void hexBytes(char* out, size_t cap, const uint8_t* d, size_t n, size_t maxBytes) {
  size_t p = 0;
  size_t shown = n < maxBytes ? n : maxBytes;
  for (size_t i = 0; i < shown && p + 4 < cap; i++) {
    if (i) out[p++] = ' ';
    out[p++] = HEX_DIGITS[d[i] >> 4];
    out[p++] = HEX_DIGITS[d[i] & 0x0F];
  }
  out[p] = 0;
  if (n > shown) snprintf(out + p, cap - p, " … (%u octets)", (unsigned)n);
}

const char* kindName(int k) {
  switch (k) {
    case 1: return "StartSession 01";
    case 2: return "RequestSeed";
    case 3: return "SendKey";
    case 4: return "StartSession 02";
    case 5: return "écriture d'identité";
    case 6: return "lecture";
    case 7: return "écriture";
    case 8: return "action 0x51";
    case 9: return "réglage : lecture";
    case 10: return "réglage : écriture";
    default: return "?";
  }
}
} // namespace

// --- libellés ---------------------------------------------------------------

const char* sessStateKey(SessState s) {
  switch (s) {
    case SS_IDLE:      return "idle";
    case SS_BACKOFF:   return "backoff";
    case SS_WAIT_ACK1: return "wait_start1";
    case SS_WAIT_SEED: return "wait_seed";
    case SS_WAIT_KEY:  return "wait_key";
    case SS_WAIT_ACK2: return "wait_start2";
    case SS_IDENT:     return "identity";
    case SS_UP:        return "up";
    case SS_LISTEN:    return "listen";
  }
  return "?";
}

const char* sessStateLabel(SessState s) {
  switch (s) {
    case SS_IDLE:      return "Fermée";
    case SS_BACKOFF:   return "Échec, nouvel essai imminent";
    case SS_WAIT_ACK1: return "StartSession 01 émis, attente de la tondeuse";
    case SS_WAIT_SEED: return "Attente de la seed";
    case SS_WAIT_KEY:  return "Clé envoyée, attente de l'accord";
    case SS_WAIT_ACK2: return "StartSession 02 émis";
    case SS_IDENT:     return "Écriture du bloc d'identité";
    case SS_UP:        return "Ouverte (cycle de lecture)";
    case SS_LISTEN:    return "Écoute seule (aucune émission)";
  }
  return "?";
}

const char* cmdStatusLabel(CmdStatus c) {
  switch (c) {
    case CMD_OK:         return "commande acceptée";
    case CMD_DISABLED:   return "action désactivée à la compilation";
    case CMD_NO_SESSION: return "session COM fermée";
    case CMD_BUSY:       return "une action est déjà en cours";
    case CMD_BAD_ARG:    return "paramètre invalide";
    case CMD_NEED_CONFIRM: return "réglage sensible : confirmation explicite requise (confirm)";
    case CMD_NO_READ:    return "réglage pas encore lu sur la tondeuse : rien n'est écrit";
  }
  return "?";
}

const char* actionOutcomeLabel(ActionOutcome o) {
  switch (o) {
    case ACT_NONE:     return "aucune";
    case ACT_QUEUED:   return "en file";
    case ACT_SENT:     return "émise, attente de la réponse";
    case ACT_ACCEPTED: return "acquittée par la tondeuse";
    case ACT_REFUSED:  return "refusée par la tondeuse";
    case ACT_TIMEOUT:  return "sans réponse";
  }
  return "?";
}

const char* setOutcomeKey(SetOutcome o) {
  switch (o) {
    case SET_NONE:       return "none";
    case SET_PENDING:    return "pending";
    case SET_VERIFIED:   return "verified";
    case SET_MISMATCH:   return "mismatch";
    case SET_UNVERIFIED: return "unverified";
    case SET_REFUSED:    return "refused";
    case SET_TIMEOUT:    return "timeout";
    case SET_ABORTED:    return "aborted";
  }
  return "?";
}

const char* setOutcomeLabel(SetOutcome o) {
  switch (o) {
    case SET_NONE:       return "aucune écriture";
    case SET_PENDING:    return "en cours";
    case SET_VERIFIED:   return "acquittée et relue identique";
    case SET_MISMATCH:   return "acquittée mais valeur relue différente";
    case SET_UNVERIFIED: return "acquittée, relecture impossible";
    case SET_REFUSED:    return "refusée par la tondeuse";
    case SET_TIMEOUT:    return "sans réponse";
    case SET_ABORTED:    return "abandonnée, rien n'a été écrit à cet index";
  }
  return "?";
}

const char* setAbortLabel(SetAbort a) {
  switch (a) {
    case AB_NONE:    return "";
    case AB_SESSION: return "la session COM s'est fermée";
    case AB_PREREAD: return "la lecture préalable a échoué";
    case AB_CHANGED: return "le plan a changé sur la tondeuse depuis son affichage";
    case AB_FORMAT:  return "le plan lu n'a pas la forme attendue";
    case AB_GUARD:   return "bloquée par le garde-fou";
  }
  return "?";
}

// --- journal des trames -----------------------------------------------------

size_t formatFrame(char* out, size_t cap, const char* tag, uint8_t dest, uint8_t src,
                   uint8_t service, const uint8_t* payload, size_t len,
                   int maskOff, size_t maskLen, const char* note) {
  if (cap == 0) return 0;
  uint8_t raw[MAX_FRAME];
  size_t n = buildFrame(dest, src, service, payload, len, raw);
  size_t p = 0;
  for (const char* t = tag; t && *t && p + 1 < cap; t++) out[p++] = *t;
  for (size_t i = 0; i < n && p + 4 < cap; i++) {
    bool masked = maskOff >= 0 &&
                  ((i >= 5 + (size_t)maskOff && i < 5 + (size_t)maskOff + maskLen) || i == n - 1);
    out[p++] = ' ';
    out[p++] = masked ? '*' : HEX_DIGITS[raw[i] >> 4];
    out[p++] = masked ? '*' : HEX_DIGITS[raw[i] & 0x0F];
  }
  if (note && *note) {
    if (p + 2 < cap) { out[p++] = ' '; out[p++] = ' '; }
    for (const char* t = note; *t && p + 1 < cap; t++) out[p++] = *t;
  }
  out[p] = 0;
  return p;
}

bool pinMaskRequest(uint8_t service, const uint8_t* payload, size_t len, int& off, size_t& mlen) {
  if ((service == SVC_WRITE_PARAM || service == SVC_WRITE_BLOCK) && len > 2 &&
      rdU16(payload) == param::PIN_CODE) {
    off = 2; mlen = len - 2;
    return true;
  }
  off = -1; mlen = 0;
  return false;
}

bool pinMaskResponse(uint8_t reqService, const uint16_t* reqIdx, size_t n,
                     size_t respLen, int& off, size_t& mlen) {
  off = -1; mlen = 0;
  if (reqService != SVC_READ_BLOCK || respLen == 0) return false;
  if (reqIdx == nullptr) { off = 0; mlen = respLen; return true; }       // requête inconnue : tout masquer
  bool hasPin = false;
  for (size_t i = 0; i < n; i++) if (reqIdx[i] == param::PIN_CODE) hasPin = true;
  if (!hasPin) return false;
  int o = offsetInResponse(SVC_READ_BLOCK, reqIdx, n, param::PIN_CODE);
  if (o >= 0 && expectedLength(SVC_READ_BLOCK, reqIdx, n) == respLen) { off = o; mlen = 2; }
  else { off = 0; mlen = respLen; }                                       // découpage impossible : tout masquer
  return true;
}

// ============================================================================
//  Session
// ============================================================================

void Session::logf(const char* fmt, ...) {
  char buf[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  _port.logLine(buf);
}

void Session::enter(SessState s, uint32_t now) {
  _diag.state = s;
  _stT = now;
  if (s == SS_IDLE || s == SS_BACKOFF) {
    if (_job.active) {
      // Un réglage en attente est abandonné : jamais d'écriture en retard après une réouverture.
      const uint16_t idx = setting::stepIndex(*_job.def, _job.step);
      if (_pending && _req.kind == RK_SET_WRITE)
        jobFinish(SET_TIMEOUT, AB_SESSION, _req.service, idx, 0, now);       // émise, réponse jamais connue
      else if (_job.phase == JP_VERIFY)
        jobFinish(SET_UNVERIFIED, AB_SESSION, _job.def->readService, idx, 0, now);
      else
        jobFinish(SET_ABORTED, AB_SESSION, _job.def->writeService, idx, 0, now);
    }
    _pending = false;
    _cycleRunning = false;
    _rtcPending = false;                // une heure calculée avant la coupure serait fausse
    if (_actionCount) {
      logf("ACTION abandonnée : la session s'est fermée avant son émission");
      _actionCount = 0;                 // ne jamais émettre une action en retard après une réouverture
    }
  }
  if (s == SS_UP) {
    _diag.sessions++;
    _diag.upSinceMs = now;
    _cycleRunning = false;
    _cyclesThisSession = 0;
    _knownNacks = 0;
    for (int g = 0; g < GROUPS; g++) _groupDue[g] = true;
    _gpsDue = true;
  }
}

void Session::fail(uint32_t now, const char* why) {
  logf("%s : nouvel essai dans %lu ms", why, (unsigned long)_cfg.lostMs);
  enter(SS_BACKOFF, now);
}

void Session::reopen(uint32_t now, const char* why) {
  if (_diag.state == SS_LISTEN) return;
  logf("réouverture de la session demandée (%s)", why ? why : "?");
  enter(SS_IDLE, now);
}

bool Session::wantFrameLog(ReqKind k) const {
  if (k == RK_ACTION || k == RK_RTC) return true;        // actions et mise à l'heure : TOUJOURS journalisées
  if (k == RK_SET_READ || k == RK_SET_WRITE) return true; // les écritures de réglage aussi (lecture, écriture, relecture)
  if (_cfg.frameLog == 0) return false;
  if (k == RK_START1 && _silentOpens >= 3 && (_silentOpens % 30) != 0) return false;  // tondeuse éteinte : ne pas inonder
  if (_cfg.frameLog >= 2) return true;
  return _diag.state != SS_UP || _cyclesThisSession == 0;
}

void Session::send(uint32_t now, const char* note) {
  _port.sendFrame(_req.service, _req.payload, _req.plen);
  _pending = true;
  _reqT = now;
  _diag.txFrames++;
  _req.logged = wantFrameLog(_req.kind);
  if (_req.logged) {
    char line[900];
    int mo = -1; size_t ml = 0;                          // le PIN n'est jamais écrit ; masqué malgré tout
    pinMaskRequest(_req.service, _req.payload, _req.plen, mo, ml);
    formatFrame(line, sizeof(line), "TX", ADDR_MOWER, ADDR_MODULE, _req.service,
                _req.payload, _req.plen, mo, ml, note);
    _port.logLine(line);
  }
}

void Session::sendSimple(ReqKind k, uint8_t service, const uint8_t* pl, size_t len,
                         uint32_t now, const char* note) {
  _req.kind = k; _req.service = service; _req.n = 0; _req.group = -1; _req.known = false;
  _req.plen = len;
  for (size_t i = 0; i < len; i++) _req.payload[i] = pl[i];
  _retries = 0;
  send(now, note);
}

bool Session::sendWrite(ReqKind k, uint16_t index, const uint8_t* data, size_t len,
                        bool known, uint32_t now) {
  // Garde-fou : seules les écritures du module d'origine acquittées par la tondeuse
  // passent, et seulement avec la taille de la table. Les réglages (WC_SETTING)
  // ne passent JAMAIS par ici : ni le bloc d'identité ni le cycle ne peuvent en écrire.
  if (data == nullptr || param::writeClass(SVC_WRITE_PARAM, index) != param::WC_MODULE ||
      len == 0 || len != param::sizeOf(SVC_READ_PARAM, index)) {
    if (_diag.refusedWrites < 255) _diag.refusedWrites++;
    logf("écriture 0x%04X (%u octets) bloquée par le garde-fou : non émise", index, (unsigned)len);
    return false;
  }
  _req.kind = k; _req.service = SVC_WRITE_PARAM; _req.n = 1; _req.idx[0] = index;
  _req.group = -1; _req.known = known;
  wrU16(_req.payload, index);
  for (size_t i = 0; i < len; i++) _req.payload[2 + i] = data[i];
  _req.plen = len + 2;
  _retries = 0;
  char note[48];
  snprintf(note, sizeof(note), "%s 0x%04X", k == RK_IDENT ? "identité" : "écriture", index);
  send(now, note);
  return true;
}

void Session::sendRead(uint8_t service, const uint16_t* idx, size_t n, int8_t group,
                       bool known, uint32_t now) {
  if (n > MAX_GROUP) n = MAX_GROUP;
  _req.kind = RK_READ; _req.service = service; _req.n = (uint8_t)n;
  _req.group = group; _req.known = known;
  for (size_t i = 0; i < n; i++) {
    _req.idx[i] = idx[i];
    wrU16(_req.payload + 2 * i, idx[i]);
  }
  _req.plen = 2 * n;
  _retries = 0;
  char note[72];
  if (n == 1) snprintf(note, sizeof(note), "lecture 0x%04X", idx[0]);
  else snprintf(note, sizeof(note), "lecture « %s » (%u index)",
                (group >= 0 && group < GROUP_COUNT) ? GROUP[group].name : "?", (unsigned)n);
  send(now, note);
}

void Session::sendAction(const PendingAction& a, uint32_t now) {
  // Double verrou : même si une action s'est glissée dans la file, elle ne part
  // pas si la configuration ne l'autorise pas.
  if (!_cfg.actionsEnabled) return;
  if (a.index8 == (uint8_t)param::START_MOW.index && !_cfg.startMowEnabled) return;
  _req.kind = RK_ACTION; _req.service = SVC_ACTION; _req.n = 0; _req.group = -1; _req.known = false;
  _req.payload[0] = a.index8;
  for (uint8_t i = 0; i < a.len; i++) _req.payload[1 + i] = a.data[i];
  _req.plen = 1u + a.len;
  _retries = 0;
  _diag.actionIndex = a.index8;
  _diag.actionOutcome = ACT_SENT;
  _diag.actionCode = 0;
  _diag.actionMs = now;
  char note[64];
  snprintf(note, sizeof(note), "ACTION %02X (%s)", a.index8,
           a.index8 == 1 ? "démarrer la tonte" : "retour base");
  send(now, note);
}

bool Session::isBad(uint8_t region, uint16_t index) const {
  for (size_t i = 0; i < _diag.badIndexCount; i++)
    if (_bad[i].region == region && _bad[i].index == index) return true;
  return false;
}

void Session::markBad(uint8_t region, uint16_t index) {
  if (isBad(region, index) || _diag.badIndexCount >= MAX_BAD) return;
  _bad[_diag.badIndexCount].region = region;
  _bad[_diag.badIndexCount].index = index;
  _diag.badIndexCount++;
}

const uint8_t* Session::identValue(uint16_t index, uint8_t wantLen) const {
  for (size_t i = 0; i < _identCount; i++)
    if (_ident[i].index == index && _ident[i].len == wantLen) return _ident[i].data;
  return nullptr;
}

void Session::addStep(uint8_t type, uint8_t service, uint16_t index, int8_t group) {
  if (_stepCount >= MAX_STEPS) return;
  _steps[_stepCount].type = type;
  _steps[_stepCount].service = service;
  _steps[_stepCount].index = index;
  _steps[_stepCount].group = group;
  _stepCount++;
}

void Session::addGroup(int g) {
  const ReadGroup& grp = GROUP[g];
  if (_diag.splitGroups & (1u << g)) {
    for (uint8_t i = 0; i < grp.n; i++) addStep(ST_READ_ONE, grp.service, grp.idx[i], (int8_t)g);
  } else {
    addStep(ST_READ_GROUP, grp.service, 0, (int8_t)g);
  }
}

void Session::buildCycle(uint32_t now) {
  _stepCount = 0;
  _stepPos = 0;
  _cycleStart = now;
  _cycleRunning = true;

  // 1) Surveillance : exactement ce que le module d'origine répète en boucle.
  addStep(ST_READ_ONE, SVC_READ_PARAM, param::SERIAL_NO, -1);
  addStep(ST_READ_ONE, SVC_READ_PARAM, param::SERIAL_CTRL, -1);
  addStep(ST_READ_ONE, SVC_READ_PARAM, param::NONSIG_CTRL, -1);
  addStep(ST_READ_ONE, SVC_READ_BLOCK, param::BLOCK_6012, -1);
  addStep(ST_WRITE_MODEM, SVC_WRITE_PARAM, param::MODEM_6005, -1);
  addStep(ST_WRITE_MODEM, SVC_WRITE_PARAM, param::MODEM_6006, -1);
  addStep(ST_WRITE_MODEM, SVC_WRITE_PARAM, param::MODEM_6007, -1);
  addStep(ST_WRITE_MODEM, SVC_WRITE_PARAM, param::MODEM_600B, -1);

  // 2) Lectures groupées : télémétrie à chaque cycle, réglages et plan plus rarement.
  for (int g = 0; g < GROUPS; g++) {
    uint32_t period = (g == 0) ? 0 : (g == 1) ? _cfg.settingsMs : _cfg.planMs;
    if (_groupDue[g] || (uint32_t)(now - _groupT[g]) >= period) {
      addGroup(g);
      _groupDue[g] = false;
      _groupT[g] = now;
    }
  }

  // 3) Bloc GPS.
  if (_cfg.gpsEnabled && (_gpsDue || (uint32_t)(now - _gpsT) >= _cfg.gpsWriteMs)) {
    for (size_t k = 0; k < sizeof(GPS_ORDER) / sizeof(GPS_ORDER[0]); k++)
      addStep(ST_WRITE_GPS, SVC_WRITE_PARAM, GPS_ORDER[k], -1);
    _gpsDue = false;
    _gpsT = now;
  }

  // 4) SleepCtrl : le module d'origine le lit à chaque cycle (58 00 -> d8 00 01).
  //    La tondeuse y annonce sa mise en veille (0), après quoi elle coupe
  //    l'alimentation du module. On ne fait que le journaliser.
  addStep(ST_SLEEPCTRL, SVC_READ_58, 0, -1);
}

bool Session::runStep(uint32_t now) {
  const Step s = _steps[_stepPos++];
  switch (s.type) {
    case ST_READ_ONE: {
      if (s.group >= 0 && isBad(s.service, s.index)) return false;   // index refusé auparavant
      uint16_t i = s.index;
      sendRead(s.service, &i, 1, s.group, s.group < 0, now);
      return true;
    }
    case ST_READ_GROUP: {
      if (s.group < 0 || s.group >= GROUP_COUNT) return false;
      const ReadGroup& grp = GROUP[s.group];
      sendRead(grp.service, grp.idx, grp.n, s.group, false, now);
      return true;
    }
    case ST_WRITE_MODEM: {
      uint8_t len = param::sizeOf(SVC_READ_PARAM, s.index);
      const uint8_t* v = identValue(s.index, len);                   // valeur du fichier d'identité si présente
      if (!v) v = (s.index == param::MODEM_600B) ? DEFAULT_600B : DEFAULT_ZERO2;
      return sendWrite(RK_WRITE, s.index, v, len, true, now);
    }
    case ST_WRITE_GPS: {
      uint8_t v[4];
      size_t n = gpsBlockValue(_gps, s.index, v);
      return sendWrite(RK_WRITE, s.index, v, n, true, now);
    }
    case ST_SLEEPCTRL: {
      const uint8_t pl[1] = { 0x00 };
      sendSimple(RK_SLEEP, SVC_READ_58, pl, 1, now, "lecture SleepCtrl");
      return true;
    }
  }
  return false;
}

void Session::tick(uint32_t now) {
  if (_diag.state == SS_LISTEN) return;

  // --- requête en attente : la tondeuse répond en ~3 ms ; sans réponse pendant
  //     lostMs (≈ 1 s) on rouvre la session, comme le module d'origine. ---
  if (_pending) {
    if ((uint32_t)(now - _reqT) < _cfg.lostMs) return;
    _pending = false;
    _diag.timeouts++;
    bool quiet = (_req.kind == RK_START1 && _silentOpens >= 3 && (_silentOpens % 30) != 0);
    if (_req.kind == RK_ACTION) {
      _diag.actionOutcome = ACT_TIMEOUT;
      logf("ACTION 51 %02X : AUCUNE réponse en %lu ms", _req.payload[0], (unsigned long)_cfg.lostMs);
    }
    if (_job.active && (_req.kind == RK_SET_READ || _req.kind == RK_SET_WRITE)) {
      // Jamais de réémission : le résultat est rapporté tel quel.
      if (_req.kind == RK_SET_WRITE)        jobFinish(SET_TIMEOUT, AB_NONE, _req.service, _req.idx[0], 0, now);
      else if (_job.phase == JP_PREREAD)    jobFinish(SET_ABORTED, AB_PREREAD, _req.service, _req.idx[0], 0, now);
      else                                  jobFinish(SET_UNVERIFIED, AB_NONE, _req.service, _req.idx[0], 0, now);
    }
    if (!quiet) {
      if (_req.kind == RK_START1)
        logf("StartSession 01 sans réponse (%lu essais) : tondeuse éteinte, débranchée ou occupée",
             (unsigned long)(_silentOpens + 1));
      else
        logf("pas de réponse en %lu ms (%s) : tondeuse muette, réouverture de la session",
             (unsigned long)_cfg.lostMs, kindName(_req.kind));
    }
    if (_req.kind == RK_START1) _silentOpens++;
    enter(SS_IDLE, now);
  }

  if (_diag.state == SS_BACKOFF) {
    if ((uint32_t)(now - _stT) < _cfg.lostMs) return;
    enter(SS_IDLE, now);
  }

  switch (_diag.state) {
    case SS_IDLE: {
      _diag.opens++;
      _diag.state = SS_WAIT_ACK1;
      _stT = now;
      const uint8_t pl[1] = { SESSION_OPEN };
      sendSimple(RK_START1, SVC_START_SESSION, pl, 1, now, "StartSession 01");
      break;
    }

    case SS_IDENT: {
      if ((uint32_t)(now - _gapT) < _cfg.gapMs) break;
      while (_identPos < _identCount) {
        const IdentField& f = _ident[_identPos++];
        if (sendWrite(RK_IDENT, f.index, f.data, f.len, false, now)) return;
      }
      logf("session ouverte : %u champs d'identité écrits, début du cycle", (unsigned)_identCount);
      enter(SS_UP, now);
      break;
    }

    case SS_UP: {
      if ((uint32_t)(now - _gapT) < _cfg.gapMs) break;
      if (_actionCount) {                                   // les actions passent avant le cycle
        PendingAction a = _actions[0];
        for (size_t i = 1; i < _actionCount; i++) _actions[i - 1] = _actions[i];
        _actionCount--;
        sendAction(a, now);
        if (_pending) break;
      }
      if (_rtcPending) {                                    // mise à l'heure : une seule trame
        _rtcPending = false;
        uint8_t pl[7] = { 0x01 };                           // sous-fonction 01, constante dans sub_0fa78
        for (int i = 0; i < 6; i++) pl[1 + i] = _rtcData[i];
        sendSimple(RK_RTC, SVC_READ_PARAM2, pl, 7, now, "mise à l'heure (AA MM JJ hh mm ss)");
        break;
      }
      if (_job.active && runJob(now)) break;                // puis le réglage en cours, avant le cycle
      if (!_cycleRunning) {
        if (_cyclesThisSession != 0 && (uint32_t)(now - _cycleStart) < _cfg.pollMs) break;
        buildCycle(now);
      }
      while (_stepPos < _stepCount) {
        if (runStep(now)) return;
      }
      _cycleRunning = false;
      _diag.cycles++;
      if (_cyclesThisSession == 0 && _cfg.frameLog == 1)
        logf("premier cycle terminé : les trames du cycle ne sont plus journalisées (niveau 1)");
      _cyclesThisSession++;
      break;
    }

    default:
      break;                                                // états d'attente : rien à faire sans réponse
  }
}

void Session::onChecksumError(uint32_t now) {
  _diag.checksumErrors++;
  if (_diag.state == SS_LISTEN) return;
  // Le module d'origine réessaie jusqu'à 3 fois après un checksum faux. On ne
  // le fait que pour les lectures et écritures du cycle : jamais pour une
  // action, ni pendant l'ouverture (le délai de 1 s s'en charge).
  if (_pending && _req.kind == RK_SET_WRITE && _job.active) {
    // La tondeuse a répondu à l'écriture d'un réglage, mais la réponse est
    // illisible. On ne réémet PAS l'écriture : la relecture dira ce qu'il en est.
    logf("RÉGLAGE « %s » : réponse à l'écriture illisible (checksum faux), pas de réémission : relecture",
         _job.def->key);
    _pending = false;
    _gapT = now;
    _job.ackUnreadable = true;
    _job.phase = JP_VERIFY;
    return;
  }
  bool retry = _pending && _retries < 3 &&
               (_req.kind == RK_READ || _req.kind == RK_WRITE || _req.kind == RK_IDENT ||
                _req.kind == RK_SET_READ);
  logf("checksum faux sur une trame reçue%s", retry ? " : requête réémise" : "");
  if (retry) {
    uint8_t r = (uint8_t)(_retries + 1);
    send(now, "réémission");
    _retries = r;
  }
}

void Session::handleRead(const Frame& f, bool nack, uint32_t now) {
  const uint8_t region = _req.service;
  const int g = _req.group;

  if (nack) {
    uint8_t code = f.len >= 2 ? f.payload[1] : 0;
    if (_req.known) {
      logf("lecture de surveillance 0x%04X refusée (code %02X)", _req.idx[0], code);
      if (++_knownNacks >= 3) {
        // Typique d'une tondeuse qui a redémarré : elle répond, mais la session n'existe plus.
        _diag.splitGroups = 0;
        _diag.badIndexCount = 0;
        fail(now, "requêtes de surveillance refusées, session perdue côté tondeuse");
      }
    } else if (g >= 0 && _req.n > 1) {
      _diag.splitGroups |= (uint8_t)(1u << g);
      _groupDue[g] = true;
      logf("lecture groupée « %s » refusée (code %02X) : ses index seront lus un par un",
           GROUP[g].name, code);
    } else {
      markBad(region, _req.idx[0]);
      logf("index 0x%04X refusé (code %02X) : il ne sera plus demandé", _req.idx[0], code);
    }
    return;
  }

  if (_req.known) _knownNacks = 0;
  const bool hadState = _data.has(MowerData::S_STATE);
  const uint16_t before = _data.state;
  int r = splitResponse(region, _req.idx, _req.n, f.payload, f.len, _data);
  if (r < 0) {
    logf("réponse de %u octets pour %u index, %u attendus : valeurs ignorées",
         (unsigned)f.len, (unsigned)_req.n, (unsigned)expectedLength(region, _req.idx, _req.n));
    if (g >= 0 && _req.n > 1) {
      _diag.splitGroups |= (uint8_t)(1u << g);
      _groupDue[g] = true;
      logf("lecture groupée « %s » : ses index seront lus un par un", GROUP[g].name);
    } else if (!_req.known) {
      markBad(region, _req.idx[0]);
    }
    return;
  }
  if (_data.has(MowerData::S_STATE) && (!hadState || before != _data.state))
    logf("état tondeuse (0x6020) : %u (%s)", (unsigned)_data.state, stateLabel(_data.state));
}

void Session::onFrame(const Frame& f, uint32_t now) {
  if (_diag.state == SS_LISTEN) return;

  char line[900];
  if (f.dest != ADDR_MODULE || f.src != ADDR_MOWER) {
    // Pas une trame de la tondeuse pour nous (écho de notre propre émission si RX et TX se touchent ?).
    _diag.unexpected++;
    if (_cfg.frameLog >= 1) {
      int mo = -1; size_t ml = 0;
      if (!pinMaskRequest(f.service, f.payload, f.len, mo, ml) && f.service == RESP_READ_BLOCK)
        pinMaskResponse(SVC_READ_BLOCK, nullptr, 0, f.len, mo, ml);
      formatFrame(line, sizeof(line), "RX", f.dest, f.src, f.service, f.payload, f.len, mo, ml,
                  "adresses inattendues, trame ignorée");
      _port.logLine(line);
    }
    return;
  }

  _diag.rxFrames++;
  _diag.lastRxMs = now;
  _diag.everRx = true;

  const bool nack = f.isNack();
  const bool match = _pending &&
      ((!nack && f.service == (uint8_t)(_req.service | RESP_BIT)) ||
       (nack && f.len >= 1 && f.payload[0] == _req.service));

  // Le code PIN ne doit jamais apparaître dans le journal.
  int maskOff = -1; size_t maskLen = 0;
  if (!nack && f.service == RESP_READ_BLOCK) {
    if (match) pinMaskResponse(_req.service, _req.idx, _req.n, f.len, maskOff, maskLen);
    else       pinMaskResponse(SVC_READ_BLOCK, nullptr, 0, f.len, maskOff, maskLen);
  }

  if (!match) {
    _diag.unexpected++;
    if (_cfg.frameLog >= 1) {
      formatFrame(line, sizeof(line), "RX", f.dest, f.src, f.service, f.payload, f.len, maskOff, maskLen,
                  _pending ? "ne correspond pas à la requête en attente, ignorée"
                           : "inattendue (aucune requête en attente), ignorée");
      _port.logLine(line);
    }
    return;
  }

  if (nack) {
    _diag.nacks++;
    _diag.lastNackService = f.payload[0];
    _diag.lastNackCode = f.len >= 2 ? f.payload[1] : 0;
  }
  if (_req.logged || (nack && _cfg.frameLog >= 1)) {
    formatFrame(line, sizeof(line), "RX", f.dest, f.src, f.service, f.payload, f.len, maskOff, maskLen,
                nack ? "REFUS" : "");
    _port.logLine(line);
  }

  _pending = false;
  _gapT = now;
  _retries = 0;
  _silentOpens = 0;

  switch (_req.kind) {
    case RK_START1: {
      if (nack) { fail(now, "StartSession 01 refusé"); break; }
      _diag.state = SS_WAIT_SEED; _stT = now;
      const uint8_t pl[1] = { 0x00 };
      sendSimple(RK_SEED, SVC_SECURITY_ACCESS, pl, 1, now, "RequestSeed");
      break;
    }
    case RK_SEED: {
      if (nack || f.len < 5 || f.payload[0] != 0x00) { fail(now, "seed refusée ou mal formée"); break; }
      uint32_t key = computeKey(rdU32(f.payload + 1));
      uint8_t pl[5];
      pl[0] = 0x01;
      wrU32(pl + 1, key);
      _diag.state = SS_WAIT_KEY; _stT = now;
      sendSimple(RK_KEY, SVC_SECURITY_ACCESS, pl, 5, now, "SendKey");
      break;
    }
    case RK_KEY: {
      if (nack || f.len < 2 || f.payload[0] != 0x01 || f.payload[1] != KEY_ACCEPTED) {
        fail(now, "clé refusée par la tondeuse (réponse différente de 83 01 03)");
        break;
      }
      _diag.state = SS_WAIT_ACK2; _stT = now;
      const uint8_t pl[1] = { SESSION_AUTH };
      sendSimple(RK_START2, SVC_START_SESSION, pl, 1, now, "StartSession 02");
      break;
    }
    case RK_START2: {
      if (nack) { fail(now, "StartSession 02 refusé"); break; }
      _identPos = 0;
      enter(SS_IDENT, now);
      break;
    }
    case RK_IDENT:
      if (nack) logf("écriture d'identité 0x%04X refusée (code %02X)", _req.idx[0], _diag.lastNackCode);
      break;
    case RK_READ:
      handleRead(f, nack, now);
      break;
    case RK_WRITE:
      if (nack) {
        logf("écriture 0x%04X refusée (code %02X)", _req.idx[0], _diag.lastNackCode);
        if (_req.known && ++_knownNacks >= 3) {
          _diag.splitGroups = 0;
          _diag.badIndexCount = 0;
          fail(now, "écritures du cycle refusées, session perdue côté tondeuse");
        }
      } else if (_req.known) {
        _knownNacks = 0;
      }
      break;
    case RK_RTC:
      if (nack) logf("mise à l'heure REFUSÉE par la tondeuse (code %02X)", _diag.lastNackCode);
      else      logf("mise à l'heure acquittée par la tondeuse");
      break;
    case RK_SLEEP:
      if (!nack && f.len >= 1) {
        int16_t v = f.payload[f.len - 1];
        if (v != _sleepCtrl) {
          _sleepCtrl = v;
          logf("SleepCtrl (58 00) = %d : %s", (int)v,
               v == 0 ? "la tondeuse annonce sa MISE EN VEILLE (elle va couper l'alimentation de la passerelle)"
                      : "la tondeuse garde le module éveillé");
        }
      }
      break;
    case RK_SET_READ:
      if (_job.active) jobRead(f, nack, now);
      break;
    case RK_SET_WRITE:
      if (_job.active) jobWritten(nack, now);
      break;
    case RK_ACTION: {
      _diag.actionOutcome = nack ? ACT_REFUSED : ACT_ACCEPTED;
      _diag.actionCode = nack ? _diag.lastNackCode : 0;
      // Réponse brute, telle que reçue : « d1 … » ou « 7f 51 xx ».
      char raw[64];
      size_t p = 0;
      raw[p++] = HEX_DIGITS[f.service >> 4];
      raw[p++] = HEX_DIGITS[f.service & 0x0F];
      for (size_t i = 0; i < f.len && p + 4 < sizeof(raw); i++) {
        raw[p++] = ' ';
        raw[p++] = HEX_DIGITS[f.payload[i] >> 4];
        raw[p++] = HEX_DIGITS[f.payload[i] & 0x0F];
      }
      raw[p] = 0;
      logf("ACTION 51 %02X : réponse brute « %s » (%s)", _req.payload[0], raw,
           nack ? "REFUSÉE" : "acquittée");
      break;
    }
    default:
      break;
  }
}

CmdStatus Session::cmdGoHome() {
  if (!_cfg.actionsEnabled) return CMD_DISABLED;
  if (_diag.state != SS_UP) return CMD_NO_SESSION;
  if (_actionCount || (_pending && _req.kind == RK_ACTION)) return CMD_BUSY;
  // Evt_GoHome : deux déclenchements sans donnée, 51 02 puis 51 03.
  _actions[0].index8 = (uint8_t)param::GO_HOME.index;   _actions[0].len = 0;
  _actions[1].index8 = (uint8_t)param::GO_HOME_2.index; _actions[1].len = 0;
  _actionCount = 2;
  _diag.actionIndex = _actions[0].index8;
  _diag.actionOutcome = ACT_QUEUED;
  logf("ACTION demandée : retour base (51 02 puis 51 03)");
  return CMD_OK;
}

CmdStatus Session::cmdSetRtc(uint8_t yy, uint8_t mo, uint8_t dd, uint8_t hh, uint8_t mi, uint8_t ss) {
  if (!_cfg.rtcEnabled) return CMD_DISABLED;
  if (yy < 24 || yy > 99 || mo < 1 || mo > 12 || dd < 1 || dd > 31 || hh > 23 || mi > 59 || ss > 59)
    return CMD_BAD_ARG;                                     // une horloge non synchronisée (1970) est refusée ici
  if (_diag.state != SS_UP) return CMD_NO_SESSION;
  if (_rtcPending || (_pending && _req.kind == RK_RTC)) return CMD_BUSY;
  _rtcData[0] = yy; _rtcData[1] = mo; _rtcData[2] = dd;
  _rtcData[3] = hh; _rtcData[4] = mi; _rtcData[5] = ss;
  _rtcPending = true;
  logf("mise à l'heure demandée : 20%02u-%02u-%02u %02u:%02u:%02u", yy, mo, dd, hh, mi, ss);
  return CMD_OK;
}

CmdStatus Session::cmdStartMow(uint16_t minutes, uint8_t startPoint) {
  if (!_cfg.actionsEnabled || !_cfg.startMowEnabled) return CMD_DISABLED;
  if (minutes == 0 || minutes > 1440 || startPoint > 8) return CMD_BAD_ARG;
  if (_diag.state != SS_UP) return CMD_NO_SESSION;
  if (_actionCount || (_pending && _req.kind == RK_ACTION)) return CMD_BUSY;
  // Evt_StartMow : 51 01 + 4 octets big-endian = (point de départ << 16) | minutes.
  uint32_t v = ((uint32_t)startPoint << 16) | minutes;
  _actions[0].index8 = (uint8_t)param::START_MOW.index;
  _actions[0].len = 4;
  wrU32(_actions[0].data, v);
  _actionCount = 1;
  _diag.actionIndex = _actions[0].index8;
  _diag.actionOutcome = ACT_QUEUED;
  logf("ACTION demandée : démarrer la tonte, %u min, point de départ %u", (unsigned)minutes, (unsigned)startPoint);
  return CMD_OK;
}

// ============================================================================
//  Écriture d'un réglage : lecture préalable -> écriture -> relecture
// ============================================================================

CmdStatus Session::cmdSetting(const setting::Request& r, uint32_t now) {
  (void)now;
  _setError = "";
  if (!_cfg.settingsWrite) return CMD_DISABLED;
  const setting::Def* d = setting::find(r.id);
  const char* err = d ? setting::validate(r) : "réglage inconnu ou non modifiable";
  if (err) { _setError = err; return CMD_BAD_ARG; }
  if (d->confirm && !r.confirm) return CMD_NEED_CONFIRM;
  if (_diag.state != SS_UP) return CMD_NO_SESSION;
  if (_job.active) return CMD_BUSY;
  // Rien n'est modifié à l'aveugle : le réglage doit déjà avoir été lu (et il
  // est relu juste avant l'écriture, voir runJob).
  if (!_data.has(d->seenBits)) return CMD_NO_READ;

  _job = SetJob();
  _job.active = true;
  _job.req = r;
  _job.def = d;
  _settings.busy = true;
  SettingResult& res = _settings.result[d->id];
  res = SettingResult();
  res.outcome = SET_PENDING;
  res.service = d->writeService;
  res.index = d->index;
  res.ms = now;
  if (d->kind == setting::K_VALUE || d->kind == setting::K_BITS)
    logf("RÉGLAGE demandé : « %s » (%s, 0x%04X) = %ld", d->key, d->label, d->index, r.value);
  else
    logf("RÉGLAGE demandé : « %s » (%s, 0x%04X)", d->key, d->label, d->index);
  return CMD_OK;
}

bool Session::runJob(uint32_t now) {
  const setting::Def& d = *_job.def;
  const uint16_t idx = setting::stepIndex(d, _job.step);
  char note[96];

  if (_job.phase == JP_WRITE) {
    // Double verrou, comme pour les actions : option compilée, couple (service,
    // index) dans la liste blanche des réglages, taille de la table.
    if (!_cfg.settingsWrite || param::writeClass(d.writeService, idx) != param::WC_SETTING ||
        _job.len == 0 || _job.len != d.size || _job.len != param::sizeOf(d.readService, idx)) {
      if (_diag.refusedWrites < 255) _diag.refusedWrites++;
      jobFinish(SET_ABORTED, AB_GUARD, d.writeService, idx, 0, now);
      return false;
    }
    _req.kind = RK_SET_WRITE; _req.service = d.writeService; _req.n = 1; _req.idx[0] = idx;
    _req.group = -1; _req.known = false;
    wrU16(_req.payload, idx);
    memcpy(_req.payload + 2, _job.data, _job.len);
    _req.plen = (size_t)_job.len + 2;
    _retries = 0;
    snprintf(note, sizeof(note), "RÉGLAGE « %s » : écriture 0x%04X", d.key, idx);
    send(now, note);
    return true;
  }

  _req.kind = RK_SET_READ; _req.service = d.readService; _req.n = 1; _req.idx[0] = idx;
  _req.group = -1; _req.known = false;
  wrU16(_req.payload, idx);
  _req.plen = 2;
  _retries = 0;
  snprintf(note, sizeof(note), "RÉGLAGE « %s » : %s 0x%04X", d.key,
           _job.phase == JP_PREREAD ? "lecture préalable" : "relecture", idx);
  send(now, note);
  return true;
}

void Session::jobRead(const Frame& f, bool nack, uint32_t now) {
  const setting::Def& d = *_job.def;
  const uint16_t idx = _req.idx[0];
  const uint8_t code = nack ? _diag.lastNackCode : 0;
  const bool bad = nack || f.len != d.size;
  char a[80], b[80];

  if (_job.phase == JP_PREREAD) {
    if (bad) { jobFinish(SET_ABORTED, AB_PREREAD, _req.service, idx, code, now); return; }
    applyValue(d.readService, idx, f.payload, f.len, _data);
    switch (d.kind) {
      case setting::K_VALUE: {
        uint16_t w = 0;
        if (!setting::encodeValue(d, _job.req.value, w)) { jobFinish(SET_ABORTED, AB_GUARD, d.writeService, idx, 0, now); return; }
        if (d.size == 1) _job.data[0] = (uint8_t)w; else wrU16(_job.data, w);
        break;
      }
      case setting::K_BITS: {
        // Champ de bits : on repart de la valeur qui vient d'être lue et on ne
        // touche qu'aux bits du masque (comme sub_0a7e8 du module d'origine).
        uint16_t w = 0;
        if (!setting::encodeValue(d, _job.req.value, w)) { jobFinish(SET_ABORTED, AB_GUARD, d.writeService, idx, 0, now); return; }
        const uint16_t old = rdU16(f.payload);
        wrU16(_job.data, (uint16_t)((old & (uint16_t)~d.mask) | (w & d.mask)));
        break;
      }
      case setting::K_POINTS:
        for (int i = 0; i < 4; i++) wrU16(_job.data + 2 * i, _job.req.points[_job.step][i]);
        break;
      case setting::K_PLAN: {
        if (setting::planHash(f.payload) != _job.req.planBase) { jobFinish(SET_ABORTED, AB_CHANGED, _req.service, idx, 0, now); return; }
        if (setting::buildPlan(f.payload, _job.req.days, _job.data) != nullptr) {
          jobFinish(SET_ABORTED, AB_FORMAT, _req.service, idx, 0, now);
          return;
        }
        break;
      }
    }
    _job.len = d.size;
    _job.phase = JP_WRITE;
    hexBytes(a, sizeof(a), f.payload, f.len, 8);
    hexBytes(b, sizeof(b), _job.data, _job.len, 8);
    logf("RÉGLAGE « %s » 0x%04X : lu « %s », à écrire « %s »", d.key, idx, a, b);
    return;
  }

  // --- relecture après une écriture acquittée ---
  if (bad) { jobFinish(SET_UNVERIFIED, AB_NONE, _req.service, idx, code, now); return; }
  applyValue(d.readService, idx, f.payload, f.len, _data);
  bool same;
  if (d.kind == setting::K_BITS) {
    // On vérifie ce qui a été demandé : les bits du masque. La tondeuse peut
    // ajuster d'elle-même d'autres bits du champ ; c'est alors signalé.
    const uint16_t got = rdU16(f.payload), want = rdU16(_job.data);
    same = ((got ^ want) & d.mask) == 0;
    if (same && got != want)
      logf("RÉGLAGE « %s » : la tondeuse a aussi modifié d'autres bits de 0x%04X (écrit %04x, relu %04x)",
           d.key, idx, want, got);
  } else {
    same = memcmp(f.payload, _job.data, d.size) == 0;
  }
  if (!same) {
    hexBytes(a, sizeof(a), _job.data, _job.len, 8);
    hexBytes(b, sizeof(b), f.payload, f.len, 8);
    logf("RÉGLAGE « %s » 0x%04X : écrit « %s », relu « %s »", d.key, idx, a, b);
    jobFinish(SET_MISMATCH, AB_NONE, d.writeService, idx, 0, now);
    return;
  }
  if (_job.step + 1 < setting::stepCount(d)) {             // points de départ : tableau suivant
    logf("RÉGLAGE « %s » 0x%04X : acquittée et relue identique, tableau suivant", d.key, idx);
    _job.step++;
    _job.phase = JP_PREREAD;
    _job.ackUnreadable = false;
    return;
  }
  jobFinish(SET_VERIFIED, AB_NONE, d.writeService, idx, 0, now);
}

void Session::jobWritten(bool nack, uint32_t now) {
  if (nack) {
    // Refus : cas normal (la tondeuse refuse déjà certaines écritures du module
    // d'origine). On le rapporte et on s'arrête là : aucune réémission.
    jobFinish(SET_REFUSED, AB_NONE, _req.service, _req.idx[0], _diag.lastNackCode, now);
    return;
  }
  _job.phase = JP_VERIFY;
}

void Session::jobFinish(SetOutcome o, SetAbort why, uint8_t service, uint16_t index, uint8_t code, uint32_t now) {
  const setting::Def& d = *_job.def;
  SettingResult& res = _settings.result[d.id];
  res.outcome = o;
  res.abort = why;
  res.service = service;
  res.index = index;
  res.code = code;
  res.ms = now;
  _job.active = false;
  _settings.busy = false;
  if (o == SET_REFUSED)
    logf("RÉGLAGE « %s » 0x%04X : REFUSÉE par la tondeuse (7f %02x %02x, %s) ; aucune réémission",
         d.key, index, service, code, nackLabel(code));
  else if (why != AB_NONE)
    logf("RÉGLAGE « %s » 0x%04X : %s (%s)", d.key, index, setOutcomeLabel(o), setAbortLabel(why));
  else
    logf("RÉGLAGE « %s » 0x%04X : %s%s", d.key, index, setOutcomeLabel(o),
         (o == SET_VERIFIED && _job.ackUnreadable) ? " (acquittement illisible, relecture conforme)" : "");
  // Tout ce qui a pu toucher la tondeuse : relire sans attendre les réglages affichés.
  if (o != SET_ABORTED) {
    _groupDue[1] = true;
    if (d.kind == setting::K_PLAN) _groupDue[2] = true;
  }
}

// ============================================================================
//  PassiveTracker — mode écoute seule
// ============================================================================

void PassiveTracker::logFrame(const char* tag, const Frame& f, int maskOff, size_t maskLen,
                              const char* note, bool important) {
  if (_level == 0) return;
  if (_level == 1 && !important) {
    if (_verbose == 0) return;
    _verbose--;
  }
  char line[900];
  formatFrame(line, sizeof(line), tag, f.dest, f.src, f.service, f.payload, f.len, maskOff, maskLen, note);
  _port.logLine(line);
}

void PassiveTracker::onChecksumError(bool moduleLine) {
  _diag.checksumErrors++;
  if (_level >= 1)
    _port.logLine(moduleLine ? "checksum faux sur la ligne du module (B)"
                             : "checksum faux sur la ligne de la tondeuse (A)");
}

void PassiveTracker::onModuleFrame(const Frame& f, uint32_t nowMs) {
  (void)nowMs;
  _diag.moduleFrames++;

  // Mémorise la requête pour l'apparier à la réponse (file courte : le dialogue est alterné).
  if (_qCount == QUEUE) { _qHead = (_qHead + 1) % QUEUE; _qCount--; }
  Heard& h = _q[(_qHead + _qCount) % QUEUE];
  h.service = f.service;
  h.len = f.len;
  memcpy(h.payload, f.payload, f.len);
  _qCount++;

  char note[96];
  note[0] = 0;
  bool important = !(f.service == SVC_READ_PARAM || f.service == SVC_WRITE_PARAM ||
                     f.service == SVC_READ_BLOCK || f.service == SVC_WRITE_BLOCK);

  if (f.service == SVC_START_SESSION && f.len >= 1 && f.payload[0] == SESSION_OPEN) {
    _diag.opens++;
    _verbose = 200;                       // au niveau 1 : journaliser les 200 trames qui suivent une ouverture
    _haveSeed = false;
    snprintf(note, sizeof(note), "StartSession 01 (module d'origine)");
  } else if (f.service == SVC_SECURITY_ACCESS && f.len >= 5 && f.payload[0] == 0x01) {
    uint32_t key = rdU32(f.payload + 1);
    if (_haveSeed) {
      _diag.keysChecked++;
      bool same = (key == computeKey(_seed));
      if (same) _diag.keysOk++;
      if (same) snprintf(note, sizeof(note), "SendKey : clé CONFORME à l'algorithme");
      else snprintf(note, sizeof(note), "SendKey : clé DIFFÉRENTE de %08lx (calculée)",
                    (unsigned long)computeKey(_seed));
    } else {
      snprintf(note, sizeof(note), "SendKey (seed non entendue)");
    }
  } else if ((f.service == SVC_READ_PARAM || f.service == SVC_READ_BLOCK) && f.len >= 2 && (f.len % 2) == 0) {
    uint16_t idx[MAX_PAYLOAD / 2];
    size_t n = f.len / 2;
    for (size_t i = 0; i < n; i++) idx[i] = rdU16(f.payload + 2 * i);
    if (n > 1)
      snprintf(note, sizeof(note), "lecture de %u index, %u octets attendus", (unsigned)n,
               (unsigned)expectedLength(f.service, idx, n));
  } else if (f.service == SVC_ACTION) {
    snprintf(note, sizeof(note), "ACTION 0x51 du module d'origine !");
  }

  int mo = -1; size_t ml = 0;
  pinMaskRequest(f.service, f.payload, f.len, mo, ml);
  logFrame("B ", f, mo, ml, note, important);
}

void PassiveTracker::onMowerFrame(const Frame& f, uint32_t nowMs) {
  _diag.rxFrames++;
  _diag.lastRxMs = nowMs;
  _diag.everRx = true;

  const bool nack = f.isNack();
  bool paired = false;
  Heard* h = nullptr;
  if (_qCount > 0) {
    h = &_q[_qHead];
    _qHead = (_qHead + 1) % QUEUE;
    _qCount--;
    paired = (!nack && f.service == (uint8_t)(h->service | RESP_BIT)) ||
             (nack && f.len >= 1 && f.payload[0] == h->service);
    if (!paired) { _qCount = 0; _qHead = 0; h = nullptr; }   // désynchronisé : repartir de zéro
  }

  char note[96];
  note[0] = 0;
  bool important = nack || !(f.service == RESP_READ_PARAM || f.service == RESP_WRITE_PARAM ||
                             f.service == RESP_READ_BLOCK || f.service == (SVC_WRITE_BLOCK | RESP_BIT));
  int mo = -1; size_t ml = 0;

  if (nack) {
    _diag.nacks++;
    _diag.lastNackService = f.len >= 1 ? f.payload[0] : 0;
    _diag.lastNackCode = f.len >= 2 ? f.payload[1] : 0;
    snprintf(note, sizeof(note), "REFUS");
  } else if (f.service == RESP_SECURITY_ACCESS && f.len >= 5 && f.payload[0] == 0x00) {
    _seed = rdU32(f.payload + 1);
    _haveSeed = true;
    snprintf(note, sizeof(note), "seed ; clé attendue : %08lx", (unsigned long)computeKey(_seed));
  } else if (f.service == RESP_SECURITY_ACCESS && f.len >= 2 && f.payload[0] == 0x01) {
    if (f.payload[1] == KEY_ACCEPTED) { _diag.sessions++; _diag.upSinceMs = nowMs; }
    snprintf(note, sizeof(note), f.payload[1] == KEY_ACCEPTED ? "accès accordé" : "réponse à la clé inattendue");
  } else if (f.service == RESP_READ_PARAM || f.service == RESP_READ_BLOCK) {
    const uint8_t region = (uint8_t)(f.service & ~RESP_BIT);
    if (paired && h && h->len >= 2 && (h->len % 2) == 0) {
      uint16_t idx[MAX_PAYLOAD / 2];
      size_t n = h->len / 2;
      for (size_t i = 0; i < n; i++) idx[i] = rdU16(h->payload + 2 * i);
      pinMaskResponse(region, idx, n, f.len, mo, ml);
      if (splitResponse(region, idx, n, f.payload, f.len, _data) < 0)
        snprintf(note, sizeof(note), "longueur inattendue (%u octets attendus)",
                 (unsigned)expectedLength(region, idx, n));
    } else {
      // Requête non entendue (ligne B absente ou trame perdue) : une réponse A8
      // peut contenir le code PIN, on la masque entièrement.
      pinMaskResponse(region, nullptr, 0, f.len, mo, ml);
      if (region == SVC_READ_BLOCK) snprintf(note, sizeof(note), "requête non entendue : contenu masqué");
    }
  }
  logFrame("A ", f, mo, ml, note, important);
}

} // namespace imow
