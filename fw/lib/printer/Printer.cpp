#include "Printer.h"
#include "RootCA.h"
#include <Log.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <esp_heap_caps.h>

// uzlib (ArduinoUZlib): software-only DEFLATE/zlib decompressor — no ROM dependency
#include <uzlib.h>

// Maximum printable width for a 58mm thermal printer at 203 DPI
#define PRINTER_MAX_WIDTH  384

// Rows buffered per strip send — 32 rows × 48 bytes = 1536 bytes
#define STRIP_HEIGHT       32

// TX ring buffer installed on the UART by Printer::begin(). HardwareSerial
// allocates none by default (_txBufferSize is 0), which made write() block
// until the FIFO drained and the delay() in _sendStrip count the transmission
// a second time — roughly twice the intended print time. It also bounds how
// much a single bitmap command may push without blocking.
#define UART_TX_BUFFER     256

// Sanity bounds on the decoded image.
#define PNG_MAX_WIDTH      4096
#define PNG_MAX_HEIGHT     20000

// How many 512-byte chunks the tail drain may consume looking for the end of
// the stream. A well-formed ticket needs one; the cap stops a malformed image
// that declares fewer rows than it carries from spinning here.
#define PNG_MAX_DRAIN_CHUNKS 64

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

// Largest ticket we accept, and the starting size when the server does not
// announce a Content-Length and the body runs until the connection closes.
// The body sits in one block while the TLS session is still up, then IDAT is
// copied out of it, and the on-board report puts the heap floor near 70KB
// with a real ticket (384x2014, about 8KB) — the old 200KB could never have
// been allocated. 32KB is four times the real size and fails as "too large"
// instead of as an OOM.
#define PNG_MAX_BYTES     32768
#define PNG_INITIAL_CAP   16384

// Longest the body may take to arrive once the headers are in, whatever the
// peer does meanwhile — trickle, stall, or vanish without the socket noticing.
#define PNG_DOWNLOAD_TIMEOUT_MS 60000

// Redirects followed before giving up. Each hop is a fresh TLS connection
// whose certificate is checked like the first one's.
#define MAX_REDIRECTS 3

// Longest a TLS handshake may take, in seconds.
#define TLS_HANDSHAKE_TIMEOUT_S 30

// ── Body buffer ───────────────────────────────────────────────────────────────

// Accumulates the HTTP body in RAM. With a known Content-Length the buffer is
// sized once and never grows; without one it starts small and doubles.
class BodyBuffer {
public:
  BodyBuffer(int initialCap, int maxCap)
    : _buf((uint8_t*)malloc(initialCap)),
      _cap(_buf ? initialCap : 0), _capLimit(maxCap), _len(0), _failed(_buf == nullptr) {}
  ~BodyBuffer() { free(_buf); }

  // Logs and returns false when the body outgrows the limit or the heap.
  bool append(const uint8_t* d, int n) {
    if (!_reserve(_len + n)) return false;
    memcpy(_buf + _len, d, n);
    _len += n;
    return true;
  }

