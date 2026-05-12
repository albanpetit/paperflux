#include "Printer.h"
#include <Log.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

// uzlib (ArduinoUZlib): software-only DEFLATE/zlib decompressor — no ROM dependency
#include <uzlib.h>

// Maximum printable width for a 58mm thermal printer at 203 DPI
#define PRINTER_MAX_WIDTH  384

// Rows buffered per strip send — 32 rows × 48 bytes = 1536 bytes
#define STRIP_HEIGHT       32

// ── Thermal printer tuning ────────────────────────────────────────────────────
// PRINT_BAUD      UART speed — must match printer factory setting (usually 9600)
// DOT_PRINT_TIME_MS  Time (ms) to wait after each dot row for the print head to
//                 advance. Lower = faster but may leave white streaks if too low.
// HEAT_DOTS       Max dot columns heated per cycle (default 11).
// HEAT_TIME       Heating pulse width per dot (×10 µs, 3-255).
//                 Higher = darker. Library default: 120 (=1200 µs).
// HEAT_INTERVAL   Cool-down between pulses (×10 µs, default 40 = 400 µs).
#define PRINT_BAUD         9600
#define DOT_PRINT_TIME_MS  20   // ms per dot row — reduced from 30 for ~33% speed gain
#define HEAT_DOTS          11   // default
#define HEAT_TIME          200  // 2000 µs — noticeably darker than default 1200 µs
#define HEAT_INTERVAL      40   // 400 µs cool-down (default)

// ── Buffer stream ─────────────────────────────────────────────────────────────

class BufStream : public Stream {
public:
  BufStream(uint8_t* buf, int cap) : _buf(buf), _cap(cap), _len(0) {}
  size_t write(uint8_t b) override {
    if (_len >= _cap) return 0;
    _buf[_len++] = b;
    return 1;
  }
  size_t write(const uint8_t* d, size_t n) override {
    int take = min((int)n, _cap - _len);
    if (take > 0) { memcpy(_buf + _len, d, take); _len += take; }
    return (size_t)take;
  }
  int available() override { return 0; }
  int read()      override { return -1; }
  int peek()      override { return -1; }
  void flush()    override {}
  int length()    const    { return _len; }
private:
  uint8_t* _buf;
  int      _cap;
  int      _len;
};

// ── Minimal PNG decoder ───────────────────────────────────────────────────────

static uint32_t _u32be(const uint8_t* p) {
  return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}

// Apply PNG row filter in-place. prev = previous reconstructed row (zeros for row 0).
static void _pngFilterRecon(uint8_t f, uint8_t* row, const uint8_t* prev, int n) {
  switch (f) {
    case 0: break;
    case 1: for (int i=1; i<n; i++) row[i] += row[i-1]; break;
    case 2: for (int i=0; i<n; i++) row[i] += prev[i]; break;
    case 3:
      for (int i=0; i<n; i++) {
        uint8_t a = i ? row[i-1] : 0;
        row[i] += (a + prev[i]) >> 1;
      } break;
    case 4:
      for (int i=0; i<n; i++) {
        int a = i ? row[i-1] : 0, b = prev[i], c = i ? prev[i-1] : 0;
        int p = a+b-c, pa = abs(p-a), pb = abs(p-b), pc = abs(p-c);
        row[i] += (pa<=pb && pa<=pc) ? a : (pb<=pc) ? b : c;
      } break;
  }
}

// Send one bitmap strip via HardwareSerial using RTOS-friendly delay().
// Avoids Adafruit_Thermal::printBitmap() which busy-waits with yield() and
// starves the FreeRTOS idle task, triggering the Task Watchdog Timer (TWDT).
static void _sendStrip(HardwareSerial& serial, int printW, int rows, const uint8_t* strip) {
  const int bytesPerRow = (printW + 7) / 8;
  const int maxChunk    = max(1, min(255, 256 / bytesPerRow));

  for (int start = 0; start < rows; start += maxChunk) {
    int h = min(rows - start, maxChunk);
    uint8_t cmd[4] = { 0x12, 0x2A, (uint8_t)h, (uint8_t)bytesPerRow };
    serial.write(cmd, 4);
    serial.write(strip + start * bytesPerRow, h * bytesPerRow);
    // vTaskDelay so the FreeRTOS idle task can run (satisfies TWDT).
    int txMs    = (int)((long)(4 + h * bytesPerRow) * 11 * 1000 / PRINT_BAUD);
    int printMs = h * DOT_PRINT_TIME_MS;
    delay(txMs + printMs + 5);
  }
}

