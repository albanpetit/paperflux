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

  // Re-reads VOUT and confirms it is still within tolerance of the negotiated
  // target. Call this before relying on the output: a negotiation that
  // succeeded at boot says nothing about the supply still being plugged in.
  // Clears the internal ready flag when the voltage is gone, so the next
  // begin() renegotiates from scratch instead of trusting a dead session.
  bool isPowered();

private:
  static const int MAX_TARGETS = 8;
  PDORequest _targets[MAX_TARGETS];
  int _numTargets;
  int _targetVoltage;
  bool _ready;
  AP33772S _controller;
};
