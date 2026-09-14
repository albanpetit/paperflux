#pragma once

#include <Arduino.h>

class NetworkHelper {
public:
  NetworkHelper(const char* ssid, const char* password, unsigned long timeoutMS = 15000);

  // Single connection attempt. Returns true on success, false when the access
  // point refused it or it timed out.
  bool begin();

  // Blocks until WiFi is connected. A failed attempt is retried after 5 s,
  // then 10, 20, 40 … up to maxRetryIntervalMS between attempts.
  void ensureConnected(unsigned long maxRetryIntervalMS = 60000);

  bool isConnected();

private:
  const char* _ssid;
  const char* _password;
  unsigned long _timeoutMS;
};
