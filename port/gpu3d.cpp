#include "gpu3d.h"
#include "gpu2d.h"
#include "hw.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <unordered_map>

GStats g_gstats;
namespace {
struct Part {
    int first, count;
    uint8_t texIndex; bool bpp4, flat, blend;
    uint16_t page, pal;
    uint64_t blocks;                     // which 64x64 blocks of that part
    uint16_t wx, wy, ww, wh;             // the part of a whole page that these triangles use, in texels
};
struct Model { std::vector<Part> parts; const GVert* v = nullptr; int count = 0; };
std::unordered_map<uint32_t, Model> g_models;
std::unordered_map<uint64_t, GTexture> g_textures;
GFrame g_frame;
std::vector<GDraw> g_blended;
uint32_t g_picture = 1;
bool g_any = false, g_mesh_full = false, g_emptied = false;

// ---- palettes: a private copy, with a version number for each 16 colours ---------------------------------
uint32_t g_pal[0x1000], g_palver[0x100], g_palnow = 1;
void palette_refresh() {
    const uint32_t* p = hw_phys_words(0x20200000);
    if (!memcmp(p, g_pal, sizeof g_pal)) return;
    g_palnow++;
    for (int b = 0; b < 0x100; b++)
        if (memcmp(p + b * 16, g_pal + b * 16, 64)) {
#ifdef SS64_PALLOG
            if (hw_frame_number() > 2500) fprintf(stderr, "[pal] %u bank %02X: %06X %06X %06X -> %06X %06X %06X\n", hw_frame_number(), b, g_pal[b*16+1], g_pal[b*16+5], g_pal[b*16+9], p[b*16+1], p[b*16+5], p[b*16+9]);
#endif
 memcpy(g_pal + b * 16, p + b * 16, 64); g_palver[b] = g_palnow; }
}
uint32_t palette_version(uint32_t first, uint32_t n) {
    uint32_t v = 0;
    for (uint32_t b = first >> 4; b <= (first + n - 1) >> 4; b++) v = std::max(v, g_palver[b & 0xff]);
    return v;
}
} const uint8_t* video3d_texels(uint32_t offset); namespace {
uint32_t palbase() { static const uint32_t* const r = hw_phys_words(0x20208000); return ((r[0x4c / 4] >> 16) & 1) ? 0x800 : 0; }

// ---- models ----------------------------------------------------------------------------------------------
struct PV { GVert g; uint16_t raw_s; };
int8_t n8(uint16_t v) { return (int8_t)std::clamp(((int16_t)v + 128) >> 8, -127, 127); }

const Model& model_get(const GModelRef& m) {
    auto it = g_models.find(m.offset);
    if (it != g_models.end()) return it->second;
    Model& out = g_models[m.offset];
    g_gstats.new_models++;
    const uint16_t* const end = m.verts + m.nverts;
    if ((uint64_t)m.offset * 3 + 21 > m.nverts) return out;
    const uint16_t* h = m.verts + (size_t)m.offset * 3;
    const uint32_t mega = (uint32_t)h[2] << 16;
    const uint32_t addr[4] = {h[0] | mega, h[1] | mega, h[3] | mega, h[4] | mega}, size[4] = {h[6], h[7], h[9], h[10]};
    struct Tri { Part mat; GVert v[3]; };
    std::vector<Tri> tris;
    GVert last[3] = {}; int16_t lastface[3] = {};
    for (int k = 0; k < 4; k++) {
        if ((uint64_t)addr[k] * 3 >= m.nverts) continue;
        const uint16_t* c = m.verts + (size_t)addr[k] * 3;
        for (uint32_t l = 0; l < size[k]; l++) {
            if (c + 40 > end) break;
            if (c[0] & 0xff00) break;                 // (the arcade code never gets past one of these)
            Tri t{};
            Part& p = t.mat;
            p.bpp4 = c[1] & 0x1000; p.page = c[2]; p.texIndex = c[1] & 15; p.flat = !(c[1] & 0x8000);
            p.blend = c[1] & 0x4000; p.pal = (uint16_t)(((c[1] & 0x0ff0) >> 4) << 3);
            int n = 3; uint16_t colour = 0; int16_t face[3] = {};
            auto vert = [&](int i) {
                GVert& v = t.v[i];
                v.x = c[n]; v.y = c[n + 1]; v.z = c[n + 2]; v.one = 1;
                colour = c[n + 4] >> 5;
                v.s = c[n + 4]; v.t = c[n + 5];
                n += 6;
            };
            auto normal = [&](GVert& v) { v.nx = n8(c[n]); v.ny = n8(c[n + 1]); v.nz = n8(c[n + 2]); };
            bool known = true;
            switch (c[0] & 0xff) {
            case 0x05: case 0x0f:
                for (int i = 0; i < 3; i++) { vert(i); normal(t.v[i]); n += 3; }
                for (int i = 0; i < 3; i++) face[i] = c[n++];
                break;
            case 0x04: case 0x0e: case 0x24: case 0x2e:
                for (int i = 0; i < 3; i++) vert(i);
                for (int i = 0; i < 3; i++) normal(t.v[i]);
                for (int i = 0; i < 3; i++) face[i] = c[n++];
                break;
            case 0x87: case 0x97: case 0xd7: case 0xc7:
                t.v[1] = last[0]; t.v[2] = last[2];
                vert(0); normal(t.v[0]); n += 3;
                for (int i = 0; i < 3; i++) face[i] = c[n++];
                break;
            case 0x86: case 0x96: case 0xb6: case 0xc6: case 0xd6:
                t.v[1] = last[0]; t.v[2] = last[2];
                vert(0);
                for (int i = 0; i < 3; i++) face[i] = lastface[i];
                t.v[0].nx = n8(face[0]); t.v[0].ny = n8(face[1]); t.v[0].nz = n8(face[2]);
                n += 3;
                break;
            default: known = false; break;
            }
            c += n;
            if (!known) continue;
            last[0] = t.v[0]; last[2] = t.v[2];
            memcpy(lastface, face, sizeof face);
            // The board hides a polygon by its stored normal; the chip by the order of the corners. Put the
            // corners in the order that agrees with the normal.
            const GVert *a = &t.v[0], *b = &t.v[1], *d = &t.v[2];
            const float e1[3] = {(float)b->x - a->x, (float)b->y - a->y, (float)b->z - a->z}, e2[3] = {(float)d->x - a->x, (float)d->y - a->y, (float)d->z - a->z};
            const float dot = (e1[1] * e2[2] - e1[2] * e2[1]) * face[0] + (e1[2] * e2[0] - e1[0] * e2[2]) * face[1] + (e1[0] * e2[1] - e1[1] * e2[0]) * face[2];
            if (dot < 0) std::swap(t.v[1], t.v[2]);
            if (p.flat) {                             // plain colour: a texel of the 64x64 palette picture
                const uint32_t idx = (uint32_t)p.pal + colour;
                for (GVert& v : t.v) { v.t = (int16_t)(idx & 63); v.s = (int16_t)((idx >> 6) & 63); }
                p.page = p.pal = 0; p.texIndex = 0; p.bpp4 = p.blend = false;
            }
            if (!p.flat && !(p.page & 0x8000)) {      // most shapes use a small part of their page: cut that out
                auto window = [](int a, int b, int c, uint16_t& at, uint16_t& size) {
                    const int lo = std::min({a, b, c}) >> 5, hi = (std::max({a, b, c}) - 1) >> 5;
                    for (int step : {512, 256}) {          // a quarter of the page if possible, else one in between
                        const int start = (lo >= 0 ? lo : lo - (step - 1)) / step * step;
                        if (hi < start + 512) { at = start & 1023; size = 512; return; }
                    }
                    at = 0; size = 1024;
                };
                window(t.v[0].t, t.v[1].t, t.v[2].t, p.wx, p.ww); window(t.v[0].s, t.v[1].s, t.v[2].s, p.wy, p.wh);
                p.ww = p.wh = std::max(p.ww, p.wh);
                if (p.ww == 1024) p.wx = p.wy = 0;
                p.blocks = ~0ull;
                if (p.ww == 512) {
                    p.blocks = 0;
                    const int x0 = ((std::min({t.v[0].t, t.v[1].t, t.v[2].t}) >> 5) - p.wx - 4) >> 6, x1 = ((std::max({t.v[0].t, t.v[1].t, t.v[2].t}) >> 5) - p.wx + 4) >> 6;
                    const int y0 = ((std::min({t.v[0].s, t.v[1].s, t.v[2].s}) >> 5) - p.wy - 4) >> 6, y1 = ((std::max({t.v[0].s, t.v[1].s, t.v[2].s}) >> 5) - p.wy + 4) >> 6;
                    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) p.blocks |= 1ull << ((y & 7) * 8 + (x & 7));
                }
            }
            tris.push_back(t);
        }
    }
    auto key = [](const Part& p) { return (uint64_t)p.blend << 40 | (uint64_t)p.flat << 39 | (uint64_t)p.texIndex << 32 | (uint64_t)p.bpp4 << 31 | (uint64_t)(p.page & 0x7fff) << 16 | (uint64_t)(p.page >> 15) << 41 | p.pal; };
    auto key2 = [](const Part& p) { return (uint64_t)p.wx << 48 | (uint64_t)p.wy << 32 | (uint64_t)p.ww << 16 | p.wh; };
    auto less = [&](const Tri& a, const Tri& b) { const uint64_t x = key(a.mat), y = key(b.mat); return x != y ? x < y : key2(a.mat) < key2(b.mat); };
    std::stable_sort(tris.begin(), tris.end(), less);
    if (tris.empty()) return out;
    const size_t bytes = tris.size() * 3 * sizeof(GVert);
    GVert* v = (GVert*)gback_mesh_alloc(bytes);
    if (!v) { g_mesh_full = true; g_models.erase(m.offset); static Model none; return none; }
    for (size_t i = 0; i < tris.size(); i++) {
        if (!i || less(tris[i - 1], tris[i])) { Part p = tris[i].mat; p.first = (int)i * 3; p.count = 0; out.parts.push_back(p); }
        out.parts.back().count += 3; out.parts.back().blocks |= tris[i].mat.blocks;
        memcpy(v + i * 3, tris[i].v, sizeof tris[i].v);
    }
    gback_mesh_ready(v, bytes);
    g_gstats.meshbytes += bytes;
    out.v = v; out.count = (int)tris.size() * 3;
    return out;
}

