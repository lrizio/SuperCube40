#pragma once
#include <string>
#include "Arduino.h"
class HTTPClient { public: std::string body; int size; int getSize() { return size; }
  int writeToStream(Stream* s) { for (size_t i = 0; i < body.size(); i += 1436) s->write((const uint8_t*)body.data() + i, std::min<size_t>(1436, body.size() - i)); return body.size(); } };
