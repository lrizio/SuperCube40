#include "worldmap.h"
#include "../callloc.h"
#include "../world_land.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#define MAPALLOC(n) heap_caps_malloc(n, MALLOC_CAP_SPIRAM)
#else
#define MAPALLOC(n) malloc(n)
#endif

namespace worldmap {

static lv_obj_t *box, *map, *lState, *lModem, *lLink, *lCall, *lCountry, *lArea, *lDist, *lHeard;
static Fonts fonts;
static int mapW, mapH;
static struct { bool home, there, live; float hLat, hLon, lat, lon; } mk;      // what the marks show now

// The part of the world a picture shows: its centre, and pixels per degree in each direction. Longitudes wrap, so a region can cross 180 degrees.
struct Region { float lat, lon, kx, ky; };
static const float REGION_W = 66;                                               // width of the zoomed view, in degrees of latitude (about 7300 km)
static float wrap(float lon) { while (lon > 180) lon -= 360; while (lon < -180) lon += 360; return lon; }
static Region worldRegion() { const float k = mapW / 360.f; const float span = mapH / k, full = WM_TOP - WM_BOT; return { span <= full ? WM_TOP - span / 2 : 13 * fmaxf(0, (180 - span) / (180 - full)), 0, k, k }; }   // taller: towards pole to pole
static Region zoomRegion(float lat, float lon) {
  Region r; r.ky = mapW / REGION_W; const float half = mapH / r.ky / 2; r.lat = LV_CLAMP(-90 + half, lat, WM_TOP - half); r.lon = lon;
  r.kx = r.ky * fmaxf(cosf(r.lat * 0.017453293f), 0.3f);                        // degrees of longitude get narrower towards the poles: keep shapes right
  if (r.kx < mapW / 360.f) r.kx = mapW / 360.f;
  return r;
}
static bool same(const Region& a, const Region& b) { return a.lat == b.lat && a.lon == b.lon && a.kx == b.kx; }

// Land is filled from the outlines by adding up signed areas: each edge adds its share to the pixels it passes, a running sum along the row then gives
// the exact cover of every pixel, so coasts are smooth at any zoom.
static float* acc;                                                              // mapH rows of mapW + 2
static void edge(float x0, float y0, float x1, float y1) {
  if (y0 == y1) return;
  float dir = 1; if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1; }
  if (y1 <= 0 || y0 >= mapH) return;
  const float m = (x1 - x0) / (y1 - y0);
  if (y0 < 0) { x0 -= y0 * m; y0 = 0; }
  if (y1 > mapH) y1 = mapH;
  float x = x0, y = y0;
  while (y < y1) {
    const int row = (int)y; float yn = fminf((float)(row + 1), y1); if (yn <= y) break;
    const float xn = x0 + (yn - y0) * m, d = (yn - y) * dir;
    float* a = acc + row * (mapW + 2);
    float l = fminf(x, xn), r = fmaxf(x, xn); const float full = r - l;
    if (r <= 0) a[0] += d;                                                      // left of the picture: covers the whole row
    else if (l < mapW) {
      if (l < 0) { a[0] += d * (-l / full); l = 0; }
      const float slope = full > 1e-6f ? d / full : 0;
      if (full <= 1e-6f) { const int i = (int)l; const float f = l - i; a[i] += d * (1 - f); a[i + 1] += d * f; }
      else for (int i = (int)l; i < mapW && i < r; i++) {
        const float s = fmaxf(l, (float)i), e = fminf(r, (float)(i + 1)); if (e <= s) continue;
        const float part = slope * (e - s), f = (s + e) / 2 - i;
        a[i] += part * (1 - f); a[i + 1] += part * f;
      }
    }
    x = xn; y = yn;
  }
}

