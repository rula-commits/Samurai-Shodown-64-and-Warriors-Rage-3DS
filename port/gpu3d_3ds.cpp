// gpu3d.h on the 3DS's graphics chip (citro3d).
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "gpu3d.h"
#include "gpu2d.h"
#include "model_shbin.h"
#include "gpu3d_3ds.h"

float g_gpu_ms;                    // the chip's time for the last picture it finished
bool g_gpu_on;
bool g_gpu_dead;
GFlush g_flush;
extern "C" { extern u32 __ctru_linear_heap, __ctru_linear_heap_size; }
namespace {
constexpr size_t POOL = 3 * 1024 * 1024;
uint8_t* s_pool; size_t s_pool_used;
C3D_RenderTarget* s_target;
DVLB_s* s_dvlb; shaderProgram_s s_prog;
int u_mvp, u_texmap, u_light;
// the 2D: its pieces in two shared pictures, drawn at the arcade's own size into two off-screen pictures, then shrunk smoothly
C3D_Tex s_atlas[G2_ATLASES], s_flat2d[2]; C3D_RenderTarget* s_to2d[2];
GVert* s_verts2d[2]; int s_verts_now;
GVert* s_whole;                                           // two triangles that cover the picture; then two for the 3D shapes' own
// The 3D slider: the shapes are drawn once, on a clear picture of their own, and then put between the 2D of each eye.
C3D_RenderTarget *s_right, *s_to3d; C3D_Tex s_flat3d; bool s_stereo;
u32* s_swizzled[4];

// ---- what the processor wrote and the chip has not been given yet ------------------------------------------
struct Span { u32 at, end; };
Span s_wrote[512]; int s_nwrote; bool s_wrote_all = true;      // (all: the first picture, or too many to list)
void wrote(const void* p, size_t n) {
    const u32 at = (u32)p, end = at + n;
    for (int i = s_nwrote - 1; i >= 0 && i >= s_nwrote - 8; i--) if (s_wrote[i].at <= at && s_wrote[i].end >= end) return;
    if (s_nwrote == 512) { s_wrote_all = true; return; }
    s_wrote[s_nwrote++] = {at, end};
}
float us_since(u64 t0) { return (float)(svcGetSystemTick() - t0) * 1000 / CPU_TICKS_PER_MSEC; }
// Before a picture. True: everything listed has been written out. False: the end of the picture must write out everything.
bool hand_over(const G2Frame& g) {
    int corners = 0;
    for (const auto* list : {&g.below, &g.over}) for (const G2Batch& b : *list) corners = std::max(corners, b.first + b.count);
    if (corners) wrote(g.v, corners * sizeof(GVert));
    for (int a = 0; a < G2_ATLASES; a++) {
        const int step = a ? 8 : 16, row = G2_ATLAS_W[a] * step * 2;
        for (uint64_t f = g2_fresh[a]; f; f &= f - 1) wrote((const uint8_t*)s_atlas[a].data + __builtin_ctzll(f) * row, row);
        g2_fresh[a] = 0;
    }
    g_flush.pictures++;
    const bool all = s_wrote_all; const int n = s_nwrote;
    s_wrote_all = false; s_nwrote = 0;
    if (all) { g_flush.whole++; return false; }
    std::sort(s_wrote, s_wrote + n, [](const Span& a, const Span& b) { return a.at < b.at; });
    int k = 0; u32 bytes = 0;
    for (int i = 0; i < n; i++) {                          // (a small gap costs less than one more call)
        if (k && s_wrote[i].at <= s_wrote[k - 1].end + 4096) s_wrote[k - 1].end = std::max(s_wrote[k - 1].end, s_wrote[i].end);
        else s_wrote[k++] = s_wrote[i];
    }
    for (int i = 0; i < k; i++) bytes += s_wrote[i].end - s_wrote[i].at;
    if (k * g_flush.small + bytes * (g_flush.large / 1048576) > g_flush.all) { g_flush.whole++; return false; }
    for (int i = 0; i < k; i++) GSPGPU_FlushDataCache((const void*)s_wrote[i].at, s_wrote[i].end - s_wrote[i].at);
    g_flush.parts += k; g_flush.kbytes += bytes >> 10;
    return true;
}

// position inside an 8x8 tile, in the order the chip reads
uint8_t s_morton[64];
inline u16 to16(uint32_t c) { return (u16)((c >> 8 & 0xf800) | (c >> 5 & 0x7c0) | (c >> 2 & 0x3e) | c >> 31); }
void swizzle(u16* out, const uint32_t* in, int w, int h) {      // 0xAARRGGBB rows -> tiles of RGBA5551
    for (int ty = 0; ty < h; ty += 8) for (int tx = 0; tx < w; tx += 8) {
        const uint32_t* s = in + ty * w + tx;
        for (int y = 0; y < 8; y++, s += w) for (int x = 0; x < 8; x++) out[s_morton[y * 8 + x]] = to16(s[x]);
        out += 64;
    }
}
void swizzle32(u32* out, const uint32_t* in, int w, int h) {    // the same in full colour (the plain-colour picture has half see-through ones)
    for (int ty = 0; ty < h; ty += 8) for (int tx = 0; tx < w; tx += 8) {
        const uint32_t* s = in + ty * w + tx;
        for (int y = 0; y < 8; y++, s += w) for (int x = 0; x < 8; x++) { const uint32_t c = s[x]; out[s_morton[y * 8 + x]] = c << 8 | c >> 24; }
        out += 64;
    }
}
void halve(uint32_t* out, const uint32_t* in, int w, int h) {   // average of the visible ones of each four
    for (int y = 0; y < h; y += 2) for (int x = 0; x < w; x += 2) {
        const uint32_t c[4] = {in[y * w + x], in[y * w + x + 1], in[(y + 1) * w + x], in[(y + 1) * w + x + 1]};
        if ((c[0] & c[1] & c[2] & c[3]) >> 24 == 255) {
            uint32_t rb = 0, g = 0;
            for (uint32_t v : c) { rb += v & 0xff00ff; g += v & 0xff00; }
            *out++ = 0xff000000u | ((rb >> 2) & 0xff00ff) | ((g >> 2) & 0xff00);
        } else {
            uint32_t rb = 0, g = 0, n = 0;
            for (uint32_t v : c) if (v >> 24) { rb += v & 0xff00ff; g += v & 0xff00; n++; }
            *out++ = n < 2 ? 0 : 0xff000000u | (((rb >> 16) / n) << 16) | (((g >> 8) / n) << 8) | ((rb & 0xffff) / n);
        }
    }
}
}

