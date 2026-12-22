// ============================================================================
//  Sniffer COM iMOW — ESP32-C3-Zero
//
//  Deux usages, même binaire (cf. config.h) :
//   - BANC  : STREAM_WIFI=0 -> log par USB-CDC (pio device monitor > fichier)
//   - CHAMP : STREAM_WIFI=1 -> le C3 soudé sur la carte, tondeuse en tonte,
//             flux poussé en WiFi vers un écouteur TCP (nc -l) sur PC/NAS.
//
//  Écoute les DEUX sens du bus COM en RX seul (UART0+UART1), décode les trames
//  (resync STX 0x02 + LEN + checksum) et émet des lignes au format habituel :
//        <ms> A <octets hex...>      (TX tondeuse, LINE_A)
//        <ms> B <octets hex...>      (TX module,   LINE_B)
//        <ms> M <texte>              (marqueur : bouton, (re)connexion, trou)
//
//  Chemin "champ" : ligne -> tampon RAM circulaire -> drainé en TCP.
//  Un décrochage WiFi court est absorbé par le tampon ; s'il déborde, les plus
//  vieux octets sont perdus et un marqueur "GAP n" est inséré à la reprise.
// ============================================================================
#include <Arduino.h>
#include "config.h"              // AVANT le test de STREAM_WIFI (c'est lui qui le définit)
#if STREAM_WIFI
  #include <WiFi.h>
#endif

// ----------------------------------------------------------------------------
static HardwareSerial UartA(1);   // LINE_A_RX_PIN
static HardwareSerial UartB(0);   // LINE_B_RX_PIN

// ---- tampon circulaire de sortie ----
static uint8_t  g_ring[RING_SIZE];
static volatile size_t g_head = 0;   // écriture
static volatile size_t g_tail = 0;   // lecture (drain TCP)
static uint32_t g_dropped = 0;       // octets perdus par débordement

static inline size_t ringCount() { return (g_head - g_tail + RING_SIZE) % RING_SIZE; }

static void ringPush(const uint8_t* s, size_t n) {
  for (size_t i = 0; i < n; i++) {
    size_t next = (g_head + 1) % RING_SIZE;
    if (next == g_tail) {            // plein : on jette le plus vieux
      g_tail = (g_tail + 1) % RING_SIZE;
      g_dropped++;
    }
    g_ring[g_head] = s[i];
    g_head = next;
  }
}

// Émission d'une ligne déjà formée : USB (optionnel) + tampon (si WiFi).
static void out(const char* s, size_t n) {
#if ECHO_USB
  Serial.write((const uint8_t*)s, n);
#endif
#if STREAM_WIFI
  ringPush((const uint8_t*)s, n);
#endif
}

static void emitMarker(const char* txt) {
  char line[64];
  int n = snprintf(line, sizeof(line), "%lu M %s\n", (unsigned long)millis(), txt);
  if (n > 0) out(line, (size_t)n);
}

static uint8_t checksum(const uint8_t* b, size_t n) {
  uint8_t s = 0; for (size_t i = 0; i < n; i++) s += b[i]; return (uint8_t)(~s);
}

// ----------------------------------------------------------------------------
//  Décodeur resynchronisant (repris du sniffer éprouvé), une instance par sens
// ----------------------------------------------------------------------------
struct Decoder {
  uint8_t  buf[512];
  size_t   n = 0;
  char     dir;
  uint32_t ok = 0, ko = 0;

  void feed(uint8_t b) {
    if (n < sizeof(buf)) buf[n++] = b;
    else { memmove(buf, buf + 1, --n); buf[n++] = b; }
    extract();
  }
  void extract() {
    size_t i = 0, consumedTo = 0; long firstIncomplete = -1;
    while (i < n) {
      if (buf[i] != 0x02) { i++; continue; }
      if (n - i < 2) { if (firstIncomplete < 0) firstIncomplete = (long)i; break; }
      uint8_t len = buf[i + 1];
      if (len < 4 || len > 254) { i++; continue; }
      size_t frameLen = 2 + len;
      if (n - i < frameLen) { if (firstIncomplete < 0) firstIncomplete = (long)i; i++; continue; }
      if (buf[i + frameLen - 1] == checksum(buf + i, frameLen - 1)) {
        emit(buf + i, frameLen); ok++;
        i += frameLen; consumedTo = i; firstIncomplete = -1;
      } else { ko++; i++; }
    }
    size_t keep = firstIncomplete >= 0 ? (size_t)firstIncomplete
                                       : (consumedTo ? consumedTo : i);
    if (keep > n) keep = n;
    if (keep > 0) { memmove(buf, buf + keep, n - keep); n -= keep; }
  }
  void emit(const uint8_t* f, size_t flen) {
    char line[16 + 3 * 256];
    int p = snprintf(line, sizeof(line), "%lu %c", (unsigned long)millis(), dir);
    for (size_t k = 0; k < flen && p < (int)sizeof(line) - 4; k++)
      p += snprintf(line + p, sizeof(line) - p, " %02x", f[k]);
    p += snprintf(line + p, sizeof(line) - p, "\n");
    out(line, (size_t)p);
  }
};
static Decoder decA, decB;

