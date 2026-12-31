// Samurai Shodown 64 on the New 3DS: the program around the translated game (start, screens, buttons, saving, timing).
// With a file 3ds/ss64/test.txt on the card it runs the fixed test fight instead (Japanese, no saving) and compares
// memory and sound with the PC version.
#include <3ds.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <dirent.h>
#include <string>
#include <sys/iosupport.h>
#include <unistd.h>
#include <malloc.h>
#include <new>
#include <sys/stat.h>
#include <vector>
#include "hw.h"
#include "input.h"
#include "funcs.h"
#include "zips_table.h"   // ZIPS_TXT: which zip entry each ROM file is
#include "gpu3d.h"
#include "gpu3d_3ds.h"
#include "gpu2d.h"
#include "games.h"
extern std::string g_pack_dir;
extern "C" void w2_80001000(uint8_t*, recomp_context*);
extern const char* g_art_cache;
#include "moves_screen.h"  // the move list on the bottom screen
#include "menu_screen.h"   // and the options menu
#include "practice.h"
#include "practice_screen.h"
#include "drills.h"

u32 __ctru_linear_heap_size = 90 * 1024 * 1024;  // packed art and programs, main RAM, 3D textures
u32 __stacksize__ = 1024 * 1024;

#define VERSION "2.3"
#define SS_DIR "sdmc:/3ds/ss64"
#define END_FRAME 4200
#define MEMORY_CHECK 0x9816B7D11F3090DEull      // what the PC version has after the same 4200 frames
#define MEMORY_CHECK2 0xC212EC092FB7627Full
#define SOUND_CHECK2 0x157F85A024655838ull
#define SOUND_CHECK 0x27AB6CBE4E3AF3FEull     // (up to the start of the last frame)

extern "C" uint64_t g_idle_skipped;
extern bool g_video3d_half;
void input_release_script(void);
Result audio_start(void);
void audio_stop(void);
uint64_t audio_check(void);   // stubs_video_host.cpp

static bool s_test;                                   // the fixed test fight
static recomp_context g_ctx;
static PrintConsole g_top, g_bottom;
static FILE* g_log;
static u64 t_sound, t_io, t_3d;                       // time inside each part on the main core, in system ticks
static volatile u32 s_sound_us;                       // time the sound core has worked, in microseconds
static std::vector<float> s_total, s_game;            // per fight step, ms
static float a_total, a_game, a_3d, a_sound, a_io, a_core;   // sums over fight steps (a_core: the sound core)

static inline float ms(u64 ticks) { return (float)ticks / (float)CPU_TICKS_PER_MSEC; }

// ---- the parts, timed (the linker routes hw.cpp's calls through here) -----------------------
#define TIMED(acc) struct T { u64 t0 = svcGetSystemTick(); ~T() { acc += svcGetSystemTick() - t0; } } timer_
extern "C" {
void __real_io_board_run(void);         void __wrap_io_board_run(void) { TIMED(t_io); __real_io_board_run(); }
void __real_video3d_dl_upload(uint32_t);
void __wrap_video3d_dl_upload(uint32_t d) { TIMED(t_3d); __real_video3d_dl_upload(d); }
}

// ---- the sound board's own core ---------------------------------------------------------------
static LightEvent s_ev_work, s_ev_progress;
static u64 s_sound_t0, s_mix_t0;                      // when the work not yet counted began (each used by one thread)
static Thread s_sound_thread;
static int s_sound_core = -1;
static volatile bool s_sound_quit;
static void sound_wake(void) { LightEvent_Signal(&s_ev_work); }
// The work loops go on as long as there is work, so the time is counted each time they report progress.
static void count(u64& t0, volatile u32& us) { const u64 t = svcGetSystemTick(); us += (u32)((t - t0) * 1000 / CPU_TICKS_PER_MSEC); t0 = t; }
static void sound_progress(void) { count(s_sound_t0, s_sound_us); LightEvent_Signal(&s_ev_progress); }
static void sound_wait(void) { TIMED(t_sound); LightEvent_WaitTimeout(&s_ev_progress, 1000000); }   // the game waiting for the sound core
static void sound_thread(void*) {
    while (!s_sound_quit) {
        s_sound_t0 = svcGetSystemTick();
        if (!sound_thread_work()) LightEvent_WaitTimeout(&s_ev_work, 2000000);
    }
}
// The mixing of the voices, on a core of its own when the system gives us one.
static LightEvent s_ev_mix, s_ev_mixed;
static Thread s_mix_thread;
static volatile u32 s_mix_us;
static void mix_thread(void*) {
    while (!s_sound_quit) {
        s_mix_t0 = svcGetSystemTick();
        if (!sound_mixer_work()) LightEvent_WaitTimeout(&s_ev_mix, 2000000);
    }
}
static void sound_start(void) {
    LightEvent_Init(&s_ev_mix, RESET_ONESHOT);
    LightEvent_Init(&s_ev_mixed, RESET_ONESHOT);
    LightEvent_Init(&s_ev_work, RESET_ONESHOT);
    LightEvent_Init(&s_ev_progress, RESET_ONESHOT);
    for (int core : {2, 3}) {
        s_sound_thread = threadCreate(sound_thread, nullptr, 128 * 1024, 0x18, core, false);
        if (s_sound_thread) { s_sound_core = core; break; }
    }
    if (s_sound_core == 2) {
        s_mix_thread = threadCreate(mix_thread, nullptr, 64 * 1024, 0x18, 3, false);
        if (s_mix_thread) sound_mixer_start({[] { LightEvent_Signal(&s_ev_mix); }, [] { count(s_mix_t0, s_mix_us); LightEvent_Signal(&s_ev_mixed); }, [] { LightEvent_WaitTimeout(&s_ev_mixed, 1000000); }});
    }
    if (s_sound_thread) sound_thread_start({sound_wake, sound_progress, sound_wait});
}
static void sound_stop(void) {
    if (!s_sound_thread || threadGetCurrent() == s_sound_thread) return;
    s_sound_quit = true;
    LightEvent_Signal(&s_ev_work);
    threadJoin(s_sound_thread, 2000000000ull);
    s_sound_thread = nullptr;
    if (s_mix_thread) { LightEvent_Signal(&s_ev_mix); threadJoin(s_mix_thread, 2000000000ull); s_mix_thread = nullptr; }
}

