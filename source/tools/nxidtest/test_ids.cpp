// PC test of src/dv/nxdn_ids.cpp with the real NXDN.csv and a pretend flash partition: sh tools/nxidtest/run.sh
#include <algorithm>
#include <fstream>
#include <sstream>
#include "HTTPClient.h"
#include "esp_partition.h"
#include "../../src/dv/nxdn_ids.h"
#if __has_include("../../src/callloc.h")
#include "../../src/callloc.h"
#define HAVE_MAP 1
#endif
Ser Serial; uint8_t* FLASH; esp_partition_t PART = { 0x920000 }; int failAfter = -1; static int fails = 0;
static void ck(const char* w, bool ok) { printf("%-58s %s\n", w, ok ? "ok" : "FAIL"); if (!ok) fails++; }
static std::string rd(const char* f) { std::ifstream i(f, std::ios::binary); std::stringstream s; s << i.rdbuf(); return s.str(); }
static bool save(const std::string& b, int size) { HTTPClient h; h.body = b; h.size = size; return nxdnid::save(h); }
int main() {
  FLASH = (uint8_t*)malloc(PART.size); memset(FLASH, 0xFF, PART.size);
  uint32_t c = 317794; memcpy(FLASH, "DMRDB1\0\0", 8); memcpy(FLASH + 8, &c, 4);
  std::string csv = rd("../data/NXDN.csv"); char n[12];
  nxdnid::begin(); ck("built-in table used at first", !nxdnid::downloaded() && nxdnid::count() > 20000);
  int bad = 0, rows = 0; std::stringstream ss(csv); std::string l; std::getline(ss, l);
  while (std::getline(ss, l)) { int id = atoi(l.c_str()); size_t a = l.find(','), b = l.find(',', a + 1); rows++; if (!nxdnid::lookup(id, n, sizeof n) || l.substr(a + 1, b - a - 1) != n) bad++; }
  printf("%d rows compared, %d wrong\n", rows, bad); ck("every ID gives its callsign (built-in)", rows > 20000 && !bad);
  nxdnid::name(1, n, sizeof n); ck("an unlisted ID stays a number", !strcmp(n, "ID 1"));
  nxdnid::name(18290, n, sizeof n); ck("18290 = VK3EI", !strcmp(n, "VK3EI"));
#ifdef HAVE_MAP
  callloc::Place p; ck("the map finds Australia for it", callloc::find(n, p) && !strcmp(p.country, "Australia"));
#endif
  ck("web page instead of a list rejected", !save("<html>Just a moment...</html>\n", 30));
  ck("cut-off download rejected", !save(csv.substr(0, 700000), csv.size()));
  std::string v2 = csv; size_t at = v2.find("\n18290,VK3EI,"); v2.replace(at, 13, "\n18290,VK9ZZ,");
  ck("good list saved", save(v2, v2.size())); nxdnid::name(18290, n, sizeof n); ck("old table until service()", !strcmp(n, "VK3EI"));
  nxdnid::service(); nxdnid::name(18290, n, sizeof n); ck("new table after service()", nxdnid::downloaded() && !strcmp(n, "VK9ZZ"));
  failAfter = 20; ck("flash error during a save reported", !save(csv, csv.size())); failAfter = -1;
  nxdnid::begin(); nxdnid::name(18290, n, sizeof n); ck("previous list survives the failed save", !strcmp(n, "VK9ZZ"));
  ck("second save (other slot), chunked transfer", save(csv, -1)); nxdnid::begin(); nxdnid::name(18290, n, sizeof n); ck("newest list used after restart", !strcmp(n, "VK3EI"));
  bool clean = true; for (uint32_t i = 16; i < 16 + 12 * c; i++) clean &= FLASH[i] == 0xFF; for (uint32_t i = PART.size - 0x20000; i < PART.size; i++) clean &= FLASH[i] == 0xFF;
  ck("DMR table and call log areas untouched", clean);
  printf(fails ? "%d FAILED\n" : "all passed\n", fails); return fails;
}
