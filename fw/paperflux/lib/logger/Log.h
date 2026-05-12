#pragma once

#include <Arduino.h>

// Structured serial logger.
//
// Format: [TAG   ] LEVEL  message
//
// Usage:
//   Log::info ("WIFI", "Connecting to %s", ssid);
//   Log::ok   ("WIFI", "IP=%s  RSSI=%ddBm", ip, rssi);
//   Log::warn ("USB-PD", "9V unavailable, trying next");
//   Log::error("NTP", "Sync timeout");

class Log {
public:
  static void info (const char* tag, const char* fmt, ...);
  static void ok   (const char* tag, const char* fmt, ...);
  static void warn (const char* tag, const char* fmt, ...);
  static void error(const char* tag, const char* fmt, ...);
};
