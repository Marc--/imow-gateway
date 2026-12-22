#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

// ============================================================================
//  JsonW — petit générateur JSON dans un tampon fixe (logique pure)
//
//  Pas d'allocation : on écrit dans le tampon fourni ; en cas de débordement
//  ok() passe à false et le document doit être jeté. Pour un élément de
//  tableau, passer key = nullptr.
// ============================================================================

namespace imow {

class JsonW {
public:
  JsonW(char* buf, size_t cap) : _b(buf), _cap(cap) { if (_cap) _b[0] = 0; }

  void beginObj(const char* key = nullptr) { pre(key); put('{'); push(); }
  void endObj()                            { pop(); put('}'); }
  void beginArr(const char* key = nullptr) { pre(key); put('['); push(); }
  void endArr()                            { pop(); put(']'); }

  void str(const char* key, const char* v) { pre(key); if (v) quoted(v); else raw("null"); }
  void num(const char* key, long v)        { pre(key); char t[24]; snprintf(t, sizeof(t), "%ld", v); raw(t); }
  void unum(const char* key, unsigned long v) { pre(key); char t[24]; snprintf(t, sizeof(t), "%lu", v); raw(t); }
  void boolean(const char* key, bool v)    { pre(key); raw(v ? "true" : "false"); }
  void null(const char* key)               { pre(key); raw("null"); }

  // Nombre décimal à virgule fixe : value / 10^decimals (ex. 1e-7 ° avec decimals = 7).
  void fixed(const char* key, long value, int decimals) {
    pre(key);
    unsigned long a = value < 0 ? (unsigned long)(-(value + 1)) + 1ul : (unsigned long)value;
    unsigned long scale = 1;
    for (int i = 0; i < decimals; i++) scale *= 10ul;
    char t[40];
    snprintf(t, sizeof(t), "%s%lu.%0*lu", value < 0 ? "-" : "", a / scale, decimals, a % scale);
    raw(t);
  }

  bool        ok() const     { return !_overflow && _depth == 0; }
  size_t      length() const { return _len; }
  const char* c_str() const  { return _b; }

private:
  void put(char c) {
    if (_len + 1 < _cap) { _b[_len++] = c; _b[_len] = 0; }
    else _overflow = true;
  }
  void raw(const char* s) { while (*s) put(*s++); }
  void quoted(const char* s) {
    put('"');
    for (; *s; s++) {
      unsigned char c = (unsigned char)*s;
      if (c == '"' || c == '\\') { put('\\'); put((char)c); }
      else if (c == '\n') raw("\\n");
      else if (c == '\r') raw("\\r");
      else if (c == '\t') raw("\\t");
      else if (c < 0x20) { char t[8]; snprintf(t, sizeof(t), "\\u%04x", c); raw(t); }
      else put((char)c);                         // UTF-8 transmis tel quel
    }
    put('"');
  }
  void pre(const char* key) {
    if (_depth > 0) {
      if (_first & (1u << _depth)) _first &= ~(1u << _depth);
      else put(',');
    }
    if (key) { quoted(key); put(':'); }
  }
  void push() { if (_depth < 30) { _depth++; _first |= (1u << _depth); } else _overflow = true; }
  void pop()  { if (_depth > 0) _depth--; else _overflow = true; }

  char*    _b;
  size_t   _cap;
  size_t   _len = 0;
  uint32_t _first = 0;       // bit d = « aucun élément encore écrit à la profondeur d »
  int      _depth = 0;
  bool     _overflow = false;
};

} // namespace imow
