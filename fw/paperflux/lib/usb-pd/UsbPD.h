#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <initializer_list>
#include "AP33772S.h"

struct PDORequest {
  int voltageMV;  // target voltage in mV  (e.g. 9000)
  int currentMA;  // minimum current in mA (e.g. 2000)
};

class UsbPD {
public:
  // Pass a priority-ordered list of {voltageMV, currentMA} targets.
  // The first one found in the source PDO list is negotiated.
  UsbPD(std::initializer_list<PDORequest> targets);

  // Initialize I2C, negotiate the best available voltage, enable output.
  // Returns true on success.
  bool begin();

  // True once a target voltage has been negotiated and verified on VBUS.
  // A cached flag: it says nothing about the supply still being there.
  bool isReady() const { return _ready; }

  // Re-reads VBUS and confirms it is still within tolerance of the negotiated
  // target. Use this, not isReady(), before relying on the output: a supply
  // unplugged after a successful negotiation leaves isReady() true forever.
  // Clears the ready flag when the voltage is gone, so begin() renegotiates.
  bool isPowered();

  // Print voltage / current / temperature to Serial (call from loop).
  void printStatus();

  int readVoltage();  // mV
  int readCurrent();  // mA
  int readTemp();     // °C

private:
  static const int MAX_TARGETS = 8;
  PDORequest _targets[MAX_TARGETS];
  int _numTargets;
  int _targetVoltage;
  bool _ready;
  AP33772S _controller;
};
