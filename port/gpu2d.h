// The arcade's 2D (tile layers and sprites) drawn by a graphics chip: every small piece on screen is kept in a
// shared picture (an "atlas"), and each step only sends where the pieces are. Shared by the 3DS and the PC check.
#pragma once
#include "gpu3d.h"

enum { G2_OPAQUE = 1, G2_ADD = 2, G2_HALF = 3 };              // how a batch joins what is behind it
enum { G2_NODEPTH, G2_MARK, G2_FRONT, G2_NOTBEHIND };         // sprites: who is in front is marked first, then only that is drawn
struct G2Batch { int first, count; uint8_t atlas, mode, depth; uint32_t add, sub; int8_t place = 0; };    // place: 31 farthest .. 0 nearest
struct G2Frame {
    bool on, no3d;
    uint32_t fill;                       // the colour behind everything, 0xRRGGBB
    const GVert* v;                      // x, y in sixteenths of an arcade pixel (512 x 448), z = order (more = nearer),
                                         // s, t in eighths of a texel (down, across)
    std::vector<G2Batch> below, over;    // behind and in front of the 3D
};
constexpr int G2_ATLASES = 2, G2_MAXQUADS = 6000;
constexpr int G2_ATLAS_W[G2_ATLASES] = {1024, 1024}, G2_ATLAS_H[G2_ATLASES] = {1024, 512};   // 16x16 pieces, 8x8 pieces
// Depth for the 3D slider: how far each eye sees a layer moved, in arcade pixels. The scenery goes into the screen, the
// life bars and the text come out a little, and what belongs to the fighters (blood, sparks) stays with them.
extern float g2_eyes;                    // the slider, 0 .. 1; 0 = one picture for both eyes
inline int g2_shift(int place) {
    const float d = place >= 16 ? (place - 16) * 0.4f : (place - 12) * 0.2f, v = d * g2_eyes;
    return (int)(v < 0 ? v - 0.5f : v + 0.5f);
}
struct G2Stats { uint32_t quads, made, full; };
extern G2Stats g_g2stats;

// the 2D art in memory, packed (art2d.cpp)
void art2d_load(const char* rom_dir, const char* cache_file);
const uint8_t* art2d_block(bool sprites, uint32_t offset);    // unpacked bytes at a 32 MB offset; good for its 4 KB block, until the next call

// from the backend
uint16_t* g2back_atlas(int which);                            // RGBA5551 in tiles of 8x8, each in the chip's zigzag order
extern uint64_t g2_fresh[G2_ATLASES];                         // rows of pieces drawn into since the chip last had them, one bit each
GVert* g2back_verts(void);                                    // room for G2_MAXQUADS * 6
void gpu2d_start(void);
const G2Frame& gpu2d_build(void);                             // reads the arcade's 2D memory as it is now
