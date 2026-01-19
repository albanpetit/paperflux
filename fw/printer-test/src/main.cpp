#include <Arduino.h>

#include <wifi-credential.h>
#include <NetworkHelper.h>

#include <AP33772S.h>

#include <Adafruit_Thermal.h>

AP33772S usbpd;

HardwareSerial printerSerial(1);
Adafruit_Thermal printer(&printerSerial);

NetworkHelper networkHelper(ssid, password);

void setup() {
  //Setup Serial communication
  Serial.begin(115200);
  printerSerial.begin(9600, SERIAL_8N1, 10, 4);

  //Setup network
  networkHelper.begin();

  //Setup Wire
  Wire.begin();

  delay(1000); //Ensure everything got enough time to bootup

  //usb pd configuration
  usbpd.begin();
  usbpd.displayProfiles();
  usbpd.setFixPDO(2, 2000);
  usbpd.setOutput(1);

  //thermal printer setup
  printer.begin();

  //print a test image
  //printer.printBitmap(adalogo_width, adalogo_height, adalogo_data);
}
 
void loop() {
}