  bool     ok()     const { return !_failed; }
  int      length() const { return _len; }
  // Hands the buffer over to the caller, who becomes responsible for free().
  uint8_t* release()      { uint8_t* b = _buf; _buf = nullptr; _cap = _len = 0; return b; }

private:
  bool _reserve(int need) {
    if (_failed) return false;
    if (need <= _cap) return true;
    if (need > _capLimit) {
      Log::error("PRINT", "Body exceeds %d bytes — aborting", _capLimit);
      _failed = true;
      return false;
    }
    int cap = _cap ? _cap : PNG_INITIAL_CAP;
    while (cap < need) cap = (cap > _capLimit / 2) ? _capLimit : cap * 2;
    uint8_t* grown = (uint8_t*)realloc(_buf, cap);
    if (!grown) {
      Log::error("PRINT", "OOM growing body to %d  Heap: %u  largest block: %u", cap,
                 ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
      _failed = true;
      return false;
    }
    _buf = grown;
    _cap = cap;
    return true;
  }

  uint8_t* _buf;
  int      _cap;
  int      _capLimit;
  int      _len;
  bool     _failed;
};

// ── Certificate validity ──────────────────────────────────────────────────────

// The framework's mbedTLS is built without MBEDTLS_HAVE_TIME_DATE (the
// sdkconfig has CONFIG_MBEDTLS_HAVE_TIME_DATE unset), so the handshake checks
// the chain up to a pinned root and the hostname, but never a validity
// window: an expired certificate passes, and so would one whose key leaked
// long after it was retired. The leaf is checked here instead.
//
// Only the leaf. The chain the server sends is not what mbedTLS verified
// against: Cloudflare sends GTS Root R4 cross-signed by GlobalSign, which
// expires in January 2028, while mbedTLS stops at the self-signed R4 pinned
// in RootCA.h, valid until 2036. Checking the sent chain would reject a sound
// connection from 2028 on.
static int _cmpX509Time(const mbedtls_x509_time& a, const int b[6]) {
  const int av[6] = { a.year, a.mon, a.day, a.hour, a.min, a.sec };
  for (int i = 0; i < 6; i++)
    if (av[i] != b[i]) return av[i] < b[i] ? -1 : 1;
  return 0;
}

static bool _leafCurrent(const mbedtls_x509_crt* leaf, time_t now) {
  if (!leaf) {
    Log::error("PRINT", "No peer certificate to check");
    return false;
  }
  struct tm t;
  gmtime_r(&now, &t);
  const int nowv[6] = { t.tm_year + 1900, t.tm_mon + 1, t.tm_mday,
                        t.tm_hour, t.tm_min, t.tm_sec };
  const mbedtls_x509_time& from = leaf->valid_from;
  const mbedtls_x509_time& to   = leaf->valid_to;
  if (_cmpX509Time(from, nowv) > 0 || _cmpX509Time(to, nowv) < 0) {
    Log::error("PRINT", "Certificate not valid now: %04d-%02d-%02d to %04d-%02d-%02d",
               from.year, from.mon, from.day, to.year, to.mon, to.day);
    return false;
  }
  return true;
}

static bool _isRedirect(int code) {
  return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
}

// ── Minimal PNG decoder ───────────────────────────────────────────────────────

static uint32_t _u32be(const uint8_t* p) {
  return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}

// A PNG always ends with a zero-length IEND chunk: 4 length bytes, the type,
// then the CRC. Its presence is the only proof of completeness that does not
// depend on the transport — an identity-encoded response with no
// Content-Length is delimited by the connection closing, and HTTPClient
// reports no error when that close lands in the middle of the body.
static bool _hasIENDTrailer(const uint8_t* buf, int len) {
  return len >= 12 && memcmp(buf + len - 8, "IEND", 4) == 0;
}

// Walks the chunk list, summing the IDAT payloads and, when dst is non-null,
// copying them into it. Called twice — once to size the buffer, once to fill
// it — so the number of IDAT chunks never has to be guessed in advance. A
// malformed length stops the walk, matching what the metadata pass does with
// the chunks it managed to read.
static int _collectIdat(const uint8_t* png, int pngLen, uint8_t* dst) {
  int total = 0;
  int pos   = 8;

  while (pos + 12 <= pngLen) {
    uint32_t clen32 = _u32be(png + pos);
    if (clen32 > (uint32_t)(pngLen - pos - 12)) break;
    int clen = (int)clen32;

    const char* ctype = (const char*)(png + pos + 4);
    if (!memcmp(ctype, "IDAT", 4)) {
      if (dst) memcpy(dst + total, png + pos + 8, clen);
      total += clen;
    } else if (!memcmp(ctype, "IEND", 4)) {
      break;
    }
    pos += 8 + clen + 4;
  }
  return total;
}

// Apply PNG row filter in-place. prev = previous reconstructed row (zeros for row 0).
// Returns false for a filter type PNG does not define.
static bool _pngFilterRecon(uint8_t f, uint8_t* row, const uint8_t* prev, int n) {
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
    default:
      return false;
  }
  return true;
}

