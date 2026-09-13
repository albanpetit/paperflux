#include "UsbPD.h"
#include <Log.h>

// VBUS is accepted as "on target" within this margin of the negotiated voltage.
#define VOLTAGE_TOLERANCE_MV 500

UsbPD::UsbPD(std::initializer_list<PDORequest> targets)
  : _numTargets(0), _targetVoltage(0), _ready(false)
{
  for (const auto& t : targets) {
    if (_numTargets >= MAX_TARGETS) break;
    _targets[_numTargets++] = t;
  }
}

bool UsbPD::begin() {
  Wire.begin();
  delay(1000); // allow the PD controller to boot and advertise profiles

  if (!_controller.begin()) {
    Log::error("USB-PD", "PD controller unreachable — cannot negotiate power");
    return false;
  }
  _controller.displayProfiles();

  for (int i = 0; i < _numTargets; i++) {
    int voltageMV = _targets[i].voltageMV;
    int currentMA = _targets[i].currentMA;

    int pdoIndex = _controller.findFixedPDO(voltageMV, currentMA);
    if (pdoIndex < 0) {
      Log::warn("USB-PD", "%dV @ %dA not available, trying next", voltageMV / 1000, currentMA / 1000);
      continue;
    }

    _targetVoltage = voltageMV;
    Log::info("USB-PD", "Requesting PDO %d: %dV @ %dA", pdoIndex, voltageMV / 1000, currentMA / 1000);

    if (!_controller.setFixPDO(pdoIndex, currentMA)) {
      Log::warn("USB-PD", "PDO %d request rejected, trying next", pdoIndex);
      continue;
    }
    if (!_controller.setOutput(1)) {
      Log::warn("USB-PD", "Enabling output failed, trying next");
      continue;
    }
    delay(500);

    int vreq  = _controller.readVREQ();
    int ireq  = _controller.readIREQ();
    int vmeas = _controller.readVoltage();

    Log::info("USB-PD", "VREQ=%dmV  IREQ=%dmA  VBUS=%dmV", vreq, ireq, vmeas);

    if (vmeas >= 0 && abs(vmeas - _targetVoltage) <= VOLTAGE_TOLERANCE_MV) {
      Log::ok("USB-PD", "Voltage OK (%dV)", _targetVoltage / 1000);
      _ready = true;
      return true;
    }

    Log::warn("USB-PD", "VBUS=%dmV differs from target=%dmV, trying next", vmeas, _targetVoltage);
    // Drop the output before renegotiating so the next PDO starts from a known state.
    _controller.setOutput(0);
    delay(100);
  }

  Log::error("USB-PD", "No compatible PDO found.");
  _controller.setOutput(0);
  return false;
}

bool UsbPD::isPowered() {
  if (!_ready) return false;

  int vmeas = _controller.readVoltage();
  if (vmeas >= 0 && abs(vmeas - _targetVoltage) <= VOLTAGE_TOLERANCE_MV)
    return true;

  // Drop the flag so the next begin() renegotiates from scratch instead of
  // trusting a negotiation whose output is no longer there.
  Log::warn("USB-PD", "VBUS=%dmV left the %dmV target — power lost", vmeas, _targetVoltage);
  _ready = false;
  return false;
}

void UsbPD::printStatus() {
  Log::info("USB-PD", "V=%dmV  I=%dmA  T=%dC",
    _controller.readVoltage(),
    _controller.readCurrent(),
    _controller.readTemp()
  );
}

int UsbPD::readVoltage() { return _controller.readVoltage(); }
int UsbPD::readCurrent() { return _controller.readCurrent(); }
int UsbPD::readTemp()    { return _controller.readTemp();    }