// 3 and 2 are the two sides' fights (a byte: reading it as a word was why test 3 and 4 never saw a fight)
static bool in_fight(void) {
    if (g_game) return hw_read8(0x802FB9BFu) == 1;          // Warriors Rage's "a stage is showing"
    const uint8_t f = hw_read8(0x8000DF28u);
    return hw_read8(0x8006A503u) == 1 && (f == 3 || f == 2);
}

// ---- screen and log -------------------------------------------------------------------------
static void show(void) {                              // once the picture is on, only the bottom screen is ours
    if (g_gpu_on) { gfxScreenSwapBuffers(GFX_BOTTOM, false); GSPGPU_FlushDataCache(gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, nullptr, nullptr), 320 * 240 * 2); }
    else { gfxFlushBuffers(); gfxSwapBuffers(); }
}
static void text_again(void) {                        // the top screen back to text, for the results
    if (!g_gpu_on) return;
    gpu3d_stop();
    consoleInit(GFX_TOP, &g_top);
}
static void say(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char* fmt, ...) {               // top screen and log.txt
    char line[256];
    va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    if (!g_gpu_on) { consoleSelect(&g_top); printf("%s\n", line); }
    fprintf(stderr, "[test] %s\n", line);
    if (g_gpu_on) return;                             // (writing to the card takes a while: not in the middle of a fight)
    fflush(stderr);
    if (g_log) fsync(fileno(g_log));
    show();
}
static void leave(int code, bool wait = true) {
    sound_stop();                                     // no thread may be left when the program ends
    audio_stop();
    text_again();
    fflush(stderr);
    if (wait) { consoleSelect(&g_top); printf("\nPress START to close.\n"); show(); }
    while (wait && aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
    gfxExit();
    exit(code);
}
static void on_fatal(const char* message) { text_again(); say("STOPPED: %s", message); say("Details are in 3ds/ss64/log.txt."); leave(3); }

static uint64_t ram_fingerprint(void) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t i = 0; i < HW_RAM_SIZE; i += 8) { uint64_t w; memcpy(&w, g_ram + i, 8); h ^= w; h *= 1099511628211ull; }
    for (uint32_t i = HW_RAM_SIZE; i < 0x1000000; i += 8) h *= 1099511628211ull;      // (the rest of the board's 16 MB is empty: as the PC counts it)
    return h;
}

static float percentile(std::vector<float> v, float p) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[(size_t)(p * (v.size() - 1))];
}

static u32 n_pictures, n_steps;
static const char* s_result = "the fixed fight was not finished";
static float a_draw, a_gpu, a_mix; static int n_gpu;
static void summary(const char* why) {
    const float n = (float)s_total.size();
    say("--- %s at frame %u ---", why, hw_frame_number());
    if (n < 1) { say("No fight steps were measured."); return; }
    int late = 0; for (float t : s_total) late += t > 33.7f;
    say("Fight steps measured: %d", (int)n);
    say("ms per step (33.7 is full speed)");
    say("  game code  %6.1f avg %6.1f slow", a_game / n, percentile(s_game, 0.95f));
    say("  shapes     %6.1f avg", a_3d / n);
    say("  picture    %6.1f avg", a_draw / n);
    say("  controls   %6.1f avg", a_io / n);
    say("  waiting    %6.1f avg (for the sound)", a_sound / n);
    say("  total      %6.1f avg %6.1f slow", a_total / n, percentile(s_total, 0.95f));
    if (s_sound_core >= 0) say("  sound core %6.1f avg (core %d)", a_core / n, s_sound_core);
    if (s_mix_us) say("  mixer core %6.1f avg (core 3)", a_mix / n);
    else say("  (sound on the main core: %s)", "in game code");
    say("Steps over 33.7 ms: %d%%", (int)(100 * late / n));
    say("  graphics chip %.1f per picture (67 max)", n_gpu ? a_gpu / n_gpu : 0);
    say("Speed of a fight: %d%%, %d pictures/s", (int)(100 * std::min(1.0f, 33.7f / (a_total / n))), n_steps ? (int)(29.7f * n_pictures / n_steps + 0.5f) : 0);
    say("%s", s_result);
}