// ---- textures --------------------------------------------------------------------------------------------
uint32_t g_texels[1024 * 1024 / 4];
uint32_t colour_of(uint32_t idx) { return (idx & 0x7ff) ? 0xff000000u | (g_pal[(idx & 0x7ff) | palbase()] & 0xffffff) : 0; }

// Are the colours now the ones the texture was made with, moved some way towards one colour?
bool tint_fits(GTexture& t, const uint32_t* now, uint32_t n) {
    float mo[3] = {}, mn[3] = {}, cov = 0, var = 0;
    int cnt = 0;
    for (uint32_t i = 1; i < n; i++) if (t.base[i]) { cnt++; for (int c = 0; c < 3; c++) { mo[c] += (t.base[i] >> (c * 8)) & 255; mn[c] += (now[i] >> (c * 8)) & 255; } }
    if (!cnt) return false;
    for (int c = 0; c < 3; c++) { mo[c] /= cnt; mn[c] /= cnt; }
    for (uint32_t i = 1; i < n; i++) if (t.base[i]) for (int c = 0; c < 3; c++) {
        const float o = ((t.base[i] >> (c * 8)) & 255) - mo[c], w = ((now[i] >> (c * 8)) & 255) - mn[c];
        cov += o * w; var += o * o;
    }
    float a = var > 1 ? cov / var : 0;
    if (a < 0 || a > 1.01f) return false;
    a = std::min(a, 1.0f);
    float to[3] = {};
    for (int c = 0; c < 3; c++) { const float b = mn[c] - a * mo[c]; to[c] = a < 0.99f ? std::clamp(b / (1 - a), 0.0f, 255.0f) : 0; }
    if (a >= 0.99f) a = 1;
    for (uint32_t i = 1; i < n; i++) for (int c = 0; c < 3; c++) {
        if (!t.base[i] != !now[i]) return false;
        const float want = (now[i] >> (c * 8)) & 255, got = ((t.base[i] >> (c * 8)) & 255) * a + to[c] * (1 - a);
        if (std::fabs(want - got) > 5) return false;
    }
    t.keep = (uint8_t)std::lround(a * 255);
    t.tint = (uint32_t)std::lround(to[0]) | (uint32_t)std::lround(to[1]) << 8 | (uint32_t)std::lround(to[2]) << 16;
    return true;
}
GTexture* texture_flat() {
    GTexture& t = g_textures[~0ull];
    if (!t.w) { t.w = t.h = 64; t.key = ~0ull; t.keep = 255; }
    t.used = g_picture;
    const uint32_t ver = g_palnow * 2 + (palbase() ? 1 : 0);
    if (t.pal_version != ver) {
        t.pal_version = ver;
        for (int i = 0; i < 4096; i++) { const uint32_t c = colour_of(i); g_texels[i] = c && (i & 0x800) ? (c & 0xffffff) | 0x80000000u : c; }
        gback_texture(&t, g_texels);
        g_gstats.retex++;
    }
    return &t;
}
struct Window { int x0, y0, w, h; };
Window window_of(const GModelRef& m, const Part& p, bool scrolls) {
    if (p.page & 0x8000) return {((p.page & 0x3f80) >> 7) * 8, (p.page & 0x7f) * 8, 1 << m.wrap[p.texIndex * 2], 1 << m.wrap[p.texIndex * 2 + 1]};
    if (scrolls) return {0, 0, 1024, 1024};
    return {p.wx, p.wy, p.ww, p.wh};
}
GTexture* texture_get(const GModelRef& m, const Part& p, uint32_t pal, const Window& win, bool scrolls) {
    const int w = win.w, h = win.h, x0 = win.x0, y0 = win.y0;
    // (a page used whole is halved: no more than 512 x 512 on the chip)
    const int step = w > 512 || h > 512 ? 2 : 1;
    const uint64_t key = (uint64_t)p.texIndex | (uint64_t)p.bpp4 << 4 | (uint64_t)(x0 >> 3) << 5 | (uint64_t)(y0 >> 3) << 12 | (uint64_t)__builtin_ctz(w) << 19 |
                         (uint64_t)__builtin_ctz(h) << 23 | (uint64_t)(p.page >> 15) << 27 | (uint64_t)pal << 28 | (uint64_t)(palbase() != 0) << 44;
    GTexture& t = g_textures[key];
    if (!t.w) { t.w = w / step; t.h = h / step; t.key = key; t.pal_version = 0; g_gstats.new_tex++; g_gstats.texbytes += t.w * t.h; }
    const bool by_blocks = t.w == 512 && t.h == 512 && step == 1;
    const uint64_t want = scrolls || (p.page & 0x8000) ? ~0ull : p.blocks;
    if (t.used == g_picture && (!by_blocks || !(want & ~t.filled))) return &t;
    t.used = g_picture;
    const uint32_t first = (pal & 0x7ff) | palbase(), n = p.bpp4 ? 16 : 256, ver = palette_version(first, n);
    if (t.pal_version == ver && (!by_blocks || !(want & ~t.filled))) return &t;
    const bool more = t.pal_version == ver;       // same colours, more blocks
    uint32_t clut[256];
    clut[0] = 0;
    for (uint32_t i = 1; i < n; i++) clut[i] = colour_of(pal + i);
    const bool made = t.pal_version != 0;
    t.pal_version = ver;
    if (made && !more && tint_fits(t, clut, n)) {     // (a fighter's glow, a flash: no new texture needed)
        if (!by_blocks || !(want & ~t.filled)) return &t;
    } else if (!more) {
        if (made) g_gstats.retex++;
        memcpy(t.base, clut, n * 4);
        t.keep = 255; t.tint = 0; t.filled = 0;
    }
    if (by_blocks) {
        const uint32_t page = (uint32_t)p.texIndex * 1024 * 1024;
        uint16_t base16[256];
        for (uint32_t i = 0; i < n; i++) { const uint32_t c = t.base[i]; base16[i] = (uint16_t)((c >> 8 & 0xf800) | (c >> 5 & 0x7c0) | (c >> 2 & 0x3e) | c >> 31); }
        for (uint64_t todo = want & ~t.filled; todo; todo &= todo - 1) {
            const int b = __builtin_ctzll(todo), bx = b & 7, by = b >> 3;
            const int sy = (y0 + by * 64) & 1023, sx = (x0 + bx * 64) & 1023;
            static uint8_t dots[64 * 64]; uint8_t* o = dots;
            if (p.bpp4) {
                for (int y = 0; y < 64; y++) { const uint8_t* row = video3d_texels(page + (sy + y) * 512 + sx / 2); for (int x = 0; x < 32; x++) { *o++ = row[x] & 15; *o++ = row[x] >> 4; } }
                gback_block(&t, bx, by, dots, 64, t.base, base16);
            } else {
                for (int y = 0; y < 64; y++) memcpy(dots + y * 64, video3d_texels(page + (sy + y) * 1024 + sx), 64);
                gback_block(&t, bx, by, dots, 64, t.base, base16);
            }
            if (!gback_ready(&t)) { t.pal_version = 0; t.filled = 0; return &t; }      // no room now: tried again next time
            g_gstats.blocks++;
        }
        t.filled |= want;
        return &t;
    }
    const uint32_t rom = (uint32_t)p.texIndex * 1024 * 1024;
    uint32_t* o = g_texels;
    for (int y = 0; y < h; y += step) {
        const int sy = (y0 + y) & 1023;
        if (p.bpp4) {
            const uint8_t* row = video3d_texels(rom + sy * 512);
            for (int x = 0; x < w; x += step) { const int sx = (x0 + x) & 1023; const uint8_t b = row[sx >> 1]; *o++ = clut[(sx & 1) ? b >> 4 : b & 15]; }
        } else {
            const uint8_t* row = video3d_texels(rom + sy * 1024);
            for (int x = 0; x < w; x += step) *o++ = clut[row[(x0 + x) & 1023]];
        }
    }
    gback_texture(&t, g_texels);
    return &t;
}
void bank_change(uint32_t first, GDraw& d) {     // the eight "add or subtract from a bank of 256" registers
    static const uint32_t* const tc = hw_phys_words(0x20208000);
    d.bank_mode = 0; d.bank_rgb = 0;
    for (int i = 0; i < 8; i++) {
        const uint32_t r = tc[0x28 / 4 + i], mode = (tc[0x24 / 4] >> (i * 2)) & 3;
        if (((r >> 24) & 15) == (first >> 8) && mode >= 2 && (r & 0xffffff)) {
            d.bank_mode = mode == 2 ? 1 : 2;
            d.bank_rgb = (r & 0xff) << 16 | (r & 0xff00) | ((r >> 16) & 0xff);
        }
    }
}
} // namespace

