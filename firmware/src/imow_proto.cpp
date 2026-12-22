// Logique pure du lien COM : trame, checksum, seed-key. Voir imow_proto.h.
#include "imow_proto.h"

namespace imow {

uint8_t checksum(const uint8_t* buf, size_t len) {
  uint8_t s = 0;
  for (size_t i = 0; i < len; i++) s = (uint8_t)(s + buf[i]);
  return (uint8_t)(~s);          // complément à un, tronqué à 8 bits
}

size_t buildFrame(uint8_t dest, uint8_t src, uint8_t service,
                  const uint8_t* payload, size_t len, uint8_t* out) {
  if (len > MAX_PAYLOAD || (len > 0 && payload == nullptr)) return 0;
  size_t p = 0;
  out[p++] = STX;                   // [0] 0x02
  out[p++] = (uint8_t)(len + 4);    // [1] LEN = payload + 4
  out[p++] = dest;                  // [2] DEST
  out[p++] = src;                   // [3] SRC
  out[p++] = service;               // [4] SERVICE
  for (size_t i = 0; i < len; i++)  // [5..] PAYLOAD
    out[p++] = payload[i];
  out[p] = checksum(out, p);        // CHECKSUM sur tout ce qui précède
  return p + 1;
}

const char* nackLabel(uint8_t code) {
  switch (code) {
    case 0: return "ResponsePending";
    case 1: return "ServiceNotSupported";
    case 2: return "InvalidLength";
    case 3: return "SubFunctionNotSupported";
    case 4: return "InvalidParameter";
    case 5: return "AccessDenied";
    case 6: return "ConditionsNotCorrect";
    case 7: return "SequenceError";
    case 8: return "BusyRepeatRequest";
    default: return "code inconnu";
  }
}

static inline uint32_t rol32(uint32_t v, uint8_t n) { n &= 31; return (v << n) | (v >> (32 - n)); }
static inline uint32_t ror32(uint32_t v, uint8_t n) { n &= 31; return (v >> n) | (v << (32 - n)); }

uint32_t computeKey(uint32_t seed) {
  uint32_t v = seed ^ 0xDEADBEAFu;
  v = rol32(v, 11);
  v = v + 0xFFFECB7Du;              // = v - 0x13483
  v = ror32(v, 7);
  return v;
}

FrameParser::Result FrameParser::feed(uint8_t b, Frame& out) {
  switch (_state) {
    case WAIT_STX:
      if (b == STX) {
        _idx = 0;
        _buf[_idx++] = b;
        _state = READ_LEN;
      }
      break;

    case READ_LEN:
      _buf[_idx++] = b;              // [1] LEN
      _expected = b;                 // octets restants après LEN (DEST..CHECKSUM)
      if (_expected < 4 || _expected > (MAX_PAYLOAD + 4)) {
        _state = WAIT_STX;           // LEN invalide -> resynchronisation
        break;
      }
      _state = READ_BODY;
      break;

    case READ_BODY:
      _buf[_idx++] = b;
      if (_idx >= 2 + _expected) {   // trame complète = STX + LEN + _expected octets
        size_t frameLen = _idx;
        _state = WAIT_STX;
        _idx = 0;
        if (_buf[frameLen - 1] != checksum(_buf, frameLen - 1)) return BAD_CHECKSUM;
        out.dest    = _buf[2];
        out.src     = _buf[3];
        out.service = _buf[4];
        out.len     = frameLen - 6;  // sans STX, LEN, DEST, SRC, SERVICE, CHECKSUM
        for (size_t i = 0; i < out.len; i++) out.payload[i] = _buf[5 + i];
        return FRAME;
      }
      break;
  }
  return NONE;
}

} // namespace imow
