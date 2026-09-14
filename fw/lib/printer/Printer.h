#pragma once

#include <Arduino.h>
#include <HardwareSerial.h>
#include <Adafruit_Thermal.h>

class Printer {
public:
  // UART1: RX=GPIO10, TX=GPIO4 @ 9600 baud
  Printer();

  // Open the UART. Sends nothing: the printer may not be powered yet.
  void begin();

  // Push the controller settings (reset, heat configuration). The printer
  // keeps them in RAM, so they are lost whenever its power is cut: call this
  // each time VOUT comes up, once the printer has had time to boot, or the
  // ticket prints with the factory heat settings instead of ours.
  void configure();

  // Download a PNG from an HTTPS url, decode it, and print it. Plain HTTP is
  // refused: the connection is TLS, verified against RootCA.h.
  // Returns true on success.
  bool printUrl(const char* url);

private:
  HardwareSerial    _serial;
  Adafruit_Thermal  _printer;
};
