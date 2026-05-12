#pragma once

#include <Arduino.h>

class NetworkHelper {
public:
  NetworkHelper(const char* ssid, const char* password, unsigned long timeoutMS = 15000);

  // Single connection attempt. Returns true on success, false on timeout.
  bool begin();

  // Blocks until WiFi is connected, retrying every retryIntervalMS on failure.
  void ensureConnected(unsigned long retryIntervalMS = 60000);

  bool isConnected();

private:
  const char* _ssid;
  const char* _password;
  unsigned long _timeoutMS;
};
