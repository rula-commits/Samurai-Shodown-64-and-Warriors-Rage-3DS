# The arcade processor's 32-bit divide is written out as a 64-bit one, which the 3DS does in software (about
# 500 instructions). Same results with the 32-bit divide.
import re, sys
helper = """// SS64 32-bit divide
static inline void ss64_div32(int32_t a, int32_t b, uint64_t* lo, uint64_t* hi) {
    if (b == -1) { *lo = (uint64_t)(int64_t)(int32_t)(0u - (uint32_t)a); *hi = 0; return; }   // (also the one overflow)
    const int32_t q = a / b;
    *lo = (uint64_t)(int64_t)q; *hi = (uint64_t)(int64_t)(int32_t)((uint32_t)a - (uint32_t)q * (uint32_t)b);
}
"""
n = 0
for p in sys.argv[1:]:
    s = open(p).read()
    t, k = re.subn(r"lo = S32\(S64\(S32\((.+?)\)\) / S64\(S32\((.+?)\)\)\); hi = S32\(S64\(S32\(\1\)\) % S64\(S32\(\2\)\)\);", r"ss64_div32(S32(\1), S32(\2), &lo, &hi);", s)
    if not k: continue
    if "SS64 32-bit divide" not in t: t = t.replace('#include "funcs.h"', '#include "funcs.h"\n' + helper, 1)
    open(p, "w").write(t); n += k
print(n, "divides patched")