// ---- bottom screen: player 1's moves -----------------------------------------------------------
static bool s_redraw = true, s_list_on;                // s_list_on: the picture list is showing, not text
static int s_help;                                    // screen refreshes the "now you can play" text stays
static char s_status[40] = "";

static bool s_pick_list;                               // practice: the list is up to pick a move from
static bool s_lift;                                     // the finger that closed the menu must leave the screen first
static void list_input(void) {
    static int now = -1; static bool any;
    if (in_fight()) {                                   // in a fight the player struct is the real one
        const int id = list_for_player1();
        if (id != now) { now = id; any = moves_choose(id); s_redraw = true; }
    }
    if (!any) return;
    const u32 keys = hidKeysDown() | hidKeysDownRepeat(), held = hidKeysHeld();
    u32 taken = 0; for (int a = 0; a < ACT_COUNT; a++) taken |= k_pad[g_set.key[a]].mask;      // (used in the fight itself)
    if (keys & ~taken & KEY_R) { moves_section(1); s_redraw = true; }
    if (keys & ~taken & KEY_L) { moves_section(-1); s_redraw = true; }
    static int last_y = -1, last_x, travelled;          // a touch that hardly moves is a tap
    if (s_lift) { if (!(held & KEY_TOUCH)) s_lift = false; last_y = -1; }
    else if (held & KEY_TOUCH) {                        // drag with the stylus
        touchPosition t; hidTouchRead(&t);
        if (last_y < 0) travelled = 0;
        else if (t.py != last_y) {
            travelled += abs(t.py - last_y);
            if (travelled > 5) { moves_scroll(last_y - t.py); s_redraw = true; }
        }
        last_y = t.py; last_x = t.px;
    } else {
        const bool tapped = last_y >= 0 && travelled <= 5;
        const int pick = tapped && s_pick_list ? drills_of_entry(moves_pick(last_x, last_y)) : -1;
        if (pick >= 0) { g_practice_show = nullptr; drills_go(pick); s_pick_list = false; s_redraw = true; }
        else if (tapped && moves_tap(last_x, last_y)) s_redraw = true;
        last_y = -1;
    }
}
static void list_show(void) {
    u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, nullptr, nullptr);
    memcpy(fb, g_moves_px, sizeof g_moves_px);
    GSPGPU_FlushDataCache(fb, sizeof g_moves_px);
}
static void list_draw(void) {
    if (!s_redraw) return;
    s_redraw = false; s_list_on = true;
    if (g_practice_on && !s_pick_list) practice_screen_draw(); else moves_draw(s_status);
    list_show();
}

// ---- practice: the move to do now; the list to pick one from
static void practice_bottom(bool touched, touchPosition t) {
    if (practice_screen_step() && !s_pick_list) s_redraw = true;
    if (g_practice.phase != PR_FIGHT) return;
    practice_screen_fighter(list_for_player1());
    if (s_pick_list) {
        if (touched && !s_lift && t.py < 22) { s_pick_list = false; s_redraw = s_lift = true; return; }
        list_input();
        return;
    }
    if (s_lift) { if (!(hidKeysHeld() & KEY_TOUCH)) s_lift = false; }
    else if (touched) {
        const int r = practice_screen_tap(t.px, t.py);
        if (r) s_redraw = true;
        if (r == PT_LIST) { s_pick_list = s_lift = true; g_moves_hint = "tap a move to practise it"; g_moves_corner = "BACK"; }
    }
    u32 taken = 0; for (int a = 0; a < ACT_COUNT; a++) taken |= k_pad[g_set.key[a]].mask;
    const u32 keys = hidKeysDown() & ~taken;
    if (keys & (KEY_L | KEY_R)) { g_practice_show = nullptr; drills_step(keys & KEY_R ? 1 : -1); s_redraw = true; }
}
// ---- saving: the arcade's own save memory (scores, records, operator settings) and our settings --------
#define SAVE_FILE (g_game ? SS_DIR "/save2.bin" : SS_DIR "/save.bin")
#define SAVE_NEW (g_game ? SS_DIR "/save2.bin.new" : SS_DIR "/save.bin.new")
#define SET_FILE SS_DIR "/settings.txt"
#define RESTART_FILE SS_DIR "/again.txt"             // practice starts again to choose another fighter
static u8 s_saved[0x4000]; static bool s_fresh;
static void save_load(void) {
    u32* nv = hw_phys_words(0x1F800000);
    FILE* f = fopen(SAVE_FILE, "rb");
    if (!f) f = fopen(SAVE_NEW, "rb");           // (switched off between the two steps of save_write)
    s_fresh = true;
    if (f) {
        static u8 b[sizeof s_saved + 1];
        if (fread(b, 1, sizeof b, f) == sizeof s_saved) { memcpy(nv, b, sizeof s_saved); s_fresh = false; }
        fclose(f);
    }
    memcpy(s_saved, nv, sizeof s_saved);
    if (hw_game_options_ready()) hw_game_option_set(GOPT_LANGUAGE, g_set.japanese ? 0 : 1);
}
static void save_write(void) {                        // only when something changed; the old file goes when the new one is whole
    const u32* nv = hw_phys_words(0x1F800000);
    if (s_test || !hw_game_options_ready() || !memcmp(s_saved, nv, sizeof s_saved)) return;
    FILE* f = fopen(SAVE_NEW, "wb");
    if (!f) return;
    bool ok = fwrite(nv, 1, sizeof s_saved, f) == sizeof s_saved;
    ok = fclose(f) == 0 && ok;
    if (!ok) return;
    memcpy(s_saved, nv, sizeof s_saved);
    remove(SAVE_FILE); rename(SAVE_NEW, SAVE_FILE);
}
static void save_tick(u32 frame, bool fighting) {
    static int seen;
    if (s_fresh && hw_game_options_ready() && ++seen == 180) {     // a new save: the game has just written its own defaults
        hw_game_option_set(GOPT_FREE_PLAY, 1);
        hw_game_option_set(GOPT_VIOLENCE, 2);                      // red blood, as in Japan
        s_fresh = false;
    }
    if (frame % 300 == 0 && !fighting && !s_fresh) save_write();
}

