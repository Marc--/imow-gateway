// Copie du journal vers un serveur syslog du réseau local, en UDP, pour le
// garder quand la passerelle (ou la tondeuse) redémarre : le journal interne ne
// vit qu'en mémoire.
//
// Chaque ligne part dans son propre datagramme, au format syslog (RFC 3164
// minimal : « <134>imow: texte »). rsyslog, syslog-ng et Graylog (entrée
// « Syslog UDP ») l'acceptent tels quels et ajoutent l'heure de réception.
// Voir README.md (« Journal sur le réseau ») pour la configuration de rsyslog.
//
// UDP est choisi exprès : l'envoi ne bloque jamais, même sans serveur (un
// connect() TCP bloquant avait fait perdre des trames au sniffer). Les lignes
// écrites avant la connexion Wi-Fi, ou pendant une coupure, sont envoyées dès
// que le Wi-Fi revient, dans la limite du tampon (IMOW_LOG_RING_BYTES).
// ⚠ Le journal contient le bloc d'identité (IMEI, IMSI, n° de SIM) : ne viser
//   qu'une machine du réseau local.
#include "app.h"

#if IMOW_LOG_UDP
#include <WiFi.h>
#include <WiFiUdp.h>

static WiFiUDP  s_udp;
static uint32_t s_cursor = 0;          // position du prochain octet du journal à envoyer
static char     s_buf[1400];

static const char PREFIX[] = "<134>" IMOW_HOSTNAME ": ";   // 134 = local0.info

void logUdpLoop() {
  if (WiFi.status() != WL_CONNECTED) return;
  uint32_t next = s_cursor;
  size_t n = appLogRead(s_cursor, s_buf, sizeof(s_buf), next);   // des lignes entières
  uint32_t base = next - (uint32_t)n;                            // position du premier octet lu
  size_t start = 0;
  for (size_t i = 0; i < n; i++) {
    if (s_buf[i] != '\n') continue;
    if (i > start) {
      if (!s_udp.beginPacket(IMOW_LOG_UDP_HOST, IMOW_LOG_UDP_PORT)) {
        s_cursor = base + (uint32_t)start;                       // reprendre à cette ligne au tour suivant
        return;
      }
      s_udp.write((const uint8_t*)PREFIX, sizeof(PREFIX) - 1);
      s_udp.write((const uint8_t*)s_buf + start, i - start);
      s_udp.endPacket();
    }
    start = i + 1;
  }
  s_cursor = next;
}
#else
void logUdpLoop() {}
#endif
