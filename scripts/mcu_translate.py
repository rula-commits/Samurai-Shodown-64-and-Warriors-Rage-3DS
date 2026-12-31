"""Translate the controls chip's program (TMP87PH40AN firmware) into C++ (build/gen/mcu_xlate.inc).

usage: mcu_translate.py <out> <tmp87ph40an.bin> <mcu_*.txt> ...
Same rules as v53_translate.py: a block runs only when no interrupt is waiting, no timer is due and all of
it fits in the time slice; anything unusual (interrupt and timer registers, odd addresses) goes back to the
interpreter. HF is not kept (only DAA/DAS read it, and they are left to the interpreter).
Every instruction is also written out by itself (the xl_s functions): where the slice ends or a timer comes due in the
middle of a block, these go on to exactly that instruction. There are few of them, but they were most of the work."""
import sys, collections
OUT, ROM, HISTS = sys.argv[1], sys.argv[2], sys.argv[3:]
rom = open(ROM, 'rb').read(); assert len(rom) == 0x8000
rb = lambda a: rom[(a & 0xFFFF) - 0x8000]
count = collections.Counter()
for h in HISTS:
    for l in open(h): a, c = l.split(); count[int(a, 16)] += int(c)
class Stop(Exception): pass
class Ins:
    def __init__(s, a): s.a, s.n, s.clk, s.kind, s.target, s.reads, s.sets, s.gen, s.cond = a, 0, 0, '', None, set(), set(), None, None
CC = {0: ('z', 'Z'), 1: ('z', '!Z'), 2: ('c', 'C'), 3: ('c', '!C'), 4: ('cz', '(C||Z)'), 5: ('cz', '!(C||Z)'), 6: ('j', 'J'), 7: ('j', '!J')}
BASE = [1, 2, 0, 0, 2, 2, 1, 1]
def s8(v): return v - 256 if v & 0x80 else v

