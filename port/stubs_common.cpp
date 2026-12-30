// Stand-ins for the PC program's window, online play, save states and file layer.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "hw.h"
#include "romfs.h"
#include "savestate.h"
#include "savefile.h"
#include "netplay.h"
#include "pagestate.h"
#include "audio_out.h"
#include "menu_art.h"
#include "frontend/frontend.h"


uint8_t* pagestate_alloc(uint32_t size) { return (uint8_t*)calloc(1, size); }
uint8_t* pagestate_alloc_plain(uint32_t size) { return (uint8_t*)calloc(1, size); }
bool pagestate_owns(const uint8_t*) { return false; }

bool netplay_active(void) { return false; }
int64_t netplay_clock(uint32_t) { return 0; }
void netplay_frame(void*, const void*, bool) {}
void netplay_frame_inputs(uint16_t bits[2]) { bits[0] = bits[1] = 0; }
void netplay_sound_command(uint32_t) {}

void savefile_frame(void*) {}
void savestate_frame(void*, const void*, bool) {}
bool savestate_pages_separate(void) { return false; }
bool savestate_skip_sound(void) { return false; }
bool savestate_skip_video(void) { return false; }
bool savestate_without_sound(void) { return false; }

void menu_art_build(void) {}

#ifndef SS64_3DS
void fe_read_host(bool[2][10], bool*, bool*) {}
#endif

#ifndef SS64_NOPICTURE
bool g_video3d_half = false;      // (only the picture-less builds use it)
#endif