void* gback_mesh_alloc(size_t n) {
    if (s_pool_used + n > POOL) return nullptr;
    void* p = s_pool + s_pool_used; s_pool_used += n; return p;
}
// Wait until the chip has finished what it was given, but never for ever: a frozen chip must not freeze the game.
static bool chip_ready(void) {
    if (g_gpu_dead) return false;
    if (gxCmdQueueWait(nullptr, 0)) return true;            // (it looks at the queue in use, whatever we pass)
    const u64 t0 = svcGetSystemTick();
    while (!gxCmdQueueWait(nullptr, 0)) {
        if (svcGetSystemTick() - t0 > 3000ull * (u64)CPU_TICKS_PER_MSEC) { g_gpu_dead = true; return false; }
        svcSleepThread(100000);
    }
    return true;
}
static void measure_flush(void) {
    void* const p = s_atlas[0].data;
    u64 t0;
    memset(p, 0, 1048576); t0 = svcGetSystemTick(); GSPGPU_FlushDataCache((void*)__ctru_linear_heap, __ctru_linear_heap_size); g_flush.all = us_since(t0);
    memset(p, 0, 1048576); t0 = svcGetSystemTick(); GSPGPU_FlushDataCache(p, 1048576); g_flush.large = us_since(t0);
    memset(p, 0, 4096); t0 = svcGetSystemTick(); GSPGPU_FlushDataCache(p, 4096); g_flush.small = us_since(t0);
}
void gback_mesh_reset(void) { chip_ready(); s_pool_used = 0; }
void gback_mesh_ready(const void* p, size_t n) { GSPGPU_FlushDataCache(p, n); }