def decode(a0):
    I = Ins(a0); p = [a0]
    def f8():
        if p[0] >= 0x10000: raise Stop
        v = rb(p[0]); p[0] += 1; return v
    def f16(): v = f8(); return v | f8() << 8
    def done(clk, gen, sets='', reads='', kind='', target=None):
        I.clk, I.gen, I.sets, I.reads, I.kind, I.target, I.n = clk, gen, set(sets), set(reads), kind, target, p[0] - a0; return I
    def fixed(x):
        if 8 <= x < 0x40 and not 0x0A <= x <= 0x0F: raise Stop   # (0A-0D port directions, 0E-0F converter)
        return ('x', x)
    ALUS, ALUR = lambda k: 'zcj' if k == 7 else 'zc' if k < 4 else 'zj', lambda k: 'c' if k in (0, 2) else ''
    op = f8(); r = op & 7
    if op == 0x00: return done(1, lambda e: None)
    if op == 0x01: return done(3, lambda e: (e.setr(0, '(uint8_t)(%s << 4 | %s >> 4)' % ((e.tmp(e.r(0)),) * 2)), e.flag('j', '1')), 'j')
    if op == 0x05: return done(6, None, kind='ret')
    if op == 0x06: raise Stop
    if op == 0x07: raise Stop
    if op == 0x0C: return done(1, lambda e: (e.flag('c', '0'), e.flag('j', '1')), 'cj')
    if op == 0x0D: return done(1, lambda e: (e.flag('c', '1'), e.flag('j', '0')), 'cj')
    if op == 0x0E: return done(1, lambda e: e.cpl(), 'cj', 'c')
    if op == 0x0F: v = f8() & 15; return done(4, lambda e: (e.out('c.m_RBS = %d; R = c.m_intram + %d;' % (v, v * 8)), e.flag('j', '1')), 'j')
    if 0x10 <= op < 0x14 or 0x18 <= op < 0x1C:
        d = op >= 0x18; q = op & 3
        def g(e): v = e.tmp('(uint16_t)(%s %s 1)' % (e.rr(q), '-' if d else '+')); e.setrr(q, v); e.flag('z', '%s == 0' % v); e.flag('j', '%s == %s' % (v, '0xffff' if d else '0'))
        return done(2, g, 'zj')
    if 0x14 <= op < 0x18: v = f16(); return done(3, lambda e: (e.setrr(op & 3, str(v)), e.flag('j', '1')), 'j')
    if 0x1C <= op < 0x20: return done(1, lambda e: e.setr(0, e.shift(op & 3, e.r(0))), 'czj', 'c' if op >= 0x1E else '')
    def rmw(o, clk, f, sets, reads='', latch=False): return done(clk, lambda e: f(e, e.place(o)), sets, reads)
    def incdec(d):
        def f(e, o): v = e.tmp('(uint8_t)(%s %s 1)' % (e.rd(o), '-' if d else '+')); e.wr(o, v); e.flag('z', '%s == 0' % v); e.flag('j', '%s == %s' % (v, '0xff' if d else '0'))
        return f
    HL = ('hl',)
    if op in (0x20, 0x28): return rmw(fixed(f8()), 5, incdec(op == 0x28), 'zj')
    if op in (0x21, 0x29): return rmw(HL, 4, incdec(op == 0x29), 'zj')
    def ld_r(n):
        def f(e, o): v = e.tmp(e.rd(o)); e.setr(n, v); e.flag('j', '1'); e.flag('z', '%s == 0' % v)
        return f
    if op == 0x22: return rmw(fixed(f8()), 3, ld_r(0), 'jz')
    if op == 0x23: return rmw(HL, 2, ld_r(0), 'jz')
    if op in (0x24, 0x25):
        o = fixed(f8()) if op == 0x24 else HL
        if o[0] == 'x' and o[1] < 0x40: raise Stop
        v = f16(); return done(6 if op == 0x24 else 5, lambda e: (e.wr16(e.place(o, 2), str(v)), e.flag('j', '1')), 'j')
    if op == 0x26:
        a, b = fixed(f8()), fixed(f8())
        def g(e): v = e.tmp(e.rd(e.place(a))); e.flag('j', '1'); e.flag('z', '%s == 0' % v); e.wr(e.place(b), v)
        return done(5, g, 'jz')
    if op == 0x2A:
        o = fixed(f8())
        def g(e): v = e.tmp(e.r(0)); e.flag('j', '1'); e.flag('z', '%s == 0' % v); e.wr(e.place(o), v)
        return done(3, g, 'jz')
    if op == 0x2B: return done(2, lambda e: (e.flag('j', '1'), e.wr(e.place(HL), e.r(0))), 'j')
    if op == 0x2C: o = fixed(f8()); v = f8(); return done(4, lambda e: (e.flag('j', '1'), e.wr(e.place(o), str(v))), 'j')
    if op == 0x2D: v = f8(); return done(3, lambda e: (e.flag('j', '1'), e.wr(e.place(HL), str(v))), 'j')
    if op == 0x2E: o = fixed(f8()); return done(4, lambda e: (e.wr(e.place(o), '0'), e.flag('j', '1')), 'j')
    if op == 0x2F: return done(2, lambda e: (e.wr(e.place(HL), '0'), e.flag('j', '1')), 'j')
    if 0x30 <= op < 0x38: v = f8(); return done(2, lambda e: (e.setr(r, str(v)), e.flag('j', '1')), 'j')
    def bit(b, k):                       # k: 0 set, 1 clear, 2 complement
        def f(e, o):
            v = e.tmp(e.rd(o, True)); t = e.tmp('(%s >> %s) & 1' % (v, b)); e.flag('z', '!%s' % t); e.flag('j', '!%s' % t)
            e.wr(o, '%s %s (1 << %s)' % (v, ['|', '& ~', '^'][k], b))
        return f
    if 0x40 <= op < 0x50: return rmw(fixed(f8()), 5, bit(op & 7, op >= 0x48), 'zj')
    if 0x50 <= op < 0x58:
        def g(e): v = e.tmp(e.r(r)); e.setr(0, v); e.flag('j', '1'); e.flag('z', '%s == 0' % v)
        return done(1, g, 'jz')
    if 0x58 <= op < 0x60:
        def g(e): v = e.tmp(e.r(0)); e.setr(r, v); e.flag('j', '1'); e.flag('z', '%s == 0' % v)
        return done(1, g, 'jz')
    if 0x60 <= op < 0x70:
        d = op >= 0x68
        def g(e): v = e.tmp('(uint8_t)(%s %s 1)' % (e.r(r), '-' if d else '+')); e.setr(r, v); e.flag('z', '%s == 0' % v); e.flag('j', '%s == %s' % (v, '0xff' if d else '0'))
        return done(1, g, 'zj')
    def alu_a(k, get):
        def g(e):
            b = e.tmp(get(e)); v = e.alu(k, e.tmp(e.r(0)), b)
            if k != 7: e.setr(0, v)
        return g
    if 0x70 <= op < 0x78: v = f8(); return done(2, alu_a(r, lambda e: str(v)), ALUS(r), ALUR(r))
    if 0x78 <= op < 0x80: o = fixed(f8()); return done(4, alu_a(r, lambda e: e.rd(e.place(o))), ALUS(r), ALUR(r))
    if 0x80 <= op < 0xC0:
        d = op & 31; d -= 32 if d & 16 else 0
        done(2, None, 'j', 'j', 'jcc', (a0 + 2 + d) & 0xFFFF); I.cond = 'J' if op < 0xA0 else '!J'; return I
    if 0xC0 <= op < 0xD0: return done(7, None, kind='call', target=0xFFC0 + (op & 15) * 2)
    if 0xD0 <= op < 0xD8:
        d = s8(f8()); reads, cond = CC[r]; done(2, None, 'j', reads, 'jcc', (a0 + 2 + d) & 0xFFFF); I.cond = cond; return I
    def testbit(b, k=0):
        def f(e, o): t = e.tmp('(%s >> %d) & 1' % (e.rd(o), b)); e.flag('c', t); e.flag('j', '!%s' % t)
        return f
    if 0xD8 <= op < 0xE0: return rmw(fixed(f8()), 4, testbit(r), 'cj')
    if 0xE0 <= op < 0xE8:
        c = BASE[r]; o = [None, ('pca', a0), ('de',), ('hl',), None, ('hlc',), ('hl+',), ('-hl',)][r]
        if r == 0: o = fixed(f8())
        if r == 4: o = ('hld', f8())
        q = f8(); k = q & 7
        if 0x14 <= q < 0x18:
            if o[0] == 'x' and o[1] < 0x40: raise Stop
            return done(c + 4, lambda e: (e.setrr(q & 3, e.tmp(e.rd16(e.place(o, 2)))), e.flag('j', '1')), 'j')
        if q in (0x20, 0x28): return rmw(o, c + 4, incdec(q == 0x28), 'zj')
        if 0x58 <= q < 0x60: return rmw(o, c + 3, ld_r(k), 'jz')
        if q == 0x26:
            x = fixed(f8())
            return done(c + 5, lambda e: (e.wr(e.place(x), e.tmp(e.rd(e.place(o)))), e.flag('j', '1')), 'j')
        if q == 0x27 and o[0] not in ('hl+', '-hl'):
            def g(e): v = e.tmp(e.rd(e.place(o))); h = e.place(HL); e.wr(h, v); e.flag('j', '1'); e.flag('z', '%s == 0' % v)
            return done(c + 4, g, 'jz')
        if q == 0x2F:
            n = f8()
            def f(e, p_): t = e.tmp('%s & %d' % (e.rd(p_), n)); a = e.tmp(e.r(0)); e.flag('z', '%s == %s' % (a, t)); e.flag('j', '%s == %s' % (a, t)); e.flag('c', '%s < %s' % (a, t))
            return rmw(o, c + 5, f, 'zjc')
        if 0x40 <= q < 0x50: return rmw(o, c + 4, bit(k, q >= 0x48), 'zj')
        if 0x60 <= q < 0x68 and o[0] not in ('hl+', '-hl'):
            def g(e):
                d = e.place(o); h = e.place(HL); v = e.tmp(e.rd(d, k != 7)); w = e.alu(k, v, e.tmp(e.rd(h)))
                if k != 7: e.wr(d, w)
            return done(c + (6 if k == 7 else 5), g, ALUS(k), ALUR(k))
        if 0x70 <= q < 0x78:
            n = f8()
            def f(e, d):
                v = e.alu(k, e.tmp(e.rd(d, k != 7)), str(n))
                if k != 7: e.wr(d, v)
            return rmw(o, c + (5 if k == 7 else 4), f, ALUS(k), ALUR(k))
        if 0x78 <= q < 0x80: return done(c + 3, alu_a(k, lambda e: e.rd(e.place(o))), ALUS(k), ALUR(k))
        if 0xA8 <= q < 0xB0:
            def f(e, d): v = e.tmp(e.rd(d, True)); t = e.tmp(e.r(k)); e.wr(d, t); e.setr(k, v); e.flag('j', '1'); e.flag('z', '%s == 0' % v)
            return rmw(o, c + 4, f, 'jz')
        if 0xC0 <= q < 0xC8: return rmw(o, c + 4, bit(k, 2), 'zj')
        if 0xC8 <= q < 0xD0:
            def f(e, d): v = e.tmp(e.rd(d, True)); e.flag('j', '1'); e.wr(d, '(%s & ~%d) | (%s << %d)' % (v, 1 << k, e.f('c'), k))
            return rmw(o, c + 4, f, 'j', 'c')
        if 0xD8 <= q < 0xE0: return rmw(o, c + 3, testbit(k), 'cj')
        if q == 0xFE and o[0] not in ('hl+', '-hl', 'x'): done(c + 5, None, 'j', '', 'jmpr'); I.target = o; return I
        raise Stop
    if 0xE8 <= op < 0xF0:
        q = f8(); k = q & 7; w = op & 3
        if q == 0x01: return done(4, lambda e: (e.setr(r, '(uint8_t)(%s << 4 | %s >> 4)' % ((e.tmp(e.r(r)),) * 2)), e.flag('j', '1')), 'j')
        if q == 0x06: return done(5, lambda e: e.setrr(w, e.tmp(e.pop16())))
        if q == 0x07: return done(4, lambda e: e.push16(e.rr(w)))
        if 0x10 <= q < 0x14:
            def g(e): x = e.tmp(e.rr(w)); y = e.tmp(e.rr(q & 3)); e.setrr(q & 3, x); e.setrr(w, y); e.flag('j', '1')
            return done(3, g, 'j')
        if 0x14 <= q < 0x18: return done(2, lambda e: (e.setrr(q & 3, e.tmp(e.rr(w))), e.flag('j', '1')), 'j')
        if 0x1C <= q < 0x20: return done(2, lambda e: e.setr(r, e.shift(q & 3, e.r(r))), 'czj', 'c' if q >= 0x1E else '')
        def alu16(get, dst):
            def g(e):
                b = e.tmp(get(e)); v = e.alu(k, e.tmp(e.rr(dst)), b, 16)
                if k != 7: e.setrr(dst, v)
            return g
        if 0x30 <= q < 0x38: return done(4, alu16(lambda e: e.rr(w), 0), ALUS(k), ALUR(k))
        if 0x38 <= q < 0x40: v = f16(); return done(4, alu16(lambda e: str(v), w), ALUS(k), ALUR(k))
        def gbit(kind):
            def g(e):
                v = e.tmp(e.r(r)); t = e.tmp('(%s >> %d) & 1' % (v, k)); e.flag('z', '!%s' % t); e.flag('j', '!%s' % t)
                e.setr(r, '(uint8_t)(%s %s %d)' % (v, ['|', '& ~', '^'][kind], 1 << k))
            return g
        if 0x40 <= q < 0x50: return done(3, gbit(q >= 0x48), 'zj')
        if 0xC0 <= q < 0xC8: return done(3, gbit(2), 'zj')
        if 0x58 <= q < 0x60:
            def g(e): v = e.tmp(e.r(r)); e.setr(k, v); e.flag('j', '1'); e.flag('z', '%s == 0' % v)
            return done(2, g, 'jz')
        if 0x60 <= q < 0x68: return done(2, alu_a(k, lambda e: e.r(r)), ALUS(k), ALUR(k))
        def alu_g(get):
            def g(e):
                b = e.tmp(get(e)); v = e.alu(k, e.tmp(e.r(r)), b)
                if k != 7: e.setr(r, v)
            return g
        if 0x68 <= q < 0x70: return done(3, alu_g(lambda e: e.r(0)), ALUS(k), ALUR(k))
        if 0x70 <= q < 0x78: v = f8(); return done(3, alu_g(lambda e: str(v)), ALUS(k), ALUR(k))
        if 0xA8 <= q < 0xB0:
            def g(e): v = e.tmp(e.r(r)); t = e.tmp(e.r(k)); e.setr(k, v); e.setr(r, t); e.flag('j', '1'); e.flag('z', '%s == 0' % v)
            return done(3, g, 'jz')
        if 0xC8 <= q < 0xD0:
            return done(2, lambda e: (e.setr(r, '(%s & ~%d) | (%s << %d)' % (e.r(r), 1 << k, e.f('c'), k)), e.flag('j', '1')), 'j', 'c')
        if 0xD8 <= q < 0xE0:
            def g(e): t = e.tmp('(%s >> %d) & 1' % (e.r(r), k)); e.flag('c', t); e.flag('j', '!%s' % t)
            return done(2, g, 'cj')
        raise Stop
    if 0xF0 <= op < 0xF8:
        c = BASE[r]
        if r in (1, 5): raise Stop
        o = [None, None, ('de',), ('hl',), None, None, ('hl+',), ('-hl',)][r]
        if r == 0: o = fixed(f8())
        if r == 4: o = ('hld', f8())
        q = f8(); k = q & 7
        if 0x10 <= q < 0x14:
            if o[0] == 'x' and o[1] < 0x40: raise Stop
            def g(e): d = e.place(o, 2); e.wr16(d, e.tmp(e.rr(q & 3))); e.flag('j', '1')
            return done(c + 4, g, 'j')
        if q == 0x2C: n = f8(); return done(c + 4, lambda e: (e.wr(e.place(o), str(n)), e.flag('j', '1')), 'j')
        if 0x50 <= q < 0x58:
            def g(e): d = e.place(o); e.wr(d, e.tmp(e.r(k))); e.flag('j', '1')
            return done(c + 3, g, 'j')
        raise Stop
    if op == 0xFA: v = f16(); return done(3, lambda e: (e.out('c.m_sp = %d;' % v), e.flag('j', '1')), 'j')
    if op == 0xFB: d = s8(f8()); return done(4, None, 'j', '', 'jmp', (a0 + 2 + d) & 0xFFFF)
    if op == 0xFC: t = f16(); return done(6, None, kind='call', target=t)
    if op == 0xFD: t = f8() + 0xFF00; return done(6, None, kind='call', target=t)
    if op == 0xFE: t = f16(); return done(4, None, 'j', '', 'jmp', t)
    raise Stop

