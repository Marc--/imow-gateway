// Réglages modifiables : liste blanche, validation, reconstruction du plan de
// tonte, lecture des demandes (JSON et forme simple). Voir imow_settings.h.
#include "imow_settings.h"
#include "imow_params.h"
#include "imow_proto.h"
#include <string.h>
#include <stdlib.h>

namespace imow {
namespace setting {

namespace {
using namespace param;
typedef MowerData M;

// Niveaux de sécurité (bits 0x07F0 de 0x3001), relevés au panneau de la tondeuse.
const uint16_t SEC_LEVELS[4] = { 0x0000, 0x04D0, 0x06E0, 0x07F0 };

// ---------------------------------------------------------------------------
//  LA LISTE BLANCHE. Colonnes : identifiant, clé, libellé, service de lecture,
//  service d'écriture, index, taille, nature, masque, min, max, pas,
//  confirmation exigée, niveau de confiance, preuve de lecture.
//
//  Handler du module d'origine pour chaque ligne (re/imow.lst) :
//    0x6021  ligne 0x7C  sub_0a164 « Evt_AutoDisableGoHome » (iCmdAutoDisableTrigger)
//    0x0811  ligne 0x5B  sub_06a4c « [CFG 4] ReqWeekTime »
//    0x0020  ligne 0x5E  drapeau « écriture » posé ; handler non suivi
//    0x3100  ligne 0x96  sub_0a6d4 (iBorderRainLevel)
//    0x5001  ligne 0x95  sub_0a6a0 (iBorderMowCount)
//    0x400B  ligne 0xA8  sub_0ad7c (iWeekPlanModeTrigger)
//    0x2020  ligne 0x97  sub_0a708 (iBorderCtrlMode)
//    0x3010  ligne 0x8D  sub_0a2dc (assistant d'installation) : n'y change que l'octet BAS
//    0x6200  lignes 0x9D (sub_0a8b8) et 0x5A (sub_06a4c)
//    0x3001  ligne 0x9B  sub_0a7e8 (iPinControl) : relit 0x3001, efface 0x07F0, pose (niveau << 4)
//    0x4010–0x4012  lignes 0x8A–0x8C  sub_0a920 (iEntryPointsTrigger) : relit les trois tableaux, les réécrit
//    0x4000  ligne 0x59  sub_069ec : bloc entier dans une seule trame
// ---------------------------------------------------------------------------
const Def DEFS[] = {
  { AUTO_MODE,    "auto",           "commande automatique",        0x20, 0x21, AUTO_OFF,      2, K_VALUE, 0,
    0, 1, 1, false, C_HANDLER, M::S_AUTO },
  { WEEK_MINUTES, "week_minutes",   "durée de tonte hebdomadaire", 0x20, 0x21, param::WEEK_MINUTES, 2, K_VALUE, 0,
    60, 10080, 30, false, C_HANDLER, M::S_WEEKMIN },
  { ENERGY,       "energy",         "mode énergie",                0x28, 0x29, ENERGY_MODE,   1, K_VALUE, 0,
    0, 1, 1, false, C_FLAG, M::S_ENERGY },
  { RAIN,         "rain",           "capteur de pluie",            0x28, 0x29, RAIN_SENSOR,   2, K_VALUE, 0,
    0, 4, 1, false, C_HANDLER, M::S_RAIN },
  { EDGE,         "edge_per_week",  "tonte du bord",               0x28, 0x29, EDGE_PER_WEEK, 2, K_VALUE, 0,
    0, 2, 1, false, C_HANDLER, M::S_EDGE },
  { PLAN_TYPE,    "plan_type",      "type de plan de tonte",       0x28, 0x29, param::PLAN_TYPE, 2, K_VALUE, 0,
    0, 1, 1, false, C_HANDLER, M::S_PLANTYPE },
  { CORRIDOR,     "corridor",       "corridor",                    0x28, 0x29, param::CORRIDOR, 2, K_VALUE, 0,
    0, 2, 1, false, C_HANDLER, M::S_CORRIDOR },
  { ANNEX_ZONE,   "annex_zone",     "zone annexe",                 0x28, 0x29, INSTALL_FLAGS, 2, K_BITS, INSTALL_ANNEX,
    0, 1, 1, true,  C_GUESS, M::S_INSTALL },
  { GPS_PROTECT,  "gps_protection", "protection GPS",              0x28, 0x29, param::GPS_PROTECT, 1, K_VALUE, 0,
    0, 1, 1, true,  C_HANDLER, M::S_GPSPROT },
  { SEC_LEVEL,    "security_level", "niveau de sécurité",          0x28, 0x29, SECURITY,      2, K_BITS, SEC_LEVEL_MASK,
    0, 3, 1, true,  C_HANDLER, M::S_SECURITY },
  { KEYPAD_LOCK,  "keypad_locked",  "blocage du clavier",          0x28, 0x29, SECURITY,      2, K_BITS, SEC_KEYPAD,
    0, 1, 1, true,  C_GUESS, M::S_SECURITY },
  { SIG_ALARM,    "signal_alarm",   "signal alarme",               0x28, 0x29, SECURITY,      2, K_BITS, SEC_SIG_ALARM,
    0, 1, 1, true,  C_GUESS, M::S_SECURITY },
  { SIG_MENU,     "signal_menu",    "signal menu",                 0x28, 0x29, SECURITY,      2, K_BITS, SEC_SIG_MENU,
    0, 1, 1, true,  C_GUESS, M::S_SECURITY },
  { SIG_START,    "signal_start",   "signal de démarrage",         0x28, 0x29, SECURITY,      2, K_BITS, SEC_SIG_START,
    0, 1, 1, true,  C_GUESS, M::S_SECURITY },
  { START_POINTS, "start_points",   "points de départ",            0x28, 0x29, SP_DISTANCE,   8, K_POINTS, 0,
    0, 0, 1, false, C_HANDLER, M::S_SPDIST | M::S_SPFREQ | M::S_SPRAD },
  { WEEK_PLAN,    "plan",           "plan de tonte",               0x28, 0x29, param::WEEK_PLAN, 112, K_PLAN, 0,
    0, 0, 1, false, C_HANDLER, M::S_PLAN },
};
const size_t DEF_COUNT = sizeof(DEFS) / sizeof(DEFS[0]);

// Bornes des points de départ. Celles de la distance et du rayon sont un choix
// de la passerelle (aucune borne relevée) ; la fréquence est en dixièmes au menu.
const uint16_t SP_MAX_DISTANCE = 2000;   // m
const uint16_t SP_MAX_RADIUS   = 100;    // m

// Libellé d'une valeur logique, pour accepter « ECO », « Large »… en entrée.
const char* valueLabel(const Def& d, long v) {
  switch (d.id) {
    case ENERGY:    return energyLabel((uint8_t)v);
    case PLAN_TYPE: return planTypeLabel((uint16_t)v);
    case CORRIDOR:  return corridorLabel((uint16_t)v);
    case SEC_LEVEL: return (v >= 0 && v <= 3) ? securityLevel(SEC_LEVELS[v]) : nullptr;
    default:        return nullptr;
  }
}

// Texte -> valeur logique : entier, booléen ou libellé.
bool textToValue(const Def& d, const char* t, long& out) {
  if (!t || !*t) return false;
  for (long v = d.minV; v <= d.maxV && d.maxV - d.minV <= 8; v++) {
    const char* l = valueLabel(d, v);
    if (l && strcmp(l, t) == 0) { out = v; return true; }
  }
  if (d.minV == 0 && d.maxV == 1) {
    if (!strcmp(t, "ON") || !strcmp(t, "on") || !strcmp(t, "true")) { out = 1; return true; }
    if (!strcmp(t, "OFF") || !strcmp(t, "off") || !strcmp(t, "false")) { out = 0; return true; }
  }
  char* end = nullptr;
  long v = strtol(t, &end, 10);
  if (end == t || *end != 0) return false;
  out = v;
  return true;
}

// ---------------------------------------------------------------------------
//  Lecteur JSON minimal (objets, tableaux, chaînes sans échappement, entiers,
//  true/false/null). Suffisant pour les demandes de l'interface ; tout ce qui
//  sort de ce cadre est refusé.
// ---------------------------------------------------------------------------
struct Cur { const char* p; int depth; };

void ws(Cur& c) { while (*c.p == ' ' || *c.p == '\t' || *c.p == '\n' || *c.p == '\r') c.p++; }
bool eat(Cur& c, char ch) { ws(c); if (*c.p != ch) return false; c.p++; return true; }
bool peek(Cur& c, char ch) { ws(c); return *c.p == ch; }

bool readString(Cur& c, char* out, size_t cap) {
  if (!eat(c, '"')) return false;
  size_t n = 0;
  while (*c.p && *c.p != '"') {
    if (*c.p == '\\') return false;                      // pas d'échappement dans nos demandes
    if (n + 1 < cap) out[n++] = *c.p;
    c.p++;
  }
  if (*c.p != '"') return false;
  c.p++;
  if (cap) out[n] = 0;
  return true;
}

bool readInt(Cur& c, long long& out) {
  ws(c);
  const char* s = c.p;
  bool neg = false;
  if (*s == '-') { neg = true; s++; }
  if (*s < '0' || *s > '9') return false;
  long long v = 0;
  int digits = 0;
  while (*s >= '0' && *s <= '9') {
    if (++digits > 12) return false;
    v = v * 10 + (*s - '0');
    s++;
  }
  if (*s == '.' || *s == 'e' || *s == 'E') return false; // entiers seulement
  c.p = s;
  out = neg ? -v : v;
  return true;
}

bool readWord(Cur& c, const char* w) {
  ws(c);
  size_t n = strlen(w);
  if (strncmp(c.p, w, n) != 0) return false;
  c.p += n;
  return true;
}

bool readBool(Cur& c, bool& out) {
  if (readWord(c, "true")) { out = true; return true; }
  if (readWord(c, "false")) { out = false; return true; }
  return false;
}

// Saute une valeur quelconque (clé inconnue).
bool skipValue(Cur& c) {
  ws(c);
  if (c.depth > 6) return false;
  if (*c.p == '"') { char t[2]; return readString(c, t, sizeof(t)); }
  if (*c.p == '{' || *c.p == '[') {
    const char close = (*c.p == '{') ? '}' : ']';
    const bool obj = (*c.p == '{');
    c.p++; c.depth++;
    if (!peek(c, close)) {
      for (;;) {
        if (obj) { char k[2]; if (!readString(c, k, sizeof(k)) || !eat(c, ':')) return false; }
        if (!skipValue(c)) return false;
        if (eat(c, ',')) continue;
        break;
      }
    }
    c.depth--;
    return eat(c, close);
  }
  bool b; long long n;
  return readBool(c, b) || readWord(c, "null") || readInt(c, n);
}

// Objet dont toutes les valeurs sont des entiers ou des booléens : appelle
// `field(clé, valeur)` pour chacune.
template <typename F>
bool readFlatObject(Cur& c, F field) {
  if (!eat(c, '{')) return false;
  if (eat(c, '}')) return true;
  for (;;) {
    char k[16];
    if (!readString(c, k, sizeof(k)) || !eat(c, ':')) return false;
    long long n = 0; bool b = false;
    if (readBool(c, b)) n = b ? 1 : 0;
    else if (readWord(c, "null")) n = -1;
    else if (!readInt(c, n)) return false;
    if (!field(k, n)) return false;
    if (eat(c, ',')) continue;
    return eat(c, '}');
  }
}

} // namespace

// --- table ------------------------------------------------------------------

const Def* find(Id id) {
  for (size_t i = 0; i < DEF_COUNT; i++) if (DEFS[i].id == id) return &DEFS[i];
  return nullptr;
}

const Def* findByKey(const char* key) {
  if (!key) return nullptr;
  for (size_t i = 0; i < DEF_COUNT; i++) if (strcmp(DEFS[i].key, key) == 0) return &DEFS[i];
  return nullptr;
}

uint8_t stepCount(const Def& d) { return d.kind == K_POINTS ? 3 : 1; }

uint16_t stepIndex(const Def& d, uint8_t step) {
  // Points de départ : 0x4010 (distance), 0x4011 (fréquence), 0x4012 (rayon),
  // dans l'ordre des lignes 0x8A, 0x8B, 0x8C déclenchées par sub_0a920.
  return (d.kind == K_POINTS && step < 3) ? (uint16_t)(d.index + step) : d.index;
}

bool isWritable(uint8_t writeService, uint16_t index) {
  if (index == param::PIN_CODE) return false;            // quoi que contienne la table
  for (size_t i = 0; i < DEF_COUNT; i++) {
    const Def& d = DEFS[i];
    if (d.writeService != writeService) continue;
    for (uint8_t s = 0; s < stepCount(d); s++)
      if (stepIndex(d, s) == index) return true;
  }
  return false;
}

const char* confidenceLabel(Confidence c) {
  switch (c) {
    case C_HANDLER: return "codage vu sur le bus, écriture déduite du désassemblage (handler identifié)";
    case C_FLAG:    return "codage vu sur le bus, écriture déduite du désassemblage (drapeau de la table)";
    case C_GUESS:   return "supposé : le module d'origine écrit cet index mais ne modifie pas ce champ";
  }
  return "?";
}

// --- valeurs ----------------------------------------------------------------

bool currentValue(const Def& d, const MowerData& m, long& out) {
  if (!m.has(d.seenBits)) return false;
  switch (d.id) {
    case AUTO_MODE:    out = (m.autoOff == 0) ? 1 : 0; return true;
    case WEEK_MINUTES: out = m.weekMinutes; return true;
    case ENERGY:       out = m.energy; return true;
    case RAIN:         out = m.rain; return true;
    case EDGE:         out = m.edgePerWeek; return true;
    case PLAN_TYPE:    out = m.planType; return true;
    case CORRIDOR:     out = m.corridor; return true;
    case ANNEX_ZONE:   out = (m.installFlags & INSTALL_ANNEX) ? 1 : 0; return true;
    case GPS_PROTECT:  out = m.gpsProtect ? 1 : 0; return true;
    case SEC_LEVEL:
      out = -1;
      for (int i = 0; i < 4; i++) if ((m.security & SEC_LEVEL_MASK) == SEC_LEVELS[i]) out = i;
      return true;
    case KEYPAD_LOCK:
    case SIG_ALARM:
    case SIG_MENU:
    case SIG_START:    out = (m.security & d.mask) ? 1 : 0; return true;
    default:           return false;                     // points de départ et plan : pas une valeur simple
  }
}

bool encodeValue(const Def& d, long logical, uint16_t& wire) {
  if (d.kind != K_VALUE && d.kind != K_BITS) return false;
  if (logical < d.minV || logical > d.maxV) return false;
  if (d.step > 1 && ((logical - d.minV) % d.step) != 0) return false;
  if (d.id == AUTO_MODE)      wire = logical ? 0 : 1;    // sur le fil : 0 = activée, 1 = désactivée
  else if (d.id == SEC_LEVEL) wire = SEC_LEVELS[logical];
  else if (d.kind == K_BITS)  wire = logical ? d.mask : 0;
  else                        wire = (uint16_t)logical;
  if (d.kind == K_BITS && (wire & ~d.mask) != 0) return false;
  if (d.size == 1 && wire > 0xFF) return false;
  return true;
}

// --- validation -------------------------------------------------------------

const char* validate(const Request& r) {
  const Def* d = find(r.id);
  if (!d) return "réglage inconnu ou non modifiable";
  switch (d->kind) {
    case K_VALUE:
    case K_BITS: {
      uint16_t w;
      if (!encodeValue(*d, r.value, w)) return "valeur hors des valeurs admises pour ce réglage";
      return nullptr;
    }
    case K_POINTS: {
      unsigned sum = 0;
      for (int i = 0; i < 4; i++) {
        if (r.points[0][i] > SP_MAX_DISTANCE) return "point de départ : distance hors bornes (0 à 2000 m)";
        if (r.points[1][i] > 100 || (r.points[1][i] % 10) != 0)
          return "point de départ : fréquence invalide (0 à 100 % par pas de 10)";
        if (r.points[2][i] > SP_MAX_RADIUS) return "point de départ : rayon hors bornes (0 à 100 m)";
        sum += r.points[1][i];
      }
      if (sum > 100) return "points de départ : la somme des fréquences dépasse 100 %";
      return nullptr;
    }
    case K_PLAN: {
      if (!r.hasBase) return "plan : empreinte du plan affiché absente (champ base)";
      for (int day = 0; day < PLAN_DAYS; day++) {
        const DayReq& dr = r.days[day];
        if (dr.n > MAX_SLOTS) return "plan : trois temps actifs par jour au plus";
        for (int i = 0; i < dr.n; i++) {
          const SlotReq& s = dr.slot[i];
          if (s.e > 144 || s.s >= s.e) return "plan : un temps actif doit finir après son début, dans la journée";
          if (i > 0 && s.s < dr.slot[i - 1].e) return "plan : temps actifs non triés ou qui se chevauchent";
          if (s.from < -1 || s.from >= PLAN_SLOTS_PER_DAY) return "plan : emplacement d'origine invalide";
          for (int k = 0; k < i; k++)
            if (s.from >= 0 && dr.slot[k].from == s.from) return "plan : emplacement d'origine repris deux fois";
        }
      }
      return nullptr;
    }
  }
  return "réglage inconnu ou non modifiable";
}

// --- plan de tonte ------------------------------------------------------------

uint32_t planHash(const uint8_t plan[112]) {
  uint32_t h = 2166136261u;
  for (int i = 0; i < 112; i++) { h ^= plan[i]; h *= 16777619u; }
  return h;
}

const char* buildPlan(const uint8_t oldPlan[112], const DayReq days[PLAN_DAYS], uint8_t out[112]) {
  memcpy(out, oldPlan, 112);
  for (int day = 0; day < PLAN_DAYS; day++) {
    const uint8_t* od = oldPlan + day * 16;
    uint8_t* nd = out + day * 16;
    const DayReq& dr = days[day];
    if (dr.n > MAX_SLOTS) return "plan : trois temps actifs par jour au plus";
    // Les octets 12 à 15 n'ont jamais été vus non nuls. S'ils portent un temps
    // actif, le bloc n'a pas la forme décrite : on ne le réécrit pas.
    if (od[12 + 2] & SLOT_PRESENT) return "plan lu : quatrième temps actif présent, format inattendu";
    for (int i = 0; i < MAX_SLOTS; i++) {
      uint8_t* ns = nd + i * 4;
      if (i >= dr.n) { ns[0] = ns[1] = ns[2] = ns[3] = 0; continue; }   // emplacement libre : à zéro
      const SlotReq& s = dr.slot[i];
      uint8_t flags = SLOT_PRESENT, reserved = 0;
      if (s.from >= 0) {
        if (s.from >= MAX_SLOTS) return "plan : emplacement d'origine invalide";
        const uint8_t* os = od + s.from * 4;
        if (!(os[2] & SLOT_PRESENT)) return "plan : le temps actif d'origine n'existe plus sur la tondeuse";
        flags = os[2];                                   // conserve 0x40, 0x10 et tout bit non compris
        reserved = os[3];
      }
      flags |= SLOT_PRESENT;
      if (s.off) flags |= SLOT_OFF; else flags &= (uint8_t)~SLOT_OFF;
      ns[0] = s.s; ns[1] = s.e; ns[2] = flags; ns[3] = reserved;
    }
    // nd[12..15] : recopiés du bloc lu par le memcpy initial.
  }
  return nullptr;
}

// --- lecture des demandes -----------------------------------------------------

const char* parseSimple(const char* key, const char* text, Request& out) {
  const Def* d = findByKey(key);
  if (!d) return "réglage inconnu ou non modifiable";
  if (d->kind != K_VALUE && d->kind != K_BITS) return "ce réglage ne se modifie pas par une valeur simple";
  out = Request();
  out.id = d->id;
  if (!textToValue(*d, text, out.value)) return "valeur illisible";
  return nullptr;
}

const char* parseRequest(const char* json, Request& out) {
  static const char* const BAD = "JSON illisible";
  if (!json) return BAD;
  out = Request();
  Cur c = { json, 0 };
  char key[24] = "";
  enum { V_NONE, V_NUM, V_STR } vk = V_NONE;
  long long vnum = 0;
  char vstr[24] = "";
  bool havePoints = false, haveDays = false;

  if (!eat(c, '{')) return BAD;
  if (!eat(c, '}')) {
    for (;;) {
      char k[16];
      if (!readString(c, k, sizeof(k)) || !eat(c, ':')) return BAD;
      if (strcmp(k, "key") == 0) {
        if (!readString(c, key, sizeof(key))) return BAD;
      } else if (strcmp(k, "value") == 0) {
        bool b;
        if (peek(c, '"')) { if (!readString(c, vstr, sizeof(vstr))) return BAD; vk = V_STR; }
        else if (readBool(c, b)) { vnum = b ? 1 : 0; vk = V_NUM; }
        else if (readInt(c, vnum)) vk = V_NUM;
        else return BAD;
      } else if (strcmp(k, "confirm") == 0) {
        if (!readBool(c, out.confirm)) return BAD;
      } else if (strcmp(k, "base") == 0) {
        long long b;
        if (!readInt(c, b) || b < 0 || b > 0xFFFFFFFFll) return BAD;
        out.planBase = (uint32_t)b;
        out.hasBase = true;
      } else if (strcmp(k, "points") == 0) {
        if (!eat(c, '[')) return BAD;
        for (int i = 0; i < 4; i++) {
          if (i > 0 && !eat(c, ',')) return "points de départ : quatre points attendus";
          int seen = 0;
          bool ok = readFlatObject(c, [&](const char* f, long long v) {
            int col = !strcmp(f, "distance") ? 0 : !strcmp(f, "frequency") ? 1 : !strcmp(f, "radius") ? 2 : -1;
            if (col < 0) return true;                    // champ inconnu : ignoré
            if (v < 0 || v > 0xFFFF) return false;
            out.points[col][i] = (uint16_t)v;
            seen |= 1 << col;
            return true;
          });
          if (!ok) return "points de départ : valeur illisible ou hors bornes";
          if (seen != 7) return "points de départ : distance, frequency et radius exigés pour chaque point";
        }
        if (!eat(c, ']')) return "points de départ : quatre points attendus";
        havePoints = true;
      } else if (strcmp(k, "days") == 0) {
        if (!eat(c, '[')) return BAD;
        for (int day = 0; day < PLAN_DAYS; day++) {
          if (day > 0 && !eat(c, ',')) return "plan : sept jours attendus";
          if (!eat(c, '[')) return "plan : sept jours attendus";
          DayReq& dr = out.days[day];
          dr.n = 0;
          if (!eat(c, ']')) {
            for (;;) {
              if (dr.n >= MAX_SLOTS) return "plan : trois temps actifs par jour au plus";
              SlotReq sl = { 0, 0, false, -1 };
              int seen = 0;
              bool ok = readFlatObject(c, [&](const char* f, long long v) {
                if (!strcmp(f, "s"))        { if (v < 0 || v > 144) return false; sl.s = (uint8_t)v; seen |= 1; }
                else if (!strcmp(f, "e"))   { if (v < 0 || v > 144) return false; sl.e = (uint8_t)v; seen |= 2; }
                else if (!strcmp(f, "off")) { sl.off = (v == 1); }
                else if (!strcmp(f, "from")) { if (v < -1 || v > 3) return false; sl.from = (int8_t)v; }
                return true;
              });
              if (!ok || seen != 3) return "plan : temps actif illisible (s et e exigés, en pas de 10 minutes)";
              dr.slot[dr.n++] = sl;
              if (eat(c, ',')) continue;
              if (!eat(c, ']')) return BAD;
              break;
            }
          }
        }
        if (!eat(c, ']')) return "plan : sept jours attendus";
        haveDays = true;
      } else {
        if (!skipValue(c)) return BAD;
      }
      if (eat(c, ',')) continue;
      if (!eat(c, '}')) return BAD;
      break;
    }
  }
  ws(c);
  if (*c.p != 0) return BAD;

  const Def* d = findByKey(key);
  if (!d) return key[0] ? "réglage inconnu ou non modifiable" : "champ key absent";
  out.id = d->id;
  switch (d->kind) {
    case K_VALUE:
    case K_BITS:
      if (vk == V_NONE) return "champ value absent";
      if (vk == V_STR) { if (!textToValue(*d, vstr, out.value)) return "valeur illisible"; }
      else {
        if (vnum < -100000 || vnum > 100000) return "valeur hors des valeurs admises pour ce réglage";
        out.value = (long)vnum;
      }
      break;
    case K_POINTS:
      if (!havePoints) return "champ points absent";
      break;
    case K_PLAN:
      if (!haveDays) return "champ days absent";
      break;
  }
  return nullptr;
}

} // namespace setting
} // namespace imow
