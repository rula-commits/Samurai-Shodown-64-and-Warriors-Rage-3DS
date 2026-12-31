#include "gpu2d.h"
#include "hw.h"
#include "games.h"
#include <algorithm>
#include <cmath>
#include <cstring>
G2Stats g_g2stats; float g2_eyes = 0; uint64_t g2_fresh[G2_ATLASES];
namespace {
typedef uint32_t u32; typedef int32_t s32;
u32 *vram, *vregs, *tc, *palram, *sprram, *sprregs;
u32 g_now = 2;                                    // picture number

// ---- the palette as the 2D uses it: with the "add to / subtract from 256 colours" registers applied ----------
u32 raw[0x1000]; u32 mods[9];
uint16_t pal16[0x1000];                           // RGBA5551, visible
u32 pal0; u32 ver16[0x100], ver256[0x10], g_palnow = 1;
inline u32 modded(u32 c, int bank) {
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    for (int i = 0; i < 8; i++) {
        const u32 t = mods[i];
        if (((t >> 24) & 15) != (u32)bank) continue;
        const int bm = (t >> 16) & 255, gm = (t >> 8) & 255, rm = t & 255, m = (mods[8] >> (i * 2)) & 3;
        if (m == 2) { r = std::min(255, r + rm); g = std::min(255, g + gm); b = std::min(255, b + bm); }
        if (m == 3) { r = std::max(0, r - rm); g = std::max(0, g - gm); b = std::max(0, b - bm); }
    }
    return (u32)r << 16 | (u32)g << 8 | (u32)b;
}
void palette_refresh() {
    u32 now[9]; for (int i = 0; i < 8; i++) now[i] = tc[0x28 / 4 + i]; now[8] = tc[0x24 / 4];
    const bool moved = memcmp(now, mods, sizeof mods) != 0;
    if (!moved && !memcmp(raw, palram, sizeof raw)) return;
    u32 touched = 0;                              // banks of 256 whose registers changed
    if (moved) {
        for (int i = 0; i < 8; i++) {
            const u32 a = (mods[8] >> (i * 2)) & 3, b = (now[8] >> (i * 2)) & 3;
            if (a >= 2 && (mods[i] & 0xffffff)) touched |= 1u << ((mods[i] >> 24) & 15);
            if (b >= 2 && (now[i] & 0xffffff)) touched |= 1u << ((now[i] >> 24) & 15);
        }
        memcpy(mods, now, sizeof mods);
    }
    g_palnow++;
    for (int b = 0; b < 0x100; b++) {
        if (!(touched >> (b >> 4) & 1) && !memcmp(raw + b * 16, palram + b * 16, 64)) continue;
        memcpy(raw + b * 16, palram + b * 16, 64);
        bool diff = false;
        for (int i = b * 16; i < b * 16 + 16; i++) {
            const u32 c = modded(raw[i], b >> 4);
            const uint16_t v = (uint16_t)((c >> 8 & 0xf800) | (c >> 5 & 0x7c0) | (c >> 2 & 0x3e) | 1);
            if (v != pal16[i]) { pal16[i] = v; diff = true; }
        }
        if (diff) ver16[b] = ver256[b >> 4] = g_palnow;
    }
    pal0 = modded(raw[0], 0);
}

// ---- the shared pictures: which piece is in which place ---------------------------------------------------------
struct Atlas {
    int n, across, step;                          // places, places in a row, size of a piece
    uint16_t* px;
    std::vector<u32> key, ver, used; std::vector<uint8_t> blank;
    std::vector<int16_t> next; int16_t head[2048];
    int hand = 0;
};
Atlas A[G2_ATLASES];
inline u32 hash(u32 k) { return (k * 2654435761u) >> 21; }
// kind: 0 8x8x4  1 8x8x8  2 16x16x4  3 16x16x8  4 sprite x4  5 sprite x8
void unzig(uint16_t* out, const uint8_t* row, int kind, int quarter, const uint16_t* clut, u32& any) {   // one 8x8
    static const uint8_t Z[8] = {0, 1, 4, 5, 16, 17, 20, 21};
    for (int y = 0; y < 8; y++) {
        uint8_t p[8];
        const int zy = Z[y] * 2;
        if (kind < 4) {
            const uint8_t* q = row + y * 4;
            if (kind & 1) { p[0] = q[3]; p[1] = q[1]; p[2] = q[2]; p[3] = q[0]; p[4] = q[35]; p[5] = q[33]; p[6] = q[34]; p[7] = q[32]; }
            else { p[0] = q[3] >> 4; p[1] = q[3] & 15; p[2] = q[1] >> 4; p[3] = q[1] & 15; p[4] = q[2] >> 4; p[5] = q[2] & 15; p[6] = q[0] >> 4; p[7] = q[0] & 15; }
        } else {
            const uint8_t* q = row + y * 8;
            if (kind & 1) { p[0] = q[7]; p[1] = q[3]; p[2] = q[6]; p[3] = q[2]; p[4] = q[5]; p[5] = q[1]; p[6] = q[4]; p[7] = q[0]; }
            else { if (quarter & 1) q -= 2; p[0] = q[7] >> 4; p[1] = q[7] & 15; p[2] = q[3] >> 4; p[3] = q[3] & 15; p[4] = q[6] >> 4; p[5] = q[6] & 15; p[6] = q[2] >> 4; p[7] = q[2] & 15; }
        }
        uint16_t* o = out + zy;
#define DOT(x, z) o[z] = p[x] ? clut[p[x]] : 0
        DOT(0, 0); DOT(1, 1); DOT(2, 4); DOT(3, 5); DOT(4, 16); DOT(5, 17); DOT(6, 20); DOT(7, 21);
        any |= p[0] | p[1] | p[2] | p[3] | p[4] | p[5] | p[6] | p[7];
    }
}
bool piece_make(Atlas& a, int c, int kind, u32 code, const uint16_t* clut) {
    static const int bytes[6] = {32, 64, 128, 256, 128, 256};
    const uint8_t* s = art2d_block(kind >= 4, code * bytes[kind]);
    const int cx = c % a.across, cy = c / a.across, wtiles = a.across * a.step / 8;
    u32 any = 0;
    g2_fresh[&a - A] |= 1ull << cy;
    if (kind < 2) unzig(a.px + (cy * wtiles + cx) * 64, s, kind, 0, clut, any);
    else for (int q = 0; q < 4; q++) {
        static const int off[6][2] = {{0, 0}, {0, 0}, {32, 64}, {128, 64}, {0, 64}, {128, 64}};
        const uint8_t* r = s + ((q & 1) ? off[kind][0] : 0) + ((q & 2) ? off[kind][1] : 0);
        unzig(a.px + ((cy * 2 + (q >> 1)) * wtiles + cx * 2 + (q & 1)) * 64, r, kind, q, clut, any);
    }
    g_g2stats.made++;
    return any;
}
// the place of a piece, or -1: nothing to see
int piece(int kind, u32 code, u32 bank) {
    Atlas& a = A[kind < 2 ? 1 : 0];
    const bool b8 = kind & 1;
    const u32 key = (u32)(kind < 4 ? 0 : 1) << 30 | (u32)b8 << 29 | bank << 21 | code;
    const u32 ver = b8 ? ver256[bank & 15] : ver16[bank & 255], h = hash(key);
    const uint16_t* clut = pal16 + (b8 ? (bank & 15) * 256 : (bank & 255) * 16);
    for (int c = a.head[h]; c >= 0; c = a.next[c]) if (a.key[c] == key) {
        a.used[c] = g_now;
        if (!a.blank[c] && a.ver[c] < ver) { piece_make(a, c, kind, code, clut); a.ver[c] = g_palnow; }
        return a.blank[c] ? -1 : c;
    }
    int c = -1;
    for (int k = 0; k < a.n; k++) { const int t = a.hand; if (++a.hand == a.n) a.hand = 0; if (a.used[t] + 2 <= g_now) { c = t; break; } }
    if (c < 0) { g_g2stats.full++; return -1; }
    if (a.key[c] != ~0u) { int16_t* p = &a.head[hash(a.key[c])]; while (*p != c) p = &a.next[*p]; *p = a.next[c]; }
    a.key[c] = key; a.next[c] = a.head[h]; a.head[h] = (int16_t)c; a.used[c] = g_now; a.ver[c] = g_palnow;
    a.blank[c] = !piece_make(a, c, kind, code, clut);
    return a.blank[c] ? -1 : c;
}

// ---- building the picture -----------------------------------------------------------------------------------------
G2Frame F; GVert* g_v; int g_n;                   // corners so far
inline bool full() { return g_n + 6 > G2_MAXQUADS * 6; }
struct P { int x, y; };
inline int16_t lim(int v) { return (int16_t)std::clamp(v, -32000, 32000); }
inline void quad(P a, P b, P c, P d, int z, int u0, int v0, int u1, int v1) {      // a b / c d
    GVert* o = g_v + g_n; g_n += 6;
    auto set = [&](GVert& q, P p, int u, int v) { q.x = lim(p.x); q.y = lim(p.y); q.z = (int16_t)z; q.one = 1; q.s = (int16_t)v; q.t = (int16_t)u; q.nx = q.ny = 0; q.nz = 100; q.nw = 0; };
    set(o[0], a, u0, v0); set(o[1], b, u1, v0); set(o[2], c, u0, v1); set(o[3], b, u1, v0); set(o[4], d, u1, v1); set(o[5], c, u0, v1);
}
inline u32 treg(int t) { return (vregs[2 + ((t >> 1) & 1)] >> ((t & 1) ? 0 : 16)) & 0xffff; }
int g_place;                                      // the board's order of the layer being made: 31 farthest .. 0 nearest
void close_batch(std::vector<G2Batch>& to, int first, int atlas, int mode, int depth, u32 add = 0, u32 sub = 0) {
    if (g_n > first) to.push_back({first, g_n - first, (uint8_t)atlas, (uint8_t)mode, (uint8_t)depth, add, sub, (int8_t)g_place});
}
void layer(int t, std::vector<G2Batch>& to) {
    const u32 r = treg(t);
    if (!((r >> 6) & 1)) return;
    const bool big = (r >> 9) & 1, wrap = (r >> 8) & 1, b8 = (r >> 10) & 1, wide = big && (vregs[0] & 0x03000000);
    const int ts = big ? 16 : 8, cols = wide ? 256 : 128, rows = wide ? 64 : 128;
    const u32 sb = (vregs[4 + ((t >> 1) & 1)] >> ((t & 1) ? 0 : 16)) & 0x3fff;
    const s32* sc = (const s32*)&vram[0x40000 / 4 + sb * 4];
    int64_t x0, y0, xx, xy, yx, yy;               // map = (x0 + sx * xx + sy * yx, y0 + sx * xy + sy * yy), 16.16
    if ((vregs[0] & 0x04000000) && sb * 4 + 0x10000 + 6 < 0x20000) {
        x0 = sc[0]; y0 = sc[2]; xx = (sc[4] - sc[0]) / 512; yy = (sc[3] - sc[2]) / 512; yx = (sc[1] - sc[0]) / 512; xy = (sc[6] - sc[2]) / 512;
    } else if (vregs[0] & 0x00010000) { x0 = y0 = 0; xx = yy = (256 << 16) / 512; yx = xy = 0; }
    else { x0 = sc[0]; y0 = sc[2]; xx = (sc[1] - sc[0]) / 512; yy = (sc[3] - sc[2]) / 512; yx = xy = 0; }
    xx *= 2; yy *= 2; yx *= 2; xy *= 2;
    const double det = (double)xx * yy - (double)yx * xy;
    if (det == 0) return;
    // which way to the screen, in sixteenths of a pixel for each map pixel
    const float ia = (float)(yy * 65536.0 * 16 / det), ib = (float)(-yx * 65536.0 * 16 / det), ic = (float)(-xy * 65536.0 * 16 / det), id = (float)(xx * 65536.0 * 16 / det);
    int64_t mx0 = INT64_MAX, mx1 = INT64_MIN, my0 = INT64_MAX, my1 = INT64_MIN;
    const int side = std::abs(g2_shift(g_place)) + (g2_eyes > 0);      // (moved for each eye: a little more at the sides)
    for (int k = 0; k < 4; k++) {
        const int sx = (k & 1) ? 512 + side : -side, sy = (k & 2) ? 448 : 0;
        const int64_t mx = x0 + sx * xx + sy * yx, my = y0 + sx * xy + sy * yy;
        mx0 = std::min(mx0, mx); mx1 = std::max(mx1, mx); my0 = std::min(my0, my); my1 = std::max(my1, my);
    }
    const int sh = big ? 20 : 19;
    int tx0 = (int)(mx0 >> sh), tx1 = (int)((mx1 - 1) >> sh), ty0 = (int)(my0 >> sh), ty1 = (int)((my1 - 1) >> sh);
    if (!wrap) { tx0 = std::max(tx0, 0); ty0 = std::max(ty0, 0); tx1 = std::min(tx1, cols - 1); ty1 = std::min(ty1, rows - 1); }
    if ((int64_t)(tx1 - tx0 + 1) * (ty1 - ty0 + 1) > 12000) return;     // (shrunk to nothing)
    const float fx = (float)(x0 / 65536.0), fy = (float)(y0 / 65536.0);
    const u32* map = vram + (t << 14);
    const int kind = (big ? 2 : 0) + (b8 ? 1 : 0), atlas = big ? 0 : 1, step = A[atlas].step;
    const bool change = (vregs[1] >> 16) & 1, straight = !yx && !xy;
    const int first = g_n;
    // (most neighbours are the same empty piece: the last three answers are kept)
    u32 last[4] = {~0u, ~0u, ~0u, ~0u}; int lastc[4] = {}, turn = 0;
    // where each column goes, worked out once
    static int px[600]; const bool cols_known = straight && tx1 - tx0 + 2 <= 600;
    if (cols_known) for (int i = 0; i <= tx1 - tx0 + 1; i++) px[i] = (int)std::floor(((tx0 + i) * ts - fx) * ia + 0.5f);
    for (int ty = ty0; ty <= ty1; ty++) {
        const u32* line = map + (ty & (rows - 1)) * cols;
        const float my = ty * ts - fy, my2 = my + ts;
        const int py0 = straight ? (int)std::floor(my * id + 0.5f) : 0, py1 = straight ? (int)std::floor(my2 * id + 0.5f) : 0;
        for (int tx = tx0; tx <= tx1; tx++) {
            u32 n = line[tx & (cols - 1)];
            const u32 word = n; int c;
            if (word == last[0] || word == last[1] || word == last[2] || word == last[3]) { c = lastc[word == last[0] ? 0 : word == last[1] ? 1 : word == last[2] ? 2 : 3]; if (c < 0) continue; }
            const u32 pal = n >> 24; const int flip = (n >> 22) & 3;
            if ((n >> 21 & 1) && change) n = (n & vregs[0xb]) | vregs[0xc];
            n &= 0x1fffff;
            const u32 code = (kind == 0 ? n : kind == 1 ? n >> 1 : kind == 2 ? n >> 2 : n >> 3) & (((0x2000000u << g_game) >> (kind == 0 ? 5 : kind == 1 ? 6 : kind == 2 ? 7 : 8)) - 1);
            c = piece(kind, code, b8 ? pal >> 4 : pal);
            if (c < 0) { last[turn] = word; lastc[turn] = c; turn = (turn + 1) & 3; continue; }
            if (full()) break;
            const int u = (c % A[atlas].across) * step * 8, v = (c / A[atlas].across) * step * 8, m = ts * 8 - 1;
            const int u0 = u + ((flip & 1) ? m : 1), u1 = u + ((flip & 1) ? 1 : m), v0 = v + ((flip & 2) ? m : 1), v1 = v + ((flip & 2) ? 1 : m);
            const float mx = tx * ts - fx, mx2 = mx + ts;
            if (cols_known) quad({px[tx - tx0], py0}, {px[tx - tx0 + 1], py0}, {px[tx - tx0], py1}, {px[tx - tx0 + 1], py1}, 0, u0, v0, u1, v1);
            else if (straight) { const int px0 = (int)std::floor(mx * ia + 0.5f), px1 = (int)std::floor(mx2 * ia + 0.5f); quad({px0, py0}, {px1, py0}, {px0, py1}, {px1, py1}, 0, u0, v0, u1, v1); }
            else {
                auto at = [&](float x, float y) { return P{(int)(x * ia + y * ib), (int)(x * ic + y * id)}; };
                quad(at(mx, my), at(mx2, my), at(mx, my2), at(mx2, my2), 0, u0, v0, u1, v1);
            }
        }
    }
    u32 add = 0, sub = 0;
    if ((r >> 7) & 1) {                           // through one of the two fade registers
        const u32 sel = tc[0x14 / 4] >> 16; const bool one = (r >> 5) & 1 ? (sel >> 1) & 1 : sel & 1;
        const u32 rgb = tc[(one ? 0x1c : 0x18) / 4], modes = tc[0x14 / 4] >> (one ? 0 : 6);
        for (int k = 0; k < 3; k++) { const u32 md = (modes >> (4 - k * 2)) & 3, part = rgb & (0xffu << (16 - 8 * k)); if (md == 1) add |= part; if (md == 3) sub |= part; }
    }
    const bool plus = ((r >> 5) & 1) ? (tc[0x0c / 4] >> 2) & 1 : (tc[0x0c / 4] >> 26) & 1;
    close_batch(to, first, atlas, plus ? G2_ADD : G2_OPAQUE, G2_NODEPTH, add, sub);
}

// sprites: the board keeps one sprite dot per place, whichever is nearest, and only then puts the groups between the layers
struct Spr { int at, x, y; s32 dx, dy; uint8_t cx, cy, chain, fx, fy, group; bool blend, stipple; u32 z; int first, count; };
std::vector<Spr> S;
void sprites_read() {
    S.clear();
    auto sext = [](int v) { return (int)((unsigned)v << 22) >> 22; };
    const int ox = sprregs[1] & 0xffff, oy = sprregs[1] >> 16; const bool zrev = !((sprregs[0] >> 24) & 1); const int zs = (sprregs[0] >> 27) & 1 ? 4 : 8;
    int next = 0, count = 0;
    for (int cur = 0; cur < 0x600; cur = next) {
        const u32* s = sprram + cur * 8;
        Spr p{};
        const u32 zv = (s[2] >> 16) & 0x7ff;
        p.at = cur; p.y = sext((int)(s[0] >> 16) + oy); p.x = sext((int)(s[0] & 0xffff) + ox);
        p.blend = s[4] & 0x00800000; p.group = (s[4] >> 20) & 7;
        if (!g_game && p.group == 4 && zv >= 0x700) p.group = 3;                 // (Hanzo's shuriken: see video.cpp)
        p.stipple = s[4] & 0x04000000; p.fy = (s[4] >> 24) & 1; p.fx = (s[4] >> 25) & 1;
        p.cy = s[2] & 15; p.cx = (s[2] >> 4) & 15; p.chain = (s[2] >> 8) & 1;
        next = p.chain ? cur + (p.cx + 1) * (p.cy + 1) : cur + 1;
        const u32 zy = s[1] >> 16, zx = s[1] & 0xffff;
        if (!zx || !zy || (zrev && !zv)) continue;
        p.dx = zx << zs; p.dy = zy << zs;
        const int w = (int)(((int64_t)(p.cx + 1) * 0x100000 + p.dx - 1) / p.dx), h = std::min<int64_t>(4096, ((int64_t)(p.cy + 1) * 0x100000 + p.dy - 1) / p.dy);
        if (p.x + w <= 0 || p.x >= 512 || p.y + h <= 0 || p.y >= 448) continue;
        // nearest: the highest depth (or the lowest, in the other mode); of equal ones the later (the earlier)
        p.z = zrev ? zv << 12 | (u32)count : (0x7ff - zv) << 12 | (u32)(0xfff - count);
        count++;
        S.push_back(p);
    }
    std::sort(S.begin(), S.end(), [](const Spr& a, const Spr& b) { return a.z < b.z; });
    const bool b8 = !((sprregs[0] >> 23) & 1); const u32 wide = g_game ? 0x3ffff : 0x1ffff;
    int rank = 0;
    for (Spr& p : S) {
        rank++; p.first = g_n;
        for (int ty = 0; ty <= p.cy; ty++) {
            const int y0 = p.y + (int)(((int64_t)ty * 0x100000 + p.dy - 1) / p.dy), y1 = p.y + (int)(((int64_t)(ty + 1) * 0x100000 + p.dy - 1) / p.dy);
            if (y1 <= 0 || y0 >= 448 || y0 == y1) continue;
            for (int tx = 0; tx <= p.cx; tx++) {
                const int x0 = p.x + (int)(((int64_t)tx * 0x100000 + p.dx - 1) / p.dx), x1 = p.x + (int)(((int64_t)(tx + 1) * 0x100000 + p.dx - 1) / p.dx);
                if (x1 <= 0 || x0 >= 512 || x0 == x1) continue;
                const int off = (p.fx ? p.cx - tx : tx) + (p.fy ? p.cy - ty : ty) * (p.cx + 1), e = p.chain ? p.at + off : p.at;
                if (e >= 0x600) continue;
                u32 code = sprram[e * 8 + 4] & 0x7ffff, pal = (sprram[e * 8 + 3] >> 16) & 0xff;
                if (b8) { code >>= 1; pal &= 15; }
                if (!p.chain) code += off;
                const int c = piece(b8 ? 5 : 4, code & (b8 ? wide : wide * 2 + 1), pal);
                if (c < 0) continue;
                if (full()) goto done;
                const int uw = std::min<int>(127, (int)((int64_t)(x1 - x0) * p.dx >> 13)), vh = std::min<int>(127, (int)((int64_t)(y1 - y0) * p.dy >> 13));
                const int u = (c % A[0].across) * 128, v = (c / A[0].across) * 128;
                // (seen backwards, the board starts from the far end of what fits)
                const int u0 = u + (p.fx ? uw : 1), u1 = u + (p.fx ? 1 : uw), v0 = v + (p.fy ? 127 : 1), v1 = v + (p.fy ? 128 - vh : vh);
                quad({x0 * 16, y0 * 16}, {x1 * 16, y0 * 16}, {x0 * 16, y1 * 16}, {x1 * 16, y1 * 16}, rank, u0, v0, u1, v1);
            }
        }
        done:
        p.count = g_n - p.first;
    }
}
int g_spr_first, g_spr_end;
void group_out(std::vector<G2Batch>& to, int group, bool& marked) {
    const int half = (tc[0x4c / 4] >> 16) & 1 ? G2_HALF : G2_ADD;
    for (const Spr& p : S) if (p.group == group && p.count) {
        if (!marked) {                            // who is in front, for all of them at once (not the stippled ones)
            marked = true;
            for (const Spr& q : S) if (!q.stipple && q.count) {
                if (!to.empty() && to.back().depth == G2_MARK && to.back().place == q.group * 4 && to.back().first + to.back().count == q.first) to.back().count += q.count;
                else to.push_back({q.first, q.count, 0, G2_OPAQUE, G2_MARK, 0, 0, (int8_t)(q.group * 4)});
            }
        }
        // a stippled sprite (every other dot) becomes a half see-through one, which is what it looks like
        const uint8_t mode = p.stipple ? G2_HALF : p.blend ? half : G2_OPAQUE, depth = p.stipple ? G2_NOTBEHIND : G2_FRONT;
        G2Batch* b = to.empty() ? nullptr : &to.back();
        if (b && b->mode == mode && b->depth == depth && b->place == g_place && b->first + b->count == p.first) b->count += p.count;
        else to.push_back({p.first, p.count, 0, mode, depth, 0, 0, (int8_t)g_place});
    }
}
} // namespace

