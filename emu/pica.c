/* A small stand-in for the 3DS graphics chip: runs the command lists citro3d makes (only what we use). */
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static uint8_t *linear, *vram;            /* physical 0x20000000 and 0x18000000 */
static uint32_t R[0x300], code[4096], desc[128]; static float U[96][4];
typedef struct { uint32_t ca, da; int w, h; float col_[512][512][4], dep_[512][512]; } FB;
static FB fbs[8], *F; static int nfb;
#define col F->col_
#define dep F->dep_
static FB *target(uint32_t ca) { for (int i = 0; i < nfb; i++) if (fbs[i].ca == ca) return &fbs[i]; if (nfb == 8) { printf("[pica] too many pictures\n"); return &fbs[7]; } fbs[nfb].ca = ca; return &fbs[nfb++]; }
static int uidx, uf32, un, cidx, didx; static uint32_t ubuf[4];
static int warned[0x400];
long g_tris, g_frags, g_draws;
static void warn(int k, const char *s, unsigned v) { if (!warned[k & 0x3ff]++) printf("[pica] %s %X\n", s, v); }
static uint8_t *phys(uint32_t a) { return a >= 0x20000000 ? linear + (a - 0x20000000) : vram + (a - 0x18000000); }
static float f24(uint32_t v) { uint32_t e = (v >> 16) & 0x7f, m = v & 0xffff, s = (v >> 23) & 1; union { uint32_t u; float f; } r; r.u = (e || m) ? (s << 31) | (e + 64) << 23 | m << 7 : s << 31; return r.f; }
static float f32(uint32_t v) { union { uint32_t u; float f; } r; r.u = v; return r.f; }
void pica_init(uint8_t *l, uint8_t *v) { linear = l; vram = v; }
void pica_clear(uint32_t ca, uint32_t color, uint32_t da, uint32_t depth) {
    F = target(ca); F->da = da;
    for (int y = 0; y < 512; y++) for (int x = 0; x < 512; x++) { for (int k = 0; k < 4; k++) col[y][x][k] = ((color >> (24 - 8 * k)) & 255) / 255.f; dep[y][x] = (depth & 0xffffff) / 16777215.f; }
}
typedef struct { float p[4], c[4], t[2]; } V;
static void shade(const float in[16][4], V *out) {
    float T[16][4] = {{0}}, O[16][4] = {{0}}; int wrote[16][4] = {{0}};
    for (int pc = R[0x2ba] & 0xffff, n = 0; n < 512; pc++, n++) {
        uint32_t i = code[pc]; int op = i >> 26;
        if (op == 0x22) break; if (op == 0x21) continue;
        uint32_t d = desc[i & 127]; int dst = (i >> 21) & 31, s1 = (i >> 12) & 127, s2 = (i >> 7) & 31;
        if (((i >> 19) & 3)) warn(1, "indexed uniform", i);
        const float *a = s1 < 16 ? in[s1] : s1 < 32 ? T[s1 - 16] : U[s1 - 32], *b = s2 < 16 ? in[s2] : T[s2 - 16];
        float A[4], B[4], r[4];
        for (int k = 0; k < 4; k++) { A[k] = a[(d >> (11 - 2 * k)) & 3] * ((d >> 4) & 1 ? -1 : 1); B[k] = b[(d >> (20 - 2 * k)) & 3] * ((d >> 13) & 1 ? -1 : 1); }
        switch (op) {
        case 0: for (int k = 0; k < 4; k++) r[k] = A[k] + B[k]; break;
        case 1: r[0] = r[1] = r[2] = r[3] = A[0] * B[0] + A[1] * B[1] + A[2] * B[2]; break;
        case 2: r[0] = r[1] = r[2] = r[3] = A[0] * B[0] + A[1] * B[1] + A[2] * B[2] + A[3] * B[3]; break;
        case 8: for (int k = 0; k < 4; k++) r[k] = (A[k] == 0 || B[k] == 0) ? 0 : A[k] * B[k]; break;
        case 0xc: for (int k = 0; k < 4; k++) r[k] = A[k] > B[k] ? A[k] : B[k]; break;
        case 0xd: for (int k = 0; k < 4; k++) r[k] = A[k] < B[k] ? A[k] : B[k]; break;
        case 0xe: r[0] = r[1] = r[2] = r[3] = 1 / A[0]; break;
        case 0xf: r[0] = r[1] = r[2] = r[3] = 1 / sqrtf(A[0]); break;
        case 0x13: for (int k = 0; k < 4; k++) r[k] = A[k]; break;
        default: warn(2, "shader instruction", op); return;
        }
        float *D = dst < 16 ? O[dst] : T[dst - 16];
        for (int k = 0; k < 4; k++) if ((d >> (3 - k)) & 1) { D[k] = r[k]; if (dst < 16) wrote[dst][k]++; }
    }
    memset(out, 0, sizeof *out);
    int o = 0;
    for (int reg = 0; reg < 16; reg++) if ((R[0x2bd] >> reg) & 1) {
        uint32_t m = R[0x50 + o]; o++;
        for (int k = 0; k < 4; k++) if (wrote[reg][k] != 1) warn(20 + reg * 4 + k, "FREEZE ON REAL CHIP: output part not written exactly once, register*4+part", reg * 4 + k);
        for (int k = 0; k < 4; k++) { int s = (m >> (8 * k)) & 31; if (s < 4) out->p[s] = O[reg][k]; else if (s >= 8 && s < 12) out->c[s - 8] = O[reg][k] < 0 ? -O[reg][k] : O[reg][k]; else if (s >= 12 && s < 14) out->t[s - 12] = O[reg][k]; }
    }
}
static const uint8_t mort[8] = {0, 1, 4, 5, 16, 17, 20, 21};
static void texel(float u, float v, float lod, float *o) {
    int w = R[0x82] >> 16 & 0x7ff, h = R[0x82] & 0x7ff; const uint8_t *p = phys(R[0x85] << 3);
    for (int i = 0; i < nfb; i++) if (fbs[i].ca == R[0x85] << 3) {     /* a picture drawn before, smoothed */
        FB *f = &fbs[i]; float (*fc)[512][4] = (float (*)[512][4])((char *)f + offsetof(FB, col_)); float fx = u * w - .5f, fy = v * h - .5f; int ix = (int)floorf(fx), iy = (int)floorf(fy); fx -= ix; fy -= iy;
        if (f == F) warn(13, "a picture used while drawn", 0);
        for (int k = 0; k < 4; k++) { o[k] = 0; for (int c = 0; c < 4; c++) { int X = ix + (c & 1), Y = iy + (c >> 1); X = X < 0 ? 0 : X > w - 1 ? w - 1 : X; Y = Y < 0 ? 0 : Y > h - 1 ? h - 1 : Y; o[k] += fc[Y][X][k] * ((c & 1) ? fx : 1 - fx) * ((c >> 1) ? fy : 1 - fy); } }
        return;
    }
    int bpp = (R[0x8e] & 15) == 2 ? 2 : 4;
    int max = (R[0x84] >> 16) & 15, l = lod > 0.5f ? (int)(lod + 0.5f) : 0; if (l > max) l = max;
    for (int k = 0; k < l; k++) { p += w * h * bpp; w /= 2; h /= 2; }
    if ((R[0x8e] & 15) != 0 && (R[0x8e] & 15) != 2) warn(3, "texture format", R[0x8e]);
    int x = (int)floorf(u * w) & (w - 1), y = h - 1 - ((int)floorf(v * h) & (h - 1));
    const uint8_t *q = p + ((y & ~7) * w + (x & ~7) * 8 + mort[x & 7] + mort[y & 7] * 2) * bpp;
    if (bpp == 2) { int t = q[0] | q[1] << 8; o[0] = (t >> 11) / 31.f; o[1] = ((t >> 6) & 31) / 31.f; o[2] = ((t >> 1) & 31) / 31.f; o[3] = t & 1; return; }
    for (int k = 0; k < 4; k++) o[k] = q[3 - k] / 255.f;
}
static float cl(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static void raster(V *a, V *b, V *c) {
    float vw = f24(R[0x41]), vh = f24(R[0x43]), vx = R[0x68] & 0x3ff, vy = (R[0x68] >> 16) & 0x3ff;
    V *q[3] = {a, b, c}; float X[3], Y[3], Z[3], W[3];
    for (int k = 0; k < 3; k++) { W[k] = q[k]->p[3]; X[k] = vx + (q[k]->p[0] / W[k] + 1) * vw; Y[k] = vy + (q[k]->p[1] / W[k] + 1) * vh; Z[k] = q[k]->p[2] / W[k] * f24(R[0x4d]) + f24(R[0x4e]); }
    float area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);   /* > 0: counter-clockwise */
    int cull = R[0x40] & 3; if (area == 0 || (cull == 1 && area > 0) || (cull == 2 && area < 0)) return;
    g_tris++;
    int x0 = 0, x1 = F->w - 1, y0 = 0, y1 = F->h - 1;
    if ((R[0x65] & 3) == 3) { x0 = R[0x66] & 0x3ff; y0 = (R[0x66] >> 16) & 0x3ff; x1 = R[0x67] & 0x3ff; y1 = (R[0x67] >> 16) & 0x3ff; }
#define MIN3(a) fminf(a[0], fminf(a[1], a[2]))
#define MAX3(a) fmaxf(a[0], fmaxf(a[1], a[2]))
    x0 = fmaxf(x0, floorf(MIN3(X))); x1 = fminf(x1, ceilf(MAX3(X))); y0 = fmaxf(y0, floorf(MIN3(Y))); y1 = fminf(y1, ceilf(MAX3(Y)));
    float uva = fabsf((b->t[0] - a->t[0]) * (c->t[1] - a->t[1]) - (c->t[0] - a->t[0]) * (b->t[1] - a->t[1])) * (R[0x82] >> 16) * (R[0x82] & 0x7ff);
    float lod = uva > 0 ? 0.5f * log2f(uva / fabsf(area)) : 0;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        float px = x + .5f, py = y + .5f;
        float e0 = ((X[1] - px) * (Y[2] - py) - (X[2] - px) * (Y[1] - py)) / area, e1 = ((X[2] - px) * (Y[0] - py) - (X[0] - px) * (Y[2] - py)) / area, e2 = 1 - e0 - e1;
        if (e0 < 0 || e1 < 0 || e2 < 0) continue;
#define TL(i, j) ((Y[j] - Y[i]) * (area > 0 ? 1 : -1) > 0 || (Y[j] == Y[i] && (X[j] - X[i]) * (area > 0 ? 1 : -1) < 0))
        if ((e0 == 0 && !TL(1, 2)) || (e1 == 0 && !TL(2, 0)) || (e2 == 0 && !TL(0, 1))) continue;
        float z = e0 * Z[0] + e1 * Z[1] + e2 * Z[2]; if (z < 0) z = 0; if (z > 1) z = 1;
        float iw = e0 / W[0] + e1 / W[1] + e2 / W[2], P[4], C[4], S[16][4] = {{0}}, W4[4]; int set[4] = {0};
#define IP(m) ((e0 * a->m / W[0] + e1 * b->m / W[1] + e2 * c->m / W[2]) / iw)
        for (int k = 0; k < 4; k++) P[k] = cl(IP(c[k]));
        texel(IP(t[0]), IP(t[1]), lod, S[3]); memcpy(S[0], P, 16);
        for (int s = 0; s < 6; s++) {
            static const int base[6] = {0xc0, 0xc8, 0xd0, 0xd8, 0xf0, 0xf8}; const uint32_t *t = R + base[s];
            for (int k = 0; k < 4; k++) S[14][k] = ((t[3] >> (8 * k)) & 255) / 255.f;
            float rgb[3][3], al[3];
            for (int j = 0; j < 3; j++) {
                const float *src = S[(t[0] >> (4 * j)) & 15], *as = S[(t[0] >> (16 + 4 * j)) & 15]; int op = (t[1] >> (4 * j)) & 15, ao = (t[1] >> (12 + 4 * j)) & 7;
                for (int k = 0; k < 3; k++) rgb[j][k] = op == 0 ? src[k] : op == 1 ? 1 - src[k] : op == 2 ? src[3] : op == 3 ? 1 - src[3] : (warn(4, "tev operand", op), 0);
                if (ao) warn(5, "tev alpha operand", ao); al[j] = as[3];
            }
            int f = t[2] & 15, fa = (t[2] >> 16) & 15;
#define CMB(f, A, B, C) (f == 0 ? A : f == 1 ? A * B : f == 2 ? A + B : f == 4 ? A * C + B * (1 - C) : f == 5 ? A - B : (warn(6, "tev function", f), 0))
            for (int k = 0; k < 3; k++) C[k] = cl(CMB(f, rgb[0][k], rgb[1][k], rgb[2][k])); C[3] = cl(CMB(fa, al[0], al[1], al[2]));
            memcpy(S[15], C, 16);
        }
        g_frags++;
        if (R[0x104] & 1) { int fn = (R[0x104] >> 4) & 7; float ref = ((R[0x104] >> 8) & 255) / 255.f; if (fn == 6 ? !(C[3] > ref) : (warn(7, "alpha test", fn), 0)) continue; }
        if (R[0x107] & 1) { int fn = (R[0x107] >> 4) & 7; float D = dep[y][x]; int ok = fn == 1 ? 1 : fn == 2 ? z == D : fn == 6 ? z > D : fn == 7 ? z >= D : (warn(8, "depth test", fn), 1); if (!ok) continue; if ((R[0x107] >> 12) & 1) dep[y][x] = z; }
        for (int k = 0; k < 4; k++) if ((R[0x107] >> (8 + k)) & 1) {
            int sf = (R[0x101] >> (k == 3 ? 24 : 16)) & 15, df = (R[0x101] >> (k == 3 ? 28 : 20)) & 15;
            float s = sf == 1 ? 1 : sf == 6 ? C[3] : (warn(9, "blend source", sf), 1), d = df == 0 ? 0 : df == 7 ? 1 - C[3] : (warn(10, "blend dest", df), 0);
            W4[k] = cl(C[k] * s + col[y][x][k] * d); set[k] = 1;
        }
        for (int k = 0; k < 4; k++) if (set[k]) col[y][x][k] = W4[k];
    }
}
static void clip(V *v) {     /* 0 >= z >= -w */
    V p[12], q[12]; int n = 3; memcpy(p, v, sizeof(V) * 3);
    for (int pl = 0; pl < 3; pl++) {
        int m = 0;
#define DI(a) (pl == 0 ? (a).p[3] - 1e-5f : pl == 1 ? (a).p[2] + (a).p[3] : -(a).p[2])
        for (int k = 0; k < n; k++) { V *a = &p[k], *b = &p[(k + 1) % n]; float da = DI(*a), db = DI(*b); if (da >= 0) q[m++] = *a; if ((da >= 0) != (db >= 0)) { float t = da / (da - db); V r; for (int j = 0; j < 10; j++) ((float *)&r)[j] = ((float *)a)[j] + (((float *)b)[j] - ((float *)a)[j]) * t; q[m++] = r; } }
        n = m; memcpy(p, q, sizeof p); if (n < 3) return;
    }
    for (int k = 1; k + 1 < n; k++) raster(&p[0], &p[k], &p[k + 1]);
}
static void draw(void) {
    for (int k = 0; k < 96; k++) for (int j = 0; j < 4; j++) if (!isfinite(U[k][j])) warn(90, "FREEZE ON REAL CHIP: bad number in constant", k);
    int n = R[0x228], first = R[0x22a]; const uint8_t *base = phys((R[0x200] << 3) + R[0x203]);
    g_draws++;
    F = target(R[0x11d] << 3); F->w = R[0x11e] & 0x7ff; F->h = ((R[0x11e] >> 12) & 0x3ff) + 1;
    if (R[0x201] == 0) warn(11, "no attributes", 0);
    uint64_t fmt = R[0x201] | (uint64_t)(R[0x202] & 0xffff) << 32, bperm = R[0x204] | (uint64_t)(R[0x205] & 0xffff) << 32; int stride = (R[0x205] >> 16) & 255, bn = R[0x205] >> 28; uint64_t vperm = R[0x2bb] | (uint64_t)R[0x2bc] << 32;
    V tri[3];
    for (int i = 0; i < n; i++) {
        float in[16][4] = {{0}}; const uint8_t *p = base + (size_t)(first + i) * stride;
        for (int c = 0; c < bn; c++) {
            int at = (bperm >> (4 * c)) & 15, f = (fmt >> (4 * at)) & 15, ty = f & 3, sz = (f >> 2) + 1; float v[4] = {0, 0, 0, 1};
            for (int k = 0; k < sz; k++) { if (ty == 0) v[k] = (int8_t)*p, p++; else if (ty == 1) v[k] = *p, p++; else if (ty == 2) v[k] = *(int16_t *)p, p += 2; else v[k] = *(float *)p, p += 4; }
            memcpy(in[(vperm >> (4 * at)) & 15], v, 16);
        }
        shade(in, &tri[i % 3]);
        if (i % 3 == 2) clip(tri);
    }
}
static void wr(int id, uint32_t v, int mask) {
    uint32_t m = 0; for (int k = 0; k < 4; k++) if ((mask >> k) & 1) m |= 0xffu << (8 * k);
    if (id >= 0x300) return;
    v = (R[id] & ~m) | (v & m); R[id] = v;
    if (id == 0x22e) draw(); if (id == 0x22f) warn(12, "indexed drawing", v);
    if (id == 0x2c0) { uidx = v & 255; uf32 = v >> 31; un = 0; }
    if (id >= 0x2c1 && id <= 0x2c8) { ubuf[un++] = v; if (un == (uf32 ? 4 : 3)) { un = 0; float *u = U[uidx < 96 ? uidx : 95];
        if (uf32) { u[3] = f32(ubuf[0]); u[2] = f32(ubuf[1]); u[1] = f32(ubuf[2]); u[0] = f32(ubuf[3]); }
        else { u[3] = f24(ubuf[0] >> 8); u[2] = f24((ubuf[0] & 255) << 16 | ubuf[1] >> 16); u[1] = f24((ubuf[1] & 0xffff) << 8 | ubuf[2] >> 24); u[0] = f24(ubuf[2] & 0xffffff); } uidx++; } }
    if (id == 0x2cb) cidx = v; if (id >= 0x2cc && id <= 0x2d3) code[cidx++ & 4095] = v;
    if (id == 0x2d5) didx = v; if (id >= 0x2d6 && id <= 0x2dd) desc[didx++ & 127] = v;
}
void pica_run(const uint32_t *p, uint32_t bytes) {
    static int nth; char nm[64]; if (nth < 2 && getenv("PICADUMP")) { snprintf(nm, 64, "/tmp/cmd%d.bin", nth++); FILE *f = fopen(nm, "wb"); fwrite(p, 1, bytes, f); fclose(f); }
    const uint32_t *e = p + bytes / 4;
    while (p < e) {
        uint32_t v = p[0], h = p[1]; p += 2; int id = h & 0xffff, mask = (h >> 16) & 15, ex = (h >> 20) & 0xff, inc = h >> 31;
        wr(id, v, mask); for (int k = 0; k < ex; k++) wr(inc ? id + k + 1 : id, *p++, mask);
        if (ex & 1) p++;
    }
}
void pica_save(const char *name, uint32_t ca) {
    F = target(ca);     /* upright, as on the screen */
    FILE *f = fopen(name, "wb"); fprintf(f, "P6 400 240 255\n");
    for (int y = 0; y < 240; y++) for (int x = 0; x < 400; x++) for (int k = 0; k < 3; k++) fputc((int)(col[399 - x][239 - y][k] * 255 + .5f), f);
    fclose(f);
}