ins, stops, leaders, seen = {}, set(), set(), set(count)
work = list(count)
def reach(a, lead):
    if lead: leaders.add(a)
    if a not in seen: seen.add(a); work.append(a)
while work:
    a = work.pop()
    if a < 0xC000: continue
    try: i = decode(a)
    except Stop: stops.add(a); continue
    ins[a] = i; n = a + i.n
    if i.kind == 'jcc': reach(i.target, True); reach(n, True)
    elif i.kind == 'jmp': reach(i.target, True)
    elif i.kind == 'call': reach(i.target, True); reach(n, True)
    elif i.kind == '': reach(n, False)
succ = {a + i.n for a, i in ins.items() if i.kind == ''}
for a in count:
    if a in ins and a not in succ: leaders.add(a)
blocks = {}
for l in sorted(leaders):
    if l not in ins: continue
    b, a = [], l
    while a in ins:
        b.append(ins[a])
        if ins[a].kind: break
        a += ins[a].n
        if a in leaders: break
    blocks[l] = b
def b_succ(l):
    i = blocks[l][-1]; n = i.a + i.n
    return [i.target, n] if i.kind == 'jcc' else [i.target] if i.kind == 'jmp' else [n] if i.kind == '' else []
parent = {l: l for l in blocks}
def find(x):
    while parent[x] != x: x = parent[x]
    return x
