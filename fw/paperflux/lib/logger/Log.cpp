#include "Log.h"
#include <stdarg.h>

static void _log(const char* tag, const char* level, const char* fmt, va_list args) {
  char msg[160];
  vsnprintf(msg, sizeof(msg), fmt, args);
  Serial.printf("[%-6s] %s  %s\n", tag, level, msg);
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
