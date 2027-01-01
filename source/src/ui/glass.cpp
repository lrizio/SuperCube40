#include "glass.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <src/misc/cache/instance/lv_image_cache.h>
#include "logtee.h"            // LAST include: from here on Serial is the logging tee (browser log viewer)

namespace glass {

struct Entry { uint16_t w, h; uint32_t rgb, used; lv_image_dsc_t img; };
static const int    MAXFACES = 96;
static const size_t BUDGET   = 2000 * 1024;     // PSRAM for all the pictures together (about 4 MB is free without them)
static const uint32_t KEEPMS = 3000;            // a face drawn this recently may still be waiting to be rendered: never dropped
static Entry* cache[MAXFACES];
static int nCache = 0;
static size_t held = 0;

struct V { float r, g, b; };
static inline V mixv(V c, V d, float t) { return { c.r + (d.r - c.r) * t, c.g + (d.g - c.g) * t, c.b + (d.b - c.b) * t }; }
static inline V scale(V c, float k) { return { c.r * k, c.g * k, c.b * k }; }
static inline V lift(V c, float k) { return { fminf(c.r + k, 255.f), fminf(c.g + k, 255.f), fminf(c.b + k, 255.f) }; }
static inline float smooth(float a, float b, float x) { float t = (x - a) / (b - a); t = t < 0 ? 0 : t > 1 ? 1 : t; return t * t * (3 - 2 * t); }
static inline float sqf(float v) { return v * v; }


int radius(int w, int h) { return (int)fminf(fminf(h * 0.22f, w / 2.f), h / 2.f); }

// Glossy button face, same look as the IC-705 display (IcomDisplayDirect glass.cpp): white outline, thin dark ring, body
// shaded light (top) to dark (bottom), faint glass sheen over the upper half and two small specular marks at the upper left.
// RGB565 with ordered dithering (smooth shades band badly in 16 bits without it), followed by an 8-bit alpha plane.
static bool render(uint16_t* px, uint8_t* alpha, int w, int h, uint32_t rgb) {
  static const uint8_t BAYER[4][4] = { {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5} };
  const V base = { (float)((rgb >> 16) & 255), (float)((rgb >> 8) & 255), (float)(rgb & 255) };
  const V top = lift(scale(base, 1.16f), 6), bot = scale(base, 0.60f), ringc = scale(base, 0.26f), white = { 244, 247, 250 };
  const float r = radius(w, h), ow = fminf(1.7f, fmaxf(1.0f, h * 0.0225f)), ih = 1.f / h;
  const float hl = h * 0.40f;
  const float gx = hl * 0.95f, gy = h * 0.19f, grx = fmaxf(4.f, hl * 0.42f), gry = fmaxf(2.f, h * 0.055f);
  const float dx = gx + grx * 1.9f, dry = fmaxf(1.5f, h * 0.035f), drx = fmaxf(2.f, hl * 0.14f);
  for (int j = 0; j < h; j++) {
    const float y = j + 0.5f, v = y * ih;
    const float qy = fabsf(y - h * 0.5f) - (h * 0.5f - r);
    const V body = mixv(top, bot, smooth(0.02f, 0.98f, v));
    for (int i = 0; i < w; i++) {
      const float x = i + 0.5f;
      const float qx = fabsf(x - w * 0.5f) - (w * 0.5f - r);
      const float d = ((qx > 0 && qy > 0) ? sqrtf(qx * qx + qy * qy) : fmaxf(qx, qy)) - r;   // signed distance, negative inside
      const float ins = -d;
      float a = 0.5f - d; a = a < 0 ? 0 : a > 1 ? 1 : a;
      alpha[j * w + i] = (uint8_t)(a * 255 + 0.5f);
      if (a <= 0) { px[j * w + i] = 0; continue; }
      V c = body;
      if (ins > ow) {
        const float k = ins - ow;
        c = mixv(c, ringc, 1 - smooth(1.0f, 2.4f, k));                                          // thin dark ring inside the outline
        const float edgeHold = smooth(2.0f, 6.0f, k);
        c = scale(c, 1 - 0.20f * (1 - edgeHold) * smooth(0.55f, 0.95f, v));
        c = lift(c, 14.f * (1 - smooth(2.0f, 7.0f, k)) * (1 - smooth(0.10f, 0.45f, v)) * smooth(0.8f, 2.2f, k));
        const float side = smooth(hl * 0.35f, hl * 1.3f, x) * (1 - smooth(w - hl * 1.3f, w - hl * 0.35f, x));
        const float sheen = (1 - smooth(0.30f, 0.52f, v)) * smooth(2.5f, 6.0f, k) * side;
        c = mixv(c, white, sheen * 0.15f * (1 - 0.5f * smooth(0.0f, 0.3f, v)));
        const float q1 = sqf((x - gx) / grx) + sqf((y - gy) / gry), q2 = sqf((x - dx) / drx) + sqf((y - gy) / dry);
        c = mixv(c, white, (1 - smooth(0.55f, 1.0f, q1)) * 0.60f);                              // specular marks
        c = mixv(c, white, (1 - smooth(0.55f, 1.0f, q2)) * 0.50f);
      } else {
        c = white;                                                                              // outline
      }
      const float t = BAYER[j & 3][i & 3] * (1.f / 16) + (0.5f - 0.47f);                        // + 0.5: the cast below rounds
      int R = (int)(c.r * (31.f / 255) + t), G = (int)(c.g * (63.f / 255) + t), B = (int)(c.b * (31.f / 255) + t);
      R = R > 31 ? 31 : R; G = G > 63 ? 63 : G; B = B > 31 ? 31 : B;
      px[j * w + i] = (uint16_t)((R << 11) | (G << 5) | B);
    }
  }
  return true;
}

// drop the least recently drawn face; false if every face is too recent to touch
static bool dropOldest(uint32_t now) {
  int old = -1;
  for (int k = 0; k < nCache; k++)
    if (now - cache[k]->used >= KEEPMS && (old < 0 || now - cache[k]->used > now - cache[old]->used)) old = k;
  if (old < 0) return false;
  Entry* e = cache[old];
  lv_image_cache_drop(&e->img);
  held -= e->img.data_size;
  free((void*)e->img.data); free(e);
  cache[old] = cache[--nCache];
  return true;
}

const lv_image_dsc_t* face(int w, int h, uint32_t rgb) {
  if (w < 4 || h < 4) return nullptr;
  const uint32_t now = millis();
  for (int k = 0; k < nCache; k++) {
    Entry& e = *cache[k];
    if (e.w == w && e.h == h && e.rgb == rgb) { e.used = now; return &e.img; }
  }
  const size_t bytes = (size_t)w * h * 3;
  while (nCache >= MAXFACES || held + bytes > BUDGET)
    if (!dropOldest(now)) { if (nCache >= MAXFACES) return nullptr; break; }               // everything is on screen: go over the budget
  Entry* e = (Entry*)heap_caps_calloc(1, sizeof(Entry), MALLOC_CAP_SPIRAM);
  uint8_t* data = (uint8_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  if (!e || !data || !render((uint16_t*)data, data + (size_t)w * h * 2, w, h, rgb)) { free(e); free(data); return nullptr; }
  e->w = w; e->h = h; e->rgb = rgb; e->used = now;
  e->img.header.magic = LV_IMAGE_HEADER_MAGIC; e->img.header.cf = LV_COLOR_FORMAT_RGB565A8;
  e->img.header.w = w; e->img.header.h = h; e->img.header.stride = w * 2;
  e->img.data_size = bytes; e->img.data = data;
  cache[nCache++] = e; held += bytes;
  Serial.printf("[ui] glass face %dx%d #%06lX: %lu ms (%d kept, %u KB)\n", w, h, (unsigned long)rgb, (unsigned long)(millis() - now), nCache, (unsigned)(held / 1024));
  return &e->img;
}

}  // namespace glass