for l in blocks:
    for t in b_succ(l):
        if t in blocks: parent[find(t)] = find(l)
regions = collections.defaultdict(list)       # (parts that jump to each other: for the single instructions)
for l in sorted(blocks): regions[find(l)].append(l)
ALL = set('jzc'); live_in = {l: set() for l in blocks}
def flow(l):
    b = blocks[l]
    if b[-1].kind in ('', 'jcc', 'jmp'):
        live = set()
        for t in b_succ(l): live |= live_in[t] if t in blocks else ALL
    else: live = set(ALL)
    after = [None] * len(b)
    for k in range(len(b) - 1, -1, -1): after[k] = set(live); live = (live - b[k].sets) | b[k].reads
    return live, after
ch = True
while ch:
    ch = False
    for l in blocks:
        n, _ = flow(l)
        if n != live_in[l]: live_in[l] = n; ch = True
BIT = {'j': 0x80, 'z': 0x40, 'c': 0x20}
class Emit:
    def __init__(s): s.lines, s.nt, s.fl, s.k = [], 0, {}, 0
    def out(s, t): s.lines.append('        ' + t)
    def tmp(s, x): s.nt += 1; s.out('const uint32_t t%d = %s;' % (s.nt, x)); return 't%d' % s.nt
    def r(s, n): return 'R[%d]' % n
    def setr(s, n, x): s.out('R[%d] = (uint8_t)(%s);' % (n, x))
    def rr(s, n): return '(uint32_t)(R[%d] | R[%d] << 8)' % (n * 2, n * 2 + 1)
    def setrr(s, n, x):
        v = s.tmp(x); s.out('R[%d] = (uint8_t)(%s >> 8); R[%d] = (uint8_t)%s;' % (n * 2 + 1, v, n * 2, v))
    def flag(s, f, x):
        if f in s.after[s.k]: s.new[f] = s.tmp(x)
        else: s.new[f] = None
    def f(s, f):
        if s.fl.get(f): return s.fl[f]
        return '((uint32_t)(c.m_F & 0x%X) != 0)' % BIT[f]
    def store(s, live, fl):
        m = [f for f in 'jzc' if f in live and fl.get(f)]
        if not m: return ''
        mask = sum(BIT[f] for f in m)
        return 'c.m_F = (uint16_t)((c.m_F & ~0x%X) | %s);' % (mask, ' | '.join('(%s << %d)' % (fl[f], BIT[f].bit_length() - 1) for f in m))
    def guard(s, cond):
        i = s.blk[s.k]; live = (s.after[s.k] - i.sets) | i.reads
        s.out('if (__builtin_expect(%s, 0)) { %s n += %d; pc = 0x%X; goto out; }' % (cond, s.store(live, s.fl), sum(x.clk for x in s.blk[:s.k]), i.a))
    # places: ('x', n) fixed address; otherwise computed, kept as (kind, C variable)
    def place(s, o, size=1):
        k = o[0]
        if k == 'x':
            if size == 2 and not 0x40 <= o[1] < 0x23F: raise Stop
            return o
        if k == 'pca': a = s.tmp('(uint16_t)(%d + R[0])' % (o[1] + 2))
        elif k == 'de': a = s.tmp(s.rr(2))
        elif k == 'hld': a = s.tmp('(uint16_t)(%s + %d)' % (s.rr(3), o[1]))
        elif k == 'hlc': a = s.tmp('(uint16_t)(%s + R[2])' % s.rr(3))
        elif k == '-hl': a = s.tmp('(uint16_t)(%s - 1)' % s.rr(3))
        else: a = s.tmp(s.rr(3))
        s.guard('(%s - 0x40u) >= %s && (%s < 0x8000u || %s)' % (a, '0x1ffu' if size == 2 else '0x200u', a, 'false' if not s.writes else 'true'))
        if k == 'hl+': s.setrr(3, '(uint16_t)(%s + 1)' % a)
        if k == '-hl': s.setrr(3, a)
        return ('d', a)
    def rd(s, o, latch=False):
        if o[0] == 'x':
            if o[1] < 8: return 'c.m_port_out_latch[%d]' % o[1] if latch else 'c.xl_port_r(%d)' % o[1]
            if o[1] < 0x40: return 'c.sfr_read(%d)' % o[1]
            return 'c.m_intram[%d]' % (o[1] - 0x40)
        if s.writes: return 'c.m_intram[%s - 0x40]' % o[1]
        return '(%s >= 0x8000 ? c.m_rom[%s - 0x8000] : c.m_intram[%s - 0x40])' % (o[1], o[1], o[1])
    def wr(s, o, x):
        if o[0] == 'x' and o[1] < 8: s.out('c.port_w(%d, (uint8_t)(%s));' % (o[1], x)); return
        if o[0] == 'x' and o[1] < 0x40: s.out('c.sfr_write(%d, (uint8_t)(%s));' % (o[1], x)); return
        s.out('c.m_intram[%s] = (uint8_t)(%s);' % (o[1] - 0x40 if o[0] == 'x' else o[1] + ' - 0x40', x))
    def rd16(s, o):
        if o[0] == 'x': return 'c.m_intram[%d] | c.m_intram[%d] << 8' % (o[1] - 0x40, o[1] - 0x3F)
        if s.writes: return 'c.m_intram[%s - 0x40] | c.m_intram[%s - 0x3f] << 8' % (o[1], o[1])
        return '(%s >= 0x8000 ? c.m_rom[%s - 0x8000] | c.m_rom[(%s - 0x7fff) & 0x7fff] << 8 : c.m_intram[%s - 0x40] | c.m_intram[%s - 0x3f] << 8)' % ((o[1],) * 5)
    def wr16(s, o, x):
        v = s.tmp(x); i = str(o[1] - 0x40) if o[0] == 'x' else o[1] + ' - 0x40'
        s.out('c.m_intram[%s] = (uint8_t)%s; c.m_intram[%s + 1] = (uint8_t)(%s >> 8);' % (i, v, i, v))
    def push16(s, x):
        v = s.tmp(x); s.guard('(uint32_t)(c.m_sp - 0x41u) >= 0x1ffu')
        s.out('c.m_intram[c.m_sp - 0x41] = (uint8_t)%s; c.m_intram[c.m_sp - 0x40] = (uint8_t)(%s >> 8); c.m_sp -= 2;' % (v, v))
    def pop16(s):
        s.guard('(uint32_t)(c.m_sp + 1 - 0x40u) >= 0x1ffu'); s.out('c.m_sp += 2;')
        return 'c.m_intram[c.m_sp - 0x41] | c.m_intram[c.m_sp - 0x40] << 8'
    def alu(s, k, a, b, bits=8):
        T = '(uint%d_t)' % bits
        if k in (0, 2): b = s.tmp('%s + %s' % (b, s.f('c')))
        if k < 2: v = s.tmp('%s(%s + %s)' % (T, a, b))
        elif k < 4: v = s.tmp('%s(%s - %s)' % (T, a, b))
        elif k < 7: v = s.tmp('%s %s %s' % (a, '&^|'[k - 4], b))
        if k < 4: s.flag('z', '%s == 0' % v); s.flag('c', '%s == 0' % v); return v     # (as the interpreter: CF follows ZF, JF stays)
        if k < 7: s.flag('z', '%s == 0' % v); s.flag('j', '%s == 0' % v); return v
        s.flag('c', '%s < %s' % (a, b)); s.flag('z', '%s == %s' % (a, b)); s.flag('j', '%s == %s' % (a, b))
    def shift(s, k, x):
        v = s.tmp(x); cy = s.tmp('%s %s' % (v, '>> 7' if k in (0, 2) else '& 1'))
        n = s.tmp({0: '(uint8_t)(%s << 1)' % v, 1: '%s >> 1' % v, 2: '(uint8_t)(%s << 1 | %s)' % (v, s.f('c')), 3: '(%s >> 1 | %s << 7)' % (v, s.f('c'))}[k])
        s.flag('c', cy); s.flag('j', cy); s.flag('z', '%s == 0' % n); return n
    def cpl(s): x = s.tmp(s.f('c')); s.flag('j', x); s.flag('c', '!%s' % x)

