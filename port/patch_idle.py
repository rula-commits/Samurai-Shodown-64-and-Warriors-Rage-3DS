# Lets the two wait loops in the game's main loop (func_800C1CFC) jump to the next hardware event
# instead of spinning. Registers and tick count end up exactly as if every turn had run.
import sys
p = sys.argv[1]
s = open(p).read()
if 'SS64 idle skip' in s: sys.exit(0)
start = s.index('RECOMP_FUNC void func_800C1CFC(')
end = s.index('RECOMP_FUNC', start + 20)
body = s[start:end]

helper = r'''// SS64 idle skip
static inline void ss64_skip_a(uint8_t* rdram, recomp_context* ctx) {
    // one turn = this label, func_800C3604, L_800C1D74, func_800C3594, L_800C35AC (+ L_800C1D98)
    if (g_next_event <= g_ticks + 7) return;
    if ((MEM_HU(MEM_W(ctx->r28, 0XF20), 0X21A) & 0XF000) != 0) return;
    const gpr base = S32(0X8001 << 16);
    const gpr a = MEM_W(base, -0X207C), five = S32(0X8000 << 16);
    if ((gpr)MEM_W(five, 0X5E54) < a) return;
    uint64_t per = 5;
    if (MEM_W(base, -0X2074) != 0) {
        if (!((gpr)ADD32(a, 1) < (gpr)MEM_W(five, 0X5E50))) return;
        per = 6;
    }
    const uint64_t k = (g_next_event - g_ticks - 1) / per;
    g_ticks += k * per;
    g_idle_skipped += k * per;
    ctx->r16 = ADD32(ctx->r16, (uint32_t)(k * 0X1E));
    ctx->r17 = (ctx->r17 + k) & 0XF;
}
static inline void ss64_skip_b(recomp_context* ctx) {
    if (g_next_event <= g_ticks + 1) return;
    const uint64_t k = g_next_event - g_ticks - 1;
    g_ticks += k;
    g_idle_skipped += k;
    ctx->r16 = ADD32(ctx->r16, (uint32_t)k);
}

'''
def sub(body, old, new):
    assert body.count(old) == 1, old
    return body.replace(old, new)

body = sub(body, 'L_800C1D34:\n    HW_LABEL_TICK()', 'L_800C1D34:\n    ss64_skip_a(rdram, ctx);\n    HW_LABEL_TICK()')
# loop B: only skip while the flag is still set (it is what keeps the loop going)
body = sub(body, 'L_800C1DD4:\n    HW_LABEL_TICK()', 'L_800C1DD4:\n    if (MEM_W(ctx->r3, 0X0) != 0) ss64_skip_b(ctx);\n    HW_LABEL_TICK()')
s = s[:start] + helper + body + s[end:]
s = s.replace('#include "funcs.h"', '#include "funcs.h"\nextern "C" uint64_t g_idle_skipped;', 1)
open(p, 'w').write(s)
print('idle loops patched')
