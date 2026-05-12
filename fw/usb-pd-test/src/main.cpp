#include <Arduino.h>
#include <UsbPD.h>

// Priority-ordered list of {voltageMV, currentMA} targets.
// The first one supported by the source is negotiated.
UsbPD pd({
  {9000, 2000},  // 9V @ 2A — preferred
  {5000, 2000},  // 5V @ 2A — fallback
});

void setup() {
  Serial.begin(115200);
  pd.begin();
}

void loop() {
  delay(1000);
  pd.printStatus();
}
