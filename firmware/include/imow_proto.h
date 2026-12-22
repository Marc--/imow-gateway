#pragma once
#include <stdint.h>
#include <stddef.h>

// ============================================================================
//  imow_proto — logique PURE du lien COM (aucune dépendance Arduino)
//
//  Tout ce qui est ici se compile aussi sur un PC : c'est ce que vérifient les
//  tests de firmware/test/ avec les vecteurs réels de la documentation.
//
//  Format de trame (reverse + CONFIRMÉ sur le bus, ../../PROTOCOLE-UART-IMOW.md §2) :
//
//    STX(0x02) | LEN | DEST | SRC | SERVICE | PAYLOAD[n] | CHECKSUM
//
//    LEN       = n + 4   (octets après LEN : DEST+SRC+SERVICE+payload+CHECKSUM), max 0xFA
//    DEST, SRC = 0x10 0x60 (module -> tondeuse)  /  0x60 0x10 (tondeuse -> module)
//    CHECKSUM  = ~(somme de tous les octets précédents) & 0xFF
//    longueur totale = n + 6
//
//  Une réponse porte SERVICE | 0x80 et la VALEUR SEULE (pas de rappel de l'index) :
//  il faut l'apparier à la requête qui la précède. Refus = 0x7F + service + code.
// ============================================================================

namespace imow {

// --- octets de structure ---
static constexpr uint8_t STX         = 0x02;
static constexpr uint8_t ADDR_MOWER  = 0x10;   // adresse de la tondeuse
static constexpr uint8_t ADDR_MODULE = 0x60;   // adresse du module (= la passerelle)

// --- services (SERVICE) : requête, et réponse = requête | 0x80 ---
enum Service : uint8_t {
  SVC_START_SESSION   = 0x00,  // payload: [type_session] ; réponse 0x80
  SVC_STOP_SESSION    = 0x01,
  SVC_TESTER_PRESENT  = 0x02,  // présent dans le firmware d'origine, JAMAIS vu sur le bus : non émis
  SVC_SECURITY_ACCESS = 0x03,  // seed/key — REQUIS à chaque session (cf. re/ANALYSE-SEEDKEY.md)
                               //   03 00         = RequestSeed   -> réponse 83 00 <seed4>
                               //   03 01 <key4>  = SendKey       -> réponse 83 01 03
  SVC_READ_PARAM      = 0x20,  // payload: [idx_hi, idx_lo]…      ; réponse 0xA0 (plusieurs index possibles)
  SVC_WRITE_PARAM     = 0x21,  // payload: [idx_hi, idx_lo, val…] ; réponse 0xA1
  SVC_READ_PARAM2     = 0x22,
  SVC_READ_BLOCK      = 0x28,  // comme 0x20, pour les index de la région 0x28 ; réponse 0xA8
  SVC_WRITE_BLOCK     = 0x29,  // comme 0x21, pour la région 0x28 ; réponse 0xA9. Réglages seulement (imow_settings.h)
  SVC_STAT_DBG        = 0x30,
  SVC_STAT_M          = 0x38,
  SVC_ACTION          = 0x51,  // payload: [idx8, données…] ; StartMow / GoHome (désassemblé, NON validé)
  SVC_READ_58         = 0x58,
  SVC_NACK            = 0x7F,  // dans une réponse : refus (7F <service refusé> <code>)
};

// --- services de RÉPONSE (bit 0x80) ---
static constexpr uint8_t RESP_BIT             = 0x80;
static constexpr uint8_t RESP_START_SESSION   = 0x80;
static constexpr uint8_t RESP_SECURITY_ACCESS = 0x83;  // 83 00 <seed> | 83 01 03
static constexpr uint8_t RESP_READ_PARAM      = 0xA0;
static constexpr uint8_t RESP_WRITE_PARAM     = 0xA1;
static constexpr uint8_t RESP_READ_BLOCK      = 0xA8;
static constexpr uint8_t RESP_WRITE_BLOCK     = 0xA9;
static constexpr uint8_t RESP_ACTION          = 0xD1;

static constexpr uint8_t KEY_ACCEPTED = 0x03;          // « 83 01 03 » = accès accordé (16 fois sur 16)

// Type de session pour StartSession. Séquence observée à chaque ouverture :
// 00 01 -> 03 00 -> 03 01 <clé> -> 00 02 -> écritures d'identité.
enum SessionType : uint8_t {
  SESSION_OPEN = 0x01,         // 1er StartSession, avant le seed/key
  SESSION_AUTH = 0x02,         // 2e StartSession, après « accès accordé »
};

static constexpr size_t MAX_PAYLOAD = 246;   // LEN = n + 4, plafonné à 0xFA
static constexpr size_t MAX_FRAME   = MAX_PAYLOAD + 6;

// Trame reçue, décodée et validée (checksum juste)
struct Frame {
  uint8_t dest = 0;            // 0x60 quand la trame vient de la tondeuse
  uint8_t src  = 0;            // 0x10 quand la trame vient de la tondeuse
  uint8_t service = 0;
  uint8_t payload[MAX_PAYLOAD];
  size_t  len = 0;             // taille du payload
  bool    isNack() const { return service == SVC_NACK; }
};

// ~(somme) & 0xFF sur len octets.
uint8_t checksum(const uint8_t* buf, size_t len);

// Construit une trame complète dans out (au moins MAX_FRAME octets).
// Renvoie sa longueur totale (n + 6), ou 0 si le payload est trop long.
size_t buildFrame(uint8_t dest, uint8_t src, uint8_t service,
                  const uint8_t* payload, size_t len, uint8_t* out);

// Libellé d'un code de refus (7F <service> <code>), d'après la table de chaînes du
// module d'origine (re/imow.lst, DATA 0x2bc). Seul le code 04 a été vu sur le bus.
const char* nackLabel(uint8_t code);

// Seed-key de session (vérifié sur 16 couples réels) :
//   key = ROR( ROL(seed ^ 0xDEADBEAF, 11) - 0x13483 , 7 )
uint32_t computeKey(uint32_t seed);

// --- entiers big-endian ---
inline uint16_t rdU16(const uint8_t* p) { return (uint16_t)(((uint16_t)p[0] << 8) | p[1]); }
inline uint32_t rdU32(const uint8_t* p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
inline void wrU16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
inline void wrU32(uint8_t* p, uint32_t v) {
  p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

// Machine à états de réception (cf. iMow_UartRx du module d'origine).
class FrameParser {
public:
  enum Result : uint8_t { NONE, FRAME, BAD_CHECKSUM };

  // Donne un octet au décodeur. FRAME : `out` contient une trame valide.
  Result feed(uint8_t b, Frame& out);
  // Abandonne une trame en cours (à appeler après un silence au milieu d'une trame).
  void   reset() { _state = WAIT_STX; _idx = 0; }
  bool   midFrame() const { return _state != WAIT_STX; }

private:
  enum State : uint8_t { WAIT_STX, READ_LEN, READ_BODY };
  State   _state = WAIT_STX;
  uint8_t _buf[MAX_FRAME];
  size_t  _idx = 0;
  size_t  _expected = 0;       // LEN : octets attendus après l'octet LEN
};

} // namespace imow
