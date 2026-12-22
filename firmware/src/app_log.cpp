// Journal : console série + tampon circulaire consultable par le web.
#include "app.h"
#include "log_ring.h"
#include <stdarg.h>

static imow::LogRing     s_ring;
static SemaphoreHandle_t s_mux = nullptr;
static char              s_line[1024];        // protégé par s_mux

void appLogBegin() {
  if (s_mux) return;
  s_mux = xSemaphoreCreateMutex();
  char* store = (char*)malloc(IMOW_LOG_RING_BYTES);
  s_ring.init(store, store ? (size_t)IMOW_LOG_RING_BYTES : 0);
}

void appLogLine(const char* line) {
  if (!s_mux) return;
  uint32_t ms = millis();
  xSemaphoreTake(s_mux, portMAX_DELAY);
  snprintf(s_line, sizeof(s_line), "[%6lu.%03lu] %s",
           (unsigned long)(ms / 1000u), (unsigned long)(ms % 1000u), line);
  s_ring.append(s_line);
#if IMOW_LOG
  Serial.println(s_line);
#endif
  xSemaphoreGive(s_mux);
}

void appLog(const char* fmt, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  appLogLine(buf);
}

size_t appLogRead(uint32_t since, char* out, size_t cap, uint32_t& next) {
  next = since;
  if (!s_mux) { if (cap) out[0] = 0; return 0; }
  xSemaphoreTake(s_mux, portMAX_DELAY);
  size_t n = s_ring.read(since, out, cap, next);
  xSemaphoreGive(s_mux);
  return n;
}

uint32_t appLogHead() {
  if (!s_mux) return 0;
  xSemaphoreTake(s_mux, portMAX_DELAY);
  uint32_t h = s_ring.head();
  xSemaphoreGive(s_mux);
  return h;
}
