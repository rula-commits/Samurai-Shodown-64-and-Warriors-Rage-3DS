// The arcade's 3D drawn by a graphics chip: every model in the game's ROM is turned once into a list of
// triangles the chip can read, and each step only sends where the models are. Shared by the 3DS (gpu3d_3ds.cpp)
// and a software stand-in on the PC (gpu3d_soft.cpp) that follows the same rules, to check the pictures.
#pragma once
#include <stdint.h>
#include <vector>

struct GVert { int16_t x, y, z, one; int16_t s, t; int8_t nx, ny, nz, nw; };   // 16 bytes, as the chip reads them

struct GTexture {                        // a window of a texture page in one palette, or the palette itself
    int w, h;                            // powers of two; texel (0,0) is the window's corner
    uint64_t key;
    uint32_t pal_version, used;          // picture number it was last used in
    void* chip;                          // the backend's copy
    uint32_t base[256];                  // the colours it was made with; the current ones may differ by a tint:
    uint64_t filled;                     // 512x512 ones are made in 64 blocks of 64x64, as shapes come to need them
    uint8_t keep; uint32_t tint;         // shown = made * keep / 255 + tint * (255 - keep) / 255   (keep 255: no tint)
};
struct GDraw {
    const GVert* v; int count;
    GTexture* tex;
    float mvp[16];                       // row by row; clip = mvp * (x, y, z, 1), depth -1 (near) .. 1 as in OpenGL
    float light[3];                      // object space; brightness to add (0..1) = max(0, dot(unit normal, light))
    float su, ou, sv, ov;                // texture coordinates 0..1: u = t * su + ou (across), v = s * sv + ov (down)
    int8_t cull;                         // 0 both sides, 1 / -1: draw counter-clockwise / clockwise (y up) only
    bool blend, lit, flat;
    uint8_t keep; uint32_t tint;         // see GTexture
    uint8_t bank_mode; uint32_t bank_rgb;   // colour change of this palette bank: 0 none, 1 add, 2 subtract
};
struct GFrame {
    std::vector<GDraw> draws;            // solid ones first
    int solid;
    uint32_t fade_add, fade_sub;         // the whole 3D picture: colours to add, then subtract (0xRRGGBB)
    int view[4];                         // left, right, top, bottom in 512x512 picture coordinates
};
// what a backend provides
void* gback_mesh_alloc(size_t bytes);
void gback_mesh_reset(void);                 // nothing on the chip uses the meshes any more; start again
void gback_mesh_ready(const void* p, size_t bytes);
void gback_texture(GTexture* t, const uint32_t* argb);      // create or refresh; argb is t->w * t->h, row by row
bool gback_ready(GTexture* t);                              // false: no room for it now, try again later
void gback_block(GTexture* t, int bx, int by, const uint8_t* dots, int stride, const uint32_t* clut, const uint16_t* clut16);      // one 64x64 block of a 512x512 texture
void gback_texture_free(GTexture* t);
struct G2Frame;
void gback_draw(const GFrame& f, const G2Frame& g);          // f.draws may be empty: only 2D

// called from video3d.cpp
struct GModelRef {
    const uint16_t* verts; size_t nverts;      // the whole vertex ROM
    uint32_t offset;                           // the model
    uint16_t flags, palstate, scrollx, scrolly;
    uint16_t scale[3];                         // applied to x, y, z when flags & 0x40
    uint8_t wrap[32];
    const float *object, *modelview, *projection, *light;
    float strength, offx, offy;
    int view[4];
};
void gpu3d_model(const GModelRef& m);
bool gpu3d_make_room(void);                    // for the backend: forget the texture unused for longest; false: all are needed
void gpu3d_clear(void);                        // at the vertical blank, when the arcade empties its 3D picture
bool gpu3d_picture(void);                      // draws the 2D as it is now and the 3D collected
struct GStats { uint32_t draws, tris, models, new_models, new_tex, retex, blocks, textures, texbytes, meshbytes; };
extern GStats g_gstats;