// Decode and print a 1-bit palette PNG.
//
// Memory strategy: pngBuf is OWNED by this function and freed early (before
// the large outBuf is allocated) to avoid OOM. pngBuf must NOT be freed by
// the caller after this function returns.
static bool _printPNG1bpp(uint8_t* pngBuf, int pngLen,
                           Adafruit_Thermal& printer, HardwareSerial& serial)
{
  // Validate PNG signature
  static const uint8_t SIG[8] = {0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A};
  if (pngLen < 8 || memcmp(pngBuf, SIG, 8) != 0) {
    Log::error("PRINT", "Not a PNG");
    free(pngBuf);
    return false;
  }

  // Parse PNG chunks — all pointers into pngBuf (valid until pngBuf is freed below)
  int width=0, height=0, bitDepth=0;
  uint8_t pal[2][3] = {{0,0,0},{255,255,255}};
  const uint8_t* idatPtrs[8];
  int            idatLens[8];
  int            numIdat = 0, totalIdatLen = 0;

  int pos = 8;
  while (pos + 12 <= pngLen) {
    int clen = _u32be(pngBuf + pos);
    if (pos + 8 + clen + 4 > pngLen) break;
    const char*    ctype = (const char*)(pngBuf + pos + 4);
    const uint8_t* cdata = pngBuf + pos + 8;
    pos += 8 + clen + 4;

    if (!memcmp(ctype, "IHDR", 4) && clen >= 13) {
      width    = _u32be(cdata);
      height   = _u32be(cdata + 4);
      bitDepth = cdata[8];
      Log::info("PRINT", "Image: %dx%d  bpp=%d", width, height, bitDepth);
    } else if (!memcmp(ctype, "PLTE", 4) && clen >= 6) {
      memcpy(pal[0], cdata, 3);
      memcpy(pal[1], cdata + 3, 3);
    } else if (!memcmp(ctype, "IDAT", 4) && numIdat < 8) {
      idatPtrs[numIdat] = cdata;
      idatLens[numIdat] = clen;
      totalIdatLen += clen;
      numIdat++;
    } else if (!memcmp(ctype, "IEND", 4)) {
      break;
    }
  }

  if (numIdat == 0) {
    Log::error("PRINT", "No IDAT chunk");
    free(pngBuf);
    return false;
  }
  if (bitDepth != 1) {
    Log::error("PRINT", "Unsupported bit depth %d (expected 1)", bitDepth);
    free(pngBuf);
    return false;
  }

  int rowBytes  = (width  + 7) / 8;
  int printW    = min(width, PRINTER_MAX_WIDTH);
  int lineBytes = (printW + 7) / 8;

  uint8_t lum0 = (uint16_t)(pal[0][0]*77 + pal[0][1]*150 + pal[0][2]*29) >> 8;
  bool invertBits = (lum0 < 128);

  // Copy all IDAT data into a standalone buffer so pngBuf can be freed.
  // We always copy (even for single-chunk IDAT) to allow the early free below.
  uint8_t* idatBuf = (uint8_t*)malloc(totalIdatLen);
  if (!idatBuf) {
    Log::error("PRINT", "OOM (idat %d bytes)  Heap: %u", totalIdatLen, ESP.getFreeHeap());
    free(pngBuf);
    return false;
  }
  {
    int off = 0;
    for (int i = 0; i < numIdat; i++) {
      memcpy(idatBuf + off, idatPtrs[i], idatLens[i]);
      off += idatLens[i];
    }
  }
  Log::info("PRINT", "IDAT: %d bytes (%d chunks)  Heap: %u",
            totalIdatLen, numIdat, ESP.getFreeHeap());

  // Free the full PNG buffer now — idatBuf has everything we need for decompression.
  // This makes enough contiguous heap available for the large output buffer below.
  free(pngBuf);

  // Allocate working buffers.
  // dict (32 KB) acts as the LZ77 sliding window — only this and small
  // row/strip buffers are needed; no full-output allocation required.
  uint8_t* strip   = (uint8_t*)malloc(STRIP_HEIGHT * lineBytes);
  uint8_t* rowBuf  = (uint8_t*)malloc(rowBytes + 1); // filter byte + pixels
  uint8_t* prevRow = (uint8_t*)calloc(rowBytes, 1);
  uint8_t* dict    = (uint8_t*)malloc(1 << 15);      // 32 KB LZ77 window
  if (!strip || !rowBuf || !prevRow || !dict) {
    Log::error("PRINT", "OOM (buffers)  Heap: %u", ESP.getFreeHeap());
    free(strip); free(rowBuf); free(prevRow); free(dict); free(idatBuf);
    return false;
  }
  Log::info("PRINT", "Strip: %d bytes  Heap: %u", STRIP_HEIGHT*lineBytes, ESP.getFreeHeap());

  // Decompress with uzlib (software DEFLATE — no ESP32-C3 ROM call).
  // The 32 KB dict_ring keeps the LZ77 sliding window; output is streamed
  // through a small stack-allocated chunk without any large heap allocation.
  struct uzlib_uncomp d;
  memset(&d, 0, sizeof(d));
  uzlib_uncompress_init(&d, dict, 1 << 15);
  d.source         = idatBuf;
  d.source_limit   = idatBuf + totalIdatLen;
  d.source_read_cb = nullptr;

  int zh = uzlib_zlib_parse_header(&d);
  if (zh < 0) {
    Log::error("PRINT", "Bad zlib header: %d", zh);
    free(dict); free(strip); free(rowBuf); free(prevRow); free(idatBuf);
    return false;
  }
  Log::info("PRINT", "Decompressing %d rows  Heap: %u", height, ESP.getFreeHeap());

  // Stream decompressed bytes through a 512-byte chunk, assemble rows, print strips.
  // TINF_OK=0: chunk filled, more data follows.  TINF_DONE=1: stream complete.
  uint8_t chunk[512];
  int rowTotal = rowBytes + 1;
  int rowFill  = 0;
  int y        = 0, stripRow = 0;
  int res      = TINF_OK;

  do {
    d.dest_start = chunk;
    d.dest       = chunk;
    d.dest_limit = chunk + sizeof(chunk);
    res = uzlib_uncompress(&d);

    const uint8_t* p        = chunk;
    int            produced = (int)(d.dest - chunk);

    while (produced-- > 0 && y < height) {
      rowBuf[rowFill++] = *p++;

      if (rowFill == rowTotal) {
        uint8_t* pixels = rowBuf + 1;
        _pngFilterRecon(rowBuf[0], pixels, prevRow, rowBytes);
        memcpy(prevRow, pixels, rowBytes);

        uint8_t* dst = strip + stripRow * lineBytes;
        if (invertBits) {
          for (int i = 0; i < lineBytes; i++) dst[i] = ~pixels[i];
        } else {
          memcpy(dst, pixels, lineBytes);
        }
        stripRow++;
        y++;
        rowFill = 0;

        if (stripRow == STRIP_HEIGHT || y == height) {
          _sendStrip(serial, printW, stripRow, strip);
          stripRow = 0;
          if ((y % 320) == 0 || y == height)
            Log::info("PRINT", "rows %d/%d  Heap: %u", y, height, ESP.getFreeHeap());
        }
      }
    }
  } while (res == TINF_OK && y < height);

  free(dict); free(idatBuf);
  free(strip); free(rowBuf); free(prevRow);

  if (res < 0) {
    Log::error("PRINT", "Decompress error %d  rows=%d/%d", res, y, height);
    return false;
  }
  if (y < height) {
    Log::error("PRINT", "Incomplete: %d/%d rows", y, height);
    return false;
  }

  printer.feed(3);
  Log::ok("PRINT", "Done (%d rows)", y);
  return true;
}

