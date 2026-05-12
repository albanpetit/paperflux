#include <Arduino.h>

#include <UsbPD.h>
#include <NetworkHelper.h>
#include <Printer.h>
#include <Log.h>

#include "wifi-credentials.h"

// ── Power ────────────────────────────────────────────────────────────────────
UsbPD pd({
  {9000, 2000},  // 9V @ 2A — preferred
  {5000, 2000},  // 5V @ 2A — fallback
});

// ── Network ──────────────────────────────────────────────────────────────────
NetworkHelper network(ssid, password);

// ── Printer ──────────────────────────────────────────────────────────────────
Printer printer;

// ── Print job ────────────────────────────────────────────────────────────────
// mbedTLS (HTTPS) requires ~40KB of stack during the TLS handshake, far beyond
// the loopTask default of 8KB. printUrl() runs in a dedicated FreeRTOS task
// with 48KB of stack. A semaphore blocks the loop until the task is done.

#define TICKET_URL      "https://paperflux.albanpetit.com/ticket/albanpetit"
#define PRINT_STACK_KB  48

struct PrintArg {
  const char*      url;
  SemaphoreHandle_t done;
};

static void _printTask(void* param) {
  PrintArg* arg = static_cast<PrintArg*>(param);
  printer.printUrl(arg->url);
  xSemaphoreGive(arg->done);
  vTaskDelete(nullptr);
}

void printJob() {
  SemaphoreHandle_t done = xSemaphoreCreateBinary();
  PrintArg arg = { TICKET_URL, done };
  xTaskCreate(_printTask, "print", PRINT_STACK_KB * 1024, &arg, 1, nullptr);
  xSemaphoreTake(done, portMAX_DELAY);
  vSemaphoreDelete(done);
}

// ─────────────────────────────────────────────────────────────────────────────

void setup() {
  Serial.begin(115200);
  pd.begin();
  network.ensureConnected(); // blocks until WiFi, retrying every 60 s on failure
  printer.begin();
  printJob(); // print immediately on boot — remove when done testing
}

void loop() {
  delay(30000);
}