// ---- the player's buttons ----------------------------------------------------------------------
static bool s_playing, s_mute;                        // s_mute: until everything held in the menu is let go
static int s_coin;                                    // refreshes a coin from the menu still counts
void fe_read_host(bool p[2][10], bool*, bool*) {
    if (!s_playing) return;
    const u32 k = hidKeysHeld() & ~KEY_TOUCH;
    if (s_coin) { s_coin--; p[0][9] = s_coin > 4; }
    if (s_mute) { if (k) return; s_mute = false; }
    p[0][0] = k & KEY_UP; p[0][1] = k & KEY_DOWN; p[0][2] = k & KEY_LEFT; p[0][3] = k & KEY_RIGHT; p[0][8] = k & KEY_START;
    static const u8 what[ACT_COUNT] = {1, 2, 4, 8, 3, 12};         // which of the arcade's A B C D each one presses
    for (int a = 0; a < ACT_COUNT; a++) if (k & k_pad[g_set.key[a]].mask) for (int b = 0; b < 4; b++) if (what[a] >> b & 1) p[0][4 + b] = true;
    if (s_test && (k & KEY_SELECT)) p[0][9] = true;
}
// The game waits in here. True: the player wants to quit.
static bool menu_run(void) {
    menu_open({[](int o) { return hw_game_option_get(o); }, [](int o, int v) { hw_game_option_set(o, v); }});
    menu_draw(); list_show();
    bool quit = false;
    for (;;) {
        gspWaitForVBlank();
        if (!aptMainLoop()) { quit = true; break; }
        hidScanInput();
        touchPosition t = {}; const bool touch = hidKeysDown() & KEY_TOUCH; if (touch) hidTouchRead(&t);
        bool changed; const int r = menu_step(hidKeysDown() & ~KEY_TOUCH, touch ? t.px : -1, t.py, &changed);
        if (r == MENU_COIN) { if (hw_game_option_get(GOPT_FREE_PLAY) == 1) continue; s_coin = 12; break; }
        if (r == MENU_CLOSE) break;
        if (r == MENU_QUIT) { quit = true; break; }
        if (r == MENU_FIGHTER) if (FILE* f = fopen(RESTART_FILE, "wb")) { fputc('1' + g_game, f); fclose(f); }
        if (r == MENU_SWITCH || r == MENU_FIGHTER) { aptSetChainloaderToSelf(); quit = true; break; }      // (start again: the picker)
        if (changed) { menu_draw(); list_show(); }
    }
    settings_save(SET_FILE); save_write();
    if (!g_set.speed) s_status[0] = 0;
    s_mute = s_redraw = s_lift = true;
    return quit;
}

// Called once per screen refresh of the arcade board (59.43 per second of game time).
static u32 s_pictures;                                // drawn so far
static u64 t_draw;                                    // handing the picture to the graphics chip (main core)
extern "C" bool gpu3d_picture_timed(void) { const u64 t0 = svcGetSystemTick(); const bool r = gpu3d_picture(); t_draw += svcGetSystemTick() - t0; s_pictures++;
    static int marks;                                   // the first pictures leave a mark in the log at once
    if (r && marks < 3 && !g_gpu_dead) { marks++; fprintf(stderr, "[test] picture %d handed over at frame %u\n", marks, (unsigned)hw_frame_number()); fflush(stderr); if (g_log) fsync(fileno(g_log)); }
    if (g_gpu_dead && g_gpu_on) { text_again(); say("The graphics chip stopped answering at\nframe %u. The test goes on without\npictures.", (unsigned)hw_frame_number()); }
    return r; }
