#include "UsbPD.h"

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

  _controller.begin();
  _controller.displayProfiles();

  for (int i = 0; i < _numTargets; i++) {
    int voltageMV = _targets[i].voltageMV;
    int currentMA = _targets[i].currentMA;

    int pdoIndex = _controller.findFixedPDO(voltageMV, currentMA);
    if (pdoIndex < 0) {
      Serial.printf("%dV @ %dA not available, trying next...\n",
        voltageMV / 1000, currentMA / 1000);
      continue;
    }

    _targetVoltage = voltageMV;
    Serial.printf("Requesting PDO %d: %dV @ %dA min...\n",
      pdoIndex, voltageMV / 1000, currentMA / 1000);

    _controller.setFixPDO(pdoIndex, currentMA);
    _controller.setOutput(1);
    delay(500); // wait for voltage to settle

    int vreq  = _controller.readVREQ();
    int ireq  = _controller.readIREQ();
    int vmeas = _controller.readVoltage();

    Serial.printf("Negotiated : VREQ=%dmV  IREQ=%dmA\n", vreq, ireq);
    Serial.printf("Measured   : VBUS=%dmV\n", vmeas);

    if (abs(vmeas - _targetVoltage) <= 500) {
      Serial.printf("OK: voltage within range of target %dV.\n", _targetVoltage / 1000);
      _ready = true;
      return true;
    }

    Serial.printf("WARNING: measured %dmV differs from target %dmV, trying next...\n",
      vmeas, _targetVoltage);
  }

  Serial.println("ERROR: no compatible PDO found in the list.");
  return false;
}

void UsbPD::printStatus() {
  Serial.printf("V=%dmV  I=%dmA  T=%dC\n",
    _controller.readVoltage(),
    _controller.readCurrent(),
    _controller.readTemp()
  );
}

int UsbPD::readVoltage() { return _controller.readVoltage(); }
int UsbPD::readCurrent() { return _controller.readCurrent(); }
int UsbPD::readTemp()    { return _controller.readTemp();    }
