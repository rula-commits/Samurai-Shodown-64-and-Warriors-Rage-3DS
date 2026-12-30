/* Fast instruction and cache profile for run.py (the callbacks run as native code).
 * ARM11 MPCore level 1: 16 KB, 4-way, 32-byte lines (code and data apart).
 * New 3DS level 2: 2 MB, 8-way, 32-byte lines. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unicorn/unicorn.h>
#define BASE 0x100000u
#define SLOTS (8u << 18)            /* 8 MB of code, one slot per instruction */
static uint64_t count[SLOTS], imiss[SLOTS], dmiss[SLOTS], l2miss[SLOTS];
static uint32_t bytes[SLOTS], cur;
typedef struct { uint32_t tag[4]; uint32_t age[4]; } Set4;
typedef struct { uint32_t tag[8]; uint32_t age[8]; } Set8;
static Set4 ic[128], dc[128];
static Set8 l2[8192];
static uint32_t stamp;
static int hit4(Set4 *s, uint32_t line) {
    int old = 0;
    for (int i = 0; i < 4; i++) {
        if (s->tag[i] == line) { s->age[i] = ++stamp; return 1; }
        if (s->age[i] < s->age[old]) old = i;
    }
    s->tag[old] = line; s->age[old] = ++stamp; return 0;
}
static int hit8(uint32_t line) {
    Set8 *s = &l2[line & 8191]; int old = 0;
    for (int i = 0; i < 8; i++) {
        if (s->tag[i] == line) { s->age[i] = ++stamp; return 1; }
        if (s->age[i] < s->age[old]) old = i;
    }
    s->tag[old] = line; s->age[old] = ++stamp; return 0;
}
void prof_block(uc_engine *uc, uint64_t address, uint32_t size, void *user) {
    uint32_t i = ((uint32_t)address - BASE) >> 2;
    if (i >= SLOTS) return;
    cur = i; count[i]++; bytes[i] = size;
    for (uint32_t line = (uint32_t)address >> 5; line <= ((uint32_t)address + size - 1) >> 5; line++)
        if (!hit4(&ic[line & 127], line)) { imiss[i]++; if (!hit8(line)) l2miss[i]++; }
}
void prof_mem(uc_engine *uc, int type, uint64_t address, int size, int64_t value, void *user) {
    uint32_t line = (uint32_t)address >> 5;
    if (!hit4(&dc[line & 127], line)) { dmiss[cur]++; if (!hit8(line)) l2miss[cur]++; }
}
void prof_reset(void) {
    memset(count, 0, sizeof count); memset(imiss, 0, sizeof imiss);
    memset(dmiss, 0, sizeof dmiss); memset(l2miss, 0, sizeof l2miss);
}
void prof_write(const char *path) {
    FILE *f = fopen(path, "w");
    for (uint32_t i = 0; i < SLOTS; i++)
        if (count[i]) fprintf(f, "%X %u %llu %llu %llu %llu\n", BASE + i * 4, bytes[i], (unsigned long long)count[i],
                              (unsigned long long)imiss[i], (unsigned long long)dmiss[i], (unsigned long long)l2miss[i]);
    fclose(f);
}
