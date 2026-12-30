# Warriors Rage: lets the waiting loops of its main loop (w2_80102F6C, w2_80103094) jump to the next hardware event.
# Registers, memory, and the tick count end up exactly as if every turn had run.
import sys, glob, re
done = 0
for p in glob.glob(sys.argv[1] + '/funcs_*.c'):
    s = open(p).read()
    if 'SS64 idle skip' in s: sys.exit(0)
    if 'RECOMP_FUNC void w2_80102F6C(' not in s: continue
    helper = r'''// SS64 idle skip
static inline void w2_skip_a(uint8_t* rdram, recomp_context* ctx) {
    // one turn = L_80102F94, w2_80102088, L_80102FD8, w2_80102018 with L_80102030 (+ L_80102FFC)
    if (g_next_event <= g_ticks + 14) return;
    if ((MEM_HU(MEM_W(ctx->r28, 0X336C), 0X21A) & 0XF000) != 0) return;
    const gpr base = S32(0X8020 << 16);
    const gpr a = MEM_W(base, 0X1264), n = MEM_W(base, 0X1274);
    if ((int64_t)a >= 0 && (int64_t)a < (int64_t)n) return;
    uint64_t per = 5;
    if (MEM_W(base, 0X127C) != 0) {
        if (!((int64_t)(gpr)ADD32(n, 1) < (int64_t)(gpr)MEM_W(base, 0X1260))) return;
        per = 6;
    }
    const uint64_t k = (g_next_event - g_ticks - 1) / per - 1;      // (one whole turn is left: it copies a line of a table)
    g_ticks += k * per;
    g_idle_skipped += k * per;
    ctx->r16 = ADD32(ctx->r16, (uint32_t)(k * 0X1E));
    ctx->r17 = (ctx->r17 + k) & 0XF;
}
static inline uint64_t w2_skip_ticks(void) {
    if (g_next_event <= g_ticks + 1) return 0;
    const uint64_t k = g_next_event - g_ticks - 1;
    g_ticks += k;
    g_idle_skipped += k;
    return k;
}

'''
    def sub(body, old, new):
        assert body.count(old) == 1, (old, body.count(old))
        return body.replace(old, new)
    i = s.index('RECOMP_FUNC void w2_80102F6C('); j = s.index('RECOMP_FUNC', i + 20); body = s[i:j]
    body = sub(body, 'L_80102F94:\n    HW_LABEL_TICK()', 'L_80102F94:\n    w2_skip_a(rdram, ctx);\n    HW_LABEL_TICK()')
    body = sub(body, 'L_8010303C:\n    HW_LABEL_TICK()', 'L_8010303C:\n    if (MEM_W(ctx->r3, 0X0) != 0) ctx->r16 = ADD32(ctx->r16, (uint32_t)w2_skip_ticks());\n    HW_LABEL_TICK()')
    s = s[:i] + helper + body + s[j:]
    i = s.index('RECOMP_FUNC void w2_80103094('); j = s.index('RECOMP_FUNC', i + 20); body = s[i:j]
    body = sub(body, 'L_801030A0:\n    HW_LABEL_TICK()', 'L_801030A0:\n    if (MEM_W(ctx->r3, 0X0) != 0) w2_skip_ticks();\n    HW_LABEL_TICK()')
    s = s[:i] + body + s[j:]
    s = s.replace('#include "funcs.h"', '#include "funcs.h"\nextern "C" uint64_t g_idle_skipped;', 1)
    open(p, 'w').write(s); done = 1
assert done
print('idle loops patched')
