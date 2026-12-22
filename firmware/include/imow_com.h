#pragma once
#include <Arduino.h>
#include <functional>
#include "imow_proto.h"

// ============================================================================
//  ImowCom — transport du lien UART tondeuse <-> module (lien « COM »)
//
//  Fine couche Arduino autour de la logique pure d'imow_proto.h : ouvre l'UART,
//  assemble les trames reçues, émet les trames. Le format de trame, le checksum
//  et le seed-key sont décrits et testés dans imow_proto.h.
//
//  En mode écoute seule (txPin < 0), l'objet ne peut rien émettre : la broche
//  TX n'est même pas rattachée à l'UART.
// ============================================================================

namespace imow {

using FrameCb    = std::function<void(const Frame&)>;
using ChecksumCb = std::function<void()>;

class ImowCom {
public:
  // Ouvre l'UART. txPin < 0 : réception seule (aucune émission possible).
  void begin(HardwareSerial& uart, uint32_t baud, int rxPin, int txPin);

  // À appeler en boucle : lit l'UART, décode, appelle les callbacks.
  void loop();

  void onFrame(FrameCb cb) { _cb = cb; }                 // trame valide
  void onChecksumError(ChecksumCb cb) { _cksCb = cb; }   // trame au checksum faux

  // Émet une trame module -> tondeuse (10 60 …). Renvoie false si rien n'est parti.
  bool sendRaw(uint8_t service, const uint8_t* payload, size_t len);

  // Conservé pour les anciens fichiers imow_identity.h (fonction push()) :
  // WriteParam brut, sans le garde-fou de la session. Ne pas utiliser ailleurs.
  bool writeParam(uint16_t index, const uint8_t* value, size_t len);

  bool     canTransmit() const { return _txEnabled; }
  uint32_t crcErrors() const { return _crcErrors; }
  uint32_t bytesReceived() const { return _rxBytes; }

  static uint8_t  checksum(const uint8_t* buf, size_t len) { return imow::checksum(buf, len); }
  static uint32_t computeKey(uint32_t seed) { return imow::computeKey(seed); }

private:
  HardwareSerial* _uart = nullptr;
  FrameCb     _cb;
  ChecksumCb  _cksCb;
  FrameParser _parser;
  Frame       _frame;
  bool        _txEnabled = false;
  uint32_t    _crcErrors = 0;
  uint32_t    _rxBytes = 0;
  uint32_t    _lastByteMs = 0;
};

} // namespace imow
