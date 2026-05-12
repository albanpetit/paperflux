#include "NetworkHelper.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Log.h>

NetworkHelper::NetworkHelper(const char* ssid, const char* password, unsigned long timeoutMS)
  : _ssid(ssid), _password(password), _timeoutMS(timeoutMS)
{}

bool NetworkHelper::begin() {
  Log::info("WIFI", "Connecting to %s", _ssid);
  WiFi.begin(_ssid, _password);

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