static C3D_Tex* chip_texture(GTexture* t, bool mips) {
    C3D_Tex* x = (C3D_Tex*)t->chip;
    if (!x) {
        x = (C3D_Tex*)calloc(1, sizeof *x);
        bool ok;
        do ok = mips ? C3D_TexInitMipmap(x, t->w, t->h, GPU_RGBA5551) : C3D_TexInit(x, t->w, t->h, t->w == 64 ? GPU_RGBA8 : GPU_RGBA5551);
        while (!ok && gpu3d_make_room());
        if (!ok) { free(x); t->pal_version = 0; static int said; if (said++ < 20) fprintf(stderr, "[gpu] no room for a texture\n"); return nullptr; }
        C3D_TexSetWrap(x, GPU_REPEAT, GPU_REPEAT);
        C3D_TexSetFilter(x, GPU_NEAREST, mips ? GPU_LINEAR : GPU_NEAREST);
        if (mips) { C3D_TexSetFilterMipmap(x, GPU_NEAREST); x->maxLevel = 3; }
        t->chip = x;
    }
    return x;
}
// The chip's zigzag order puts each 2x2 square of dots next to each other: a smaller copy is the average of every four.
static inline u16 four(const u16* p) {
    const u32 a = p[0], b = p[1], c = p[2], d = p[3];
    auto wide = [](u32 v) { return (v | v << 16) & 0x07C0F83Eu; };
    u32 s;
    if (a & b & c & d & 1) s = (wide(a) + wide(b) + wide(c) + wide(d)) >> 2;
    else {
        const int n = (a & 1) + (b & 1) + (c & 1) + (d & 1);
        if (n < 2) return 0;
        s = (a & 1 ? wide(a) : 0) + (b & 1 ? wide(b) : 0) + (c & 1 ? wide(c) : 0) + (d & 1 ? wide(d) : 0);
        s = n == 2 ? s >> 1 : (s + wide(a & 1 ? a : b)) >> 2;      // (of three, one counts twice)
    }
    s &= 0x07C0F83Eu;
    return (u16)(s | s >> 16 | 1);
}
void gback_block(GTexture* t, int bx, int by, const uint8_t* d, int stride, const uint32_t*, const uint16_t* clut) {
    const bool fresh = !t->chip;
    C3D_Tex* x = chip_texture(t, true);
    if (!x) return;
    if (fresh) { const size_t n = C3D_TexCalcTotalSize(x->size, x->maxLevel); memset(x->data, 0, n); wrote(x->data, n); }
    u16* base = (u16*)x->data;
    if (!fresh) wrote(base + by * 8 * 64 * 64, 8 * 64 * 64 * 2);      // (the whole row of blocks: often more of it follow)
    for (int ty = 0; ty < 8; ty++) for (int tx = 0; tx < 8; tx++) {
        u16* o = base + ((by * 8 + ty) * 64 + bx * 8 + tx) * 64;
        const uint8_t* s = d + (ty * stride + tx) * 8;
        static const uint8_t Z[8] = {0, 2, 8, 10, 32, 34, 40, 42};
        for (int y = 0; y < 8; y++, s += stride) {
            u16* q = o + Z[y];
            q[0] = clut[s[0]]; q[1] = clut[s[1]]; q[4] = clut[s[2]]; q[5] = clut[s[3]];
            q[16] = clut[s[4]]; q[17] = clut[s[5]]; q[20] = clut[s[6]]; q[21] = clut[s[7]];
        }
    }
    for (int l = 0, w = 64, n = 8; l < 3; l++, w /= 2, n /= 2) {      // w: tiles in a row of the whole texture, n: of the block
        u16* small = base + w * w * 64;
        for (int ty = 0; ty < n; ty++) for (int tx = 0; tx < n; tx++) {
            const u16* s = base + ((by * n + ty) * w + bx * n + tx) * 64;
            u16* o = small + ((by * n / 2 + ty / 2) * (w / 2) + bx * n / 2 + tx / 2) * 64 + ((ty & 1) * 2 + (tx & 1)) * 16;
            for (int i = 0; i < 16; i++) o[i] = four(s + i * 4);
        }
        if (!fresh) wrote(small + by * n / 2 * (w / 2) * 64, n / 2 * (w / 2) * 64 * 2);
        base = small;
    }
}
void gback_texture(GTexture* t, const uint32_t* argb) {
    const bool mips = t->w >= 128 && t->h >= 128;
    C3D_Tex* x = chip_texture(t, mips);
    if (!x) return;
    if (t->w == 64) swizzle32((u32*)x->data, argb, t->w, t->h);
    u16* o = (u16*)x->data;
    if (t->w != 64) swizzle(o, argb, t->w, t->h);
    if (mips) {
        static uint32_t small[256 * 256 + 128 * 128 + 64 * 64];
        const uint32_t* from = argb; uint32_t* to = small; int w = t->w, h = t->h;
        for (int l = 0; l < 3; l++) {
            o += w * h; halve(to, from, w, h); w /= 2; h /= 2;
            swizzle(o, to, w, h); from = to; to += w * h;
        }
    }
    GSPGPU_FlushDataCache(x->data, C3D_TexCalcTotalSize(x->size, x->maxLevel));
}
bool gback_ready(GTexture* t) { return t->chip; }
void gback_texture_free(GTexture* t) { if (C3D_Tex* x = (C3D_Tex*)t->chip) { C3D_TexDelete(x); free(x); t->chip = nullptr; } }

