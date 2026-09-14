#include "Scheduler.h"
#include <Log.h>

Scheduler::Scheduler(unsigned long intervalSeconds)
  : _intervalSeconds(intervalSeconds), _ntpSynced(false), _lastPrintRAM(0),
    _nvsLoaded(false)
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

  int64_t lastPrint = _loadLastPrint();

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

  int64_t lastPrint = _loadLastPrint();
  if (lastPrint == 0) return true;

  time_t now;
  time(&now);

  // An NTP correction can move the clock backwards and leave lastPrint in the
  // future. Compare signed: the previous unsigned subtraction wrapped to a huge
  // elapsed time and triggered a spurious print.
  int64_t elapsed = (int64_t)now - lastPrint;
  if (elapsed < -(int64_t)_intervalSeconds) {
    // markDone() never records a date ahead of the clock, and a correction
    // this large is not skew: the date was stored while the clock was wrong —
    // NTP is unauthenticated. Holding on it would skip every ticket until
    // that date came round, so drop it and print.
    Log::error("SCHED", "Last print is %llds in the future — discarding it", -elapsed);
    _lastPrintRAM = 0;
    return true;
  }
  if (elapsed < 0) {
    Log::warn("SCHED", "Last print is %llds in the future — clock skew, holding", -elapsed);
    return false;
  }

  return (uint64_t)elapsed >= (uint64_t)_intervalSeconds;
}

void Scheduler::markDone() {
  time_t now;
  time(&now);

  // Record the slot the ticket was due in, not the moment it finished. Using
  // `now` pushed every print later by the job itself — about three minutes —
  // plus up to a loop tick, week after week, and a retry that ran for hours
  // moved the day for good. A ticket more than a whole interval late starts a
  // new cadence from now rather than owing a catch-up print.
  int64_t slot = (int64_t)now;
  int64_t last = _loadLastPrint();
  if (last > 0) {
    int64_t due = last + (int64_t)_intervalSeconds;
    if ((int64_t)now >= due && (int64_t)now - due < (int64_t)_intervalSeconds)
      slot = due;
  }

  // Recorded before the NVS write and kept whatever it does. isDue() reads the
  // stored date back, so leaving it stale on a failed write made the ticket due
  // again on the very next tick and reprinted it every minute.
  _lastPrintRAM = slot;

  if (!_prefs.begin("scheduler", false)) {
    Log::error("SCHED", "Cannot open NVS — schedule kept in RAM, a reboot will reprint");
  } else {
    size_t written = _prefs.putLong64("lastPrint", slot);
    _prefs.end();
    if (written == 0)
      Log::error("SCHED", "NVS write failed — schedule kept in RAM, a reboot will reprint");
  }

  char tbuf[32];
  _formatRemaining((unsigned long)(slot + (int64_t)_intervalSeconds - (int64_t)now),
                   tbuf, sizeof(tbuf));
  Log::ok("SCHED", "Print done — next in %s", tbuf);
}

// snprintf() returns the length it *would* have written, so advancing the
// cursor by its raw return value can push it past the end of the buffer and
// make the remaining size underflow on the next call. Clamp instead.
static size_t _append(char* buf, size_t len, size_t off, const char* fmt, unsigned long v) {
  if (off + 1 >= len) return off;
  int n = snprintf(buf + off, len - off, fmt, v);
  if (n < 0) return off;
  return ((size_t)n < len - off) ? off + (size_t)n : len - 1;
}

void Scheduler::_formatRemaining(unsigned long s, char* buf, size_t len) {
  if (!buf || len == 0) return;
  buf[0] = '\0';

  unsigned long w = s / 604800; s %= 604800;
  unsigned long d = s / 86400;  s %= 86400;
  unsigned long h = s / 3600;   s %= 3600;
  unsigned long m = s / 60;

  size_t off = 0;
  if (w) off = _append(buf, len, off, "%luw ", w);
  if (d) off = _append(buf, len, off, "%lud ", d);
  if (h) off = _append(buf, len, off, "%luh ", h);
  _append(buf, len, off, "%lum", m);
}

// Reads the stored date once and keeps it in RAM afterwards. isDue() runs every
// tick, and nothing outside this class ever writes the key, so re-opening the
// namespace each minute only bought flash reads. A failed open is not cached,
// so it is retried on the next call. The RAM copy wins when it is more recent,
// which is the case exactly when the last NVS write failed.
int64_t Scheduler::_loadLastPrint() {
  if (!_nvsLoaded) {
    // Opens read-only; a missing namespace (first boot) reads as 0 instead of
    // letting Preferences log an error.
    if (_prefs.begin("scheduler", true)) {
      int64_t stored = _prefs.getLong64("lastPrint", 0);
      _prefs.end();
      if (stored > _lastPrintRAM) _lastPrintRAM = stored;
      _nvsLoaded = true;
    }
  }
  return _lastPrintRAM;
}
