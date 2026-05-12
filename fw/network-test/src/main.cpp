#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>

#include "wifi-credentials.h"

void setup() {
  Serial.begin(115200);

  // --- WiFi connection ---
  Serial.printf("Connecting to %s", ssid);
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println(" connected.");

  Serial.printf("IP      : %s\n", WiFi.localIP().toString().c_str());
  Serial.printf("Gateway : %s\n", WiFi.gatewayIP().toString().c_str());
  Serial.printf("DNS     : %s\n", WiFi.dnsIP().toString().c_str());
  Serial.printf("RSSI    : %d dBm\n", WiFi.RSSI());

  // --- Internet connectivity check ---
  // Expects HTTP 204 (no content) from Google's connectivity endpoint
  HTTPClient http;
  http.begin("http://clients3.google.com/generate_204");
  int code = http.GET();
  if (code == 204) {
    Serial.println("Internet: OK (HTTP 204)");
  } else {
    Serial.printf("Internet: FAIL (HTTP %d)\n", code);
  }
  http.end();
}

void loop() {
  delay(5000);
  Serial.printf("RSSI: %d dBm\n", WiFi.RSSI());
}
