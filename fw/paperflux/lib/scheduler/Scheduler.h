#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <time.h>

// Convenience macros — use these in main.cpp to set the interval
#define SCHED_SECONDS(n) ((unsigned long)(n))
#define SCHED_MINUTES(n) ((unsigned long)(n) * 60UL)
#define SCHED_HOURS(n)   ((unsigned long)(n) * 3600UL)
#define SCHED_DAYS(n)    ((unsigned long)(n) * 86400UL)
#define SCHED_WEEKS(n)   ((unsigned long)(n) * 604800UL)

class Scheduler {
public:
  // intervalSeconds: time between prints (use the macros above)
  Scheduler(unsigned long intervalSeconds);

  // Sync time via NTP and report next scheduled print.
  // Must be called after WiFi is connected. Returns true on success.
  bool begin();

  // Returns true if the interval has elapsed since the last markDone().
  // Always returns true on first run (never printed before).
  bool isDue();

  // Save current time as the last completed print.
  void markDone();

private:
  unsigned long _intervalSeconds;
  bool _ntpSynced;
  Preferences _prefs;

  void _formatRemaining(unsigned long seconds, char* buf, size_t len);
};