void gpu2d_start(void) {
    vram = hw_phys_words(0x20100000); vregs = hw_phys_words(0x20190000); tc = hw_phys_words(0x20208000);
    palram = hw_phys_words(0x20200000); sprram = hw_phys_words(0x20000000); sprregs = hw_phys_words(0x20010000);
    for (int i = 0; i < G2_ATLASES; i++) {
        Atlas& a = A[i]; a.step = i ? 8 : 16; a.across = G2_ATLAS_W[i] / a.step; a.n = a.across * (G2_ATLAS_H[i] / a.step); a.px = g2back_atlas(i);
        a.key.assign(a.n, ~0u); a.ver.assign(a.n, 0); a.used.assign(a.n, 0); a.blank.assign(a.n, 1); a.next.assign(a.n, -1);
        for (int16_t& h : a.head) h = -1;
    }
    for (u32& v : ver16) v = 1;
    for (u32& v : ver256) v = 1;
    for (u32& v : raw) v = ~0u;
    S.reserve(256);
}
const G2Frame& gpu2d_build(void) {
    g_now++; g_n = 0; F.below.clear(); F.over.clear();
    F.v = g_v = g2back_verts();
    const bool blank = !(tc[2] >> 16) || !(tc[2] & 0xffff);
    const u32 fb = hw_phys_words(0x30000000)[0] >> 24;
    palette_refresh();
    F.on = true; F.no3d = blank || (fb & 1); F.fill = (fb & 1) && !blank ? pal0 : 0;
    if (blank || ((tc[0x24 / 4] >> 17) & 1)) { F.no3d = true; return F; }
    sprites_read();
    bool mark_b = false, mark_o = false;
    for (int i = 0x1f; i >= 0; i--) {
        auto& to = i >= 0x10 ? F.below : F.over; g_place = i;
        for (int t = 0; t < 4; t++) if ((int)(treg(t) & 0x1f) == i) layer(t, to);
        if (!(i & 3)) group_out(to, i / 4, i >= 0x10 ? mark_b : mark_o);
    }
    g_g2stats.quads += g_n / 6;
    return F;
}