void gpu3d_model(const GModelRef& m) {
    if (!g_any) {
        if (g_mesh_full) { g_mesh_full = false; gback_mesh_reset(); g_models.clear(); }
        g_any = true; g_picture++; palette_refresh(); g_frame.draws.clear(); g_blended.clear(); memcpy(g_frame.view, m.view, sizeof m.view); }
    const Model& mod = model_get(m);
    if (!mod.v) return;
    g_gstats.models++;
    GDraw d{};
    // clip = projection * modelview * scale; both matrices are stored column by column
    float mv[16], mvp[16];
    const float k = 1.0f / 32768.0f;
    const float sc[4] = {m.flags & 0x40 ? k * m.scale[0] / 256 : k, m.flags & 0x40 ? k * m.scale[1] / 256 : k, m.flags & 0x40 ? k * m.scale[2] / 256 : k, 1.0f};
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) mv[c * 4 + r] = m.modelview[c * 4 + r] * sc[c];
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) {
        float s = 0; for (int i = 0; i < 4; i++) s += m.projection[i * 4 + r] * mv[c * 4 + i];
        mvp[r * 4 + c] = s;
    }
    // out of sight altogether? (corners of nothing are known, so: the origin of the model far outside is not enough)
    for (int c = 0; c < 4; c++) { mvp[c] += mvp[12 + c] * (m.offx / 256.0f); mvp[4 + c] -= mvp[12 + c] * (m.offy / 256.0f); }
    memcpy(d.mvp, mvp, sizeof mvp);
    const float* o = m.object;
    const float det = o[0] * (o[5] * o[10] - o[9] * o[6]) - o[4] * (o[1] * o[10] - o[9] * o[2]) + o[8] * (o[1] * o[6] - o[5] * o[2]);
    d.cull = !(m.flags & 0x10) ? 0 : det >= 0 ? 1 : -1;
    d.lit = (m.flags & 8) && m.strength > 0.0f;
    if (d.lit) {
        const float len = std::cbrt(std::fabs(det));
        const float g = -m.strength * 16384.0f / 255.0f * (255.0f / 16.0f * 4.0f / 255.0f) / (len > 1e-9f ? len : 1.0f);
        for (int c = 0; c < 3; c++) d.light[c] = g * (o[c * 4] * m.light[0] + o[c * 4 + 1] * m.light[1] + o[c * 4 + 2] * m.light[2]);
    }
    const bool lit = d.lit;
    const uint32_t bank = (m.flags & 0x100) ? ((m.palstate >> 8) & 0x3f) * 0x80u : 0;
    const float scs = (m.flags & 0x80) ? (float)((m.scrolly & 0x3fff) >> 5) : 0, sct = (m.flags & 0x80) ? (float)((m.scrollx & 0x3fff) >> 5) : 0;
    for (const Part& p : mod.parts) {
        const uint32_t pal = p.pal | bank;
        d.v = mod.v + p.first; d.count = p.count;
        d.flat = p.flat; d.blend = p.blend || p.flat; d.lit = lit && !p.flat;
        if (p.flat) {
            d.tex = texture_flat();
            d.su = d.sv = 1.0f / 64; d.ou = 0.5f / 64; d.ov = (0.5f + (bank >> 6)) / 64;
        } else {
            const Window win = window_of(m, p, scs || sct);
            d.tex = texture_get(m, p, pal, win, scs || sct);
            const float bx = p.page & 0x8000 ? 0 : win.x0, by = p.page & 0x8000 ? 0 : win.y0;     // (a tile starts at its corner already)
            d.su = 1.0f / 32 / win.w; d.ou = (sct - bx) / win.w; d.sv = 1.0f / 32 / win.h; d.ov = (scs - by) / win.h;
        }
        d.keep = d.tex->keep; d.tint = d.tex->tint;
        bank_change((pal & 0x7ff) | palbase(), d);
        g_gstats.draws++; g_gstats.tris += p.count / 3;
        (p.blend ? g_blended : g_frame.draws).push_back(d);
    }
}
bool gpu3d_picture(void) {
    const G2Frame& two = gpu2d_build();
    if (!g_any) {
        g_picture++;
        if (g_emptied) g_frame.draws.clear();
        else {                                       // the arcade keeps showing the same shapes: high scores over a frozen fight
            palette_refresh();                       // (their colours may still fade)
            for (GDraw& d : g_frame.draws) {
                GTexture& t = *d.tex;
                if (t.used != g_picture) {
                    t.used = g_picture;
                    if (t.key == ~0ull) texture_flat();
                    else {
                        const uint32_t pal = (uint32_t)(t.key >> 28) & 0xffff, n = (t.key >> 4 & 1) ? 16 : 256;
                        uint32_t clut[256]; clut[0] = 0;
                        for (uint32_t i = 1; i < n; i++) clut[i] = colour_of(pal + i);
                        tint_fits(t, clut, n);
                    }
                }
                d.keep = t.keep; d.tint = t.tint;
                if (t.key != ~0ull) bank_change((uint32_t)(t.key >> 28) & 0x7ff | palbase(), d);
            }
        }
    }
    g_any = g_emptied = false;
    g_frame.solid = (int)g_frame.draws.size();
    g_frame.draws.insert(g_frame.draws.end(), g_blended.begin(), g_blended.end());
    g_blended.clear();
    const uint32_t* tc = hw_phys_words(0x20208000);
    const uint32_t mode = tc[0x14 / 4], rgb = tc[0x18 / 4];
    g_frame.fade_add = g_frame.fade_sub = 0;
    for (int c = 0; c < 3; c++) {
        const uint32_t part = rgb & (0xffu << (16 - c * 8)), md = (mode >> (10 - c * 2)) & 3;
        if (md == 1) g_frame.fade_add |= part;
        if (md == 3) g_frame.fade_sub |= part;
    }
    gback_draw(g_frame, two);
    // forget textures nothing has used for ten seconds
    const uint32_t keep = g_gstats.texbytes > 7u << 20 ? 30 : 300;
    if ((g_picture & 7) == 0)
        for (auto it = g_textures.begin(); it != g_textures.end();)
            if (g_picture - it->second.used > keep) { g_gstats.texbytes -= it->second.w * it->second.h; gback_texture_free(&it->second); it = g_textures.erase(it); } else ++it;
    g_gstats.textures = (uint32_t)g_textures.size();
    return true;
}
void gpu3d_clear(void) { g_emptied = true; }
bool gpu3d_make_room(void) {
    GTexture* old = nullptr;
    for (auto& [k, t] : g_textures) if (t.chip && k != ~0ull && t.used + 2 <= g_picture && (!old || t.used < old->used)) old = &t;
    if (!old) return false;
    g_gstats.texbytes -= old->w * old->h;
    gback_texture_free(old);
    g_textures.erase(old->key);
    return true;
}