def emit_block(l, region, single=False):
    away = lambda t: 'pc = %s; goto out;' % t if single else 'pc = %s; goto next;' % t      # (where to is only known while running)
    b = [ins[l]] if single else blocks[l]; e = Emit(); e.blk = b; e.after = [ALL] if single else flow(l)[1]; total = sum(i.clk for i in b)
    go = lambda t: 'goto L%X;' % t if t in region else 'pc = 0x%X; goto out;' % t
    worst = total + (2 if b[-1].kind == 'jcc' else 0)
    for k, i in enumerate(b):
        e.k = k; e.new = {}; op = rb(i.a); q = rb(i.a + 1 + (op in (0xE0, 0xE4))) if 0xE0 <= op < 0xE8 else 0
        # may this instruction write to a computed address? (then only RAM will do)
        e.writes = not (0xE0 <= op < 0xE8 and (0x14 <= q < 0x18 or 0x58 <= q < 0x60 or 0x77 <= q < 0x80 or q in (0x2F, 0x26, 0xFE) or 0xD8 <= q < 0xE0) or op == 0x23)
        if i.gen: i.gen(e)
        elif i.kind == 'jcc':
            cd = i.cond.replace('C', '@c').replace('Z', '@z').replace('J', '@j')
            for f in 'czj': cd = cd.replace('@' + f, e.f(f))
            cd = e.tmp(cd); e.flag('j', '1'); e.fl.update(e.new); st = e.store(e.after[k], e.fl)
            e.out('%s n += %d; if (%s) { n += 2; %s } %s' % (st, total, cd, go(i.target), go(i.a + i.n)))
        elif i.kind == 'jmp': e.flag('j', '1'); e.fl.update(e.new); e.out('%s n += %d; %s' % (e.store(e.after[k], e.fl), total, go(i.target)))
        elif i.kind == 'jmpr': t = e.tmp(e.rd16(e.place(i.target, 2))); e.flag('j', '1'); e.fl.update(e.new); e.out('%s n += %d; %s' % (e.store(e.after[k], e.fl), total, away(t)))
        elif i.kind == 'call': e.push16(str(i.a + i.n)); e.out('%s n += %d; %s' % (e.store(e.after[k], e.fl), total, go(i.target)))
        elif i.kind == 'ret': t = e.tmp(e.pop16()); e.out('%s n += %d; %s' % (e.store(e.after[k], e.fl), total, away(t)))
        e.fl.update(e.new)
    if not b[-1].kind: e.out('%s n += %d; %s' % (e.store(e.after[-1], e.fl), total, go(b[-1].a + b[-1].n)))
    if single:
        L = ['    L%X:' % l, '    if (n >= limit) { pc = 0x%X; goto out; }' % l]
        if l in blocks:                    # (a whole block fits again: back to those)
            w = blocks[l]; L.append('    if (n && n + %d < limit) { pc = 0x%X; goto out; }' % (sum(i.clk for i in w) + (2 if w[-1].kind == 'jcc' else 0), l))
        return L + ['    {'] + e.lines + ['    }']
    return ['    L%X:' % l, '    if (__builtin_expect(n + %d >= limit, 0)) { pc = 0x%X; goto out; }' % (worst, l), '    {'] + e.lines + ['    }']
