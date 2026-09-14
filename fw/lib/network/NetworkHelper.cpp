#include "NetworkHelper.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Log.h>

// First wait after a failed attempt. It doubles on each further failure, up to
// the interval given to ensureConnected().
#define RETRY_FIRST_MS  5000

// How long the link must stay quiet after a failure before the attempt is
// declared lost. The core may still be retrying on its own (see begin()), and
// that retry reports back within about half a second.
#define FAIL_SETTLE_MS  3000

// Written from the network event task, read from the loop task; 32-bit reads
// are atomic on this core.
static volatile uint32_t _failures      = 0;
static volatile uint32_t _lastFailureMs = 0;

// The driver only prints "E wifi:..." and the core logs the disconnect reason
// at warning level, which this build compiles out, so a refused association
// left no clue as to why. Log it ourselves.
static void _onDisconnected(arduino_event_t* ev) {
  const wifi_event_sta_disconnected_t& info = ev->event_info.wifi_sta_disconnected;
  // What our own disconnect() produces; not a failure.
  if (info.reason == WIFI_REASON_ASSOC_LEAVE) return;

  _lastFailureMs = millis();
  _failures = _failures + 1;  // ++ on a volatile is deprecated in C++20
  Log::warn("WIFI", "Disconnected — reason %u %s  RSSI=%ddBm", info.reason,
            WiFi.disconnectReasonName((wifi_err_reason_t)info.reason), info.rssi);
}

NetworkHelper::NetworkHelper(const char* ssid, const char* password, unsigned long timeoutMS)
  : _ssid(ssid), _password(password), _timeoutMS(timeoutMS)
{}

bool NetworkHelper::begin() {
  static bool eventRegistered = false;
  if (!eventRegistered) {
    WiFi.onEvent(_onDisconnected, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    eventRegistered = true;
  }

  Log::info("WIFI", "Connecting to %s", _ssid);

  // The credentials are compiled in, so letting the core write them to NVS on
  // every attempt buys nothing but flash wear.
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);

  // This class owns reconnection: loop() checks the link every tick and calls
  // ensureConnected(). Left on, the core's auto-reconnect fires its own
  // disconnect() + connect() from the event handler on every failure, racing
  // these retries. It cannot be silenced completely: after the first failure
  // following boot the core retries once whatever this flag says, which is why
  // a refusal at boot shows up twice, about half a second apart.
  WiFi.setAutoReconnect(false);

  // Drop whatever half-open association a previous attempt left behind, so
  // this attempt starts clean instead of stacking on top of it.
  WiFi.disconnect();
  delay(100);

  uint32_t failuresBefore = _failures;
  WiFi.begin(_ssid, _password);

  // Failure is read from the disconnect events, not from WiFi.status(): the
  // core updates the status only from events and neither connect() nor
  // disconnect() resets it, so right after begin() it can still hold the
  // previous attempt's failure. Waiting for the link to go quiet instead of
  // for the full timeout means a refusal no longer costs 15 s on top of the
  // retry delay.
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (_failures != failuresBefore) {
      uint32_t last = _lastFailureMs;
      if (millis() - last > FAIL_SETTLE_MS) {
        Log::error("WIFI", "Connection failed");
        return false;
      }
    }
    if (millis() - start > _timeoutMS) {
      Log::error("WIFI", "Connection timeout");
      return false;
    }
    delay(500);
  }

  Log::ok("WIFI", "IP=%s  RSSI=%ddBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  return true;
}

void NetworkHelper::ensureConnected(unsigned long maxRetryIntervalMS) {
  // The usual refusal is transient. After a reset the access point still
  // holds the board's previous PMF-protected session, answers the new
  // association with a comeback request while it checks that session, and
  // the driver gives up at once (reason 208, ASSOC_COMEBACK_TIME_TOO_LONG).
  // On the Livebox the retry 5 s later connects. The backoff only keeps a
  // network that is really down from being hammered.
  unsigned long wait = RETRY_FIRST_MS;
  while (!begin()) {
    if (wait > maxRetryIntervalMS) wait = maxRetryIntervalMS;
    Log::info("WIFI", "Retry in %lus...", wait / 1000);
    delay(wait);
    wait *= 2;
  }
}

bool NetworkHelper::isConnected() {
  return WiFi.status() == WL_CONNECTED;
}
