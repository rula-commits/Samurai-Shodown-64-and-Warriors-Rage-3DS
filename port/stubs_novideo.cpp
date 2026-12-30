// Speed test: no picture. The 3D geometry (moving and lighting every shape) still runs, so it can be
// timed; nothing is drawn.
#include "hw.h"
#include "video.h"
extern "C" void video3d_init(const char* rom_dir);
void video3d_set_software(bool on);

VideoConfig g_video_cfg;
uint16_t g_color_buffer_3d[1];   // only the software painter writes it, and that is off
extern "C" uint64_t g_idle_skipped;
uint64_t g_idle_skipped = 0;

extern bool g_video3d_skip;
extern uint32_t g_video3d_blocks;
bool g_video3d_half = false;
#ifdef SS64_GPU3D
#include "gpu3d.h"
#include "gpu2d.h"
const char* g_art_cache = nullptr;      // where to keep the packed 2D art (3DS: on the card)
extern "C" bool gpu3d_picture_timed(void);
#endif

void platform_frame(void);   // main_3ds.cpp (timing) or main_host.cpp (nothing)

extern "C" void video_init(const char* rom_dir) {
#ifdef SS64_GPU3D
#endif
    video3d_init(rom_dir);
    video3d_set_software(false);
}
extern "C" void video_frame(void) {
    // The game shows a picture and starts the 3D list afresh every second refresh. Before its first 3D it never
    // says so: then every second refresh is taken.
    const bool fresh = (hw_phys_words(0x20208000)[0x50 / 4] >> 16) & 1;
    static uint32_t since = 0;
    since = fresh ? 0 : since + 1;
#ifdef SS64_GPU3D
    if ((fresh || (since > 3 && !(hw_frame_number() & 1))) && !g_video3d_skip) {
#ifdef SS64_3DS
        gpu3d_picture_timed();
#else
        gpu3d_picture();
#endif
    }
#endif
    if (fresh || since > 3) {
        // when there is no time for a picture each step, the next step leaves its shapes out
        if (fresh || !(hw_frame_number() & 1)) { g_video3d_blocks = 0; g_video3d_skip = g_video3d_half && !g_video3d_skip; }
        if (fresh) {
#ifdef SS64_GPU3D
            gpu3d_clear();
#endif
            video3d_clear();
        }
    }
    platform_frame();
}
