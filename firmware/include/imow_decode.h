#pragma once
#include <stdint.h>
#include <stddef.h>

// ============================================================================
//  imow_decode — décodage des index connus (logique pure, sans Arduino)
//
//  Source de vérité : ../../re/PARAM-TABLE.md, section « Signification observée
//  sur le bus ». Le code PIN (0x3000) n'est volontairement PAS décodé ni stocké.
// ============================================================================

namespace imow {

// Dernières valeurs lues sur la tondeuse. `seen` dit lesquelles sont valides.
struct MowerData {
  enum : uint32_t {
    S_STATE    = 1u << 0,  S_BATTERY  = 1u << 1,  S_RTC      = 1u << 2,  S_NEXT     = 1u << 3,
    S_AUTO     = 1u << 4,  S_WEEKMIN  = 1u << 5,  S_UPTIME   = 1u << 6,  S_STARTS   = 1u << 7,
    S_BLADE    = 1u << 8,  S_SECURITY = 1u << 9,  S_INSTALL  = 1u << 10, S_EDGE     = 1u << 11,
    S_RAIN     = 1u << 12, S_ENERGY   = 1u << 13, S_PLANTYPE = 1u << 14, S_CORRIDOR = 1u << 15,
    S_GPSPROT  = 1u << 16, S_SPDIST   = 1u << 17, S_SPFREQ   = 1u << 18, S_SPRAD    = 1u << 19,
    S_ZLONMAX  = 1u << 20, S_ZLONMIN  = 1u << 21, S_ZLATMAX  = 1u << 22, S_ZLATMIN  = 1u << 23,
    S_PLAN     = 1u << 24, S_AUTO_DUP = 1u << 25,
    S_ZONE     = S_ZLONMAX | S_ZLONMIN | S_ZLATMAX | S_ZLATMIN,
  };
  uint32_t seen = 0;
  bool has(uint32_t bits) const { return (seen & bits) == bits; }

  uint16_t state = 0;          // 0x6020
  uint16_t battery = 0;        // 0x010B, %
  uint32_t rtc = 0;            // 0xF801, secondes depuis 2000-01-01 (heure locale)
  uint32_t nextStart = 0;      // 0x0804, même base
  uint16_t autoOff = 0;        // 0x6021, 0 = commande automatique activée
  uint16_t autoOffDup = 0;     // 0x3200
  uint16_t weekMinutes = 0;    // 0x0811
  uint32_t uptimeMs = 0;       // 0xF800
  uint32_t mowStarts = 0;      // 0x040A
  uint32_t bladeSeconds = 0;   // 0x042D
  uint16_t security = 0;       // 0x3001
  uint16_t installFlags = 0;   // 0x3010
  uint16_t edgePerWeek = 0;    // 0x5001
  uint16_t rain = 0;           // 0x3100
  uint8_t  energy = 0;         // 0x0020
  uint16_t planType = 0;       // 0x400B
  uint16_t corridor = 0;       // 0x2020
  uint8_t  gpsProtect = 0;     // 0x6200
  uint16_t spDistance[4] = {0, 0, 0, 0};   // 0x4010, m
  uint16_t spFrequency[4] = {0, 0, 0, 0};  // 0x4011, %
  uint16_t spRadius[4] = {0, 0, 0, 0};     // 0x4012, m
  int32_t  zoneLonMax = 0, zoneLonMin = 0, zoneLatMax = 0, zoneLatMin = 0; // 0x6210..0x6213, 1e-7 °
  uint8_t  plan[112];          // 0x4000 brut : 7 jours × 16 octets, lundi en premier
};

// Range une valeur lue dans MowerData. `len` doit être la taille de la table.
// Renvoie true si l'index est connu de la passerelle (et a été rangé).
bool applyValue(uint8_t region, uint16_t index, const uint8_t* v, size_t len, MowerData& m);

// Longueur attendue de la réponse à une lecture groupée (somme des tailles de la
// table). Renvoie 0 si un des index n'est pas dans la table.
size_t expectedLength(uint8_t region, const uint16_t* idx, size_t n);

// Position (en octets) de la valeur de `target` dans la réponse à une lecture
// groupée, ou -1 s'il n'y figure pas ou si une taille est inconnue.
int offsetInResponse(uint8_t region, const uint16_t* idx, size_t n, uint16_t target);

// Découpe la réponse à une lecture groupée d'après les tailles de la table et
// range chaque valeur. Renvoie le nombre d'index décodés, ou -1 si la longueur
// reçue ne correspond pas à la somme attendue (rien n'est alors rangé).
int splitResponse(uint8_t region, const uint16_t* idx, size_t n,
                  const uint8_t* payload, size_t len, MowerData& m);

// --- libellés ---
// Clé d'état pour l'interface web : idle | stopped | mowing | docked | unknown.
const char* stateKey(uint16_t raw);
const char* stateLabel(uint16_t raw);          // libellé français
const char* securityLevel(uint16_t v);         // Aucune | Faible | Moyenne | Élevée | Personnalisé
const char* energyLabel(uint8_t v);            // ECO | Standard
const char* planTypeLabel(uint16_t v);         // Standard | Dynamique
const char* corridorLabel(uint16_t v);         // OFF | Étroit | Large

// Bits de 0x3001
static constexpr uint16_t SEC_LEVEL_MASK = 0x07F0;
static constexpr uint16_t SEC_KEYPAD     = 0x0800;  // clavier bloqué
static constexpr uint16_t SEC_SIG_ALARM  = 0x1000;  // signal alarme
static constexpr uint16_t SEC_SIG_MENU   = 0x2000;  // signal menu
static constexpr uint16_t SEC_SIG_START  = 0x4000;  // signal de démarrage
// Bit de 0x3010
static constexpr uint16_t INSTALL_ANNEX  = 0x1000;  // zone annexe active

// --- horloge : secondes depuis le 2000-01-01 00:00:00 (heure locale de la tondeuse) ---
struct CivilTime { uint16_t year; uint8_t month, day, hour, minute, second; uint8_t weekday; }; // weekday : 0 = lundi
CivilTime civilFrom2000(uint32_t secs);
// Écrit « AAAA-MM-JJ HH:MM:SS » (19 caractères + 0 final). out : au moins 20 octets.
void formatClock(uint32_t secs, char* out);

// --- plan de tonte (0x4000) ---
static constexpr int PLAN_DAYS = 7;
static constexpr int PLAN_SLOTS_PER_DAY = 4;   // 16 octets / 4 ; le menu n'en propose que 3
static constexpr uint8_t SLOT_PRESENT = 0x01;  // temps actif présent
static constexpr uint8_t SLOT_SKIPPED = 0x10;  // temps actif omis (« Omettre prochain temps actif »)
static constexpr uint8_t SLOT_OFF     = 0x20;  // temps actif sur OFF
struct PlanSlot { uint8_t start10, end10, flags, reserved; };  // heures en pas de 10 minutes depuis minuit
PlanSlot planSlot(const MowerData& m, int day, int slot);
inline bool slotUsed(const PlanSlot& s) { return (s.flags & SLOT_PRESENT) != 0; }
// Écrit « HH:MM » pour une heure en pas de 10 minutes. out : au moins 6 octets.
void formatTime10(uint8_t t10, char* out);

} // namespace imow
