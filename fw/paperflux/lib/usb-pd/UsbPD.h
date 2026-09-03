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
  bool isReady() const { return _ready; }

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
