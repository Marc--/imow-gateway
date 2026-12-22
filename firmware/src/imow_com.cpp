// Couche Arduino du lien COM. Voir imow_com.h.
#include "imow_com.h"
#include "app_config.h"

namespace imow {

// Silence au milieu d'une trame au-delà duquel on l'abandonne (un octet dure
// 0,26 ms à 38400 bauds : 50 ms sans rien, c'est une trame tronquée).
static const uint32_t FRAME_GAP_MS = 50;

void ImowCom::begin(HardwareSerial& uart, uint32_t baud, int rxPin, int txPin) {
  _uart = &uart;
#if IMOW_LISTEN_ONLY
  txPin = -1;                              // écoute seule : jamais de broche d'émission
#endif
  _txEnabled = (txPin >= 0);
  _uart->setRxBufferSize(2048);            // ~0,5 s de trafic à 38400 bauds
  _uart->begin(baud, SERIAL_8N1, (int8_t)rxPin, (int8_t)txPin);
  _parser.reset();
}

bool ImowCom::sendRaw(uint8_t service, const uint8_t* payload, size_t len) {
#if IMOW_LISTEN_ONLY
  (void)service; (void)payload; (void)len;
  return false;                            // écoute seule : le code d'émission n'est pas compilé
#else
  if (!_uart || !_txEnabled) return false;
  uint8_t frame[MAX_FRAME];
  size_t n = buildFrame(ADDR_MOWER, ADDR_MODULE, service, payload, len, frame);
  if (n == 0) return false;
  _uart->write(frame, n);
  return true;
#endif
}

bool ImowCom::writeParam(uint16_t index, const uint8_t* value, size_t len) {
  uint8_t pl[MAX_PAYLOAD];
  if (len + 2 > MAX_PAYLOAD) return false;
  wrU16(pl, index);
  for (size_t i = 0; i < len; i++) pl[2 + i] = value[i];
  return sendRaw(SVC_WRITE_PARAM, pl, len + 2);
}

void ImowCom::loop() {
  if (!_uart) return;
  uint32_t now = millis();
  if (_parser.midFrame() && (uint32_t)(now - _lastByteMs) > FRAME_GAP_MS) _parser.reset();
  int budget = 512;                        // ne pas monopoliser la tâche si le flux est continu
  while (budget-- > 0 && _uart->available() > 0) {
    int c = _uart->read();
    if (c < 0) break;
    _rxBytes++;
    _lastByteMs = now;
    switch (_parser.feed((uint8_t)c, _frame)) {
      case FrameParser::FRAME:
        if (_cb) _cb(_frame);
        break;
      case FrameParser::BAD_CHECKSUM:
        _crcErrors++;
        if (_cksCb) _cksCb();
        break;
      default:
        break;
    }
  }
}

} // namespace imow