bad = True
while bad:                                 # (an instruction found untranslatable while writing it out)
    bad = False; body = []; entries = []; singles = []
    # the blocks: all in one function, so that calls and returns stay inside it
    reg = sorted(blocks); S = set(reg); L = []
    for l in reg: L += emit_block(l, S)
    body += ['static void xl_run(Tlcs870& c, uint32_t entry) {', '    int32_t n = 0; const int32_t limit = c.m_xl_limit; uint32_t pc; uint8_t* R = c.m_intram + (c.m_RBS & 15) * 8;',
             'again:', '    switch (entry) {'] + ['    case %d: goto L%X;' % (k, l) for k, l in enumerate(reg)] + ['    default: __builtin_unreachable();', '    }']
    body += L + ['next:', '    if (pc >= 0x8000 && (entry = map[pc - 0x8000]) != 0xffff) goto again;', 'out:', '    c.m_pc = pc; c.m_xl_used = n;', '}']
    entries = reg
    order = sorted(regions.values(), key=lambda r: -sum(count[l] for l in r))
    for n, reg in enumerate(order):
        each = sorted({i.a for l in reg for i in blocks[l]} - {a for a, _, _ in singles}); S = set(each)
        if not each: each = [reg[0]]; S = set(each)
        body += ['static void xl_s%d(Tlcs870& c, uint32_t entry) {' % n, '    int32_t n = 0; const int32_t limit = c.m_xl_limit; uint32_t pc; uint8_t* R = c.m_intram + (c.m_RBS & 15) * 8;']
        if len(each) > 1: body += ['    switch (entry) {'] + ['    case %d: goto L%X;' % (k, l) for k, l in enumerate(each[1:], 1)] + ['    default: break;', '    }']
        for l in each: body += emit_block(l, S, True)
        body += ['out:', '    c.m_pc = pc; c.m_xl_used = n;', '}']
        singles += [(l, n, k) for k, l in enumerate(each)]
