// The 64 MB (Warriors Rage: 128 MB) of 2D art, kept packed (packed.h): about 23 MB (49 MB).
#include "gpu2d.h"
#include "packed.h"
#include "romfs.h"
#include "hw.h"
#include "games.h"
#include <cstdio>
#include <cstring>
#include <string>
namespace {
constexpr uint32_t BLOCK = Packed::BLOCK;
Packed g_art;
void read(std::vector<uint8_t>& v, const std::string& path) {
    if (!romfs_read(path, v) || v.size() < 0x400000) hw_fatal("can't read %s", path.c_str());
}
}

void art2d_load(const char* rom_dir, const char* cache_file) {
    const uint32_t REGION = game().tile_chip * 8, BLOCKS = REGION / BLOCK * 2;      // bytes of tiles (and of sprites)
    g_art.begin(BLOCKS, 384);
    if (g_art.load(cache_file)) { fprintf(stderr, "[art] 2D art from the card, %u MB\n", (unsigned)g_art.chunks); return; }
    g_art.begin(BLOCKS, 384);
    const GameRoms& G = game();
    const std::string d = std::string(rom_dir) + "/" + G.dir + "/";
    static uint8_t out[BLOCK];
    std::vector<uint8_t> f[4];
    // tile layers: two 4-bit tiles share each 8-bit one; put next to each other as MAME's hng64_reorder does
    for (int p = 0; p < 2; p++) {
        for (int i = 0; i < 4; i++) read(f[i], d + G.tiles[p * 4 + i]);
        for (uint32_t b = 0; b < REGION / 2 / BLOCK; b++) {
            for (uint32_t t = 0; t < BLOCK / 64; t++) {
                const uint32_t at = (b * BLOCK + t * 64) / 4;           // where the 32 bytes start in each file
                uint8_t* o = out + t * 64;
                for (int i = 0; i < 16; i++) { o[i * 2] = f[2][at + i]; o[i * 2 + 1] = f[3][at + i]; o[32 + i * 2] = f[0][at + i]; o[33 + i * 2] = f[1][at + i]; }
            }
            g_art.add(p * (REGION / 2 / BLOCK) + b, out);
        }
    }
    for (int p = 0; p < 2; p++) {
        for (int i = 0; i < 4; i++) read(f[i], d + G.sprites[p * 4 + i]);
        for (uint32_t b = 0; b < REGION / 2 / BLOCK; b++) {
            const uint32_t at = b * BLOCK / 4;
            if (at >= f[0].size()) { memset(out, 0, BLOCK); g_art.add(BLOCKS / 2 + p * (REGION / 2 / BLOCK) + b, out); continue; }      // (no chips there)
            for (uint32_t i = 0; i < BLOCK / 4; i++) { out[i * 4] = f[0][at + i]; out[i * 4 + 1] = f[1][at + i]; out[i * 4 + 2] = f[2][at + i]; out[i * 4 + 3] = f[3][at + i]; }
            g_art.add(BLOCKS / 2 + p * (REGION / 2 / BLOCK) + b, out);
        }
    }
    fprintf(stderr, "[art] 2D art packed: %u MB in %.1f MB\n", (unsigned)(REGION >> 19), g_art.total / 1048576.0);
    g_art.save(cache_file);
}
const uint8_t* art2d_block(bool sprites, uint32_t offset) {
    return g_art.block(offset / BLOCK + (sprites ? g_art.blocks / 2 : 0)) + offset % BLOCK;
}
