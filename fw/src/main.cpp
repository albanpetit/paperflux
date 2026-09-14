#include <Arduino.h>
#include <esp_system.h>
#include <Preferences.h>
#include <time.h>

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

// ── Last print report ────────────────────────────────────────────────────────
// The board carries the PD contract and the USB console on the same USB-C
// connector, so a ticket that needs an external supply cannot be watched over
// serial: printing and observing are mutually exclusive. Every attempt
// therefore leaves its measurements in NVS, and they are replayed on the next
// boot — print on the bench supply, plug into a laptop afterwards, and the run
// reports itself.

#define REPORT_VERSION 3

// Stored in PrintReport::result.
enum : uint8_t {
  RESULT_FAILED      = 0,
  RESULT_PRINTED     = 1,
  RESULT_TIMED_OUT   = 2,  // the job hung and the board restarted
  RESULT_INTERRUPTED = 3,  // written as the job starts: found at boot, the board reset mid-job
};

struct PrintReport {
  uint8_t  version;
  uint8_t  result;
  uint8_t  pdFaults;     // STATUS protection bits latched during the job, 0xFF if unreadable
  uint8_t  retryLevel;   // the backoff interval, in ticks, when the attempt began
  uint32_t durationMs;
  uint32_t stackUsed;    // 0 unless the job ran to completion — only then is it measured
  uint32_t stackFree;
  uint32_t heapMinEver;  // lowest free heap seen during that whole boot
  int64_t  when;         // unix time of the attempt; jobs only run once NTP has synced
};

// ── Retry policy ─────────────────────────────────────────────────────────────
// A failure that happens after rows have been sent wastes paper, so a failed
// attempt is not retried on every tick. Wait 1, 2, 4 … up to MAX_RETRY_TICKS
// ticks (one tick = LOOP_TICK_MS = one minute) and reset once a ticket prints.
//
// The level is stored with each report, so a reboot does not reset it. It
// used to live in RAM only: a job that took the board down — a brownout when
// the head fires, a hang the timeout restarts — was retried the moment the
// board came back, and every cycle fed out another length of paper, forever.

#define MAX_RETRY_TICKS 60  // one hour between attempts at worst

static int _retryTicks    = 0;  // ticks left before the next attempt
static int _retryInterval = 0;  // ticks to wait after the next failure

// atBoot: no tick has gone by since the failure, so the whole interval is
// waited instead of the interval less the tick the failure happened on.
static void _holdTicket(const char* why, bool atBoot = false) {
  _retryInterval = _retryInterval ? min(_retryInterval * 2, MAX_RETRY_TICKS) : 1;
  // The tick this failure happened on is already the first minute of the wait,
  // so one fewer tick is skipped than the interval. Setting the full interval
  // here made every level run a minute long — 61 minutes at saturation.
  _retryTicks    = atBoot ? _retryInterval : _retryInterval - 1;
  Log::error("MAIN", "%s — next attempt in %dmin", why, _retryInterval);
}

static void _saveReport(uint8_t result, int pdFaults, uint32_t durationMs,
                        uint32_t stackUsed, uint32_t stackFree) {
  time_t now = 0;
  time(&now);
  const PrintReport r = {
    REPORT_VERSION, result, (uint8_t)(pdFaults < 0 ? 0xFF : pdFaults),
    (uint8_t)_retryInterval, durationMs, stackUsed, stackFree,
    ESP.getMinFreeHeap(), (int64_t)now
  };

  Preferences prefs;
  if (!prefs.begin("print", false)) {
    Log::warn("PRINT", "Cannot open NVS — this attempt will not be reported at boot");
    return;
  }
  if (prefs.putBytes("last", &r, sizeof(r)) != sizeof(r))
    Log::warn("PRINT", "Report not stored — NVS write failed");
  prefs.end();
}

