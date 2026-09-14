#include "Log.h"
#include <stdarg.h>

// The print job runs in its own FreeRTOS task while loop() keeps logging, so
// lines from the two would interleave mid-message on the console. A function
// local static is initialised once, thread-safely, on first use.
static SemaphoreHandle_t _lock() {
  static SemaphoreHandle_t m = xSemaphoreCreateMutex();
  return m;
}

static void _log(const char* tag, const char* level, const char* fmt, va_list args) {
  char msg[160];
  vsnprintf(msg, sizeof(msg), fmt, args);

  SemaphoreHandle_t m = _lock();
  if (m) xSemaphoreTake(m, portMAX_DELAY);
  Serial.printf("[%-6s] %s  %s\n", tag, level, msg);
  if (m) xSemaphoreGive(m);
}

void Log::info(const char* tag, const char* fmt, ...) {
  va_list a; va_start(a, fmt);
  _log(tag, "..", fmt, a);
  va_end(a);
}

void Log::ok(const char* tag, const char* fmt, ...) {
  va_list a; va_start(a, fmt);
  _log(tag, "OK", fmt, a);
  va_end(a);
}

void Log::warn(const char* tag, const char* fmt, ...) {
  va_list a; va_start(a, fmt);
  _log(tag, "WW", fmt, a);
  va_end(a);
}

void Log::error(const char* tag, const char* fmt, ...) {
  va_list a; va_start(a, fmt);
  _log(tag, "EE", fmt, a);
  va_end(a);
}