uint16_t* g2back_atlas(int i) { return (uint16_t*)s_atlas[i].data; }
GVert* g2back_verts(void) { s_verts_now ^= 1; return s_verts2d[s_verts_now]; }
// Two pictures that are never drawn at the same time share a depth buffer. The chip is quicker when a picture and its
// depth are in different halves of its memory; citro3d puts each new one where more is free, so the order here matters:
//   first half: the 2D pictures, the 3D's depth      second half: the 2D's depth, the screens, the 3D's own picture
static bool start_flat2d(int i) {
    if (!C3D_TexInitVRAM(&s_flat2d[i], 512, 512, GPU_RGBA8)) return false;
    C3D_TexSetFilter(&s_flat2d[i], GPU_LINEAR, GPU_LINEAR);
    s_to2d[i] = i ? C3D_RenderTargetCreateFromTex(&s_flat2d[i], GPU_TEXFACE_2D, 0, (C3D_DEPTHTYPE){-1}) : C3D_RenderTargetCreateFromTex(&s_flat2d[i], GPU_TEXFACE_2D, 0, GPU_RB_DEPTH16);
    // (who is in front is marked the same way in both, so the second may find the first one's marks)
    if (i && s_to2d[1]) C3D_FrameBufDepth(&s_to2d[1]->frameBuf, s_to2d[0]->frameBuf.depthBuf, GPU_RB_DEPTH16);
    return s_to2d[i];
}
static bool start_2d(void) {
    for (int i = 0; i < G2_ATLASES; i++) {
        if (!C3D_TexInit(&s_atlas[i], G2_ATLAS_W[i], G2_ATLAS_H[i], GPU_RGBA5551)) return false;
        memset(s_atlas[i].data, 0, s_atlas[i].size);
        C3D_TexSetFilter(&s_atlas[i], GPU_NEAREST, GPU_NEAREST);
    }
    for (int i = 0; i < 2; i++) {
        if (!(s_verts2d[i] = (GVert*)linearMemAlign(G2_MAXQUADS * 6 * sizeof(GVert), 0x80))) return false;
    }
    if (!(s_whole = (GVert*)linearMemAlign(12 * sizeof(GVert), 0x80))) return false;
    static const uint8_t corner[6] = {0, 1, 2, 1, 3, 2};
    for (int i = 0; i < 6; i++) {
        const bool r = corner[i] & 1, d = corner[i] & 2;
        s_whole[i] = {(int16_t)(r ? 100 : -100), (int16_t)(d ? -100 : 100), 0, 1, (int16_t)(d ? 448 : 0), (int16_t)(r ? 512 : 0), 0, 0, 100, 0};
        s_whole[6 + i] = {(int16_t)(r ? 100 : -100), (int16_t)(d ? 100 : -100), 0, 1, (int16_t)(d ? 360 : 40), (int16_t)(r ? 240 : 0), 0, 0, 100, 0};
    }
    GSPGPU_FlushDataCache(s_whole, 12 * sizeof(GVert));
    return true;
}
bool gpu3d_start(void) {
    for (int i = 0; i < 64; i++) s_morton[i] = (i & 1) | (i & 8) >> 2 | (i & 2) << 1 | (i & 16) >> 1 | (i & 4) << 2 | (i & 32);
    s_pool = (uint8_t*)linearMemAlign(POOL, 0x80);
    if (!s_pool || !C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) return false;
    if (!start_flat2d(0)) return false;
    s_target = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, (C3D_DEPTHTYPE){-1});
    void* deep = vramAllocAt(256 * 512 * 4, VRAM_ALLOC_A);     // for the 3D: on the screen, or on its own picture
    if (!deep) deep = vramAlloc(256 * 512 * 4);
    if (!s_target || !deep) return false;
    C3D_FrameBufDepth(&s_target->frameBuf, deep, GPU_RB_DEPTH24_STENCIL8);
    s_right = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, (C3D_DEPTHTYPE){-1});
    if (s_right && C3D_TexInitVRAM(&s_flat3d, 256, 512, GPU_RGBA8)) {
        C3D_TexSetFilter(&s_flat3d, GPU_NEAREST, GPU_NEAREST);
        s_to3d = C3D_RenderTargetCreateFromTex(&s_flat3d, GPU_TEXFACE_2D, 0, (C3D_DEPTHTYPE){-1});
        if (s_to3d) C3D_FrameBufDepth(&s_to3d->frameBuf, deep, GPU_RB_DEPTH24_STENCIL8);
    }
    if (!start_flat2d(1) || !start_2d()) return false;
    measure_flush();
    if (!s_to3d) fprintf(stderr, "[depth] no room for a second eye\n");
    s_dvlb = DVLB_ParseFile((u32*)model_shbin, model_shbin_len);
    shaderProgramInit(&s_prog);
    shaderProgramSetVsh(&s_prog, &s_dvlb->DVLE[0]);
    u_mvp = shaderInstanceGetUniformLocation(s_prog.vertexShader, "mvp");
    u_texmap = shaderInstanceGetUniformLocation(s_prog.vertexShader, "texmap");
    u_light = shaderInstanceGetUniformLocation(s_prog.vertexShader, "lightdir");
    return true;
}
static void screen_on(void) {
    gfxSetScreenFormat(GFX_TOP, GSP_BGR8_OES);
    gfxSetDoubleBuffering(GFX_TOP, true);
    for (int i = 0; i < (s_to3d ? 2 : 1); i++) C3D_RenderTargetSetOutput(i ? s_right : s_target, GFX_TOP, i ? GFX_RIGHT : GFX_LEFT,
        GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
        GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
    g_gpu_on = true;
}
void gpu3d_stop(void) {
    if (!g_gpu_on) return;
    g_gpu_on = false; g2_eyes = 0;
    if (s_stereo) { s_stereo = false; gfxSet3D(false); }
    if (chip_ready()) C3D_Fini();                          // (it would wait for a frozen chip for ever)
}

// colours as the chip takes them: 0xAABBGGRR
static u32 abgr(uint32_t rgb, u32 a) { return a << 24 | (rgb & 0xff) << 16 | (rgb & 0xff00) | ((rgb >> 16) & 0xff); }

static bool s_checking;
static bool usable(const float* m) {                       // numbers the chip cannot hold can freeze it too
    for (int i = 0; i < 16; i++) if (!(fabsf(m[i]) < 1e15f)) return false;
    return true;
}
static void vertices_from(const void* p) {
    C3D_BufInfo* bi = C3D_GetBufInfo();
    BufInfo_Init(bi);
    BufInfo_Add(bi, p, sizeof(GVert), 3, 0x210);
}
static void constants(float su, float sv, float ou, float ov, const float (*m)[4]) {
    C3D_FVec* u = C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, u_mvp, 4);
    for (int i = 0; i < 4; i++) u[i] = FVec4_New(m[i][0], m[i][1], m[i][2], m[i][3]);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, u_texmap, su, sv, ou, ov);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, u_light, 0, 0, 0, 0);
}
static void plain_stages(void) {
    for (int i = 0; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));
    C3D_TexEnv* e = C3D_GetTexEnv(0);
    C3D_TexEnvSrc(e, C3D_Both, GPU_TEXTURE0, GPU_CONSTANT, GPU_CONSTANT); C3D_TexEnvFunc(e, C3D_Both, GPU_REPLACE);
}
// one of the two off-screen pictures. Its colours are kept ready to be laid over something: already multiplied by how
// solid they are, with the alpha saying how much of what is behind they hide.
static void draw_2d(const G2Frame& g, const std::vector<G2Batch>& list, C3D_RenderTarget* to, int eye) {
    C3D_FrameDrawOn(to);
    C3D_SetViewport(0, 0, 512, 512);
    C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 0, 512, 448);
    // (1/32 of a dot aside: an edge exactly on a dot's middle would leave it to rounding which piece of the atlas is read)
    constexpr float X0 = -1 - 1 / 8192.f;
    float m[4][4] = {{1 / 4096.f, 0, 0, X0}, {0, 1 / 4096.f, 0, X0}, {0, 0, -1 / 2048.f, 0}, {0, 0, 0, 1}};
    vertices_from(g.v);
    C3D_AlphaTest(true, GPU_GREATER, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
    plain_stages();
    int atlas = -1, mode = 0, depth = -1, moved = 0; u32 add = 0, sub = 0;
    C3D_TexEnv* e;
    for (const G2Batch& b : list) {
        const int mv = eye * g2_shift(b.place);
        if (b.atlas != atlas || mv != moved) {
            moved = mv; m[0][3] = mv / 256.f + X0;
            atlas = b.atlas; C3D_TexBind(0, &s_atlas[atlas]);
            constants(0.125f / G2_ATLAS_W[atlas], -0.125f / G2_ATLAS_H[atlas], 0, 1, m);
        }
        if (b.add != add) {
            add = b.add; e = C3D_GetTexEnv(0); C3D_TexEnvFunc(e, C3D_RGB, add ? GPU_ADD : GPU_REPLACE); C3D_TexEnvColor(e, abgr(add, 255));
        }
        if (b.sub != sub) {
            sub = b.sub; e = C3D_GetTexEnv(1); C3D_TexEnvInit(e);
            if (sub) { C3D_TexEnvSrc(e, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT); C3D_TexEnvFunc(e, C3D_RGB, GPU_SUBTRACT); C3D_TexEnvColor(e, abgr(sub, 255)); }
        }
        if (b.mode != mode) {
            mode = b.mode; e = C3D_GetTexEnv(2); C3D_TexEnvInit(e);
            if (mode != G2_OPAQUE) {
                C3D_TexEnvSrc(e, C3D_Both, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT); C3D_TexEnvFunc(e, C3D_Both, GPU_MODULATE);
                C3D_TexEnvColor(e, mode == G2_HALF ? 0x80808080 : 0x01ffffff);
            }
        }
        if (b.depth != depth) {
            depth = b.depth;
            if (depth == G2_NODEPTH) C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
            else if (depth == G2_MARK) C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_DEPTH);
            else C3D_DepthTest(true, depth == G2_FRONT ? GPU_EQUAL : GPU_GEQUAL, GPU_WRITE_COLOR);
        }
        if (mv && &b == &list.front() && b.depth == G2_NODEPTH) {      // the farthest layer may end where it is moved from: its own edge fills that
            m[0][3] = X0; constants(0.125f / G2_ATLAS_W[atlas], -0.125f / G2_ATLAS_H[atlas], 0, 1, m);
            C3D_SetScissor(GPU_SCISSOR_NORMAL, mv < 0 ? 512 + mv : 0, 0, mv < 0 ? 512 : mv, 448);
            C3D_DrawArrays(GPU_TRIANGLES, b.first, b.count);
            C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 0, 512, 448);
            m[0][3] = mv / 256.f + X0; constants(0.125f / G2_ATLAS_W[atlas], -0.125f / G2_ATLAS_H[atlas], 0, 1, m);
        }
        C3D_DrawArrays(GPU_TRIANGLES, b.first, b.count);
    }
}
static void lay_2d(int which) {                            // an off-screen picture onto the screen
    C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 40, 240, 360);
    static const float m[4][4] = {{0, 0.01f, 0, 0}, {-0.01f, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 1}};
    vertices_from(s_whole);
    constants(1 / 512.f, 1 / 512.f, 0, 0, m);
    plain_stages();
    C3D_TexBind(0, &s_flat2d[which]);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaTest(which == 1, GPU_GREATER, 0);
    if (which) C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
    else C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    C3D_DrawArrays(GPU_TRIANGLES, 0, 6);
}
static void lay_3d(void) {                                 // the shapes' own picture onto the screen, dot for dot
    C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 40, 240, 360);
    static const float m[4][4] = {{0.01f, 0, 0, 0}, {0, 0.01f, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 1}};
    vertices_from(s_whole);
    constants(1 / 256.f, 1 / 512.f, 0, 0, m);
    plain_stages();
    C3D_TexBind(0, &s_flat3d);
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C3D_AlphaTest(true, GPU_GREATER, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
    C3D_DrawArrays(GPU_TRIANGLES, 6, 6);
}
static void draw_3d(const GFrame& f, const G2Frame& g, bool alone) {      // alone: on a clear picture
    const int vl = f.view[0] * 320 / 512, vr = f.view[1] * 320 / 512, vt = f.view[2] * 240 / 512, vb = f.view[3] * 240 / 512;
    C3D_SetScissor(GPU_SCISSOR_NORMAL, 240 - vb, 40 + 320 - vr, 240 - vt, 40 + 320 - vl);

    vertices_from(s_pool);
    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
    C3D_AlphaTest(true, GPU_GREATER, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    const GPU_BLENDFACTOR keep = alone ? GPU_ONE_MINUS_SRC_ALPHA : GPU_ZERO;     // (how much of what is behind each dot hides)

    C3D_TexEnv* e;
    // 0: the texture, moved towards the tint     1: palette bank change     2: light, and see-through shapes
    // 3, 4: the fade of the whole picture
    e = C3D_GetTexEnv(0); C3D_TexEnvInit(e);
    C3D_TexEnvSrc(e, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_CONSTANT); C3D_TexEnvOpRgb(e, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
    C3D_TexEnvFunc(e, C3D_RGB, GPU_INTERPOLATE);
    C3D_TexEnvSrc(e, C3D_Alpha, GPU_TEXTURE0, GPU_TEXTURE0, GPU_TEXTURE0); C3D_TexEnvFunc(e, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(e, 0xff000000);
    e = C3D_GetTexEnv(1); C3D_TexEnvInit(e);
    e = C3D_GetTexEnv(2); C3D_TexEnvInit(e);
    C3D_TexEnvSrc(e, C3D_RGB, GPU_PREVIOUS, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR); C3D_TexEnvFunc(e, C3D_RGB, GPU_REPLACE);
    C3D_TexEnvSrc(e, C3D_Alpha, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT); C3D_TexEnvFunc(e, C3D_Alpha, GPU_MODULATE);
    C3D_TexEnvColor(e, 0xffffffff);
    for (int i = 0; i < 2; i++) {
        const uint32_t c = i ? f.fade_sub : f.fade_add;
        e = C3D_GetTexEnv(3 + i); C3D_TexEnvInit(e);
        if (!c) continue;
        C3D_TexEnvSrc(e, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT); C3D_TexEnvFunc(e, C3D_RGB, i ? GPU_SUBTRACT : GPU_ADD);
        C3D_TexEnvColor(e, abgr(c, 255));
    }
    C3D_TexEnvInit(C3D_GetTexEnv(5));

    // what the chip was last told, to tell it only what changes
    u32 tint = 0xff000000, bank = 0; int cull = 99, lit = 0, half = 0;
    const GTexture* tex = nullptr; bool blending = false;
    for (int i = 0; i < (int)f.draws.size(); i++) {
        const GDraw& d = f.draws[i];
        if (g.no3d || !d.tex->chip || d.count < 3 || !usable(d.mvp)) continue;
        const bool want_blend = d.blend;
        if (want_blend != blending) {
            blending = want_blend;
            if (blending) C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, keep);
            else C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
        }
        if (d.tex != tex) { tex = d.tex; C3D_TexBind(0, (C3D_Tex*)tex->chip); }
        if (d.cull != cull) { cull = d.cull; C3D_CullFace(!cull ? GPU_CULL_NONE : cull > 0 ? GPU_CULL_BACK_CCW : GPU_CULL_FRONT_CCW); }
        const u32 tn = abgr(d.tint, d.keep);
        if (tn != tint) { tint = tn; C3D_TexEnvColor(C3D_GetTexEnv(0), tint); }
        const u32 bk = d.bank_mode ? (u32)d.bank_mode << 24 | d.bank_rgb : 0;
        if (bk != bank) {
            bank = bk; e = C3D_GetTexEnv(1); C3D_TexEnvInit(e);
            if (bk) {
                C3D_TexEnvSrc(e, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_CONSTANT);
                C3D_TexEnvFunc(e, C3D_RGB, d.bank_mode == 1 ? GPU_ADD : GPU_SUBTRACT);
                C3D_TexEnvColor(e, abgr(d.bank_rgb, 255));
            }
        }
        if (d.lit != lit) { lit = d.lit; C3D_TexEnvFunc(C3D_GetTexEnv(2), C3D_RGB, lit ? GPU_ADD : GPU_REPLACE); }
        const int h = d.blend && !d.flat;
        if (h != half) { half = h; C3D_TexEnvColor(C3D_GetTexEnv(2), half ? 0x80ffffff : 0xffffffff); }

        // The screen is on its side: x becomes up, y becomes left. Depth goes from -1..1 to -1..0 (near .. far).
        C3D_FVec* m = C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, u_mvp, 4);
        const float* s = d.mvp;
        m[0] = FVec4_New(s[4], s[5], s[6], s[7]);
        m[1] = FVec4_New(-s[0], -s[1], -s[2], -s[3]);
        m[2] = FVec4_New((s[8] - s[12]) * 0.5f, (s[9] - s[13]) * 0.5f, (s[10] - s[14]) * 0.5f, (s[11] - s[15]) * 0.5f);
        m[3] = FVec4_New(s[12], s[13], s[14], s[15]);
        C3D_FVUnifSet(GPU_VERTEX_SHADER, u_texmap, d.su, -d.sv, d.ou, 1.0f - d.ov);      // the chip counts texture rows from the bottom
        C3D_FVUnifSet(GPU_VERTEX_SHADER, u_light, d.lit ? d.light[0] : 0, d.lit ? d.light[1] : 0, d.lit ? d.light[2] : 0, 0);
        C3D_DrawArrays(GPU_TRIANGLES, (int)(d.v - (const GVert*)s_pool), d.count);
    }
}
void gback_draw(const GFrame& f, const G2Frame& g) {
    if (!chip_ready()) return;
    if (!g_gpu_on && !s_checking) screen_on();
    if (!C3D_FrameBegin(0)) return;
    const u64 t0 = svcGetSystemTick();
    if (s_checking) s_wrote_all = true;
    const u8 flush = hand_over(g) ? GX_CMDLIST_FLUSH : 0;
    float took = us_since(t0);
    g_gpu_ms = C3D_GetDrawingTime();
    const bool behind = g.on && !g.below.empty(), before = g.on && !g.over.empty();
    if (s_checking) g2_eyes = f.draws.empty() ? 0 : 1;      // (both ways are tried before the game starts)
    const bool stereo = g2_eyes > 0 && s_to3d;
    if (!s_checking && stereo != s_stereo) { s_stereo = stereo; gfxSet3D(stereo); }
    C3D_BindProgram(&s_prog);
    C3D_AttrInfo* at = C3D_GetAttrInfo();
    AttrInfo_Init(at);
    AttrInfo_AddLoader(at, 0, GPU_SHORT, 4);
    AttrInfo_AddLoader(at, 1, GPU_SHORT, 2);
    AttrInfo_AddLoader(at, 2, GPU_BYTE, 4);
    C3D_DepthMap(true, -1.0f, 0.0f);
    C3D_CullFace(GPU_CULL_NONE);
    if (stereo) {
        C3D_RenderTargetClear(s_to3d, C3D_CLEAR_ALL, 0, 0);
        C3D_FrameDrawOn(s_to3d);
        C3D_SetViewport(0, 40, 240, 320);
        draw_3d(f, g, true);
        C3D_CullFace(GPU_CULL_NONE);
    }
    for (int eye = stereo ? -1 : 0; eye <= 1; eye += 2) {      // left, right; or one for both
        C3D_RenderTarget* to = eye > 0 ? s_right : s_target;
        if (eye > 0) C3D_FrameSplit(flush);                    // what is drawn so far first: a clear does not wait for it by itself
        C3D_RenderTargetClear(to, stereo ? C3D_CLEAR_COLOR : C3D_CLEAR_ALL, g.fill << 8 | 0xff, 0);
        if (behind) C3D_RenderTargetClear(s_to2d[0], C3D_CLEAR_ALL, g.fill << 8 | 0xff, 0);
        if (before) C3D_RenderTargetClear(s_to2d[1], C3D_CLEAR_ALL, 0, 0);
        if (behind) draw_2d(g, g.below, s_to2d[0], eye);
        if (before) draw_2d(g, g.over, s_to2d[1], eye);
        C3D_FrameDrawOn(to);
        // The arcade's 4:3 picture in the middle of the wide screen: 320 of 400 columns (the screen lies on its side).
        C3D_SetViewport(0, 40, 240, 320);
        if (behind) lay_2d(0);
        if (stereo) lay_3d(); else { draw_3d(f, g, false); C3D_CullFace(GPU_CULL_NONE); }
        if (before) lay_2d(1);
        if (!eye) break;
    }
    const u64 t1 = svcGetSystemTick();
    C3D_FrameEnd(flush);
    took += us_since(t1); g_flush.us += took;
    if (!s_checking) g2_eyes = s_to3d ? osGet3DSliderState() : 0;      // for the next picture
}

int gpu3d_check(void (*step)(int, bool)) {
    s_checking = true;
    static uint32_t dots[64 * 64];
    for (int i = 0; i < 64 * 64; i++) dots[i] = 0xff000000u | (uint32_t)i * 1037;
    GTexture small = {}, big = {};
    small.w = small.h = 64; big.w = big.h = 512;
    gback_texture(&small, dots);
    static uint8_t spots[64 * 64]; static uint16_t inks[256]; static uint32_t none[256];
    for (int i = 0; i < 4096; i++) spots[i] = (uint8_t)i;
    for (int i = 0; i < 256; i++) inks[i] = (uint16_t)(i * 259 | 1);
    gback_block(&big, 0, 0, spots, 64, none, inks);
    GVert* v = (GVert*)gback_mesh_alloc(3 * sizeof(GVert));
    int worked = 0;
    G2Frame g = {};
    GVert* q = g2back_verts();
    if (v && small.chip && big.chip) {
        for (int i = 0; i < 3; i++) v[i] = {(int16_t)(i == 1 ? 90 : -90), (int16_t)(i == 2 ? 90 : -90), 0, 1, (int16_t)(i == 1 ? 63 : 0), (int16_t)(i == 2 ? 63 : 0), 0, 0, 100, 0};
        gback_mesh_ready(v, 3 * sizeof(GVert));
        GFrame f = {};
        f.view[1] = f.view[3] = 512;
        for (int n = 1; n <= 4; n++) {                     // an empty picture; one plain shape; one with everything; the 2D
            if (n == 2 || n == 3) {
                GDraw d = {};
                d.v = v; d.count = 3; d.tex = n == 2 ? &small : &big; d.keep = 255;
                d.mvp[0] = d.mvp[5] = 0.01f; d.mvp[15] = 1;
                d.su = d.sv = 1.0f / d.tex->w;
                if (n == 3) { d.lit = d.blend = true; d.light[2] = 0.2f; d.keep = 128; d.tint = 0xff0000; d.bank_mode = 1; d.bank_rgb = 0x101010; f.fade_sub = 0x101010; }
                f.draws.push_back(d); f.solid = (int)f.draws.size();
            }
            if (n == 4) {                                  // the 2D: a sprite behind, one in front, each marked first
                for (int i = 0; i < 6; i++) { q[i] = s_whole[i]; q[i].x = (int16_t)((s_whole[i].t ? 64 : 0) * 16); q[i].y = (int16_t)((s_whole[i].s ? 64 : 0) * 16); q[i].z = 1; q[i].s = s_whole[i].s ? 127 : 1; q[i].t = s_whole[i].t ? 127 : 1; }
                memset(s_atlas[0].data, 0xff, 512);
                g.on = true; g.v = q;
                g.below = {{0, 6, 0, G2_OPAQUE, G2_NODEPTH, 0x101010, 0}, {0, 6, 0, G2_OPAQUE, G2_MARK, 0, 0}, {0, 6, 0, G2_HALF, G2_FRONT, 0, 0x101010}};
                g.over = g.below;
            }
            step(n, false);                                // (written down before trying)
            gback_draw(f, g);
            if (!chip_ready()) break;
            worked = n; step(n, true);
        }
    }
    if (!g_gpu_dead) { memset(s_atlas[0].data, 0, 512); gback_texture_free(&small); gback_texture_free(&big); s_pool_used = 0; }
    s_checking = false; s_wrote_all = true;
    return worked;
}
