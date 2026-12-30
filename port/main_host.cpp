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
#ifdef SS64_GPU3D
#include "practice.h"
#include "drills.h"
#include "moves_screen.h"
#include <vector>
#include "practice_screen.h"
#include <cstring>
// SS64_DRILLS=first-last[:way]: the program does these moves one after the other and says whether the check saw them and what hit
static struct { int at, last, way, wait, t0, hits0, hp_low, id; bool seen, on; } s_dt;
static std::vector<PastInput> s_dt_in; static size_t s_dt_at;
static void drill_test_input(bool me[10]) {
    int st, b; practice_read(&st, &b);
    auto say = [&] { printf("[drill] %d %s: %s, %d hits, frames %d-%u\n", s_dt.at, g_drills[s_dt.at].name, s_dt.seen ? "seen" : "NOT SEEN", g_practice_hits - s_dt.hits0, s_dt.t0, hw_frame_number()); for (auto& p : g_drills[s_dt.at].parts) printf("     %s\n", p.in); };
    for (int i = 0; i < 10; i++) me[i] = false;
    if (!s_dt.on) { static int calm; if (++calm < 260) return; s_dt.on = true; const char* e = getenv("SS64_DRILLS"); sscanf(e, "%d-%d:%d", &s_dt.at, &s_dt.last, &s_dt.way); drills_choose(list_for_player1()); printf("[drill] fighter %02X %s, %d moves\n", list_for_player1(), moves_name(list_for_player1()), (int)g_drills.size()); s_dt.at--; s_dt.wait = 1; }
    if (s_dt.wait && !--s_dt.wait) {
        if (s_dt.t0) say();
        do s_dt.at++; while (s_dt.at < (int)g_drills.size() && !g_drills[s_dt.at].turn);
        if (s_dt.at > s_dt.last || s_dt.at >= (int)g_drills.size()) { extern int g_side_same, g_side_other; printf("[drill] side: %d the same, %d not\n", g_side_same, g_side_other); exit(0); }
        drills_go(s_dt.at); s_dt_in = drills_example(s_dt.way, getenv("SS64_GAP") ? atoi(getenv("SS64_GAP")) : 14); s_dt_at = 0; s_dt.t0 = hw_frame_number(); s_dt.hits0 = g_practice_hits; s_dt.seen = false; g_practice_rage = g_drills[s_dt.at].rage;
    }
    if (drills_input(st, b) || g_drill_done) if (g_drill_done && g_drill == s_dt.at) { s_dt.seen = true; g_drill_done = 2; }
    if (g_drill != s_dt.at) drills_go(s_dt.at);
    if (s_dt_at < s_dt_in.size()) {
        const PastInput p = s_dt_in[s_dt_at++]; const int x = ((p.stick - 1) % 3 - 1) * practice_facing(), y = (p.stick - 1) / 3 - 1;
        me[0] = y > 0; me[1] = y < 0; me[2] = x < 0; me[3] = x > 0; for (int i = 0; i < 4; i++) me[4 + i] = p.buttons >> i & 1;
        if (s_dt_at == s_dt_in.size()) s_dt.wait = 150;
    }
}
#endif
extern "C" int g_practice_on;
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
    if (const char* d = getenv("SS64_DUMP")) {          // SS64_DUMP=file:frame,frame,...  main memory as it is then, big-endian
        static std::string file = std::string(d).substr(0, std::string(d).find(':')); static const std::string list = "," + std::string(d).substr(std::string(d).find(':') + 1) + ",";
        if (list.find("," + std::to_string(hw_frame_number()) + ",") != std::string::npos) {
            FILE* f = fopen((file + "." + std::to_string(hw_frame_number())).c_str(), "wb");
            for (uint32_t i = 0; i < 0x400000; i += 4) { const uint32_t w = __builtin_bswap32(*(uint32_t*)(g_ram + i)); fwrite(&w, 4, 1, f); }
            fclose(f);
        }
    }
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
    { extern bool g_practice_p2, g_practice_rage; g_practice_on = getenv("SS64_PRACTICE") != nullptr; g_practice_p2 = getenv("SS64_P2"); g_practice_rage = getenv("SS64_RAGE");
#ifdef SS64_GPU3D
      if (getenv("SS64_DRILLS")) g_practice_show = drill_test_input;
#endif
    }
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
