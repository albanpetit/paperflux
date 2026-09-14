#include "NetworkHelper.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Log.h>

NetworkHelper::NetworkHelper(const char* ssid, const char* password, unsigned long timeoutMS)
  : _ssid(ssid), _password(password), _timeoutMS(timeoutMS)
{}

bool NetworkHelper::begin() {
  Log::info("WIFI", "Connecting to %s", _ssid);

  // The credentials are compiled in, so letting the core write them to NVS on
  // every attempt buys nothing but flash wear.
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);

  // This class owns reconnection: loop() checks the link every tick and calls
  // ensureConnected(). The core's auto-reconnect is on by default and, on a
  // failed association, immediately fires its own disconnect() + connect() —
  // so each of our retries raced one of its own, and the access point answered
  // the collision with "Association refused too many times".
  WiFi.setAutoReconnect(false);

  // Drop whatever half-open association a previous attempt or a power cycle
  // left behind, so this attempt starts clean instead of stacking on top of it.
  WiFi.disconnect();
  delay(100);

  WiFi.begin(_ssid, _password);

  // No early exit on WL_CONNECT_FAILED: the core only updates the status from
  // WiFi events, and neither connect() nor disconnect() resets it, so right
  // after begin() it can still hold the previous attempt's failure. Bailing
  // out on it would fail every retry forever. Waiting for the timeout is slow
  // but cannot be fooled by a stale value.

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > _timeoutMS) {
      Log::error("WIFI", "Connection timeout");
      return false;
    }
    delay(500);
  }

  Log::ok("WIFI", "IP=%s  RSSI=%ddBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  return true;
}

void NetworkHelper::ensureConnected(unsigned long retryIntervalMS) {
  while (!begin()) {
    Log::info("WIFI", "Retry in %lus...", retryIntervalMS / 1000);
    delay(retryIntervalMS);
  }
}

bool NetworkHelper::isConnected() {
  return WiFi.status() == WL_CONNECTED;
}
