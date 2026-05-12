#include "Scheduler.h"
#include <Log.h>

Scheduler::Scheduler(unsigned long intervalSeconds)
  : _intervalSeconds(intervalSeconds), _ntpSynced(false)
{}

bool Scheduler::begin() {
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  Log::info("NTP", "Syncing time...");

  unsigned long start = millis();
  time_t now = 0;
  while (now < 1000000000UL) {
    if (millis() - start > 10000) {
      Log::error("NTP", "Sync timeout");
      return false;
    }
    delay(500);
    time(&now);
  }

  _ntpSynced = true;
  char ts[32];
  strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", gmtime(&now));
  Log::ok("NTP", "%s UTC", ts);

  _prefs.begin("scheduler", true);
  int64_t lastPrint = _prefs.getLong64("lastPrint", 0);
  _prefs.end();

  char tbuf[32];
  if (lastPrint == 0) {
    Log::info("SCHED", "First run — printing now");
  } else {
    time_t next = (time_t)(lastPrint + _intervalSeconds);
    if (now >= next) {
      Log::info("SCHED", "Interval elapsed — printing now");
    } else {
      _formatRemaining((unsigned long)(next - now), tbuf, sizeof(tbuf));
      Log::info("SCHED", "Next print in %s", tbuf);
    }
  }

  return true;
}

bool Scheduler::isDue() {
  if (!_ntpSynced) return false;

  _prefs.begin("scheduler", true);
  int64_t lastPrint = _prefs.getLong64("lastPrint", 0);
  _prefs.end();

  if (lastPrint == 0) return true;

  time_t now;
  time(&now);
  return (unsigned long)(now - (time_t)lastPrint) >= _intervalSeconds;
}

void Scheduler::markDone() {
  time_t now;
  time(&now);

  _prefs.begin("scheduler", false);
  _prefs.putLong64("lastPrint", (int64_t)now);
  _prefs.end();

  char tbuf[32];
  _formatRemaining(_intervalSeconds, tbuf, sizeof(tbuf));
  Log::ok("SCHED", "Print done — next in %s", tbuf);
}

void Scheduler::_formatRemaining(unsigned long s, char* buf, size_t len) {
  unsigned long w = s / 604800; s %= 604800;
  unsigned long d = s / 86400;  s %= 86400;
  unsigned long h = s / 3600;   s %= 3600;
  unsigned long m = s / 60;

  char* p = buf;
  char* end = buf + len;
  if (w) p += snprintf(p, end - p, "%luw ", w);
  if (d) p += snprintf(p, end - p, "%lud ", d);
  if (h) p += snprintf(p, end - p, "%luh ", h);
  snprintf(p, end - p, "%lum", m);
}