// ── Printer ───────────────────────────────────────────────────────────────────

Printer::Printer()
  : _serial(1), _printer(&_serial)
{}

void Printer::begin() {
  _serial.begin(PRINT_BAUD, SERIAL_8N1, 10, 4); // RX=GPIO10, TX=GPIO4
  _printer.begin();
  _printer.setHeatConfig(HEAT_DOTS, HEAT_TIME, HEAT_INTERVAL);
  Log::ok("PRINT", "Printer ready");
}

bool Printer::printUrl(const char* url) {
  Log::info("PRINT", "Heap before fetch: %u bytes free", ESP.getFreeHeap());
  Log::info("PRINT", "Fetching %s", url);

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.begin(client, url);
  int code = http.GET();

  if (code != HTTP_CODE_OK) {
    Log::error("PRINT", "HTTP %d", code);
    http.end();
    return false;
  }

  int pngLen = http.getSize();
  Log::info("PRINT", "Content-Length: %d  Heap: %u", pngLen, ESP.getFreeHeap());

  if (pngLen <= 0 || pngLen > 200000) {
    Log::error("PRINT", "Unexpected content-length: %d", pngLen);
    http.end();
    return false;
  }

  uint8_t* pngBuf = (uint8_t*)malloc(pngLen);
  if (!pngBuf) {
    Log::error("PRINT", "Out of memory (%d bytes needed for PNG)", pngLen);
    http.end();
    return false;
  }

  BufStream bs(pngBuf, pngLen);
  http.writeToStream(&bs);
  http.end();
  int received = bs.length();
  Log::info("PRINT", "Downloaded %d / %d bytes  Heap: %u", received, pngLen, ESP.getFreeHeap());

  if (received < pngLen) {
    Log::error("PRINT", "Incomplete download (%d / %d bytes)", received, pngLen);
    free(pngBuf);
    return false;
  }

  // pngBuf ownership transferred to _printPNG1bpp — it frees it internally.
  return _printPNG1bpp(pngBuf, received, _printer, _serial);
}

Adafruit_Thermal& Printer::get() {
  return _printer;
}
