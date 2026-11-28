#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define AL_BOOT_MAGIC 0x414C4231u
#define AL_BOOTCTL_ADDR 0xFE0000u
#define AL_BOOT_PROTOCOL_TAG "_LAUNCHER_BOOT_V1"
#define AL_BOOT_MARKER "MMD" AL_BOOT_PROTOCOL_TAG
typedef struct { uint32_t magic, slot, invertedSlot, crc; } ALBootRequest;
static inline uint32_t al_crc32(const void *data, size_t size) {
  const uint8_t *p=(const uint8_t*)data; uint32_t crc=0xffffffffu;
  while(size--) { crc^=*p++; for(unsigned i=0;i<8;i++) crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u); }
  return ~crc;
}
// An application-only update can leave an rc1 bootloader in flash. Recognize its
// complete 21-byte marker by the shared tag and its original full-string CRC32.
#define AL_LEGACY_MARKER_LEN (4 + sizeof(AL_BOOT_PROTOCOL_TAG) - 1)
static inline int al_has_boot_marker(const uint8_t *data, size_t size) {
  for (size_t i = 0; i + sizeof(AL_BOOT_MARKER) - 1 <= size; ++i) {
    if (memcmp(data + i, AL_BOOT_MARKER, sizeof(AL_BOOT_MARKER) - 1) == 0) return 1;
    if (i + AL_LEGACY_MARKER_LEN <= size &&
        memcmp(data + i + 4, AL_BOOT_PROTOCOL_TAG, sizeof(AL_BOOT_PROTOCOL_TAG) - 1) == 0 &&
        al_crc32(data + i, AL_LEGACY_MARKER_LEN) == 0xd3e32874u) return 1;
  }
  return 0;
}
static inline int al_valid_request(const ALBootRequest *r) {
  return r->magic==AL_BOOT_MAGIC && r->slot<2 && r->invertedSlot==~r->slot && r->crc==al_crc32(r,12);
}
