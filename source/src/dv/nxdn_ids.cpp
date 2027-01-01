#include "nxdn_ids.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <esp_partition.h>
#include <esp_crc.h>
#include <esp_heap_caps.h>
#include <ctype.h>
#include "logtee.h"            // LAST include: from here on Serial is the logging tee (browser log viewer)

extern const uint8_t nxdnids_start[] asm("_binary_tools_data_nxdnids_bin_start");
extern const uint8_t nxdnids_end[]   asm("_binary_tools_data_nxdnids_bin_end");

namespace nxdnid {

const char* const FILE_NAME = "NXDN.csv";
static const size_t PACKED = 7;                                         // built-in table: u16 id, then the callsign as a 5-byte base-37 number
static const size_t REC = 10;                                          // u16 id (little endian), 8-byte callsign, NUL padded; sorted by id
static const uint32_t LOG_AREA = 0x20000, SLOT_SIZE = 0xB0000, HDR_AREA = 0x1000;   // the call log owns the last 128 KB; a slot holds all 65535 IDs
static const size_t MAX_CSV = 6 * 1024 * 1024;
struct SlotHdr { char magic[8]; uint32_t seq, n, crc, pad[3]; };       // written last, so an interrupted save is never valid
static const char MAGIC[8] = { 'S', 'S', 'N', 'X', 'I', 'D', '0', '1' };

static const esp_partition_t* part = nullptr;
static uint32_t slot0 = 0;
static uint8_t* own = nullptr; static int nOwn = 0;                    // table in use, in PSRAM
static bool dl = false;                                                // it is a downloaded one
static volatile bool pending = false;

int  builtinCount() { return (nxdnids_end - nxdnids_start) / PACKED; }
int  count() { return own ? nOwn : 0; }
bool downloaded() { return dl; }
bool storage() { return part != nullptr; }

bool lookup(uint16_t id, char* call, size_t len) {
  if (!len) return false;
  const uint8_t* t = own;
  int lo = 0, hi = count() - 1;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2; const uint8_t* r = t + REC * mid;
    const uint16_t v = r[0] | (r[1] << 8);
    if (v == id) { size_t k = 0; while (k < 8 && r[2 + k] && k + 1 < len) { call[k] = (char)r[2 + k]; k++; } call[k] = 0; return true; }
    if (v < id) lo = mid + 1; else hi = mid - 1;
  }
  return false;
}
void name(uint16_t id, char* out, size_t len) { if (!lookup(id, out, len)) snprintf(out, len, "ID %u", id); }

// ── flash slots ──
static bool readHdr(int s, SlotHdr& h) {
  return part && esp_partition_read(part, slot0 + s * SLOT_SIZE, &h, sizeof h) == ESP_OK && !memcmp(h.magic, MAGIC, 8) && h.n > 0 && h.n <= 65535;
}
static uint8_t* readSlot(int s, SlotHdr& h) {
  if (!readHdr(s, h)) return nullptr;
  uint8_t* b = (uint8_t*)heap_caps_malloc(h.n * REC, MALLOC_CAP_SPIRAM); if (!b) return nullptr;
  if (esp_partition_read(part, slot0 + s * SLOT_SIZE + HDR_AREA, b, h.n * REC) != ESP_OK || esp_crc32_le(0, b, h.n * REC) != h.crc) { free(b); return nullptr; }
  return b;
}
static int newest() { SlotHdr a, b; const bool x = readHdr(0, a), y = readHdr(1, b); return x && y ? (b.seq > a.seq ? 1 : 0) : y ? 1 : x ? 0 : -1; }

static uint8_t* unpack() {                                             // built-in table -> 10-byte records in PSRAM
  const int n = builtinCount(); uint8_t* t = (uint8_t*)heap_caps_calloc(n, REC, MALLOC_CAP_SPIRAM); if (!t) return nullptr;
  for (int i = 0; i < n; i++) {
    const uint8_t* p = nxdnids_start + PACKED * i; uint8_t* r = t + REC * i; r[0] = p[0]; r[1] = p[1];
    uint64_t v = 0; for (int k = 6; k >= 2; k--) v = (v << 8) | p[k];
    for (int k = 2; v; k++, v /= 37) { const int d = v % 37; r[k] = d < 27 ? 'A' + d - 1 : '0' + d - 27; }     // 1..26 = A..Z, 27..36 = 0..9; first letter in the lowest digit
  }
  return t;
}
static void load() {
  SlotHdr h; uint8_t* t = nullptr; const int s = newest();
  if (s >= 0) { t = readSlot(s, h); if (!t) t = readSlot(1 - s, h); }
  if (t) { free(own); own = t; nOwn = h.n; dl = true; }
  else if (!own) { own = unpack(); nOwn = own ? builtinCount() : 0; }
  Serial.printf("[nxdnid] %d IDs (%s)\n", count(), dl ? "downloaded" : "built-in");
}

