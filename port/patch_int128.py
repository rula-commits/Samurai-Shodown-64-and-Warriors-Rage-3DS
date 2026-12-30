# 32-bit ARM has no 128-bit integer: build the 64x64 multiply from 32-bit halves.
import sys
p = sys.argv[1]; s = open(p).read()
old = '#else\n#error "128-bit integer type not found"\n#endif'
if old not in s: sys.exit(0)
new = r'''#else

static inline void DMULTU(uint64_t a, uint64_t b, uint64_t* lo64, uint64_t* hi64) {
    const uint64_t al = (uint32_t)a, ah = a >> 32, bl = (uint32_t)b, bh = b >> 32;
    const uint64_t ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    const uint64_t mid = (ll >> 32) + (uint32_t)lh + (uint32_t)hl;
    *lo64 = (mid << 32) | (uint32_t)ll;
    *hi64 = hh + (lh >> 32) + (hl >> 32) + (mid >> 32);
}
static inline void DMULT(int64_t a, int64_t b, uint64_t* lo64, uint64_t* hi64) {
    DMULTU((uint64_t)a, (uint64_t)b, lo64, hi64);
    if (a < 0) *hi64 -= (uint64_t)b;
    if (b < 0) *hi64 -= (uint64_t)a;
}
#endif'''
open(p, 'w').write(s.replace(old, new))