// ----------------------------------------------------------------------------
//  Bouton marqueur
// ----------------------------------------------------------------------------
static int g_btnPrev = HIGH; static uint32_t g_btnT = 0;
static void pollButton() {
#if MARKER_BTN_PIN >= 0
  int raw = digitalRead(MARKER_BTN_PIN);
  int cur = ((MARKER_BTN_ACTIVE_LOW ? (raw == LOW) : (raw == HIGH))) ? LOW : HIGH;
  if (cur != g_btnPrev && millis() - g_btnT > 200) {
    g_btnT = millis(); g_btnPrev = cur;
    if (cur == LOW) emitMarker("marqueur-bouton");
  }
#endif
}

// ----------------------------------------------------------------------------
//  Transport WiFi -> TCP (non bloquant)
// ----------------------------------------------------------------------------
#if STREAM_WIFI
static WiFiClient g_cli;
static uint32_t   g_lastTry = 0;
static bool       g_wasConn = false;

static void pumpNet() {
  // 1) WiFi
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - g_lastTry > 3000) { g_lastTry = millis(); WiFi.begin(WIFI_SSID, WIFI_PASSWORD); }
    return;
  }
  // 2) TCP
  if (!g_cli.connected()) {
    if (g_wasConn) { g_wasConn = false; }
    if (millis() - g_lastTry > 2000) {
      g_lastTry = millis();
      g_cli.stop();
      if (g_cli.connect(LOG_HOST, LOG_PORT)) {       // bref blocage toléré (ring absorbe)
        g_cli.setNoDelay(true);
        g_wasConn = true;
        char m[64];
        int n = snprintf(m, sizeof(m), "%lu M tcp-up\n", (unsigned long)millis());
        g_cli.write((const uint8_t*)m, n);
      }
    }
    return;
  }
  // 3) trou éventuel signalé en tête de reprise
  if (g_dropped) {
    char m[80];
    int n = snprintf(m, sizeof(m), "%lu M GAP %lu octets perdus\n",
                     (unsigned long)millis(), (unsigned long)g_dropped);
    if (g_cli.write((const uint8_t*)m, n) == (size_t)n) g_dropped = 0;
  }
  // 4) drain du tampon (borné par itération pour ne pas monopoliser la boucle)
  int budget = 8;
  while (g_cli.connected() && ringCount() && budget--) {
    size_t h = g_head, t = g_tail;
    size_t span = (h >= t) ? (h - t) : (RING_SIZE - t);   // bloc contigu
    if (span > 1460) span = 1460;                         // ~1 MSS
    size_t w = g_cli.write(g_ring + t, span);
    if (w == 0) break;                                    // socket pleine : on réessaie
    g_tail = (t + w) % RING_SIZE;
  }
}
#endif

// ----------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n=== Sniffer COM iMOW (ESP32-C3-Zero) ===");

  decA.dir = 'A'; decB.dir = 'B';
  UartA.setRxBufferSize(RX_BUFFER_SIZE);
  UartB.setRxBufferSize(RX_BUFFER_SIZE);
  UartA.begin(COM_BAUD, SERIAL_8N1, LINE_A_RX_PIN, -1);
  if (LINE_B_RX_PIN >= 0) UartB.begin(COM_BAUD, SERIAL_8N1, LINE_B_RX_PIN, -1);

#if MARKER_BTN_PIN >= 0
  pinMode(MARKER_BTN_PIN, MARKER_BTN_ACTIVE_LOW ? INPUT_PULLUP : INPUT_PULLDOWN);
#endif

#if STREAM_WIFI
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);               // latence/portée plus stables en roulant
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
#endif

  emitMarker("demarrage");
}

void loop() {
  // priorité absolue : vider les UART (sinon perte d'octets bus)
  while (UartA.available()) decA.feed((uint8_t)UartA.read());
  if (LINE_B_RX_PIN >= 0)
    while (UartB.available()) decB.feed((uint8_t)UartB.read());
  pollButton();
#if STREAM_WIFI
  pumpNet();
#endif
}
