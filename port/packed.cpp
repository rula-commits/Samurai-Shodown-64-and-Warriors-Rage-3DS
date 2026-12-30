// A small LZ77 packer in the LZ4 block layout.
#include "packed.h"
#include "hw.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#ifdef SS64_3DS
extern "C" void* linearAlloc(size_t size);
#define BIG_ALLOC linearAlloc
#else
#define BIG_ALLOC malloc
#endif
namespace {
constexpr uint32_t BLOCK = Packed::BLOCK;
int pack(const uint8_t* s, uint8_t* o) {    // returns BLOCK when it does not get smaller (then it is a plain copy)
    static uint16_t table[1024];
    memset(table, 0xff, sizeof table);
    uint8_t* const o0 = o; uint8_t* const lim = o + BLOCK - 16;
    int i = 0, lit = 0;
    auto put = [&](int from, int n, int len, int back) -> bool {
        if (o + n + n / 255 + len / 255 + 8 > lim) return false;
        uint8_t* tok = o++; *tok = (uint8_t)((n < 15 ? n : 15) << 4);
        if (n >= 15) { int r = n - 15; for (; r >= 255; r -= 255) *o++ = 255; *o++ = (uint8_t)r; }
        memcpy(o, s + from, n); o += n;
        if (len) {
            *o++ = (uint8_t)back; *o++ = (uint8_t)(back >> 8);
            int m = len - 4; *tok |= m < 15 ? m : 15;
            if (m >= 15) { m -= 15; for (; m >= 255; m -= 255) *o++ = 255; *o++ = (uint8_t)m; }
        }
        return true;
    };
    while (i + 12 < (int)BLOCK) {
        uint32_t w; memcpy(&w, s + i, 4);
        const uint32_t h = (w * 2654435761u) >> 22;
        const int c = table[h]; table[h] = (uint16_t)i;
        uint32_t w2 = ~w; if (c != 0xffff) memcpy(&w2, s + c, 4);
        if (w2 != w) { i++; continue; }
        int len = 4; while (i + len < (int)BLOCK - 5 && s[c + len] == s[i + len]) len++;
        if (!put(lit, i - lit, len, i - c)) goto plain;
        i += len; lit = i;
    }
    if (!put(lit, BLOCK - lit, 0, 0)) goto plain;
    return (int)(o - o0);
plain:
    memcpy(o0, s, BLOCK); return BLOCK;
}
void unpack(const uint8_t* s, int n, uint8_t* o) {
    if (n == (int)BLOCK) { memcpy(o, s, BLOCK); return; }
    const uint8_t* const e = s + n; uint8_t* const oe = o + BLOCK;
    while (s < e) {
        const int tok = *s++; int l = tok >> 4;
        if (l == 15) { int b; do { b = *s++; l += b; } while (b == 255); }
        if (o + l > oe || s + l > e) return;
        memcpy(o, s, l); o += l; s += l;
        if (s >= e) return;
        const int back = s[0] | s[1] << 8; s += 2;
        int m = (tok & 15) + 4; if (m == 19) { int b; do { b = *s++; m += b; } while (b == 255); }
        if (o + m > oe) return;
        const uint8_t* f = o - back;
        if (back >= m) { memcpy(o, f, m); o += m; }
        else if (back == 1) { memset(o, *f, m); o += m; }
        else while (m--) *o++ = *f++;
    }
}
constexpr uint32_t MAGIC = 0x32445331;       // "1SD2"
}
void Packed::begin(uint32_t n, int recent) {
    if (!at) {
        blocks = n; slots = recent;
        at = (uint32_t*)calloc(n, 4); len = (uint16_t*)calloc(n, 2); where = (int16_t*)malloc(n * 2);
        slot = (uint8_t*)malloc((size_t)recent * BLOCK); slot_block = (int*)malloc(recent * sizeof(int)); ref = (uint8_t*)calloc(recent, 1);
        if (!at || !len || !where || !slot || !slot_block || !ref) hw_fatal("no memory for packed data");
    }
    for (int i = 0; i < slots; i++) slot_block[i] = -1;
    memset(where, 0xff, n * 2);
    chunks = 0; used = CHUNK; total = 0;
}
void Packed::reserve(int n) { for (int i = 0; i < n; i++) if (!chunk[i]) chunk[i] = (uint8_t*)(ordinary ? malloc(CHUNK) : BIG_ALLOC(CHUNK)); }
void Packed::add(uint32_t b, const uint8_t* data) {
    static uint8_t tmp[BLOCK + 64];
    const int n = pack(data, tmp);
    if (used + n > CHUNK) {
        if (chunks == 128 || (!chunk[chunks] && !(chunk[chunks] = (uint8_t*)(ordinary ? malloc(CHUNK) : BIG_ALLOC(CHUNK))))) hw_fatal("no memory for packed data (%u MB so far)", chunks);
        chunks++; used = 0;
    }
    memcpy(chunk[chunks - 1] + used, tmp, n);
    at[b] = (chunks - 1) << 20 | used; len[b] = (uint16_t)n; used += n; total += n;
}
bool Packed::load(const char* name) {
    FILE* f = name ? fopen(name, "rb") : nullptr;
    if (!f) return false;
    uint32_t h[4] = {}; bool ok = fread(h, 4, 4, f) == 4 && h[0] == MAGIC && h[1] == blocks && h[2] && h[2] <= 128 && h[3] <= CHUNK;
    ok = ok && fread(at, 4, blocks, f) == blocks && fread(len, 2, blocks, f) == blocks;
    uint32_t sum = 0, want = 0;
    for (uint32_t c = 0; ok && c < h[2]; c++) {
        if (!chunk[c] && !(chunk[c] = (uint8_t*)(ordinary ? malloc(CHUNK) : BIG_ALLOC(CHUNK)))) hw_fatal("no memory for packed data (%u MB so far)", c);
        ok = fread(chunk[c], 1, CHUNK, f) == CHUNK;
        for (uint32_t i = 0; ok && i < CHUNK / 4; i++) sum = (sum << 5 | sum >> 27) ^ ((uint32_t*)chunk[c])[i];
    }
    ok = ok && fread(&want, 4, 1, f) == 1 && want == sum;
    for (uint32_t b = 0; ok && b < blocks; b++) ok = len[b] && len[b] <= BLOCK && (at[b] >> 20) < h[2] && (at[b] & (CHUNK - 1)) + len[b] <= CHUNK;
    fclose(f);
    if (ok) { chunks = h[2]; used = h[3]; }
    return ok;
}
void Packed::save(const char* name) const {
    if (!name) return;
    const std::string tmp = std::string(name) + ".new";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    const uint32_t h[4] = {MAGIC, blocks, chunks, used};
    bool ok = fwrite(h, 4, 4, f) == 4 && fwrite(at, 4, blocks, f) == blocks && fwrite(len, 2, blocks, f) == blocks;
    uint32_t sum = 0;
    for (uint32_t c = 0; ok && c < chunks; c++) {
        for (uint32_t i = 0; i < CHUNK / 4; i++) sum = (sum << 5 | sum >> 27) ^ ((uint32_t*)chunk[c])[i];
        ok = fwrite(chunk[c], 1, CHUNK, f) == CHUNK;
    }
    ok = ok && fwrite(&sum, 4, 1, f) == 1;
    ok = fclose(f) == 0 && ok;
    remove(name);
    if (!ok || rename(tmp.c_str(), name)) remove(tmp.c_str());
}
const uint8_t* Packed::fetch(uint32_t b) {
    while (ref[hand]) { ref[hand] = 0; hand = (hand + 1) % slots; }
    const int s = hand; hand = (hand + 1) % slots;
    if (slot_block[s] >= 0) where[slot_block[s]] = -1;
    slot_block[s] = (int)b; where[b] = (int16_t)s; ref[s] = 1;
    unpack(chunk[at[b] >> 20] + (at[b] & (CHUNK - 1)), len[b], slot + s * BLOCK);
    return slot + s * BLOCK;
}