// Country borders: thin smooth lines blended into the finished picture
static void blend(uint16_t* px, int x, int y, float a) {
  if (x < 0 || y < 0 || x >= mapW || y >= mapH) return;
  uint16_t& c = px[y * mapW + x];
  const int k = (int)(a * 32), r = c >> 11, g = (c >> 5) & 63, b = c & 31;
  c = (uint16_t)(((r + (((27 - r) * k) >> 5)) << 11) | ((g + (((60 - g) * k) >> 5)) << 5) | (b + (((29 - b) * k) >> 5)));
}
static void thin(uint16_t* px, float x0, float y0, float x1, float y1, float a) {
  if (fmaxf(x0, x1) < 0 || fminf(x0, x1) > mapW || fmaxf(y0, y1) < 0 || fminf(y0, y1) > mapH) return;
  const bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
  if (steep) { float t = x0; x0 = y0; y0 = t; t = x1; x1 = y1; y1 = t; }
  if (x0 > x1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
  const int end = steep ? mapH : mapW; const float m = x1 > x0 ? (y1 - y0) / (x1 - x0) : 0;
  int i = (int)ceilf(x0 - 0.5f); if (i < 0) i = 0;
  for (; i < end && i + 0.5f < x1; i++) {                                       // pixels whose middle is on the line: no pixel is drawn twice at a joint
    const float v = y0 + (i + 0.5f - x0) * m - 0.5f; const int j = (int)floorf(v); const float f = v - j;
    if (steep) { blend(px, j, i, a * (1 - f)); blend(px, j + 1, i, a * f); } else { blend(px, i, j, a * (1 - f)); blend(px, i, j + 1, a * f); }
  }
}

static bool paint(uint16_t* px, const Region& g) {
  const size_t n = (size_t)(mapW + 2) * mapH;
  acc = (float*)MAPALLOC(n * sizeof(float));
  if (!acc) return false;
  memset(acc, 0, n * sizeof(float));
  const float cx = mapW / 2.f, cy = mapH / 2.f, halfW = cx / g.kx, halfH = cy / g.ky, U = 1.f / WM_UNIT;
  const int16_t* p = WM_PTS;
  for (int r = 0; r < WM_NRINGS; p += WM_RING[r] * 2, r++) {
    int x0 = 32767, x1 = -32768, y0 = 32767, y1 = -32768;
    for (int i = 0; i < WM_RING[r]; i++) { const int x = p[i * 2], y = p[i * 2 + 1]; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    if (y0 * U > g.lat + halfH || y1 * U < g.lat - halfH) continue;
    for (int turn = -360; turn <= 360; turn += 360) {                           // the same land again, one turn round the world to either side
      const float off = turn - g.lon;
      if (x0 * U + off > halfW || x1 * U + off < -halfW) continue;
      float ax = 0, ay = 0;
      for (int i = 0; i < WM_RING[r]; i++) {
        const float bx = cx + (p[i * 2] * U + off) * g.kx, by = cy - (p[i * 2 + 1] * U - g.lat) * g.ky;
        if (i) edge(ax, ay, bx, by);
        ax = bx; ay = by;
      }
    }
  }
  const float step = g.ky > 3 ? 10 : 30;                                        // grid lines
  for (int y = 0; y < mapH; y++) {
    const float lat = g.lat + (cy - y - 0.5f) / g.ky, pole = fabsf(lat) / 90.f;
    const bool gy = fabsf(lat - step * roundf(lat / step)) < 0.5f / g.ky;
    const float* a = acc + y * (mapW + 2); float sum = 0;
    for (int x = 0; x < mapW; x++) {
      sum += a[x];
      const float c = fminf(fabsf(sum), 1.f), coast = 4 * c * (1 - c), lon = g.lon + (x + 0.5f - cx) / g.kx;
      const bool grid = gy || fabsf(lon - step * roundf(lon / step)) < 0.5f / g.kx;
      float r = 5, gr = 18, b = 40;                                             // sea
      if (grid) { r += 12; gr += 26; b += 40; }
      float lr = 26 + 12 * pole, lg = 128 - 30 * pole, lb = 142 + 12 * pole;    // land
      if (grid && step < 30) { lr += 10; lg += 16; lb += 16; }
      r += (lr - r) * c + 30 * coast; gr += (lg - gr) * c + 60 * coast; b += (lb - b) * c + 60 * coast;
      px[y * mapW + x] = lv_color_to_u16(lv_color_make((uint8_t)LV_MIN(r, 255.f), (uint8_t)LV_MIN(gr, 255.f), (uint8_t)LV_MIN(b, 255.f)));
    }
  }
  free(acc); acc = nullptr;
  p = WM_BPTS;
  for (int r = 0; r < WM_NBORDERS; p += WM_BORDER[r] * 2, r++)
    for (int turn = -360; turn <= 360; turn += 360) {
      const float off = turn - g.lon; float ax = 0, ay = 0;
      if (fabsf(p[0] * U + off) > halfW + 60) continue;                         // no border line is longer than 60 degrees
      for (int i = 0; i < WM_BORDER[r]; i++) {
        const float bx = cx + (p[i * 2] * U + off) * g.kx, by = cy - (p[i * 2 + 1] * U - g.lat) * g.ky;
        if (i) thin(px, ax, ay, bx, by, g.ky > 3 ? 0.8f : 0.35f);
        ax = bx; ay = by;
      }
    }
  return true;
}

// Two pictures: one is on screen while the other is painted by a low-priority task, because painting takes longer than call audio can wait.
static struct Pic { lv_image_dsc_t img; Region g; } pic[2];
static int shown = -1;                                                          // the picture on screen, -1 = none yet
static Region wanted;
static volatile uint8_t job = 0;                                                // 0 idle, 1 painting, 2 painted, 3 failed
static void work() { Pic& q = pic[shown == 0 ? 1 : 0]; job = paint((uint16_t*)q.img.data, q.g) ? 2 : 3; }
#ifdef ESP_PLATFORM
static void task(void*) { work(); vTaskDelete(nullptr); }
#endif
static void service() {                                                         // display lock held
  if (job == 1) return;
  if (job == 2) {
    shown = shown == 0 ? 1 : 0; job = 0;
    lv_image_set_src(map, &pic[shown].img); lv_obj_invalidate(map);
  }
  static uint32_t failMs = 0;
  if (job == 3) { job = 0; failMs = lv_tick_get(); }
  if (failMs && lv_tick_elaps(failMs) < 5000) return;                           // no memory just now: try again later
  failMs = 0;
  if (shown >= 0 && same(pic[shown].g, wanted)) return;
  Pic& q = pic[shown == 0 ? 1 : 0];
  if (!q.img.data) {
    q.img.data_size = (uint32_t)mapW * mapH * 2; q.img.data = (const uint8_t*)MAPALLOC(q.img.data_size);
    if (!q.img.data) return;
    q.img.header.magic = LV_IMAGE_HEADER_MAGIC; q.img.header.cf = LV_COLOR_FORMAT_RGB565;
    q.img.header.w = mapW; q.img.header.h = mapH; q.img.header.stride = mapW * 2;
  }
  q.g = wanted; job = 1;
#ifdef ESP_PLATFORM
  if (xTaskCreatePinnedToCore(task, "map", 4096, nullptr, 1, nullptr, 0) != pdPASS) job = 3;
#else
  work(); service();
#endif
}

static void project(float lat, float lon, float& x, float& y) {                 // on the picture that is on screen
  const Region& g = pic[shown].g;
  x = mapW / 2.f + wrap(lon - g.lon) * g.kx; y = mapH / 2.f - (lat - g.lat) * g.ky;
}

static void dot(lv_layer_t* layer, float cx, float cy, int r, lv_color_t c, lv_opa_t opa, int ring) {     // ring = 0: filled
  lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  if (ring) { d.bg_opa = LV_OPA_TRANSP; d.border_color = c; d.border_opa = opa; d.border_width = ring; } else { d.bg_color = c; d.bg_opa = opa; }
  const lv_area_t a = { (int32_t)cx - r, (int32_t)cy - r, (int32_t)cx + r, (int32_t)cy + r };
  lv_draw_rect(layer, &d, &a);
}

static void cbDraw(lv_event_t* e) {                                             // the path and the two marks, over the picture
  if (shown < 0) return;
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t o; lv_obj_get_coords(map, &o);
  const lv_color_t col = mk.live ? lv_color_hex(0x3DDC84) : lv_color_hex(0xFFB300), white = lv_color_white();
  const int u = LV_MAX(2, mapW / 150);                                          // 2 or 3 pixels
  if (mk.home && mk.there) {
    const int N = 96; float px = 0, py = 0;
    for (int i = 0; i <= N; i++) {
      float la, lo, x, y; callloc::pathPoint(mk.hLat, mk.hLon, mk.lat, mk.lon, (float)i / N, la, lo); project(la, lo, x, y);
      const bool in = LV_MAX(x, px) >= 0 && LV_MIN(x, px) <= mapW && LV_MAX(y, py) >= 0 && LV_MIN(y, py) <= mapH;
      if (i && in && fabsf(x - px) < 180 * pic[shown].g.kx) {                   // not across the whole map where the path passes the far side
        lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d);
        d.color = col; d.width = u; d.opa = LV_OPA_80; d.round_start = d.round_end = 1;
        d.p1.x = (lv_value_precise_t)(o.x1 + px); d.p1.y = (lv_value_precise_t)(o.y1 + py); d.p2.x = (lv_value_precise_t)(o.x1 + x); d.p2.y = (lv_value_precise_t)(o.y1 + y);
        lv_draw_line(layer, &d);
      }
      px = x; py = y;
    }
  }
  float x, y;
  if (mk.home) project(mk.hLat, mk.hLon, x, y);
  if (mk.home && x > -20 && x < mapW + 20 && y > -20 && y < mapH + 20) { dot(layer, o.x1 + x, o.y1 + y, u * 2, lv_color_hex(0x03060D), LV_OPA_COVER, 0); dot(layer, o.x1 + x, o.y1 + y, u + 1, lv_color_hex(0x28C8E6), LV_OPA_COVER, 0); }
  if (mk.there) {
    project(mk.lat, mk.lon, x, y);
    dot(layer, o.x1 + x, o.y1 + y, u * 6, col, LV_OPA_30, 0);
    dot(layer, o.x1 + x, o.y1 + y, u * 6, col, LV_OPA_COVER, LV_MAX(1, u - 1));
    dot(layer, o.x1 + x, o.y1 + y, u * 2, white, LV_OPA_COVER, 0);
    dot(layer, o.x1 + x, o.y1 + y, u * 2 - 1, lv_color_hex(0xFF3B30), LV_OPA_COVER, 0);
  }
}

static lv_obj_t* label(lv_obj_t* p, const lv_font_t* f, uint32_t c, int x, int y, int w, int lines = 1) {
  lv_obj_t* l = lv_label_create(p);
  lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
  lv_obj_set_pos(l, x, y); lv_obj_set_size(l, w, lv_font_get_line_height(f) * lines);
  lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP); lv_label_set_text(l, "");
  return l;
}
static void text(lv_obj_t* l, const char* t) { if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t); }
static void color(lv_obj_t* l, lv_color_t c) { if (!lv_color_eq(lv_obj_get_style_text_color(l, LV_PART_MAIN), c)) lv_obj_set_style_text_color(l, c, 0); }
static int widthOf(const char* t, const lv_font_t* f) { lv_point_t s; lv_text_get_size(&s, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE); return s.x; }

