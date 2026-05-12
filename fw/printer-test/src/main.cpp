#include <Arduino.h>
#include <Adafruit_Thermal.h>

#include "adalogo.h"
#include "adaqrcode.h"

HardwareSerial printerSerial(1);
Adafruit_Thermal printer(&printerSerial);

void setup() {
  Serial.begin(115200);
  printerSerial.begin(9600, SERIAL_8N1, 10, 4); // RX=GPIO10, TX=GPIO4

  printer.begin();
  Serial.println("Printer initialized. Starting test...");

  // --- Text rendering ---
  printer.justify('C');
  printer.setSize('L');
  printer.println("PAPERFLUX");
  printer.setSize('S');
  printer.println("Thermal printer test");
  printer.feed(1);

  // --- Font styles ---
  printer.justify('L');
  printer.setSize('S');
  printer.println("Normal text");
  printer.boldOn();
  printer.println("Bold text");
  printer.boldOff();
  printer.underlineOn();
  printer.println("Underlined text");
  printer.underlineOff();
  printer.setSize('M');
  printer.println("Medium size");
  printer.setSize('L');
  printer.println("Large size");
  printer.setDefault();
  printer.feed(1);

  // --- Bitmap: Adafruit logo ---
  printer.justify('C');
  printer.println("-- Bitmap test --");
  printer.printBitmap(adalogo_width, adalogo_height, adalogo_data);
  printer.feed(1);

  // --- Bitmap: QR code ---
  printer.println("-- QR code test --");
  printer.printBitmap(adaqrcode_width, adaqrcode_height, adaqrcode_data);
  printer.feed(2);

  Serial.println("Test complete.");
}

void loop() {}