with open(OUT, 'w') as f:
    f.write("// Generated by scripts/mcu_translate.py from the player's own ROMs. Do not edit, do not share.\n" + '\n'.join(body) + '\n')
    f.write('typedef void (*XlFn)(Tlcs870&, uint32_t);\n')
    f.write('static constexpr XlFn xl_sfn[%d] = {%s};\n' % (len(order), ', '.join('xl_s%d' % n for n in range(len(order)))))
    f.write('struct XlEntry { uint16_t at, region, entry; };\nstatic constexpr uint16_t xl_entries[%d] = {' % len(entries) + ', '.join('0x%X' % x for x in entries) + '};\n')
    singles.sort(); f.write('static constexpr XlEntry xl_singles[%d] = {\n' % len(singles) + ''.join('    {0x%X, %d, %d},\n' % x for x in singles) + '};\n')
    h = 2166136261
    for x in rom: h = ((h ^ x) * 16777619) & 0xFFFFFFFF
    f.write('static constexpr uint32_t XL_HASH = 0x%08Xu;\n' % h)
inb = {i.a for b in blocks.values() for i in b}; tot = sum(count.values())
print('%d instructions in %d blocks, %d functions; translated share of what runs: %.2f%%' % (len(inb), len(blocks), len(order), 100 * sum(v for a, v in count.items() if a in inb) / tot))
print('left:', [('%X' % a, '%02X %02X %02X' % (rb(a), rb(a + 1), rb(a + 2)), '%.2f%%' % (100 * v / tot)) for a, v in collections.Counter({a: count[a] for a in count if a not in inb}).most_common(14)])
