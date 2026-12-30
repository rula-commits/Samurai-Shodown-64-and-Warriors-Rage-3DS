// Linux check build: boot the game headless with a scripted controller.
//   probe <romdir> <frames> [input script] [dump dir] [dump every]
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include "hw.h"
#include "video.h"
#include "input.h"
#include "funcs.h"
#include "games.h"
#ifdef TICKHIST
#include "trace.h"
#include <vector>
#include <algorithm>
#endif
extern "C" void w2_80001000(uint8_t*, recomp_context*);
extern "C" { __attribute__((weak)) uint64_t g_idle_skipped = 0; }
static recomp_context g_ctx;
#ifdef SS64_PCHIST
#include <cstring>
extern "C" { extern unsigned short g_v53_cs[0x100000]; extern unsigned g_v53_cs_mixed; extern unsigned g_v53_hist[0x100000], g_mcu_hist[0x10000]; }
static void dump(const char* name, const unsigned* h, int n) {
    FILE* f = fopen(name, "w");
    for (int i = 0; i < n; i++) if (h[i]) fprintf(f, "%X %u\n", i, h[i]);
    fclose(f);
}
void platform_frame(void) {
    static unsigned frame = 0;
    static const unsigned from = (unsigned)atoi(getenv("HIST_FROM")), count = (unsigned)atoi(getenv("HIST_COUNT"));
    ++frame;
    if (getenv("HIST_RAM") && frame == from + count) {      // the sound program as it is in memory now
        FILE* f = fopen("soundram.bin", "wb"); fwrite(hw_phys_words(0x60200000), 1, 0x200000, f); fclose(f);
        extern void sound_debug_state(FILE*); f = fopen("sound_state.txt", "w"); sound_debug_state(f); fclose(f);
        f = fopen("v53_cs.txt", "w"); fprintf(f, "mixed %u\n", g_v53_cs_mixed);
        for (int i = 0; i < 0x100000; i++) if (g_v53_hist[i]) fprintf(f, "%X %X %u\n", i, g_v53_cs[i], g_v53_hist[i]);
        fclose(f);
    }
    if (frame == from) { memset(g_v53_hist, 0, sizeof g_v53_hist); memset(g_mcu_hist, 0, sizeof g_mcu_hist); }
    if (frame == from + count) {
        char n[64];
        snprintf(n, sizeof n, "v53_%u.txt", from); dump(n, g_v53_hist, 0x100000);
        snprintf(n, sizeof n, "mcu_%u.txt", from); dump(n, g_mcu_hist, 0x10000);
    }
}
#else
extern bool g_video3d_half;
void platform_frame(void) {             // SS64_SKIP3D: every other step without shapes, as on the 3DS
    static const bool skip = getenv("SS64_SKIP3D") != nullptr;
    if (hw_frame_number() == 4200) {      // the moment the 3DS test makes its comparison
        extern uint64_t audio_check(void); sound_mixer_sync();
        { uint64_t h = 1469598103934665603ull; for (uint32_t i = 0; i < HW_RAM_SIZE; i += 8) { h ^= *(uint64_t*)(g_ram + i); h *= 1099511628211ull; } fprintf(stderr, "[check] memory at frame 4200: %016llX\n", (unsigned long long)h); }
        fprintf(stderr, "[check] sound at frame 4200: %016llX\n", (unsigned long long)audio_check());
    }
    g_video3d_half = skip;
    if (getenv("SS64_RAMTOP") && (hw_frame_number() % 600) == 0) {      // how much of the main memory was ever used
        uint32_t top = 0; for (uint32_t i = 0; i < HW_RAM_SIZE; i += 4) if (*(uint32_t*)(g_ram + i)) top = i;
        fprintf(stderr, "[ram] frame %u: highest used %08X\n", hw_frame_number(), top);
    }
}
#endif
int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: probe romdir frames [script] [dumpdir] [every]\n"); return 1; }
    HwConfig cfg = {};
    cfg.rom_dir = argv[1];
    cfg.max_frames = (uint32_t)atoi(argv[2]);
    cfg.ticks_per_frame = 50000;
    cfg.io_log_limit = 0;
    g_video_cfg.headless = true;
    cfg.bios_file = getenv("SS64_BIOS");
    if (argc > 3 && argv[3][0]) input_set_script(argv[3]);
    if (argc > 4) g_video_cfg.dump_dir = argv[4];
    if (argc > 5) g_video_cfg.dump_every = (uint32_t)atoi(argv[5]);
    setvbuf(stderr, nullptr, _IOLBF, 1 << 16);
#ifdef SS64_GPU3D
    { extern const char* g_art_cache; g_art_cache = getenv("SS64_ART"); }
#endif
    if (getenv("SS64_GAME")) g_game = atoi(getenv("SS64_GAME"));
    hw_init(&cfg);
#ifdef SS64_GPU3D
    { extern void gpu2d_start(void); gpu2d_start(); }
#endif
    if (getenv("SS64_SOUND_THREAD")) {
        // plain spinning: this is only to prove that the threaded sound board gives the same results
        sound_thread_start({[] {}, [] {}, [] { std::this_thread::yield(); }});
        if (getenv("SS64_SOUND_THREAD")[0] == '2') {
            sound_mixer_start({[] {}, [] {}, [] { std::this_thread::yield(); }});
            std::thread([] { for (;;) if (!sound_mixer_work()) std::this_thread::yield(); }).detach();
        }
        std::thread([] { for (;;) if (!sound_thread_work()) std::this_thread::yield(); }).detach();
    }
    if (const char* nv = getenv("SS64_NVRAM")) {          // the save memory: read at the start, written at the end
        static std::string name; name = nv;
        if (FILE* f = fopen(nv, "rb")) { if (fread(hw_phys_words(0x1F800000), 1, 0x4000, f)) {} fclose(f); }
        atexit([] { if (FILE* f = fopen(name.c_str(), "wb")) { fwrite(hw_phys_words(0x1F800000), 1, 0x4000, f); fclose(f); } });
    }
#ifdef TICKHIST
    atexit([] { std::vector<TickSite*> v; unsigned long long t = 0; for (TickSite* p = TickSite::head; p; p = p->next) { v.push_back(p); t += p->n; } std::sort(v.begin(), v.end(), [](TickSite* a, TickSite* b) { return a->n > b->n; });
        for (int i = 0; i < 40 && i < (int)v.size(); i++) fprintf(stderr, "[tick] %5.2f%% %s line %d\n", 100.0 * v[i]->n / t, v[i]->f, v[i]->l); });
#endif
    hw_boot(&g_ctx);
#ifdef SS64_BOTH
    if (g_game) w2_80001000(g_ram, &g_ctx); else
#endif
    func_80001000(g_ram, &g_ctx);
    hw_fatal("game entry point returned");
}