// Replays the last attempt and, unless it printed, resumes the backoff it was
// under — its level stored as it was before that attempt failed, so holding
// the ticket here steps it up exactly as the failure itself would have.
static void _restoreLastAttempt() {
  Preferences prefs;
  if (!prefs.begin("print", true)) return;  // nothing recorded yet

  PrintReport r = {};
  size_t n = prefs.getBytes("last", &r, sizeof(r));
  prefs.end();

  // A struct written by an older firmware would be read as garbage.
  if (n != sizeof(r) || r.version != REPORT_VERSION) return;

  char ts[32] = "an unknown date";
  if (r.when > 0) {
    time_t t = (time_t)r.when;
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", gmtime(&t));
  }

  if (r.result == RESULT_INTERRUPTED) {
    // Nothing after the start of the job was recorded: the reset reason
    // logged just before this line is the only account of what happened.
    Log::warn("PRINT", "Last attempt, %s UTC: INTERRUPTED — the board reset mid-job", ts);
  } else {
    const char* outcome = r.result == RESULT_PRINTED   ? "printed"
                        : r.result == RESULT_TIMED_OUT ? "TIMED OUT, board restarted"
                        :                                "FAILED";
    Log::info("PRINT", "Last attempt, %s UTC: %s after %us",
              ts, outcome, r.durationMs / 1000);
    if (r.result != RESULT_TIMED_OUT)
      Log::info("PRINT", "  stack %u of %u bytes used, %u free",
                r.stackUsed, r.stackUsed + r.stackFree, r.stackFree);
    Log::info("PRINT", "  lowest free heap that boot: %u bytes", r.heapMinEver);

    char faults[24];
    UsbPD::formatFaults(r.pdFaults == 0xFF ? -1 : r.pdFaults, faults, sizeof(faults));
    Log::info("PRINT", "  PD protection during the job: %s", faults);
  }

  if (r.result != RESULT_PRINTED) {
    _retryInterval = min((int)r.retryLevel, MAX_RETRY_TICKS);
    _holdTicket("Last attempt did not print", true);
  }
}

// ── Printer power ────────────────────────────────────────────────────────────
// The printer keeps its settings in RAM. Whenever VOUT comes up — at boot or
// after a renegotiation — it cold-starts with the factory heat settings, and
// ours have to be pushed again once it listens.
//
// How long the printer needs after its supply comes up before it listens.
// Adafruit_Thermal::begin() means to wait half a second for this, but the
// wake() it calls right after resets that timeout to zero, so the reset and
// heat commands go out at once and a printer still booting drops them.
#define PRINTER_COLD_BOOT_MS 2000

static uint32_t _poweredAtMs       = 0;      // millis() when VOUT was last brought up
static bool     _printerConfigured = false;  // settings pushed since then

// Returns true when the printer has power and our settings. The boot wait
// used to apply to renegotiations only: at boot the settings went out as soon
// as WiFi had connected, which can take under a second, and the first ticket
// came out with the factory heat settings.
static bool _ensurePower() {
  if (!pd.isPowered()) {
    _printerConfigured = false;
    if (!pd.begin()) return false;
    _poweredAtMs = millis();
  }
  if (!_printerConfigured) {
    uint32_t upMs = millis() - _poweredAtMs;
    if (upMs < PRINTER_COLD_BOOT_MS) delay(PRINTER_COLD_BOOT_MS - upMs);
    printer.configure();
    _printerConfigured = true;
  }
  return true;
}

// ── Print job ────────────────────────────────────────────────────────────────
// printUrl() runs in a dedicated FreeRTOS task, and a semaphore blocks the loop
// until it is done.
//
// Stack size is measured, not folklore. The on-board report of a complete
// print — TLS handshake, download, decode, 2014 rows — showed 5136 bytes used:
// ESP-IDF's mbedTLS keeps its record buffers on the heap, so the handshake
// needs nowhere near the tens of KB often quoted. 16KB is three times that
// peak, and a run that eats into the margin says so (see printJob()). The
// earlier 64KB came from misreading a core dump and reserved 60KB for nothing.

#define TICKET_URL      "https://paperflux.albanpetit.com/ticket/albanpetit"
#define PRINT_STACK_KB  16
#define LOOP_TICK_MS    60000

