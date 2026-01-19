#include <NetworkHelper.h>
#include <Arduino.h>
#include <WiFi.h>

NetworkHelper::NetworkHelper(const char* ssid, const char* password){
  _ssid = ssid;
  _password = password;
}

void NetworkHelper::begin(){
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  scanNetworks();
  connectNetwork();
}

void NetworkHelper::scanNetworks() {
  int networks = WiFi.scanNetworks();

  if (networks == 0){
    Serial.println("WIFI : Their is no wifi available");
  } else {
    for (int i = 0; i < networks; i++){
      Serial.print("WIFI : ");
      Serial.println(WiFi.SSID(i));
    }
  }
}

void NetworkHelper::connectNetwork(){
  WiFi.begin(_ssid, _password);
  Serial.println("WIFI : Connection init");
  Serial.print("WIFI : ");
  while(WiFi.status() != WL_CONNECTED){
    Serial.print(".");
    delay(200);
  }
  Serial.println("");
}
