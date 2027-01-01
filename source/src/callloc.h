// Where is a caller? The digital voice modes do not send a position, so the place comes from the callsign: the country from its prefix, and for
// big countries (Australia, USA, Canada, Japan, China, New Zealand) the call area, shown at that area's main city. A DMR ID with no callsign gives the
// country only. No Arduino code in here, so it can be tested on a PC.
#pragma once
#include <stddef.h>

namespace callloc {
struct Place { const char* country; const char* area; float lat, lon; };      // area: "" if only the country is known
bool find(const char* call, Place& out);                                       // false: not a callsign, or an unknown prefix
bool sameCall(const char* heard, const char* own);                             // "VK3EI B", "VK3EI-7" and "VK3EI/P" are all VK3EI
float distanceKm(float lat1, float lon1, float lat2, float lon2);
int   bearingDeg(float lat1, float lon1, float lat2, float lon2);              // short path, 0 .. 359
void  pathPoint(float lat1, float lon1, float lat2, float lon2, float t, float& lat, float& lon);   // t = 0 .. 1 along the great circle
}