// Safety net for a job that never returns. Nothing in the fetch or the decode
// is expected to hang — the handshake, the headers and the body each carry a
// deadline — but the loop would otherwise wait on the task forever, and no
// watchdog would notice. The bound has to clear the slowest legitimate job:
//   print   20000 rows, the tallest the decoder accepts, at the ~77ms per row
//           the printer is paced at                              25.6 min
//   fetch   4 connections (3 redirects), each 5s connect + 30s handshake
//           + 5s of silence on the headers                        2.7 min
//   body    PNG_DOWNLOAD_TIMEOUT_MS                                 1 min
// That is 29.3 minutes, which the former 30 min bound would have cut into
// with a single slow hop. 40 leaves a real margin.
#define PRINT_TIMEOUT_MS  (40UL * 60 * 1000)

struct PrintArg {
  const char*       url;
  SemaphoreHandle_t done;
  bool              ok;
  unsigned          stackFree;  // smallest free stack seen during the job
};

// The stack is a static buffer rather than a heap allocation. After weeks of
// uptime a contiguous 16KB block may simply not be there any more, and
// xTaskCreate() would then fail once a week with nothing but a log line to show
// for it. The same memory is spoken for either way — this only makes it
// deterministic. StackType_t is uint8_t on this port, so the depth is in bytes.
// Reusing the buffers is safe because the idle task reclaims a self-deleted
// task long before the next attempt, a minute away at the earliest.
static __attribute__((aligned(16))) StackType_t _printStack[PRINT_STACK_KB * 1024];
static StaticTask_t _printTaskTcb;

static void _printTask(void* param) {
  PrintArg* arg = static_cast<PrintArg*>(param);
  arg->ok = printer.printUrl(arg->url);
  // Must be read before the task deletes itself. ESP-IDF reports this in
  // bytes, where upstream FreeRTOS would report words — if the figure ever
  // looks four times too small, that is why.
  arg->stackFree = uxTaskGetStackHighWaterMark(nullptr);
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
  // the task has signalled completion — or restart the board if it never does.
  PrintArg arg = { TICKET_URL, done, false, 0 };

  // STATUS clears on read: drain what earlier events left latched, so the read
  // after the job reports only what the job itself tripped.
  pd.readFaults();

  // Recorded before anything reaches the printer. If the board goes down
  // during the job, this is what the next boot finds — and it holds the
  // ticket instead of printing it again straight away.
  _saveReport(RESULT_INTERRUPTED, -1, 0, 0, 0);

  if (xTaskCreateStatic(_printTask, "print", sizeof(_printStack) / sizeof(StackType_t),
                        &arg, 1, _printStack, &_printTaskTcb) == nullptr) {
    // Without this check a failed task creation left the semaphore ungiven and
    // xSemaphoreTake() below blocked forever, hanging the device until reset.
    Log::error("PRINT", "Cannot create print task (%dKB stack)  Heap: %u",
               PRINT_STACK_KB, ESP.getFreeHeap());
    _saveReport(RESULT_FAILED, -1, 0, 0, 0);
    vSemaphoreDelete(done);
    return false;
  }

  uint32_t startMs = millis();
  if (xSemaphoreTake(done, pdMS_TO_TICKS(PRINT_TIMEOUT_MS)) != pdTRUE) {
    // A FreeRTOS task cannot be stopped safely from outside: it still uses arg
    // and done, and whatever it has open would leak. Restart instead. The
    // schedule lives in NVS, so the ticket stays due and is retried after boot.
    Log::error("PRINT", "No result after %lumin — restarting", PRINT_TIMEOUT_MS / 60000);
    _saveReport(RESULT_TIMED_OUT, pd.readFaults(), millis() - startMs, 0, 0);
    delay(100);  // give the console a chance to flush the line above
    esp_restart();
  }
  vSemaphoreDelete(done);
  uint32_t elapsedMs = millis() - startMs;

  unsigned used = sizeof(_printStack) - arg.stackFree;
  Log::info("PRINT", "Stack: %u of %u bytes used, %u free",
            used, (unsigned)sizeof(_printStack), arg.stackFree);
  if (arg.stackFree < 8192)
    Log::warn("PRINT", "Stack margin below 8KB — raise PRINT_STACK_KB");

  bool ok = arg.ok;

  // printUrl() cannot see the printer lose power — the UART takes the bytes
  // either way — so whatever it reported, a job during which VOUT went away
  // did not put a whole ticket on paper. Hold the ticket rather than mark it
  // done.
  //
  // A protection trip opens VOUT mid-ticket — UVP, when the print head drags
  // the supply down, is the likely one. UVP, OCP and OTP latch the output off,
  // which the isPowered() check below would catch on its own. OVP does not:
  // the AP33772S hard-resets and restarts by itself, so VOUT can be back by
  // the end of the job, and the ticket used to be counted as printed.
  int faults = pd.readFaults();
  if (faults > 0) {
    char names[24];
    UsbPD::formatFaults(faults, names, sizeof(names));
    Log::error("PRINT", "PD protection tripped during the job: %s — ticket not counted", names);
    _printerConfigured = false;  // the printer lost power, and our settings with it
    ok = false;
  }

  if (ok && !pd.isPowered()) {
    Log::error("PRINT", "VOUT lost during the job — ticket not counted");
    ok = false;
  }

  _saveReport(ok ? RESULT_PRINTED : RESULT_FAILED, faults, elapsedMs, used, arg.stackFree);

  return ok;
}

