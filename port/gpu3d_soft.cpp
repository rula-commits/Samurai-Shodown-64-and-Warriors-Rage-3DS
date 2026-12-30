// A software graphics chip that follows gpu3d.h, for looking at the pictures on the PC.
//   SS64_SHOTS=dir:every   saves dir/gpu_NNNNN.ppm (512x448)
#include "gpu3d.h"
#include "gpu2d.h"
#include "hw.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
void* gback_mesh_alloc(size_t n) { return malloc(n); }
void gback_mesh_reset(void) {}
void gback_mesh_ready(const void*, size_t) {}
void gback_texture(GTexture* t, const uint32_t* argb) { if (!t->chip) t->chip = malloc((size_t)t->w * t->h * 4); memcpy(t->chip, argb, (size_t)t->w * t->h * 4); }
void gback_block(GTexture* t, int bx, int by, const uint8_t* d, int stride, const uint32_t* clut, const uint16_t*) {
    if (!t->chip) t->chip = calloc((size_t)t->w * t->h, 4);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) ((uint32_t*)t->chip)[(by * 64 + y) * t->w + bx * 64 + x] = clut[d[y * stride + x]];
}
void gback_texture_free(GTexture* t) { free(t->chip); }
bool gback_ready(GTexture*) { return true; }
static uint16_t* s_atlas[2];
uint16_t* g2back_atlas(int i) { return s_atlas[i] = (uint16_t*)calloc(G2_ATLAS_W[i] * G2_ATLAS_H[i], 2); }
GVert* g2back_verts(void) { static GVert v[G2_MAXQUADS * 6]; return v; }
namespace {
constexpr int W = 512, H = 448;
float fb[H][W][3], zb[H][W];
struct V { float x, y, z, w, u, v, l; };
void tri(const GDraw& d, V a, V b, V c, const GFrame& f) {
    auto scr = [](const V& p, float& x, float& y) { x = (p.x / p.w + 1) * W / 2; y = (1 - p.y / p.w) * H / 2; };
    float x0, y0, x1, y1, x2, y2; scr(a, x0, y0); scr(b, x1, y1); scr(c, x2, y2);
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);        // y down: counter-clockwise (y up) is negative
    if (area == 0) return;
    if (d.cull == 1 && area > 0) return;
    if (d.cull == -1 && area < 0) return;
    const float sy = H / 512.0f;
    const int X0 = std::max({0, f.view[0], (int)std::floor(std::min({x0, x1, x2}))}), X1 = std::min({W - 1, f.view[1], (int)std::ceil(std::max({x0, x1, x2}))});
    const int Y0 = std::max({0, (int)(f.view[2] * sy), (int)std::floor(std::min({y0, y1, y2}))}), Y1 = std::min({H - 1, (int)(f.view[3] * sy), (int)std::ceil(std::max({y0, y1, y2}))});
    const uint32_t* tx = (const uint32_t*)d.tex->chip;
    for (int y = Y0; y <= Y1; y++) for (int x = X0; x <= X1; x++) {
        const float px = x + 0.5f, py = y + 0.5f;
        const float e0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area, e1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area, e2 = 1 - e0 - e1;
        if (e0 < 0 || e1 < 0 || e2 < 0) continue;
        const float z = e0 * a.z / a.w + e1 * b.z / b.w + e2 * c.z / c.w;
        if (z >= zb[y][x]) continue;
        const float iw = e0 / a.w + e1 / b.w + e2 / c.w;
        auto ip = [&](float V::*m) { return (e0 * a.*m / a.w + e1 * b.*m / b.w + e2 * c.*m / c.w) / iw; };
        const int u = (int)std::floor(ip(&V::u) * d.tex->w) & (d.tex->w - 1), v = (int)std::floor(ip(&V::v) * d.tex->h) & (d.tex->h - 1);
        const uint32_t t = tx[v * d.tex->w + u];
        if (!(t >> 24)) continue;
        zb[y][x] = z;
        const float al = (d.blend && !(d.flat && (t >> 24) == 255)) ? 0.5f : 1.0f, l = d.lit ? ip(&V::l) : 0;
        for (int k = 0; k < 3; k++) {
            const int sh = 16 - 8 * k;
            auto ch = [&](uint32_t q) { return ((q >> sh) & 255) / 255.0f; };
            float q = ch(t);
            q = q * d.keep / 255 + ch(d.tint) * (255 - d.keep) / 255;
            if (d.bank_mode == 1) q = std::min(1.0f, q + ch(d.bank_rgb)); else if (d.bank_mode == 2) q = std::max(0.0f, q - ch(d.bank_rgb));
            q = std::min(1.0f, q + l); q = std::min(1.0f, q + ch(f.fade_add)); q = std::max(0.0f, q - ch(f.fade_sub));
            fb[y][x][k] = q * al + fb[y][x][k] * (1 - al);
        }
    }
}

