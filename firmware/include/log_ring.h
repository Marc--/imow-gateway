#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// ============================================================================
//  LogRing — journal texte circulaire (logique pure)
//
//  Les lignes sont rangées bout à bout, terminées par '\n'. Chaque octet écrit
//  a un numéro croissant : un lecteur garde le numéro du dernier octet lu
//  (« next ») et redemande la suite, ce qui permet à la page web de n'afficher
//  que les nouvelles lignes.
// ============================================================================

namespace imow {

class LogRing {
public:
  LogRing() {}
  // cap est ramené à la puissance de deux inférieure (le compteur d'octets peut
  // ainsi repasser par zéro sans casser la correspondance position -> case).
  void init(char* storage, size_t cap) {
    size_t p = 1;
    while (p * 2 <= cap) p *= 2;
    _b = storage; _cap = cap ? p : 0; _head = 0;
  }

  uint32_t head() const { return _head; }       // nombre total d'octets écrits

  void append(const char* line) {
    if (!_b || _cap == 0) return;
    size_t n = strlen(line);
    if (n + 1 > _cap) { line += n + 1 - _cap; n = _cap - 1; }   // ligne géante : on garde la fin
    for (size_t i = 0; i < n; i++) put(line[i]);
    put('\n');
  }

  // Copie dans out (cap octets, 0 final compris) les lignes complètes écrites
  // depuis l'octet `since`. `next` reçoit la position où reprendre.
  size_t read(uint32_t since, char* out, size_t cap, uint32_t& next) const {
    next = _head;
    if (!_b || cap < 2) { if (cap) out[0] = 0; return 0; }
    uint32_t avail = _head < _cap ? _head : (uint32_t)_cap;     // octets encore en mémoire
    uint32_t oldest = _head - avail;
    uint32_t pos = since;
    if (pos > _head) pos = oldest;                              // lecteur en avance (redémarrage) : tout renvoyer
    if (pos < oldest) pos = oldest;
    if (pos == oldest && oldest > 0) {
      // le plus ancien octet tombe (sans doute) au milieu d'une ligne écrasée :
      // avancer au début de la ligne suivante
      while (pos < _head && at(pos) != '\n') pos++;
      if (pos < _head) pos++;
    }
    size_t n = 0;
    size_t lastNl = 0;                                          // longueur jusqu'au dernier '\n' copié
    while (pos + n < _head && n < cap - 1) {
      out[n] = at(pos + (uint32_t)n);
      n++;
      if (out[n - 1] == '\n') lastNl = n;
    }
    if (pos + n < _head) n = lastNl;                            // tampon plein : s'arrêter sur une fin de ligne
    out[n] = 0;
    next = pos + (uint32_t)n;
    if (n == 0 && pos < _head && lastNl == 0) {
      // une seule ligne plus longue que le tampon de sortie : la sauter pour ne pas boucler
      uint32_t p = pos;
      while (p < _head && at(p) != '\n') p++;
      next = p < _head ? p + 1 : _head;
    }
    return n;
  }

private:
  void put(char c) { _b[_head % _cap] = c; _head++; }
  char at(uint32_t pos) const { return _b[pos % _cap]; }

  char*    _b = nullptr;
  size_t   _cap = 0;
  uint32_t _head = 0;
};

} // namespace imow
