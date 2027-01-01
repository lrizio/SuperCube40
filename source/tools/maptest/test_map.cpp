// Draws the real caller map (src/ui/worldmap.cpp) on a PC and checks the callsign -> place lookup (src/callloc.cpp).
// Usage: test_map OUTDIR  -> *.ppm pictures of the HOME panel for both screen sizes. Build with tools/maptest/build.bat.
#include "ui/worldmap.h"
#include "callloc.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
static int bad = 0;
static void place(const char* call, const char* country, const char* area) {
  callloc::Place p = { "-", "", 0, 0 }; const bool ok = callloc::find(call, p);
  const bool good = country ? ok && !strcmp(p.country, country) && !strcmp(p.area, area) : !ok;
  if (!good) bad++;
  printf("%s %-10s %s / %s (%.1f %.1f)\n", good ? "ok  " : "FAIL", call, ok ? p.country : "unknown", p.area, p.lat, p.lon);
}
static void check(bool c, const char* what) { printf("%s %s\n", c ? "ok  " : "FAIL", what); if (!c) bad++; }
static std::vector<uint16_t> fb; static int fw, fh;
static void flush(lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); }
static uint32_t ticks = 0; static uint32_t tick() { return ticks; }
static void save(const std::string& fn) {
  for (int i = 0; i < 5; i++) { ticks += 40; lv_timer_handler(); } lv_refr_now(nullptr);
  FILE* f = fopen(fn.c_str(), "wb"); fprintf(f, "P6 %d %d 255\n", fw, fh);
  for (uint16_t c : fb) { const uint8_t p[3] = { (uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3) }; fwrite(p, 1, 3, f); }
  fclose(f);
}
int main(int argc, char** argv) {
  place("VK3EI", "Australia", "Victoria"); place("VK2/VK3EI", "Australia", "New South Wales"); place("VK3EI/2", "Australia", "New South Wales"); place("VK3EI/P", "Australia", "Victoria");
  place("VK9NX", "Norfolk Island", ""); place("BG4ABC B", "China", "Shanghai, Jiangsu"); place("G4ABC-ROB", "England", ""); place("GM4ABC", "Scotland", ""); place("W6XYZ", "United States", "California");
  place("KH6ABC", "Hawaii", ""); place("KA1ABC", "United States", "New England"); place("K1ABC/VE3", "Canada", "Ontario"); place("VO1AB", "Canada", "Newfoundland"); place("VA3ABC", "Canada", "Ontario");
  place("7K1ABC", "Japan", "Kanto, Tokyo"); place("ZL1ABC", "New Zealand", "Auckland"); place("DL1ABC", "Fed. Rep. of Germany", ""); place("9A1AA", "Croatia", ""); place("vk3abc", "Australia", "Victoria");
  place("5059999", "Australia", ""); place("2359999", "England", ""); place("3109999", "United States", "");
  place("ECHO", nullptr, ""); place("PARROT", nullptr, ""); place("ID 1234", nullptr, ""); place("1234", nullptr, ""); place("", nullptr, ""); place("????????", nullptr, ""); place("/", nullptr, ""); place("VK3", nullptr, "");
  check(callloc::sameCall("VK3EI  B", "VK3EI") && callloc::sameCall("VK3EI/P", "VK3EI") && !callloc::sameCall("VK3EI/2", "VK3EI") && !callloc::sameCall("VK3EIX", "VK3EI"), "own callsign");
  const float km = callloc::distanceKm(-37.81f, 144.96f, 51.51f, -0.13f); const int br = callloc::bearingDeg(-37.81f, 144.96f, 51.51f, -0.13f);
  printf("     Melbourne - London %.0f km %d deg\n", km, br); check(fabsf(km - 16900) < 60 && br > 300 && br < 325, "distance and bearing");

  lv_init(); lv_tick_set_cb(tick);
  const std::string dir = argc > 1 ? argv[1] : ".";
  for (int big = 0; big < 2; big++) {                                            // the same sizes and fonts as ui.cpp
    const int LW = big ? 1024 : 800, LH = big ? 600 : 480; auto X = [&](int v) { return v * LW / 480; }; auto Y = [&](int v) { return v * LH / 272; };
    const int WH = big ? 183 : 138;                                              // the 7in build (UI_PANEL) has a taller panel
    fw = X(468); fh = Y(WH); fb.assign((size_t)fw * fh, 0);
    lv_display_t* d = lv_display_create(fw, fh); lv_display_set_default(d); lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers_with_stride(d, fb.data(), nullptr, (uint32_t)fb.size() * 2, fw * 2, LV_DISPLAY_RENDER_MODE_DIRECT); lv_display_set_flush_cb(d, flush);
    lv_obj_t* s = lv_display_get_screen_active(d); lv_obj_remove_style_all(s);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0); lv_obj_set_style_bg_color(s, lv_color_hex(0x02040A), 0); lv_obj_set_style_border_width(s, Y(2), 0); lv_obj_set_style_border_color(s, lv_color_hex(0x2A364B), 0);
    worldmap::create(s, X(468) - Y(2) * 2, Y(WH) - Y(2) * 2, big ? worldmap::Fonts{ &lv_font_montserrat_48, &lv_font_montserrat_40, &lv_font_montserrat_30, &lv_font_montserrat_28 }
                                                                  : worldmap::Fonts{ &lv_font_montserrat_48, &lv_font_montserrat_32, &lv_font_montserrat_24, &lv_font_montserrat_22 }, big);
    worldmap::View v; v.homeSet = true; v.homeCall = "VK3EI"; v.homeLat = -37.5f; v.homeLon = 145.2f; const char* n = big ? "1024_" : "800_";
    auto go = [&](const std::string& name) { worldmap::update(v); save(dir + "/" + n + name + ".ppm"); };
    v.state = "Listening"; v.stateCol = lv_color_hex(0xE6EDF3); v.link = "reflector: linked REF030 C   42 ms"; v.linkCol = lv_color_hex(0x3DDC84);
    v.modem = LV_SYMBOL_OK " Modem OK"; v.modemCol = lv_color_hex(0x3DDC84);
    v.heard = "\ntap for details"; go("none");
    v.call = "BG4ABC"; v.heard = "REF030 C\nD-STAR  12 min ago"; go("china");
    v.call = "W6WWW"; v.live = true; v.state = "REF  W6WWW"; v.stateCol = lv_color_hex(0x28C8E6); v.heard = "REF030 C\nD-STAR  now"; go("pacific_live");
    v.live = false; v.call = "DL1WWWWW"; v.state = "Not listening"; v.stateCol = v.modemCol = lv_color_hex(0xFF5252); v.modem = LV_SYMBOL_CLOSE " Config failed"; v.heard = "00006 AU-LONG NAME REFL\nYSF  3 h ago"; go("longest");
    v.call = "VK3EI"; v.heard = "local RF  -55 dBm\nD-STAR  8 s ago"; go("own");
    v.call = "ECHO"; go("unknown");
    v.zoom = true; go("z_unknown");
    v.modem = LV_SYMBOL_OK " Modem OK"; v.modemCol = lv_color_hex(0x3DDC84);
    v.heard = "REF030 C\nD-STAR  12 min ago"; v.state = "Listening"; v.stateCol = lv_color_hex(0xE6EDF3);
    for (const char* c : { "BG4ABC", "VK7ABC", "G4ABC", "W6XYZ", "ZL1ABC", "LA1ABC", "JW1ABC", "3D2AB", "PY2ABC", "VK3EI", "OE1ABC", "HS1ABC", "ZS6ABC", "VU2ABC", "KC4AAA" }) { v.call = c; go((std::string("z_") + c).c_str()); }
  }
  printf("%s\n", bad ? "FAILED" : "all passed"); return bad != 0;
}
