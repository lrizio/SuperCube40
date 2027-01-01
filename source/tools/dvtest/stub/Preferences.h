#pragma once
#include "Arduino.h"
class Preferences {
public:
  void begin(const char*, bool = false) {}
  void end() {}
  void putString(const char*, const String&) {}
  void putString(const char*, const char*) {}
  String getString(const char*, const char* d = "") { return String(d); }
  void putBool(const char*, bool) {}
  bool getBool(const char*, bool d = false) { return d; }
  int getInt(const char*, int d = 0) { return d; }
  void putInt(const char*, int) {}
  uint32_t getUInt(const char*, uint32_t d = 0) { return d; }
  void putUInt(const char*, uint32_t) {}
  double getDouble(const char*, double d = 0) { return d; }
  void putDouble(const char*, double) {}
};
