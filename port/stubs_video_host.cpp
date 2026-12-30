#include <cstdint>
#include <cstddef>
void fe_present_frame(const uint32_t*, int, int) {}
bool fe_setting_enhanced() { return false; }
void fe_window_open(void) {}
bool hd3d_drew_last_frame(void) { return false; }
void hd3d_install() {}
void video_set_wide_factor(float) {}
float video_wide_factor(void) { return 1.0f; }
bool wide_art_active(void) { return false; }
const uint32_t* wide_art_find(uint64_t, int*) { return nullptr; }
uint64_t wide_art_key(const uint32_t*, int) { return 0; }
// A running hash of every sound sample, so that a change to the sound code can be shown not to have changed
// a single one. The PC checks print it at exit; the 3DS speed test compares it with the PC's.
#include <cstdio>
#include <cstdlib>
static uint64_t g_audio_hash = 1469598103934665603ull, g_audio_frames = 0;
#ifdef SS64_3DS
void platform_audio(const int16_t* s, int frames);     // audio_3ds.cpp
#endif
uint64_t audio_check(void) { return g_audio_hash; }
static void audio_report() { fprintf(stderr, "[audio] %llu samples, hash %016llX\n", (unsigned long long)g_audio_frames, (unsigned long long)g_audio_hash); }
void audio_out_init(int, bool, const char*) {
#ifndef SS64_3DS
    atexit(audio_report);
#endif
}
void audio_out_push(const int16_t* s, int frames) {
    for (int i = 0; i < frames * 2; i++) { g_audio_hash ^= (uint16_t)s[i]; g_audio_hash *= 1099511628211ull; }
    g_audio_frames += frames;
#ifdef SS64_3DS
    platform_audio(s, frames);
#endif
}
void audio_out_close(void) {}