// the 2D, dot by dot at the arcade's size: colours already multiplied by how solid they are, [3] = how much they hide
float pic[H][W][4]; int zz[H][W];
void draw_2d(const G2Frame& g, const std::vector<G2Batch>& list, float fill, int eye) {
    static const uint8_t Z[8] = {0, 1, 4, 5, 16, 17, 20, 21};
    for (auto& r : pic) for (auto& p : r) { for (int k = 0; k < 3; k++) p[k] = fill ? ((g.fill >> (16 - 8 * k)) & 255) / 255.0f : 0; p[3] = fill; }
    for (auto& r : zz) for (int& z : r) z = 0;
    static const int only = getenv("SS64_ONLY") ? atoi(getenv("SS64_ONLY")) : -1;
    for (const G2Batch& b : list) if (only < 0 || b.place == only) for (int edge = eye && &b == &list.front() && b.depth == G2_NODEPTH; edge >= 0; edge--) for (int i = b.first; i + 2 < b.first + b.count; i += 3) {
        const GVert *A = g.v + i, *B = A + 1, *C = A + 2;
        const float mv = edge ? 0.f : (float)(eye * g2_shift(b.place)), ax = A->x / 16.f + mv, ay = A->y / 16.f, bx = B->x / 16.f + mv, by = B->y / 16.f, cx = C->x / 16.f + mv, cy = C->y / 16.f;
        const float area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
        if (!area) continue;
        const int X0 = std::max(0, (int)std::floor(std::min({ax, bx, cx}))), X1 = std::min(W - 1, (int)std::ceil(std::max({ax, bx, cx})));
        const int Y0 = std::max(0, (int)std::floor(std::min({ay, by, cy}))), Y1 = std::min(H - 1, (int)std::ceil(std::max({ay, by, cy})));
        for (int y = Y0; y <= Y1; y++) for (int x = X0; x <= X1; x++) {
            const float px = x + .5f, py = y + .5f;
            const float e0 = ((bx - px) * (cy - py) - (cx - px) * (by - py)) / area, e1 = ((cx - px) * (ay - py) - (ax - px) * (cy - py)) / area, e2 = 1 - e0 - e1;
            if (e0 < 0 || e1 < 0 || e2 < 0 || (e2 == 0 && e0 == 0) || (((i - b.first) / 3) & 1 && e1 == 0)) continue;      // (a dot on the shared edge belongs to one half)
            const int u = (int)std::floor((e0 * A->t + e1 * B->t + e2 * C->t) / 8), v = (int)std::floor((e0 * A->s + e1 * B->s + e2 * C->s) / 8), w = G2_ATLAS_W[b.atlas];
            const uint16_t t = s_atlas[b.atlas][((v >> 3) * (w >> 3) + (u >> 3)) * 64 + Z[u & 7] + Z[v & 7] * 2];
            if (!(t & 1)) continue;
            if (b.depth == G2_MARK) { if (A->z > zz[y][x]) zz[y][x] = A->z; continue; }
            if (b.depth == G2_FRONT ? A->z != zz[y][x] : b.depth == G2_NOTBEHIND ? A->z < zz[y][x] : false) continue;
            const float mul = b.mode == G2_HALF ? .5f : 1, al = b.mode == G2_HALF ? .5f : b.mode == G2_ADD ? 0 : 1;
            float* p = pic[y][x];
            for (int k = 0; k < 3; k++) {
                float q = ((t >> (11 - 5 * k)) & 31) / 31.0f;
                q = std::max(0.0f, std::min(1.0f, q + ((b.add >> (16 - 8 * k)) & 255) / 255.0f) - ((b.sub >> (16 - 8 * k)) & 255) / 255.0f);
                p[k] = std::min(1.0f, q * mul + p[k] * (1 - al));
            }
            p[3] = al + p[3] * (1 - al);
        }
    }
}
}
void gback_draw(const GFrame& f, const G2Frame& g) {
    static uint32_t n = 0, last = 0; static uint64_t sd = 0, st = 0, sm = 0; static uint32_t rt = 0, nt = 0, nm = 0;
    n++; sd += f.draws.size(); st += g_gstats.tris; sm += g_gstats.models;
    if (hw_frame_number() - last >= 240) {
        last = hw_frame_number();
        fprintf(stderr, "[gpu3d] frame %u: %u pictures; each %.0f draws, %.0f triangles, %.0f models; new models %u, new textures %u, recoloured %u, blocks %u; %u textures of %.1f Mtexel, meshes %.1f MB\n", last, n,
                (double)sd / n, (double)st / n, (double)sm / n, g_gstats.new_models - nm, g_gstats.new_tex - nt, g_gstats.retex - rt, g_gstats.blocks, g_gstats.textures, g_gstats.texbytes / 1048576.0, g_gstats.meshbytes / 1048576.0);
        fprintf(stderr, "[gpu2d] quads %u, pieces made %u, no place %u\n", g_g2stats.quads, g_g2stats.made, g_g2stats.full); g_g2stats = {};
        n = 0; sd = st = sm = 0; rt = g_gstats.retex; nt = g_gstats.new_tex; nm = g_gstats.new_models; g_gstats.blocks = 0;
    }
    g_gstats.tris = g_gstats.models = g_gstats.draws = 0;
    static const char* e = getenv("SS64_SHOTS");
    static std::string dir; static int every = 0; static uint32_t next = 0;
    if (!e) return;
    if (dir.empty()) { dir = e; auto c = dir.rfind(':'); every = atoi(dir.c_str() + c + 1); dir.resize(c); }
    if (hw_frame_number() < next) return;
    next = (hw_frame_number() / every + 1) * every;
    if (getenv("SS64_LAYERS")) for (int k = 0; k < 2; k++) for (const G2Batch& b : k ? g.over : g.below) if (b.depth != G2_MARK) {
        int x0 = 9999, x1 = -9999, y0 = 9999, y1 = -9999;
        for (int i = b.first; i < b.first + b.count; i++) { x0 = std::min(x0, g.v[i].x / 16); x1 = std::max(x1, g.v[i].x / 16); y0 = std::min(y0, g.v[i].y / 16); y1 = std::max(y1, g.v[i].y / 16); }
        fprintf(stderr, "[layer] %u %s place %2d %s mode %d: %4d pieces  x %d..%d  y %d..%d\n", hw_frame_number(), k ? "over " : "below", b.place, b.depth ? "sprite" : "tiles ", b.mode, b.count / 6, x0, x1, y0, y1);
    }
    g2_eyes = getenv("SS64_EYES") ? (float)atof(getenv("SS64_EYES")) : 0;
    for (int eye = g2_eyes > 0 ? -1 : 0; eye <= 1; eye += 2) {
    draw_2d(g, g.below, 1, eye);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int k = 0; k < 3; k++) fb[y][x][k] = pic[y][x][k];
    for (auto& r : zb) for (float& z : r) z = 1e9f;
    for (const GDraw& d : f.draws) if (!g.no3d) for (int i = 0; i + 2 < d.count; i += 3) {
        V p[12]; int c = 3;
        for (int k = 0; k < 3; k++) {
            const GVert& g = d.v[i + k]; const float q[4] = {(float)g.x, (float)g.y, (float)g.z, 1}; float o[4];
            for (int r = 0; r < 4; r++) o[r] = d.mvp[r * 4] * q[0] + d.mvp[r * 4 + 1] * q[1] + d.mvp[r * 4 + 2] * q[2] + d.mvp[r * 4 + 3];
            const float nl = std::sqrt((float)g.nx * g.nx + g.ny * g.ny + g.nz * g.nz) + 1e-6f;
            p[k] = {o[0], o[1], o[2], o[3], g.t * d.su + d.ou, g.s * d.sv + d.ov, d.lit ? std::clamp((g.nx * d.light[0] + g.ny * d.light[1] + g.nz * d.light[2]) / nl, 0.0f, 0.25f) : 0};
        }
        V q[12]; int m = 0;                               // near plane: z >= -w
        for (int k = 0; k < 3; k++) {
            const V &a = p[k], &b = p[(k + 1) % 3]; const float da = a.z + a.w, db = b.z + b.w;
            if (da >= 0) q[m++] = a;
            if ((da >= 0) != (db >= 0)) { const float t = da / (da - db); V r; for (int j = 0; j < 7; j++) (&r.x)[j] = (&a.x)[j] + ((&b.x)[j] - (&a.x)[j]) * t; q[m++] = r; }
        }
        for (int k = 1; k + 1 < m; k++) tri(d, q[0], q[k], q[k + 1], f);
    }
    draw_2d(g, g.over, 0, eye);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int k = 0; k < 3; k++) fb[y][x][k] = std::min(1.0f, pic[y][x][k] + fb[y][x][k] * (1 - pic[y][x][3]));
    char name[300]; snprintf(name, sizeof name, "%s/gpu_%05u%s.ppm", dir.c_str(), hw_frame_number(), eye < 0 ? "L" : eye > 0 ? "R" : "");
    if (FILE* o = fopen(name, "wb")) { fprintf(o, "P6 %d %d 255\n", W, H); for (auto& r : fb) for (auto& p : r) for (float c : p) fputc((int)(c * 255 + 0.5f), o); fclose(o); }
    if (!eye) break;
    }
}
