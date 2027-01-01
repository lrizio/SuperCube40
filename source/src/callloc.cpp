#include "callloc.h"
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include "world_places.h"

namespace callloc {

static const float RAD = 0.017453293f;

static const WmPlace* byPrefix(const char* call) {                              // the longest prefix that matches
  char k[7];
  for (int n = (int)strnlen(call, 6); n > 0; n--) {
    memcpy(k, call, n); k[n] = 0;
    int lo = 0, hi = WM_NPREFIX - 1;
    while (lo <= hi) {
      const int mid = (lo + hi) / 2, c = strcmp(WM_PREFIXES[mid].p, k);
      if (!c) return &WM_PLACES[WM_PREFIXES[mid].place];
      if (c < 0) lo = mid + 1; else hi = mid - 1;
    }
  }
  return nullptr;
}

static int areaDigit(const char* s) {                                           // VK3EI 3, 7K1ABC 1, W1AW 1; -1 = none
  if (isdigit((unsigned char)*s)) s++;
  if (!isalpha((unsigned char)*s)) return -1;
  while (isalpha((unsigned char)*s)) s++;
  return isdigit((unsigned char)*s) ? *s - '0' : -1;
}
static bool fullCall(const char* s) {                                           // letters after the area number: a complete callsign, not a bare prefix
  const int n = (int)strlen(s);
  if (n < 3 || !isalpha((unsigned char)s[n - 1])) return false;
  for (int i = 1; i < n; i++) if (isdigit((unsigned char)s[i])) return true;
  return false;
}
static bool barePrefix(const char* s) {                                         // a prefix with its number, such as VE3 or 9A1. "R2" is one too
  const int n = (int)strlen(s);
  if (n < 2 || n > 4 || !isdigit((unsigned char)s[n - 1])) return false;
  for (int i = 0; i < n; i++) if (isalpha((unsigned char)s[i])) return true;
  return false;
}

// The country part (first three digits) of a 7-digit DMR ID, as a callsign prefix
struct Mcc { uint16_t mcc; char pre[4]; };
static const Mcc MCCS[] = {
  {202,"SV"},{204,"PA"},{206,"ON"},{208,"F"},{213,"C3"},{214,"EA"},{216,"HA"},{218,"E7"},{219,"9A"},{220,"YU"},{222,"I"},{226,"YO"},{228,"HB"},{230,"OK"},
  {231,"OM"},{232,"OE"},{234,"G"},{235,"G"},{238,"OZ"},{240,"SM"},{242,"LA"},{244,"OH"},{246,"LY"},{247,"YL"},{248,"ES"},{250,"UA"},{255,"UR"},{257,"EU"},
  {259,"ER"},{260,"SP"},{262,"DL"},{263,"DL"},{268,"CT"},{270,"LX"},{272,"EI"},{274,"TF"},{276,"ZA"},{278,"9H"},{280,"5B"},{282,"4L"},{283,"EK"},{284,"LZ"},
  {286,"TA"},{293,"S5"},{294,"Z3"},{295,"HB0"},{297,"4O"},{302,"VE"},{310,"K"},{311,"K"},{312,"K"},{313,"K"},{314,"K"},{315,"K"},{316,"K"},{317,"K"},
  {334,"XE"},{404,"VU"},{405,"VU"},{413,"4S"},{424,"A6"},{425,"4X"},{427,"A7"},{440,"JA"},{441,"JA"},{450,"HL"},{452,"3W"},{454,"VR"},{455,"XX9"},{460,"BY"},
  {466,"BV"},{502,"9M2"},{505,"VK"},{510,"YB"},{515,"DU"},{520,"HS"},{525,"9V"},{530,"ZL"},{655,"ZS"},{704,"TG"},{706,"YS"},{708,"HR"},{710,"YN"},{712,"TI"},
  {714,"HP"},{716,"OA"},{722,"LU"},{724,"PY"},{730,"CE"},{732,"HK"},{734,"YV"},{736,"CP"},{740,"HC"},{744,"ZP"},{748,"CX"},
};

// upper case, up to the first character that is not part of a callsign (a module letter, "-ROB" and so on), "/" kept
static void clean(const char* in, char* out, size_t n) {
  while (*in == ' ') in++;
  size_t k = 0;
  for (; k + 1 < n && (isalnum((unsigned char)*in) || *in == '/'); in++) out[k++] = (char)toupper((unsigned char)*in);
  out[k] = 0;
}

bool find(const char* call, Place& out) {
  char c[16]; clean(call, c, sizeof c);
  const size_t len = strlen(c);
  if (strspn(c, "0123456789") == len) {                                         // only a number: a DMR ID
    if (len != 7) return false;
    const int mcc = atoi(c) / 10000;
    for (const Mcc& m : MCCS) if (m.mcc == mcc) {
      const WmPlace* p = byPrefix(m.pre); if (!p) return false;
      out = { p->name, "", p->lat, p->lon }; return true;
    }
    return false;
  }
  char* where = c; int digit = -1;                                              // the part that says where the station is
  if (char* sl = strchr(c, '/')) {
    *sl++ = 0; if (char* s2 = strchr(sl, '/')) *s2 = 0;
    if (!fullCall(c)) { if (byPrefix(c) && *sl) {} else return false; }          // VK9/K1ABC: the first part
    else if (isdigit((unsigned char)sl[0]) && !sl[1]) digit = sl[0] - '0';       // VK3EI/2
    else if (barePrefix(sl) && byPrefix(sl)) where = sl;                         // K1ABC/VE3
    // anything else (/P, /M, a name) does not move the station
  } else if (!fullCall(c)) return false;                                        // "ECHO", "PARROT", "TG 505" ...
  const WmPlace* p = byPrefix(where);
  if (!p) return false;
  out = { p->name, p->area, p->lat, p->lon };
  if (p->set) {
    if (digit < 0) digit = areaDigit(where);
    if (digit >= 0) { const WmArea& a = WM_AREAS[p->set - 1][digit]; if (a.name) { out.area = a.name; out.lat = a.lat; out.lon = a.lon; } }
  }
  return true;
}

bool sameCall(const char* heard, const char* own) {
  char a[16], b[16]; clean(heard, a, sizeof a); clean(own, b, sizeof b);
  if (char* s = strchr(a, '/')) { if (s[1] && (s[2] || isdigit((unsigned char)s[1]))) return false; *s = 0; }      // only /P, /M and the like are still "at home"
  return a[0] && strcmp(a, b) == 0;
}

float distanceKm(float la1, float lo1, float la2, float lo2) {
  const float a = sinf((la2 - la1) * RAD / 2), b = sinf((lo2 - lo1) * RAD / 2);
  return 12742.f * asinf(fminf(1.f, sqrtf(a * a + cosf(la1 * RAD) * cosf(la2 * RAD) * b * b)));
}
int bearingDeg(float la1, float lo1, float la2, float lo2) {
  const float d = (lo2 - lo1) * RAD, p1 = la1 * RAD, p2 = la2 * RAD;
  return ((int)lroundf(atan2f(sinf(d) * cosf(p2), cosf(p1) * sinf(p2) - sinf(p1) * cosf(p2) * cosf(d)) / RAD) + 360) % 360;
}
void pathPoint(float la1, float lo1, float la2, float lo2, float t, float& lat, float& lon) {
  const float w = distanceKm(la1, lo1, la2, lo2) / 6371.f, s = sinf(w);
  if (fabsf(s) < 1e-4f) { lat = t < 0.5f ? la1 : la2; lon = t < 0.5f ? lo1 : lo2; return; }
  const float a = sinf((1 - t) * w) / s, b = sinf(t * w) / s, c1 = cosf(la1 * RAD), c2 = cosf(la2 * RAD);
  const float x = a * c1 * cosf(lo1 * RAD) + b * c2 * cosf(lo2 * RAD), y = a * c1 * sinf(lo1 * RAD) + b * c2 * sinf(lo2 * RAD), z = a * sinf(la1 * RAD) + b * sinf(la2 * RAD);
  lat = atan2f(z, sqrtf(x * x + y * y)) / RAD; lon = atan2f(y, x) / RAD;
}

}  // namespace callloc
