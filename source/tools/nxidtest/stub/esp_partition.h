#pragma once
#include <stdint.h>
#include <string.h>
#define ESP_OK 0
enum { ESP_PARTITION_TYPE_DATA = 1 }; typedef int esp_partition_subtype_t;
struct esp_partition_t { uint32_t size; };
extern uint8_t* FLASH; extern esp_partition_t PART; extern int failAfter;
inline const esp_partition_t* esp_partition_find_first(int, int, const char*) { return &PART; }
inline int esp_partition_read(const esp_partition_t* p, uint32_t o, void* d, size_t n) { if (o + n > p->size) return 1; memcpy(d, FLASH + o, n); return 0; }
inline int esp_partition_erase_range(const esp_partition_t* p, uint32_t o, size_t n) { if (o + n > p->size) return 1; memset(FLASH + o, 0xFF, n); return 0; }
inline int esp_partition_write(const esp_partition_t* p, uint32_t o, const void* s, size_t n) { if (o + n > p->size || failAfter-- == 0) return 1; for (size_t i = 0; i < n; i++) FLASH[o + i] &= ((const uint8_t*)s)[i]; return 0; }
