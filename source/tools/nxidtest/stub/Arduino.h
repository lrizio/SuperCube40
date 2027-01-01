#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct Stream { virtual ~Stream() {} virtual size_t write(uint8_t) = 0; virtual size_t write(const uint8_t* b, size_t l) = 0; virtual int available() = 0; virtual int read() = 0; virtual int peek() = 0; };
struct Ser { template <class... A> void printf(const char* f, A... a) { ::printf(f, a...); } void println(const char* s) { puts(s); } };
extern Ser Serial;
inline void vTaskDelay(int) {}