void begin() {
  part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "dmrdb");
  if (part) {
    uint8_t d[12] = {}; uint32_t c = 0, used = 0;                      // never touch the DMR table, however long it is
    if (esp_partition_read(part, 0, d, sizeof d) == ESP_OK && !memcmp(d, "DMRDB1", 6)) { memcpy(&c, d + 8, 4); used = c < 1000000 ? 16 + 12 * c : part->size; }
    if (part->size < LOG_AREA + 2 * SLOT_SIZE || part->size - LOG_AREA - 2 * SLOT_SIZE < used) { part = nullptr; Serial.println("[nxdnid] no room to store updates"); }
    else slot0 = part->size - LOG_AREA - 2 * SLOT_SIZE;
  }
  load();
}
void service() { if (pending) { pending = false; load(); } }

// ── download: the 1.1 MB file is parsed as it arrives; only ID and callsign are kept ──
class CsvSink : public Stream {
public:
  char* calls;                                                         // 65536 x 8 bytes, index = ID
  int n = 0, bad = 0, total = 0;
  explicit CsvSink(char* c) : calls(c) {}
  size_t write(uint8_t c) override {
    if (c == '\n') { line(); len = 0; } else if (len < sizeof buf - 1) buf[len++] = c;      // the start of the line is enough
    return 1;
  }
  size_t write(const uint8_t* b, size_t l) override { for (size_t i = 0; i < l; i++) write(b[i]); return l; }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void finish() { if (len) { line(); len = 0; } }
private:
  char buf[40]; size_t len = 0; bool first = true;
  void line() {
    while (len && (buf[len - 1] == '\r' || buf[len - 1] == ' ')) len--;
    buf[len] = 0;
    const bool head = first; first = false;
    if (!len || (head && !isdigit((unsigned char)buf[0]))) return;     // the column titles
    total++;
    uint32_t id = 0; const char* p = buf; int d = 0;
    while (isdigit((unsigned char)*p) && d < 6) { id = id * 10 + (*p++ - '0'); d++; }
    if (!d || *p != ',' || id < 1 || id > 65535) { bad++; return; }
    char cs[8] = {}; size_t k = 0;
    for (p++; isalnum((unsigned char)*p) && k < 8; p++) cs[k++] = toupper((unsigned char)*p);
    if (k < 3 || (*p && *p != ',')) { bad++; return; }
    if (!calls[id * 8]) n++;
    memcpy(calls + id * 8, cs, 8);
  }
};

bool save(HTTPClient& http) {
  const int size = http.getSize();
  if (!part || size > (int)MAX_CSV) return false;
  char* calls = (char*)heap_caps_calloc(65536, 8, MALLOC_CAP_SPIRAM); if (!calls) return false;
  CsvSink sink(calls);
  const int got = http.writeToStream(&sink); sink.finish();
  const bool good = got > 0 && (size < 0 || got == size) && sink.n >= 10000 && sink.n * 2 >= builtinCount() && sink.bad * 20 <= sink.total;
  Serial.printf("[nxdnid] %d of %d bytes, %d IDs, %d bad of %d lines, built-in %d -> %s\n", got, size, sink.n, sink.bad, sink.total, builtinCount(), good ? "ok" : "REJECTED");
  uint8_t* t = good ? (uint8_t*)heap_caps_malloc(sink.n * REC, MALLOC_CAP_SPIRAM) : nullptr;
  if (!t) { free(calls); return false; }
  uint32_t n = 0;
  for (uint32_t id = 1; id < 65536; id++) if (calls[id * 8]) { uint8_t* r = t + REC * n++; r[0] = id; r[1] = id >> 8; memcpy(r + 2, calls + id * 8, 8); }
  free(calls);

  const int cur = newest(), target = cur < 0 ? 0 : 1 - cur; SlotHdr o = {}; if (cur >= 0) readHdr(cur, o);
  const uint32_t len = n * REC, base = slot0 + target * SLOT_SIZE; bool ok = true;
  for (uint32_t a = 0; ok && a < HDR_AREA + len; a += 4096) { ok = esp_partition_erase_range(part, base + a, 4096) == ESP_OK; vTaskDelay(2); }
  for (uint32_t a = 0; ok && a < len; a += 4096) { ok = esp_partition_write(part, base + HDR_AREA + a, t + a, len - a < 4096 ? len - a : 4096) == ESP_OK; vTaskDelay(1); }
  if (ok) {
    SlotHdr h; memset(&h, 0xFF, sizeof h); memcpy(h.magic, MAGIC, 8); h.seq = o.seq + 1; h.n = n; h.crc = esp_crc32_le(0, t, len);
    ok = esp_partition_write(part, base, &h, sizeof h) == ESP_OK;
  }
  free(t);
  if (ok) { SlotHdr h; uint8_t* chk = readSlot(target, h); ok = chk && h.seq == o.seq + 1; free(chk); }     // read it back
  if (ok) pending = true; else Serial.println("[nxdnid] could not save the list");
  return ok;
}

}  // namespace nxdnid
