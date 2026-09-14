#include "UsbPD.h"
#include <Log.h>

// VOUT is accepted as "on target" within this margin of the negotiated voltage.
// The controller's VOLTAGE register measures VOUT, downstream of its MOS
// switches — not VBUS — so a protection trip that opens them reads as lost
// power too, which is exactly what the printer experiences.
#define VOLTAGE_TOLERANCE_MV 500

// readVoltage() returns -1 on a NACK or a short read, which says nothing about
// the supply. Give the bus this many extra tries before concluding the output
// is gone, since concluding it costs a full renegotiation.
#define VOUT_READ_RETRIES 2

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

    Log::info("USB-PD", "VREQ=%dmV  IREQ=%dmA  VOUT=%dmV", vreq, ireq, vmeas);

    if (vmeas >= 0 && abs(vmeas - _targetVoltage) <= VOLTAGE_TOLERANCE_MV) {
      Log::ok("USB-PD", "Voltage OK (%dV)", _targetVoltage / 1000);
      _ready = true;
      return true;
    }

    Log::warn("USB-PD", "VOUT=%dmV differs from target=%dmV, trying next", vmeas, _targetVoltage);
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

  int vmeas = -1;
  for (int attempt = 0; attempt <= VOUT_READ_RETRIES; attempt++) {
    vmeas = _controller.readVoltage();
    if (vmeas >= 0) break;
    // A failed read is a bus problem, not a power problem: retry rather than
    // tear down a working negotiation over one NACK.
    Log::warn("USB-PD", "VOUT read failed (attempt %d)", attempt + 1);
    delay(10);
  }

  if (vmeas < 0) {
    // Still no answer from the controller. Renegotiating starts by probing it
    // again, which is the right move when the whole I2C link is down.
    Log::error("USB-PD", "PD controller unreachable — assuming power is gone");
    _ready = false;
    return false;
  }

  if (abs(vmeas - _targetVoltage) <= VOLTAGE_TOLERANCE_MV)
    return true;

  // Drop the flag so the next begin() renegotiates from scratch instead of
  // trusting a negotiation whose output is no longer there.
  Log::warn("USB-PD", "VOUT=%dmV left the %dmV target — power lost", vmeas, _targetVoltage);
  _ready = false;
  return false;
}


int UsbPD::readFaults() {
  int status = _controller.readStatus();
  if (status < 0) return -1;
  return status & (UVP_MSK | OVP_MSK | OCP_MSK | OTP_MSK);
}

void UsbPD::formatFaults(int faults, char* buf, size_t len) {
  if (!buf || len == 0) return;
  if (faults < 0)  { snprintf(buf, len, "unreadable"); return; }
  if (faults == 0) { snprintf(buf, len, "none");       return; }
  snprintf(buf, len, "%s%s%s%s",
           (faults & UVP_MSK) ? "UVP " : "", (faults & OVP_MSK) ? "OVP " : "",
           (faults & OCP_MSK) ? "OCP " : "", (faults & OTP_MSK) ? "OTP " : "");
  size_t n = strlen(buf);
  if (n > 0 && buf[n - 1] == ' ') buf[n - 1] = '\0';
}