void platform_frame(void) {
    static u64 last, sound0, io0, d30, draw0, due;
    static float block_game, block_total, block_3d, block_sound, block_io, block_core, block_draw, block_gpu;
    static u32 pictures0;
    static u32 core0, mix0; static float block_mix;
    static int block_steps; static u32 pics0;
    const u32 frame = hw_frame_number();
    const u64 now = svcGetSystemTick();
    const bool fighting = in_fight();
    if (!(frame & 1)) {                                 // the game takes one step every two refreshes
        if (last) {
            const float total = ms(now - last), snd = ms(t_sound - sound0), io = ms(t_io - io0), d3 = ms(t_3d - d30), dr = ms(t_draw - draw0);
            const float game = total - snd - io - d3 - dr, core = (float)(s_sound_us - core0) / 1000, mix = (float)(s_mix_us - mix0) / 1000;
            block_total += total; block_game += game; block_3d += d3; block_sound += snd; block_io += io; block_core += core; block_mix += mix; block_draw += dr; block_gpu += g_gpu_ms; block_steps++;
            if (fighting && !s_playing) {
                s_total.push_back(total); s_game.push_back(game);
                a_total += total; a_game += game; a_3d += d3; a_sound += snd; a_io += io; a_core += core; a_mix += mix; a_draw += dr;
                a_gpu += g_gpu_ms; n_gpu++; n_steps++; n_pictures += s_pictures - pictures0;
            }
        }
        if (frame % 120 == 0 && block_steps) {
            const float n = (float)block_steps;
            const bool log = s_test || frame % 1200 == 0;             // (the card is slow to write to)
            if (log) say("%4u %s %.1f: g%.1f 3d%.1f p%.1f c%.1f w%.1f S%.1f M%.1f G%.1f", (unsigned)frame,
                fighting ? "FIGHT" : "menu ", block_total / n, block_game / n, block_3d / n, block_draw / n,
                block_io / n, block_sound / n, block_core / n, block_mix / n, block_gpu / n);
            const GStats& q = g_gstats;
            if (log) fprintf(stderr, "[gpu] textures %u (%.1f Mtexel), new %u, redone %u, blocks %u, models %u, linear free %u MB\n", (unsigned)q.textures, q.texbytes / 1048576.0f,
                    (unsigned)q.new_tex, (unsigned)q.retex, (unsigned)q.blocks, (unsigned)q.new_models, (unsigned)(linearSpaceFree() >> 20));
            if (log) fprintf(stderr, "[2d] pictures %u, pieces drawn %u, made %u, no place %u\n", (unsigned)(s_pictures - pics0), (unsigned)g_g2stats.quads, (unsigned)g_g2stats.made, (unsigned)g_g2stats.full);
            const GFlush& w = g_flush; const float np = w.pictures ? (float)w.pictures : 1;
            if (log) fprintf(stderr, "[flush] %.0f us a picture, %.1f parts, %.0f KB; everything %u of %u times (everything takes %.0f us, 4 KB %.0f, 1 MB %.0f)\n",
                    w.us / np, w.parts / np, w.kbytes / np, (unsigned)w.whole, (unsigned)w.pictures, w.all, w.small, w.large);
            g_flush.us = 0; g_flush.pictures = g_flush.whole = g_flush.parts = g_flush.kbytes = 0;
            const u32 pics = s_pictures - pics0; pics0 = s_pictures; g_g2stats = {};
            if (s_test || g_set.speed) snprintf(s_status, sizeof s_status, "%d%% speed  %u pictures/s", (int)(100 * std::min(1.0f, 33.7f / (block_total / n))), (unsigned)(pics * 29.7f / n + 0.5f));
            if (s_list_on && !s_help && s_status[0] && (!g_practice_on || s_pick_list)) { moves_status(s_status); list_show(); }
            block_total = block_game = block_3d = block_sound = block_io = block_core = block_mix = block_draw = block_gpu = 0; block_steps = 0;
        }
    }
    hidScanInput();
    const u32 held = hidKeysHeld();
    bool quit = !aptMainLoop();
    if (!s_test) {
        touchPosition t = {}; if (hidKeysDown() & KEY_TOUCH) hidTouchRead(&t);
        if (!quit && ((hidKeysDown() & KEY_SELECT) || ((hidKeysDown() & KEY_TOUCH) && t.px >= MENU_BTN_X && t.py >= MENU_BTN_Y - 9))) { quit = menu_run(); last = due = 0; }
        if (quit) { save_write(); leave(0, false); }
        save_tick(frame, fighting);
    }
    else quit = quit || (s_playing ? (held & (KEY_START | KEY_SELECT)) == (KEY_START | KEY_SELECT) : (held & KEY_START) != 0);
    const bool skip_test = s_test && !s_playing && frame > 700 && (held & KEY_SELECT);
    if ((frame == END_FRAME || skip_test) && !s_playing) {
        sound_mixer_sync();
        const uint64_t mem = ram_fingerprint(), snd = audio_check();
        const uint64_t memory_check = g_game ? MEMORY_CHECK2 : MEMORY_CHECK, sound_check = g_game ? SOUND_CHECK2 : SOUND_CHECK;
        s_result = skip_test ? "the fight test was skipped" : mem == memory_check && snd == sound_check ? "memory and sound same as PC" : mem == memory_check ? "memory same as PC, sound DIFFERENT" : "memory DIFFERENT";
        fprintf(stderr, "[test] memory %016llX sound %016llX\n", (unsigned long long)mem, (unsigned long long)snd);
        summary("fight test done");                     // (to the log now, on screen when the program is closed)
        fflush(stderr); if (g_log) fsync(fileno(g_log));
        input_release_script();                         // the test is over: the buttons are yours
        s_playing = true; last = due = 0;
        consoleSelect(&g_bottom);
        printf("\x1b[2J\x1b[1;1H\x1b[33mNow you can play!\x1b[0m\n\nY light slash   X medium slash\nY+X strong slash\nB kick          A step\nSTART start    SELECT coin\n\nHold START and SELECT to quit.\n");
        show(); s_help = 600; s_redraw = s_list_on = false;
    }
    if (quit) {
        text_again();
        summary(s_playing ? "closed" : "stopped early");
        say("wait-loop ticks skipped: %llu of %llu", (unsigned long long)g_idle_skipped, (unsigned long long)g_ticks);
        say("Results are in 3ds/ss64/log.txt.");
        leave(0);
    }
    if (s_help && !--s_help) s_redraw = true;
    if (g_practice_on) { touchPosition t = {}; const bool touch = hidKeysDown() & KEY_TOUCH; if (touch) hidTouchRead(&t); practice_bottom(touch, t); }
    else list_input();
    if (!(frame & 1)) {
        if (!s_help) list_draw();
        // never faster than the arcade: wait for this step's time (the menus of the test run flat out)
        if (fighting || (s_playing && frame > 620 && !practice_rush())) {               // (the power-on checks run flat out)
            const u64 step = (u64)(33.653 * CPU_TICKS_PER_MSEC);
            const u64 t = svcGetSystemTick();
            // Too late for this step? Then only every other step gets a picture for a while (it is the step that must be on time).
            // One late step leaves out one picture; only when it keeps happening does it last longer (up to a second).
            static int spare = 0, penalty = 1, calm = 0;
            if (due && t > due + step / 16) { if (!spare) { spare = penalty; penalty = std::min(penalty * 2, 30); } calm = 0; }
            else { if (spare) spare--; if (++calm > 60) penalty = 1; }
            g_video3d_half = spare > 0;
            if (!due || t > due + 2 * step) due = t;
            if (due > t) svcSleepThread((s64)((due - t) / CPU_TICKS_PER_MSEC * 1000000));
            due += step;
        } else { due = 0; g_video3d_half = false; }
        last = svcGetSystemTick(); sound0 = t_sound; io0 = t_io; d30 = t_3d; draw0 = t_draw; pictures0 = s_pictures; core0 = s_sound_us; mix0 = s_mix_us;   // printing and waiting are not counted
    }
}