// Send one bitmap strip via HardwareSerial using RTOS-friendly delay().
//
// Adafruit_Thermal::printBitmap() paces itself with a busy-wait on micros(),
// which holds the CPU for the whole ticket — minutes — and starves every task
// below this one, WiFi included. (It does not trip the task watchdog in this
// build: CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0 is unset, so the idle task
// is not monitored. Starving it is still the wrong thing to do.) delay() maps
// to vTaskDelay, which blocks this task and lets the scheduler run the rest.
static void _sendStrip(HardwareSerial& serial, int printW, int rows, const uint8_t* strip) {
  const int bytesPerRow = (printW + 7) / 8;
  // UART_TX_BUFFER is the TX ring size set in Printer::begin(): capping a chunk
  // at command + payload keeps write() from blocking, so the delay() below
  // accounts for the transmission once instead of waiting on top of an
  // already-blocking write.
  const int maxChunk    = max(1, min(255, UART_TX_BUFFER / bytesPerRow));

  for (int start = 0; start < rows; start += maxChunk) {
    int h = min(rows - start, maxChunk);
    uint8_t cmd[4] = { 0x12, 0x2A, (uint8_t)h, (uint8_t)bytesPerRow };
    serial.write(cmd, 4);
    serial.write(strip + start * bytesPerRow, h * bytesPerRow);
    // vTaskDelay: blocks this task so the scheduler can run the others.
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
  int width=0, height=0, bitDepth=0, colorType=-1, interlace=0;
  uint8_t pal[2][3] = {{0,0,0},{255,255,255}};

  int pos = 8;
  while (pos + 12 <= pngLen) {
    // Chunk length is an unsigned 32-bit field. Bound it against what we
    // actually downloaded before any signed arithmetic: a value above INT_MAX
    // used to overflow the range check, and a negative one moved pos backwards
    // and spun the loop forever.
    uint32_t clen32 = _u32be(pngBuf + pos);
    if (clen32 > (uint32_t)(pngLen - pos - 12)) {
      Log::error("PRINT", "Malformed chunk length %u at offset %d", clen32, pos);
      break;
    }
    int clen = (int)clen32;

    const char*    ctype = (const char*)(pngBuf + pos + 4);
    const uint8_t* cdata = pngBuf + pos + 8;
    pos += 8 + clen + 4;

    if (!memcmp(ctype, "IHDR", 4) && clen >= 13) {
      width     = (int)_u32be(cdata);
      height    = (int)_u32be(cdata + 4);
      bitDepth  = cdata[8];
      colorType = cdata[9];
      interlace = cdata[12];
      Log::info("PRINT", "Image: %dx%d  bpp=%d  colorType=%d  interlace=%d",
                width, height, bitDepth, colorType, interlace);
    } else if (!memcmp(ctype, "PLTE", 4) && clen >= 6) {
      memcpy(pal[0], cdata, 3);
      memcpy(pal[1], cdata + 3, 3);
    } else if (!memcmp(ctype, "IEND", 4)) {
      break;
    }
  }

  if (width <= 0 || height <= 0 || width > PNG_MAX_WIDTH || height > PNG_MAX_HEIGHT) {
    Log::error("PRINT", "Bad or missing IHDR (%dx%d)", width, height);
    free(pngBuf);
    return false;
  }
  if (bitDepth != 1) {
    Log::error("PRINT", "Unsupported bit depth %d (expected 1)", bitDepth);
    free(pngBuf);
    return false;
  }
  // colorType 0 = grayscale (what the ticket generator emits), 3 = palette.
  // Both are one sample per pixel, which is what the row unpacking assumes.
  if (colorType != 0 && colorType != 3) {
    Log::error("PRINT", "Unsupported color type %d (expected 0 or 3)", colorType);
    free(pngBuf);
    return false;
  }
  // Adam7 rows are not stored sequentially; decoding one as progressive would
  // print a scrambled ticket instead of reporting a problem.
  if (interlace != 0) {
    Log::error("PRINT", "Interlaced PNG not supported");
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
  int totalIdatLen = _collectIdat(pngBuf, pngLen, nullptr);
  if (totalIdatLen <= 0) {
    Log::error("PRINT", "No IDAT chunk");
    free(pngBuf);
    return false;
  }
  uint8_t* idatBuf = (uint8_t*)malloc(totalIdatLen);
  if (!idatBuf) {
    Log::error("PRINT", "OOM (idat %d bytes)  Heap: %u  largest block: %u", totalIdatLen,
               ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    free(pngBuf);
    return false;
  }
  _collectIdat(pngBuf, pngLen, idatBuf);
  Log::info("PRINT", "IDAT: %d bytes  Heap: %u", totalIdatLen, ESP.getFreeHeap());

  // Free the full PNG buffer now — idatBuf has everything we need for decompression.
  // This makes enough contiguous heap available for the large output buffer below.
  free(pngBuf);

  // Allocate working buffers.
  // dict (32 KB) acts as the LZ77 sliding window — only this and small
  // row/strip buffers are needed; no full-output allocation required.
  uint8_t* strip   = (uint8_t*)malloc(STRIP_HEIGHT * lineBytes);
  uint8_t* rowBuf  = (uint8_t*)malloc(rowBytes + 1); // filter byte + pixels
  uint8_t* prevRow = (uint8_t*)calloc(rowBytes, 1);
  // Zeroed: a back-reference into the part of the window not written yet
  // reads it, and uzlib leaves clearing it to the caller.
  uint8_t* dict    = (uint8_t*)calloc(1 << 15, 1);   // 32 KB LZ77 window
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
  // The _chksum variant accumulates the adler32 over each chunk it produces and
  // verifies it against the zlib trailer on the final call. It can only report
  // corruption once the rows are already on paper, but the retry then fetches a
  // clean ticket instead of leaving a silently garbled one as the week's print.
  uint8_t chunk[512];
  int rowTotal = rowBytes + 1;
  int rowFill  = 0;
  int y        = 0, stripRow = 0;
  int res      = TINF_OK;
  bool badFilter = false;
  bool truncated = false;

  do {
    d.dest_start = chunk;
    d.dest       = chunk;
    d.dest_limit = chunk + sizeof(chunk);
    res = uzlib_uncompress_chksum(&d);

    // Past the end of its input uzlib reads zeros and flags eof, but only a
    // Huffman block checks the flag. A stored block copies the zeros out as
    // pixels, which the inversion turns into solid black rows — a length of
    // paper and a peak of heat before the stream errors at last. Nothing a
    // call produced after running dry reaches the printer.
    if (d.eof) {
      truncated = true;
      break;
    }

    const uint8_t* p        = chunk;
    int            produced = (int)(d.dest - chunk);

    while (produced-- > 0 && y < height) {
      rowBuf[rowFill++] = *p++;

      if (rowFill == rowTotal) {
        uint8_t* pixels = rowBuf + 1;
        if (!_pngFilterRecon(rowBuf[0], pixels, prevRow, rowBytes)) {
          // Leaving the row unfiltered would put garbage on paper, and the
          // checksum would vouch for it: the fault is in the image itself,
          // not in transit.
          Log::error("PRINT", "Unknown filter type %u on row %d", rowBuf[0], y);
          badFilter = true;
          break;
        }
        memcpy(prevRow, pixels, rowBytes);

        uint8_t* dst = strip + stripRow * lineBytes;
        if (invertBits) {
          for (int i = 0; i < lineBytes; i++) dst[i] = ~pixels[i];
        } else {
          memcpy(dst, pixels, lineBytes);
        }
        // PNG leaves the bits past the image width unspecified, and encoders
        // pad with zeros, which the inversion turns black: an image narrower
        // than a whole byte multiple printed stray dots down its right edge.
        // A cropped row is always 384 dots, a whole number of bytes.
        if (printW % 8)
          dst[lineBytes - 1] &= (uint8_t)(0xFF << (8 - printW % 8));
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
  } while (res == TINF_OK && y < height && !badFilter);

  // The rows can run out on a call that returned TINF_OK — it happens whenever
  // the decompressed size lands exactly on a chunk boundary, so at 384px wide
  // every height that is a multiple of 512. Leaving it there skipped the
  // checksum entirely for those tickets. Drain the tail so the stream reaches
  // TINF_DONE and the adler32 is actually compared, bounded in case a malformed
  // image declares fewer rows than it carries data.
  for (int drain = 0;
       res == TINF_OK && !badFilter && !truncated && drain < PNG_MAX_DRAIN_CHUNKS;
       drain++) {
    d.dest_start = chunk;
    d.dest       = chunk;
    d.dest_limit = chunk + sizeof(chunk);
    res = uzlib_uncompress_chksum(&d);
    if (d.eof) truncated = true;
  }

  free(dict); free(idatBuf);
  free(strip); free(rowBuf); free(prevRow);

  if (badFilter) return false;
  if (truncated) {
    Log::error("PRINT", "Compressed data ends early — rows=%d/%d", y, height);
    return false;
  }
  // Still TINF_OK once the drain gave up: more than PNG_MAX_DRAIN_CHUNKS of
  // data lie past the last row, and the adler32 was never reached. Accepting
  // that printed an unverified ticket as if it had been checked.
  if (res == TINF_OK && y == height) {
    Log::error("PRINT", "Data continues past the last row — checksum not reached");
    return false;
  }
  if (res == TINF_CHKSUM_ERROR) {
    Log::error("PRINT", "Checksum mismatch — the ticket data was corrupted in transit");
    return false;
  }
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
  // Must precede begin(): the driver refuses to resize the ring once the UART
  // is running, and without the ring every write() blocks on the 128-byte FIFO.
  _serial.setTxBufferSize(UART_TX_BUFFER);
  _serial.begin(PRINT_BAUD, SERIAL_8N1, 10, 4); // RX=GPIO10, TX=GPIO4
  Log::ok("PRINT", "UART ready");
}

void Printer::configure() {
  _printer.begin();
  _printer.setHeatConfig(HEAT_DOTS, HEAT_TIME, HEAT_INTERVAL);
  Log::ok("PRINT", "Printer settings pushed");
}

bool Printer::printUrl(const char* url) {
  Log::info("PRINT", "Heap before fetch: %u bytes free", ESP.getFreeHeap());
  Log::info("PRINT", "Fetching %s", url);

  // _leafCurrent() checks the certificate dates against the system clock, so
  // a device that has not synced NTP yet would reject a sound certificate.
  time_t now = 0;
  time(&now);
  if (now < 1000000000UL) {
    Log::error("PRINT", "Clock not set — cannot validate the TLS certificate");
    return false;
  }

  String target = url;
  for (int hop = 0; ; hop++) {
    WiFiClientSecure client;
    client.setCACert(TICKET_ROOT_CA);
    // The default is 120s, per hop — enough on its own to push a tall ticket
    // past the job timeout in main.cpp. A handshake takes about a second.
    client.setHandshakeTimeout(TLS_HANDSHAKE_TIMEOUT_S);

    HTTPClient http;
    if (!http.begin(client, target)) {
      Log::error("PRINT", "Malformed URL: %s", target.c_str());
      return false;
    }
    // HTTP/1.0 rules out chunked transfer, so the body is plain bytes up to
    // Content-Length or the connection closing, which the loop below reads
    // without an HTTP parser. It also turns reuse off: kept open, end() would
    // leave the whole mbedTLS session — tens of KB, the parsed CA bundle
    // included — allocated for the minutes the print takes, on top of the
    // decoder buffers. We fetch one ticket a week: there is nothing to reuse.
    http.useHTTP10(true);
    // Redirects are followed here rather than by HTTPClient, which switches
    // connections internally and leaves only the last one to inspect. Every
    // hop's certificate has to pass _leafCurrent(), or an expired certificate
    // for the ticket host could redirect to any site the pinned CAs sign.
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    int code = http.GET();

    if (code < 0) {
      Log::error("PRINT", "Connection failed (%d) — TLS handshake or network; "
                          "if the CA rotated, regenerate RootCA.h", code);
      http.end();
      return false;
    }
    // The request is out, but nothing of the response has been used yet.
    if (!_leafCurrent(client.getPeerCertificate(), now)) {
      http.end();
      return false;
    }

    if (_isRedirect(code)) {
      String location = http.getLocation();
      http.end();
      if (hop == MAX_REDIRECTS) {
        Log::error("PRINT", "Too many redirects (%d)", hop + 1);
        return false;
      }
      // A path-only location stays on the current origin. Anything else must
      // be absolute HTTPS: following a downgrade would bypass the pinned roots.
      if (location.startsWith("/")) {
        int pathAt = target.indexOf('/', strlen("https://"));
        location = (pathAt < 0 ? target : target.substring(0, pathAt)) + location;
      } else if (!location.startsWith("https://")) {
        Log::error("PRINT", "HTTP %d to an unusable location: '%s'",
                   code, location.c_str());
        return false;
      }
      Log::info("PRINT", "HTTP %d — following to %s", code, location.c_str());
      target = location;
      continue;
    }

    if (code != HTTP_CODE_OK) {
      Log::error("PRINT", "HTTP %d", code);
      http.end();
      return false;
    }

    // -1 when no length is announced: the body then runs until the peer closes.
    int announced = http.getSize();
    Log::info("PRINT", "Content-Length: %d  Heap: %u", announced, ESP.getFreeHeap());

    if (announced > PNG_MAX_BYTES) {
      Log::error("PRINT", "Ticket too large: %d bytes", announced);
      http.end();
      return false;
    }

    {
      BodyBuffer body(announced > 0 ? announced : PNG_INITIAL_CAP, PNG_MAX_BYTES);
      if (!body.ok()) {
        Log::error("PRINT", "Out of memory for PNG buffer  Heap: %u  largest block: %u",
                   ESP.getFreeHeap(), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
        http.end();
        return false;
      }

      // Read here rather than through writeToStream(). Without a length, that
      // call polls available() and waits for as long as the socket looks
      // open, never reaching the stream it writes to: a peer that stopped
      // sending, or a WiFi drop the socket never noticed, held the job until
      // the job timeout restarted the board. Every byte now arrives under
      // the one deadline.
      uint8_t  chunk[512];
      uint32_t startMs = millis();
      while (announced < 0 || body.length() < announced) {
        if (millis() - startMs > PNG_DOWNLOAD_TIMEOUT_MS) {
          Log::error("PRINT", "Download stalled — %d bytes after %ds",
                     body.length(), PNG_DOWNLOAD_TIMEOUT_MS / 1000);
          http.end();
          return false;
        }
        int want = client.available();
        if (want > 0) {
          if (want > (int)sizeof(chunk)) want = sizeof(chunk);
          if (announced > 0 && want > announced - body.length())
            want = announced - body.length();
          int n = client.read(chunk, want);
          if (n > 0 && !body.append(chunk, n)) {
            http.end();
            return false;
          }
        } else if (!client.connected()) {
          break;  // closed — the checks below tell an end from a cut
        } else {
          delay(10);
        }
      }
      http.end();

      int received = body.length();
      Log::info("PRINT", "Downloaded %d bytes  Heap: %u", received, ESP.getFreeHeap());

      if (announced > 0 && received < announced) {
        Log::error("PRINT", "Incomplete download (%d / %d bytes)", received, announced);
        return false;
      }
      if (received < 8) {
        Log::error("PRINT", "Response too short (%d bytes)", received);
        return false;
      }

      // Ownership moves out of BodyBuffer; _printPNG1bpp frees it internally.
      uint8_t* png = body.release();

      if (!_hasIENDTrailer(png, received)) {
        Log::error("PRINT", "Truncated download: no IEND trailer in %d bytes", received);
        free(png);
        return false;
      }

      return _printPNG1bpp(png, received, _printer, _serial);
    }
  }
}

