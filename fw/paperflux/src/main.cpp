#include <Arduino.h>

#include <UsbPD.h>
#include <NetworkHelper.h>
#include <Printer.h>
#include <Scheduler.h>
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

// ── Schedule ─────────────────────────────────────────────────────────────────
// One ticket per week. The completion date is persisted in NVS, so a reset or a
// power cycle does not reprint — only a genuinely elapsed interval does.
Scheduler scheduler(SCHED_WEEKS(1));

// ── Print job ────────────────────────────────────────────────────────────────
// mbedTLS (HTTPS) requires ~40KB of stack during the TLS handshake, far beyond
// the loopTask default of 8KB. printUrl() runs in a dedicated FreeRTOS task
// with 48KB of stack. A semaphore blocks the loop until the task is done.

#define TICKET_URL      "https://paperflux.albanpetit.com/ticket/albanpetit"
#define PRINT_STACK_KB  48
#define LOOP_TICK_MS    60000

struct PrintArg {
  const char*       url;
  SemaphoreHandle_t done;
  bool              ok;
};

static void _printTask(void* param) {
  PrintArg* arg = static_cast<PrintArg*>(param);
  arg->ok = printer.printUrl(arg->url);
  xSemaphoreGive(arg->done);
  vTaskDelete(nullptr);
}

// Returns false if the ticket could not be fetched or printed.
bool printJob() {
  SemaphoreHandle_t done = xSemaphoreCreateBinary();
  if (done == nullptr) {
    Log::error("PRINT", "Cannot create semaphore  Heap: %u", ESP.getFreeHeap());
    return false;
  }

  // arg lives on this stack, which stays valid because we block below until
  // the task has signalled completion.
  PrintArg arg = { TICKET_URL, done, false };

  if (xTaskCreate(_printTask, "print", PRINT_STACK_KB * 1024, &arg, 1, nullptr) != pdPASS) {
    // Without this check a failed task creation left the semaphore ungiven and
    // xSemaphoreTake() below blocked forever, hanging the device until reset.
    Log::error("PRINT", "Cannot create print task (%dKB stack)  Heap: %u",
               PRINT_STACK_KB, ESP.getFreeHeap());
    vSemaphoreDelete(done);
    return false;
  }

  xSemaphoreTake(done, portMAX_DELAY);
  vSemaphoreDelete(done);
  return arg.ok;
}

// ─────────────────────────────────────────────────────────────────────────────

void setup() {
  Serial.begin(115200);

  if (!pd.begin())
    Log::error("MAIN", "USB-PD negotiation failed — printer is likely unpowered");

  network.ensureConnected(); // blocks until WiFi, retrying every 60 s on failure
  printer.begin();

  // NTP must be synced before the first HTTPS fetch: the TLS handshake checks
  // the certificate validity window against the system clock.
  if (!scheduler.begin())
    Log::warn("MAIN", "NTP sync failed — retrying from loop, no print until then");
}

void loop() {
  if (!network.isConnected()) {
    Log::warn("MAIN", "WiFi connection lost — reconnecting");
    network.ensureConnected();
  }

  if (!scheduler.isSynced()) {
    scheduler.begin(); // isDue() stays false until the clock is trustworthy
  } else if (scheduler.isDue()) {
    // A failed negotiation leaves the PD output disabled, so the printer has no
    // VOUT: printUrl() would push bytes into a dead UART, report success, and
    // markDone() would record a ticket that never came out. Renegotiate first,
    // and hold the ticket rather than lose it if there is still no power.
    if (!pd.isReady() && !pd.begin()) {
      Log::error("MAIN", "No USB-PD power — holding the ticket");
    } else if (printJob()) {
      scheduler.markDone();
    } else {
      Log::error("MAIN", "Print failed — retrying on next tick");
    }
  }

  delay(LOOP_TICK_MS);
}