void create(lv_obj_t* parent, int w, int h, const Fonts& f, bool tall) {
  fonts = f;
  const int pad = w / 130, two = lv_font_get_line_height(f.text) + lv_font_get_line_height(f.small);
  mapH = h - pad * 2 - two; mapW = mapH * 360 / (WM_TOP - WM_BOT);                           // as large as the two lines under it allow ...
  if (tall) { mapW = LV_MIN(mapH * 2, w * 63 / 100); mapH = LV_MIN(mapH, mapW / 2); }
  else if (mapW > w * 59 / 100) { mapW = w * 59 / 100; mapH = mapW * (WM_TOP - WM_BOT) / 360; }   // ... and the card beside it
  for (Pic& q : pic) { free((void*)q.img.data); q = Pic(); }                    // sized for this screen
  shown = -1; job = 0; wanted = worldRegion();
  box = lv_obj_create(parent); lv_obj_remove_style_all(box);
  lv_obj_set_pos(box, 0, 0); lv_obj_set_size(box, w, h);
  lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
  map = lv_image_create(box); lv_obj_set_pos(map, pad, pad); lv_obj_set_size(map, mapW, mapH);
  lv_obj_remove_flag(map, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(map, cbDraw, LV_EVENT_DRAW_MAIN_END, nullptr);
  int y = h - pad / 2 - two;
  const int mw = widthOf(LV_SYMBOL_CLOSE " Config failed", f.text) + 4;
  lState = label(box, f.text, 0xE6EDF3, pad + 2, y, mapW - mw - pad);
  lModem = label(box, f.text, 0x3DDC84, pad + mapW - mw, y, mw); lv_obj_set_style_text_align(lModem, LV_TEXT_ALIGN_RIGHT, 0);
  y += lv_font_get_line_height(f.text);
  lLink = label(box, f.small, 0x9AA7B6, pad + 2, y, mapW); lv_label_set_long_mode(lLink, LV_LABEL_LONG_SCROLL_CIRCULAR);

  const int cx = pad * 2 + mapW, cw = w - cx - pad;                             // the card
  lv_obj_t* card = lv_obj_create(box); lv_obj_remove_style_all(card);
  lv_obj_set_pos(card, cx, pad); lv_obj_set_size(card, cw, h - pad * 2);
  lv_obj_set_style_radius(card, pad, 0); lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(card, lv_color_hex(0x14294A), 0); lv_obj_set_style_bg_grad_color(card, lv_color_hex(0x0A1428), 0); lv_obj_set_style_bg_grad_dir(card, LV_GRAD_DIR_VER, 0);
  lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  const int in = pad + 4, iw = cw - in * 2, ch = h - pad * 2;
  y = pad / 2;
  lCall = label(card, f.big, 0xFFE000, in, y, iw); y += lv_font_get_line_height(f.big);
  lCountry = label(card, f.text, 0xF4F8FF, in, y, iw); y += lv_font_get_line_height(f.text);
  lArea = label(card, f.small, 0x9AA7B6, in, y, iw); y += lv_font_get_line_height(f.small) + pad / 2;
  lDist = label(card, f.text, 0x3DDC84, in, y, iw);
  lHeard = label(card, f.small, 0x28C8E6, in, ch - pad / 2 - lv_font_get_line_height(f.small) * 2, iw, 2);
}

void show(bool on) { if (on) lv_obj_remove_flag(box, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(box, LV_OBJ_FLAG_HIDDEN); }

void update(const View& v) {
  text(lState, v.state); color(lState, v.stateCol);
  text(lModem, v.modem); color(lModem, v.modemCol);
  text(lLink, v.link); color(lLink, v.linkCol);
  text(lHeard, v.heard);
  color(lCall, v.live ? lv_color_hex(0x3DDC84) : lv_color_hex(0xFFE000));

  static char last[16] = "\x01"; static float hLat, hLon; static bool hSet, live, zoom; static char hCall[12];
  if (strcmp(last, v.call) == 0 && hLat == v.homeLat && hLon == v.homeLon && hSet == v.homeSet && live == v.live && zoom == v.zoom && strcmp(hCall, v.homeCall) == 0) { service(); return; }
  snprintf(last, sizeof last, "%s", v.call); snprintf(hCall, sizeof hCall, "%s", v.homeCall); hLat = v.homeLat; hLon = v.homeLon; hSet = v.homeSet; live = v.live; zoom = v.zoom;

  callloc::Place p = { "", "", 0, 0 };
  const bool own = v.homeSet && callloc::sameCall(v.call, v.homeCall);
  const bool known = v.call[0] && callloc::find(v.call, p);
  mk.home = v.homeSet; mk.hLat = v.homeLat; mk.hLon = v.homeLon; mk.live = v.live;
  mk.there = known && !own; mk.lat = p.lat; mk.lon = p.lon;
  const char* c = v.call[0] ? v.call : "- - -";
  const int iw = lv_obj_get_style_width(lCall, LV_PART_MAIN);
  const lv_font_t* f = widthOf(c, fonts.big) <= iw ? fonts.big : widthOf(c, fonts.mid) <= iw ? fonts.mid : fonts.text;
  if (lv_obj_get_style_text_font(lCall, LV_PART_MAIN) != f) lv_obj_set_style_text_font(lCall, f, 0);
  text(lCall, c);
  char b[48];
  text(lCountry, known ? p.country : v.call[0] ? "Location unknown" : "Nobody heard yet");
  lv_obj_set_style_text_font(lCountry, known && widthOf(p.country, fonts.text) > iw ? fonts.small : fonts.text, 0);
  text(lArea, own ? "your station" : known ? p.area : "");
  if (mk.home && mk.there) snprintf(b, sizeof b, "%.0f km   %d\xC2\xB0", callloc::distanceKm(mk.hLat, mk.hLon, mk.lat, mk.lon), callloc::bearingDeg(mk.hLat, mk.hLon, mk.lat, mk.lon));
  else b[0] = 0;
  text(lDist, b);
  wanted = v.zoom && known ? (own ? zoomRegion(v.homeLat, v.homeLon) : zoomRegion(p.lat, p.lon)) : worldRegion();
  service();
  lv_obj_invalidate(map);
}

}  // namespace worldmap