static bool exists(const char* path) { struct stat st; return stat(path, &st) == 0; }
// ---- SD card check: what the program itself can do with the card, shown on the bottom screen --
static std::vector<std::string> s_card;
static void note(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void note(const char* fmt, ...) {
    char line[96];
    va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    s_card.push_back(line);
}
static void list_folder(const char* path, const char* label, int limit) {
    note("%s holds:", label);
    ::DIR* d = opendir(path);
    if (!d) { note("  (cannot open: %d %s)", errno, strerror(errno)); return; }
    int n = 0;
    while (dirent* e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (++n > limit) continue;
        char full[320]; struct stat st;
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        if (stat(full, &st)) note("  %.28s ?", e->d_name);
        else if (S_ISDIR(st.st_mode)) note("  %.28s/", e->d_name);
        else note("  %.24s %lu KB", e->d_name, (unsigned long)((st.st_size + 1023) / 1024));
    }
    closedir(d);
    if (!n) note("  (nothing)");
    if (n > limit) note("  ... and %d more", n - limit);
}
static bool card_check(void) {                           // false: the card could not be opened
    note("SD card check");
    note("file service  %08lX", (unsigned long)fsInit());
    FS_Archive card = 0;
    const Result open = FSUSER_OpenArchive(&card, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""));
    note("card open     %08lX", (unsigned long)open);
    if (FindDevice("sdmc:") < 0) note("card mount    %08lX", (unsigned long)archiveMountSdmc());
    const bool mounted = FindDevice("sdmc:") >= 0;       // mkdir crashes on a card that is not mounted
    note("card mount    %s", mounted ? "ok" : "FAILED");
    if (mounted) {
    errno = 0; if (mkdir("sdmc:/3ds", 0777) && errno != EEXIST) note("folder 3ds    error %d", errno);
    errno = 0; if (mkdir(SS_DIR, 0777) && errno != EEXIST) note("folder ss64   error %d", errno);
    errno = 0; g_log = freopen(SS_DIR "/log.txt", "w", stderr);
    if (g_log) setvbuf(stderr, nullptr, _IOFBF, 16 * 1024);
    note("log.txt       %s %d", g_log ? "ok" : "error", g_log ? 0 : errno);
    }
    if (R_SUCCEEDED(open)) {                             // the same write, without the C library
        Handle h = 0; u32 done = 0;
        const FS_Path path = fsMakePath(PATH_ASCII, "/3ds/ss64/write_test.txt");
        Result r = FSUSER_OpenFile(&h, card, path, FS_OPEN_WRITE | FS_OPEN_CREATE, 0);
        note("direct create %08lX", (unsigned long)r);
        if (R_SUCCEEDED(r)) {
            r = FSFILE_Write(h, &done, 0, "ok\n", 3, FS_WRITE_FLUSH);
            note("direct write  %08lX (%lu)", (unsigned long)r, (unsigned long)done);
            FSFILE_Close(h);
        }
        FSUSER_CloseArchive(card);
    }
    if (mounted) {
        list_folder(SS_DIR, "3ds/ss64", 6);
        struct stat st;
        if (!stat("sdmc:/ss64", &st)) list_folder("sdmc:/ss64", "ss64", 6);
        list_folder("sdmc:/3ds", "3ds", 6);
    }
    consoleSelect(&g_bottom);
    for (const std::string& l : s_card) { printf("%.39s\n", l.c_str()); fprintf(stderr, "[card] %s\n", l.c_str()); }
    if (g_log) { fflush(stderr); fsync(fileno(g_log)); }
    show();
    return mounted;
}


