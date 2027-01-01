#include "screen.h"
#include <Preferences.h>
#include "hw/display.h"
#include "logtee.h"            // LAST include: from here on Serial is the logging tee (browser log viewer)

namespace screen {

static Preferences prefs;
static int dayPct = 100, dimPct = 20, nightPct = 5, idle = 0;
static bool nightMode = false;
static int shown = -1;
static bool alertEnabled = true; static uint32_t alertUntil = 0;
static uint32_t lastCheck = 0;

static int clampPct(int p) { return p < 1 ? 1 : p > 100 ? 100 : p; }

void begin() {
  prefs.begin("screen", false);
  dayPct = clampPct(prefs.getUChar("day2", 100)); dimPct = clampPct(prefs.getUChar("dim", 20)); nightPct = clampPct(prefs.getUChar("night", 5));
  idle = prefs.getUShort("idle", 0); nightMode = false;   /* night mode never survives a reboot: it pins the backlight at the night level */ alertEnabled = prefs.getBool("alert", true);
}

int day() { return dayPct; }
int dim() { return dimPct; }
int night() { return nightPct; }
int idleS() { return idle; }
bool nightOn() { return nightMode; }
void setDay(int p) { dayPct = clampPct(p); prefs.putUChar("day2", dayPct); shown = -1; }
void setDim(int p) { dimPct = clampPct(p); prefs.putUChar("dim", dimPct); shown = -1; }
void setNight(int p) { nightPct = clampPct(p); prefs.putUChar("night", nightPct); shown = -1; }
void setIdleS(int s) { idle = s < 0 ? 0 : s; prefs.putUShort("idle", (uint16_t)idle); }
void setNightOn(bool on) { nightMode = on; shown = -1; Serial.printf("[screen] night mode %s\n", on ? "ON" : "OFF"); }
bool alertOn() { return alertEnabled; }
void setAlertOn(bool on) { alertEnabled = on; prefs.putBool("alert", on); }
void alert(uint32_t now) { if (alertEnabled) alertUntil = now + 8000; }
int nextIdle(int c) { return c < 30 ? 30 : c < 60 ? 60 : c < 300 ? 300 : c < 600 ? 600 : 0; }

void service(uint32_t now) {
  if (now - lastCheck < 200) return;
  lastCheck = now;
  int target = dayPct;
  if (nightMode) target = nightPct;
  else if (idle > 0 && displayInactiveMs() > (uint32_t)idle * 1000UL) target = dimPct;
  if (alertEnabled && alertUntil && (int32_t)(alertUntil - now) > 0) {              // a call: bright enough to read (a gentler level in night mode)
    const int lvl = nightMode ? (nightPct > 30 ? nightPct : (dayPct < 30 ? dayPct : 30)) : dayPct;
    if (lvl > target) target = lvl;
  }
  if (target != shown) { shown = target; Serial.printf("[screen] target %d%% (day %d dim %d night %d idle %d nightOn %d)\n", target, dayPct, dimPct, nightPct, idle, (int)nightMode); displayBrightness(target); }
}

}  // namespace screen
