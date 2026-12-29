// ps5-mod-kit: small inline memory read/write helpers (GPL-3.0-or-later).
// Included by ps5-mod-kit / bg3-ps5-camera users to read/write game memory at known offsets.
#pragma once
#include <stdint.h>
#include <string.h>

static inline int valid_entity_handle(uint64_t h) { return h != 0 && (h >> 0x36) <= 0x40ULL; }
static inline uint64_t rd64(uint64_t addr) { uint64_t v; memcpy(&v, (const void *)addr, 8); return v; }
static inline void wr64(uint64_t addr, uint64_t v) { memcpy((void *)addr, &v, 8); }
static inline float rdf(uint64_t addr) { float v; memcpy(&v, (const void *)addr, 4); return v; }
static inline uint32_t rdu32(uint64_t addr) { uint32_t v; memcpy(&v, (const void *)addr, 4); return v; }
static inline void wrf(uint64_t addr, float v) { memcpy((void *)addr, &v, 4); }
static inline uint8_t rd8(uint64_t addr) { uint8_t v; memcpy(&v, (const void *)addr, 1); return v; }
static inline uint16_t rdu16(uint64_t addr) { uint16_t v; memcpy(&v, (const void *)addr, 2); return v; }
static inline void wr8(uint64_t addr, uint8_t v) { memcpy((void *)addr, &v, 1); }
static inline void wr32v(uint64_t addr, uint32_t v) { memcpy((void *)addr, &v, 4); }
static inline void rdvec3(uint64_t addr, float *o) { memcpy(o, (const void *)addr, 12); }
static inline void wrvec3(uint64_t addr, const float *v) { memcpy((void *)addr, v, 12); }
