// Big read-only data kept packed in memory, in blocks of 4 KB; the ones used last stay unpacked (packed.cpp).
#pragma once
#include <cstdint>
struct Packed {
    static constexpr uint32_t BLOCK = 4096, CHUNK = 1 << 20;
    uint32_t blocks = 0, chunks = 0, used = CHUNK, total = 0;
    bool ordinary = false;                                  // 3DS: in ordinary memory, not in the chip's
    void begin(uint32_t n, int recent);                     // n blocks; how many to keep unpacked
    void reserve(int megabytes);                            // take the room before big temporary files leave gaps in memory
    void add(uint32_t block, const uint8_t* data);
    bool load(const char* file);                            // begin() first
    void save(const char* file) const;
    const uint8_t* block(uint32_t b) { const int s = where[b]; if (s >= 0) { ref[s] = 1; return slot + s * BLOCK; } return fetch(b); }
private:
    const uint8_t* fetch(uint32_t b);
    uint32_t* at = nullptr;                                 // where each block is: chunk << 20 | offset
    uint16_t* len = nullptr; int16_t* where = nullptr;
    uint8_t* chunk[128] = {}; uint8_t* slot = nullptr; int* slot_block = nullptr; uint8_t* ref = nullptr; int slots = 0, hand = 0;
};
