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
  // Safe to call again to retry after a failed sync.
  bool begin();

  // True once NTP has been synced. isDue() always returns false before that,
  // since no scheduling decision can be trusted without a valid clock.
  bool isSynced() const { return _ntpSynced; }

  // Returns true if the interval has elapsed since the last markDone().
  // Always returns true on first run (never printed before).
  bool isDue();

  // Record the ticket as printed, against the slot it was due in rather than
  // the current time, so late prints do not shift the ones that follow.
  void markDone();

private:
  unsigned long _intervalSeconds;
  bool _ntpSynced;
  // Last print date as held in RAM. NVS stays the record that survives a
  // reboot; this one keeps the schedule honest when writing to it fails, and
  // spares a flash read on every tick once _nvsLoaded is set.
  int64_t _lastPrintRAM;
  bool    _nvsLoaded;
  Preferences _prefs;

  int64_t _loadLastPrint();
  void _formatRemaining(unsigned long seconds, char* buf, size_t len);
};