// the folders where the two zips may be; the first one holding both is used
static const char* const k_zip_dirs[] = {SS_DIR, "sdmc:/ss64", "sdmc:/3ds", "sdmc:"};
static std::string s_zip_dir;
#ifdef SS64_BOTH
static constexpr bool k_both = true;
#else
static constexpr bool k_both = false;                 // (built without Warriors Rage)
#endif
static bool find_zips(void) {
    for (const char* dir : k_zip_dirs) {
        const std::string d = dir;
        const bool one = exists((d + "/sams64.zip").c_str()), two = k_both && exists((d + "/sams64_2.zip").c_str());
        if ((one || two) && exists((d + "/hng64.zip").c_str())) { s_zip_dir = d; g_can_switch = one && two; g_game = one ? 0 : 1; return true; }
    }
    return false;
}
static unsigned long file_bytes(const std::string& path) { struct stat st; return stat(path.c_str(), &st) ? 0 : (unsigned long)st.st_size; }

int main(void) {
    gfxInitDefault();
    bool new3ds = false; APT_CheckNew3DS(&new3ds);
    osSetSpeedupEnable(true);
    consoleInit(GFX_TOP, &g_top);
    consoleInit(GFX_BOTTOM, &g_bottom);
    const bool have_card = card_check();
    s_test = exists(SS_DIR "/test.txt"); s_playing = !s_test;
    aptSetSleepAllowed(!s_test);
    settings_load(SET_FILE);
    if (have_card && !s_test) { moves_draw("Loading, please wait..."); list_show(); }
    g_fatal_hook = on_fatal;
    std::set_new_handler([] { std::set_new_handler(nullptr); { const struct mallinfo m = mallinfo(); fprintf(stderr, "[test] ordinary memory: %u KB taken, %u KB used, %u KB in gaps; linear free %u KB\n", (unsigned)(m.arena >> 10), (unsigned)(m.uordblks >> 10), (unsigned)(m.fordblks >> 10), (unsigned)(linearSpaceFree() >> 10)); } on_fatal("out of memory"); });

    say("Samurai Shodown 64, version " VERSION "%s", s_test ? ", test fight" : "");
    if (!new3ds) say("This is not a New 3DS: the game will be\nmuch too slow.");
    fprintf(stderr, "[test] built " __DATE__ " " __TIME__ "\n");
    if (!have_card) {
        say("\nThe program cannot open the SD card.");
        leave(1);
    }
    if (!find_zips()) {
        say("\nI need hng64.zip, and sams64.zip or\nsams64_2.zip (or both), in ss64, 3ds/ss64, 3ds or the root.");
        leave(1);
    }
    if (s_test) { if (FILE* f = fopen(SS_DIR "/test.txt", "rb")) { if (fgetc(f) == '2' && k_both && exists((s_zip_dir + "/sams64_2.zip").c_str())) g_game = 1; fclose(f); } }
    else {                                              // which game, and play or practice?
        int last = g_game, again = 0; if (FILE* f = fopen(SS_DIR "/game.txt", "rb")) { last = fgetc(f) == '2'; fclose(f); }
        if (FILE* f = fopen(RESTART_FILE, "rb")) { again = fgetc(f) == '2' ? 2 : 1; fclose(f); remove(RESTART_FILE); }
        if (again && (g_can_switch || again - 1 == g_game)) { g_game = again - 1; g_practice_on = 1; }
        else {
            const int only = g_game; int page = g_can_switch ? 0 : 1;
            pick_start(page, page ? 0 : last); pick_draw(); list_show();
            for (;;) {
                gspWaitForVBlank();
                if (!aptMainLoop()) leave(0, false);
                hidScanInput();
                touchPosition t = {}; const bool touch = hidKeysDown() & KEY_TOUCH; if (touch) hidTouchRead(&t);
                bool changed; const int g = pick_step(hidKeysDown() & ~KEY_TOUCH, touch ? t.px : -1, t.py, &changed);
                if (g == -2) { page = 0; pick_start(0, g_game); }
                else if (g >= 0 && !page) { g_game = g; page = 1; pick_start(1, 0); changed = true; }
                else if (g >= 0) { g_practice_on = g; break; }
                if (changed) { pick_draw(); list_show(); }
            }
            if (!g_can_switch) g_game = only;
            else if (g_game != last) if (FILE* f = fopen(SS_DIR "/game.txt", "wb")) { fputc('1' + g_game, f); fclose(f); }
        }
        g_menu_practice = g_practice_on;
        moves_draw("Loading, please wait..."); list_show();
    }
    say("%s", game().name);
    g_pack_dir = SS_DIR;
    const unsigned long size1 = file_bytes(s_zip_dir + (g_game ? "/sams64_2.zip" : "/sams64.zip")), size2 = file_bytes(s_zip_dir + "/hng64.zip");
    fprintf(stderr, "[test] zips in %s, %lu and %lu bytes\n", s_zip_dir.c_str() + 5, size1, size2);
    if (size1 != (g_game ? 72067304ul : 39930335ul) || size2 != 41232ul) say("Note: these zips differ from the ones this\nprogram was made for.");
    if (FILE* f = fopen((s_zip_dir + "/zips.txt").c_str(), "wb")) { fputs(ZIPS_TXT, f); fclose(f); }

    g_art_cache = g_game ? SS_DIR "/art2.bin" : SS_DIR "/art.bin";
    if (exists(g_art_cache)) say("Loading, please wait...");
    else say("Loading and packing the 2D art. This first\ntime takes longer (%s).", g_game ? "a few minutes" : "up to a minute or so");
    fprintf(stderr, "[test] app memory %u MB, linear free %u MB\n", (unsigned)(osGetMemRegionSize(MEMREGION_APPLICATION) >> 20),
            (unsigned)(linearSpaceFree() >> 20));
    fflush(stderr);
    const u64 t0 = svcGetSystemTick();
    static HwConfig cfg = {};
    cfg.rom_dir = s_zip_dir.c_str();
    cfg.max_frames = 0;
    cfg.ticks_per_frame = 50000;
    cfg.io_log_limit = 0;
    // insert a coin, press start, then press A until the fight begins: the same run every time
    cfg.bios_file = s_test || g_set.japanese ? nullptr : "bios_us.bin";      // the board's own language
    if (s_test && g_game) input_set_script("2400=coin1;2406=;2500=p1start;2506=;2700=p1b1;2706=;2900=p1b1;2906=;3100=p1b1;3106=;3300=p1b1;3306=;4300=p1b1;4306=;4500=p1b1,p1b2;4506=;4700=p1b3;4706=");
    else if (s_test) input_set_script("1800=coin1;1806=;1900=p1start;1906=;2100=p1b1;2106=;2300=p1b1;2306=;2500=p1b1;2506=;2700=p1b1;2706=");
    if (s_test) setenv("SAMS64_RTC", "0", 1);            // the arcade clock stands still, as on the PC, so the results can be compared
    hw_init(&cfg);
    const Result audio = audio_start();
    if (!gpu3d_start()) on_fatal("the graphics chip could not be set up");
    fprintf(stderr, "[test] Graphics check: %d of 4 worked\n", gpu3d_check([](int n, bool ok) {
        fprintf(stderr, "[test] graphics check %d %s\n", n, ok ? "worked" : "starts"); fflush(stderr); if (g_log) fsync(fileno(g_log));
    }));
    if (g_gpu_dead) say("The graphics chip stopped answering.\nThe game goes on without pictures.");
    gpu2d_start();                            // (30 pictures a second; 15 while there is no time: see platform_frame)
    sound_start();
    {   // what one look at the clock costs (the timers here take about 1,000 a step)
        const u64 c0 = svcGetSystemTick();
        for (int i = 0; i < 9999; i++) svcGetSystemTick();
        fprintf(stderr, "[test] one clock reading takes %.3f microseconds\n", ms(svcGetSystemTick() - c0) / 10);
    }
    if (!s_test) save_load();
    hw_boot(&g_ctx);
    struct mallinfo mi = mallinfo();
    fprintf(stderr, "[test] Loaded in %.0f s\n", ms(svcGetSystemTick() - t0) / 1000);
    fprintf(stderr, "[test] Sound: %s\n", s_sound_core < 0 ? "on the main core" : s_mix_thread ? "on cores 2 and 3" : s_sound_core == 2 ? "on core 2" : "on core 3");
    fprintf(stderr, "[test] Memory: %u MB used, %u MB linear free\n", (unsigned)(mi.uordblks >> 20), (unsigned)(linearSpaceFree() >> 20));
    if (audio) say("Speakers: %s", audio == 0 ? "on" : "off (no 3ds/dspfirm.cdc?)");
    if (s_test) say("The fight starts by itself in under a minute.");
    if (s_test) say("Leave it until the bottom screen says that");
    if (s_test) say("you can play, or press SELECT to skip the");
    if (s_test) say("test and play now. START stops it.\n");
    fflush(stderr); if (g_log) fsync(fileno(g_log));
    s_redraw = true;
    hidSetRepeatParameters(15, 4);
    list_draw();
#ifdef SS64_BOTH
    if (g_game) w2_80001000(g_ram, &g_ctx); else
#endif
    func_80001000(g_ram, &g_ctx);
    say("STOPPED: the game returned");
    leave(2);
}