// ── Boot diagnostics ─────────────────────────────────────────────────────────
// A print that kills the board takes the USB CDC port down with it, so the
// serial log just stops. The reset reason on the next boot is what separates a
// brownout (the supply sagging when the print head fires) from a panic or a
// watchdog timeout — and from a host that merely dropped the port while the
// firmware carried on printing, in which case no reset is recorded at all.
static const char* _resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:    return "power-on";
    case ESP_RST_EXT:        return "external reset";
    case ESP_RST_SW:         return "software restart";
    case ESP_RST_PANIC:      return "panic or exception";
    case ESP_RST_INT_WDT:    return "interrupt watchdog";
    case ESP_RST_TASK_WDT:   return "task watchdog";
    case ESP_RST_WDT:        return "other watchdog";
    case ESP_RST_DEEPSLEEP:  return "deep sleep wake";
    case ESP_RST_BROWNOUT:   return "brownout — supply sagged";
    case ESP_RST_PWR_GLITCH: return "power glitch — supply sagged";
    case ESP_RST_CPU_LOCKUP: return "CPU lockup (double exception)";
    case ESP_RST_USB:        return "USB peripheral (e.g. after flashing)";
    case ESP_RST_JTAG:       return "JTAG";
    case ESP_RST_EFUSE:      return "efuse error";
    case ESP_RST_SDIO:       return "SDIO";
    default:                 return "unknown";
  }
}

// ─────────────────────────────────────────────────────────────────────────────

void setup() {
  Serial.begin(115200);

  // The USB CDC port takes a moment to enumerate after a reset; without this
  // the first lines, including the reset reason, are lost to the host.
  delay(2000);
  Log::info("MAIN", "Boot — last reset: %s", _resetReason());
  _restoreLastAttempt();

  if (pd.begin())
    _poweredAtMs = millis();
  else
    Log::error("MAIN", "USB-PD negotiation failed — printer is likely unpowered");

  network.ensureConnected(); // blocks until WiFi, backing off up to 60 s between attempts
  printer.begin();  // UART only — _ensurePower() configures before the first ticket

  // NTP must be synced before the first HTTPS fetch: the certificate validity
  // window is checked against the system clock (see _leafCurrent() in Printer).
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
    if (_retryTicks > 0) {
      _retryTicks--;
    // Without VOUT the printer is dead: printUrl() would push bytes into a
    // silent UART, report success, and markDone() would record a ticket that
    // never came out. Hold the ticket rather than lose it.
    } else if (!_ensurePower()) {
      _holdTicket("No USB-PD power");
    } else if (printJob()) {
      scheduler.markDone();
      _retryInterval = _retryTicks = 0;
    } else {
      _holdTicket("Print failed");
    }
  }

  delay(LOOP_TICK_MS);
}
