#pragma once
#include <stdint.h>
#include <stddef.h>
inline uint32_t esp_crc32_le(uint32_t c, const uint8_t* b, size_t n) { c = ~c; while (n--) { c ^= *b++; for (int k = 0; k < 8; k++) c = c & 1 ? (c >> 1) ^ 0xEDB88320u : c >> 1; } return ~c; }
