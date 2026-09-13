#pragma once

#include <Arduino.h>
#include <HardwareSerial.h>
#include <Adafruit_Thermal.h>

class Printer {
public:
  // UART1: RX=GPIO10, TX=GPIO4 @ 9600 baud
  Printer();

  // Initialize the UART and the thermal printer controller.
  void begin();

  // Push the controller settings (reset, heat configuration). The printer
  // keeps them in RAM, so they are lost whenever its power is cut: call this
  // again after the PD output has been renegotiated, or the ticket prints
  // with the factory heat settings instead of ours.
  void configure();

  // Download a PNG from url (HTTP or HTTPS), decode it, and print it.
  // Returns true on success.
  bool printUrl(const char* url);

  // Direct access to the Adafruit Thermal API for manual printing.
  Adafruit_Thermal& get();

private:
  HardwareSerial    _serial;
  Adafruit_Thermal  _printer;
};
