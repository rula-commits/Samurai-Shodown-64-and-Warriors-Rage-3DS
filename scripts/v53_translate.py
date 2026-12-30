"""Translate the V53 sound program into C++ (build/gen/v53_xlate.inc), block by block.

usage: v53_translate.py <out> <hist dir> [<hist dir> ...]
A hist dir (from port/build_hist.sh) holds v53_cs.txt (addresses that ran, with their PS) and soundram.bin.
Exact by design: a block only runs when nothing can interrupt it (see V53A::execute_run), costs the same
clocks as the interpreter (including the prefetch queue), and hands anything unusual back to the interpreter.
Only AF and PF are not kept: the sound program never reads them."""
import sys, collections
OUT, DIRS = sys.argv[1], sys.argv[2:]
cs_of, count = {}, collections.Counter()
for d in DIRS:
    for l in open(d + '/v53_cs.txt').read().split('\n')[1:]:
        if l:
            a, c, n = l.split(); a = int(a, 16); cs_of[a] = int(c, 16); count[a] += int(n)
ram = open(DIRS[0] + '/soundram.bin', 'rb').read()
BANK = [0x1F, 1, 2, 3, 2, 3, 4, 5, 6, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 0x1F, 7]
rb = lambda a: ram[((BANK[(a >> 16) & 15] << 16) | (a & 0xFFFF)) ^ 3]
s8 = lambda v: v - 256 if v & 0x80 else v
s16 = lambda v: v - 65536 if v & 0x8000 else v
AW, CW, DW, BW, SP, BP, IX, IY = range(8)
DS1, PS, SS, DS0 = range(4)

class Stop(Exception): pass          # leave this instruction to the interpreter

class Ins:
    """n bytes, clk clocks, kind: '' | jcc | jmp | call | ret | retf | callf | jmpr | callr | loop"""
    def __init__(s, a): s.a, s.n, s.clk, s.kind, s.target, s.reads, s.sets, s.gen, s.stack, s.cond, s.clk2, s.reset, s.mrm = a, 0, 0, '', None, set(), set(), None, False, None, None, False, None

ALU = ['add', 'or', 'adc', 'sbb', 'and', 'sub', 'xor', 'cmp']
CC = {0: ('o', 'O'), 1: ('o', '!O'), 2: ('c', 'C'), 3: ('c', '!C'), 4: ('z', 'Z'), 5: ('z', '!Z'), 6: ('cz', '(C||Z)'), 7: ('cz', '!(C||Z)'),
      8: ('s', 'S'), 9: ('s', '!S'), 12: ('so', '(S!=O)'), 13: ('so', '(S==O)'), 14: ('soz', '(Z||S!=O)'), 15: ('soz', '(S==O&&!Z)')}

def decode(cs, a0):
    I = Ins(a0); p = [a0]
    ip = lambda: (p[0] - (cs << 4)) & 0xFFFF
    def f8(): v = rb(p[0]); p[0] += 1; return v
    def f16(): v = f8(); return v | f8() << 8
    clk = 0; seg = None
    op = f8()
    while op in (0x26, 0x2E, 0x36, 0x3E):
        if seg is not None: raise Stop
        seg = {0x26: DS1, 0x2E: PS, 0x36: SS, 0x3E: DS0}[op]; clk += 2; op = f8()
    def modrm():
        m, reg, o = modrm_(); I.mrm = o; return m, reg, o
    def modrm_():
        m = f8(); mod, reg, rm = m >> 6, (m >> 3) & 7, m & 7
        if mod == 3: return m, reg, ('r', rm)
        if mod == 0 and rm == 6: d = f16(); return m, reg, ('m', seg if seg is not None else DS0, [], d)
        regs = [[BW, IX], [BW, IY], [BP, IX], [BP, IY], [IX], [IY], [BP], [BW]][rm]
        s = SS if rm in (2, 3, 6) else DS0
        d = 0 if mod == 0 else s8(f8()) if mod == 1 else s16(f16())
        return m, reg, ('m', seg if seg is not None else s, regs, d)
    def done(c, gen, reads='', sets='', stack=False):
        o = I.mrm                         # a word at a fixed odd address: rare, left to the interpreter
        if o and o[0] == 'm' and not o[2] and o[3] & 1 and (op & 1 or op in (0x8C, 0x8E, 0xC4)): raise Stop
        I.clk = clk + c; I.n = p[0] - a0; I.gen = gen; I.reads, I.sets, I.stack = set(reads), set(sets), stack; return I
    def alu(k, w, dst, src, c):          # dst, src: operand descriptions
        name = ALU[k]
        def g(e):
            # the order of the interpreter: register source first, then the memory operand
            s = e.get(src, w); d = e.get(dst, w)
            r = e.alu(name, w, d, s)
            if name != 'cmp': e.put(dst, w, r)
        return done(c, g, 'c' if name in ('adc', 'sbb') else '', 'coz' + 's')
    mem = lambda o: o[0] == 'm'
    if op < 0x40 and (op & 7) < 6:
        k, form = op >> 3, op & 7
        if form < 4:
            w = form & 1; m, reg, rm = modrm(); r = ('r', reg)
            if form < 2: c = (6 if k == 7 else 7) if mem(rm) else 2; return alu(k, w, rm, r, c)
            c = 6 if mem(rm) else 2; return alu(k, w, r, rm, c)
        if form == 4: return alu(k, 0, ('r', 0), ('i', f8()), 2)
        return alu(k, 1, ('r', 0), ('i', f16()), 2)
    if op in (0x06, 0x0E, 0x16, 0x1E):
        s = op >> 3; return done(3, lambda e: e.push(e.sreg(s)), stack=True)
    if op in (0x07, 0x17, 0x1F):
        s = op >> 3; return done(5, lambda e: e.setsreg(s, e.pop()), stack=True)
    if 0x40 <= op < 0x50:
        r = op & 7; d = op >= 0x48
        return done(2, lambda e: e.setw(r, e.incdec(1, e.w(r), d)), '', 'ozs')
    if 0x50 <= op < 0x58 and op != 0x54: r = op & 7; return done(3, lambda e: e.push(e.w(r)), stack=True)
    if 0x58 <= op < 0x60 and op != 0x5C: r = op & 7; return done(5, lambda e: e.setw(r, e.pop()), stack=True)
    if op == 0x68: v = f16(); return done(5, lambda e: e.push(str(v)), stack=True)
    if op == 0x6A: v = s8(f8()) & 0xFFFF; return done(3, lambda e: e.push(str(v)), stack=True)
    if 0x70 <= op < 0x80 and op & 15 in CC:
        d = s8(f8()); reads, cond = CC[op & 15]
        done(3, None, reads); I.kind = 'jcc'; I.cond = cond; I.target = (ip() + d) & 0xFFFF; I.reset = True; return I
    if op in (0x80, 0x82, 0x83, 0x81):
        w = op & 1; m, reg, rm = modrm()
        v = f16() if op == 0x81 else f8()
        if op == 0x83: v = s8(v) & 0xFFFF
        if not mem(rm): c = 2
        elif w: c = 6 if reg == 7 else 7
        else: c = 6 if reg == 7 else 7
        return alu(reg, w, rm, ('i', v), c)
    if op in (0x84, 0x85):
        w = op & 1; m, reg, rm = modrm()
        def g(e): s = e.get(('r', reg), w); d = e.get(rm, w); e.alu('and', w, d, s)
        return done(6 if mem(rm) else 2, g, '', 'cozs')
    if op in (0x86, 0x87):
        w = op & 1; m, reg, rm = modrm()
        def g(e): s = e.tmp(e.get(('r', reg), w)); d = e.tmp(e.get(rm, w)); e.put(('r', reg), w, d); e.put(rm, w, s)
        return done(8 if mem(rm) else 3, g)
    if op in (0x88, 0x89):
        w = op & 1; m, reg, rm = modrm()
        return done(3 if mem(rm) else 2, lambda e: e.put(rm, w, e.get(('r', reg), w)))
    if op in (0x8A, 0x8B):
        w = op & 1; m, reg, rm = modrm()
        return done(5 if mem(rm) else 2, lambda e: e.put(('r', reg), w, e.get(rm, w)))
    if op == 0x8C:
        m, reg, rm = modrm()
        if reg > 3: raise Stop
        return done(3 if mem(rm) else 2, lambda e: e.put(rm, 1, e.sreg(reg)))
    if op == 0x8D:
        m, reg, rm = modrm()
        if not mem(rm): raise Stop
        return done(2, lambda e: e.setw(reg, e.eo(rm)))
    if op == 0x8E:
        m, reg, rm = modrm()
        if reg > 3 or reg == PS: raise Stop
        return done(5 if mem(rm) else 2, lambda e: e.setsreg(reg, e.get(rm, 1)))
    if op == 0x90: return done(3, lambda e: None)
    if 0x91 <= op < 0x98:
        r = op & 7
        if r == SP: raise Stop
        def g(e): t = e.tmp(e.w(r)); e.setw(r, e.w(0)); e.setw(0, t)
        return done(3, g)
    if op == 0x98: return done(2, lambda e: e.setw(0, '(uint16_t)(int8_t)(%s)' % e.w(0)))
    if op == 0x99: return done(4, lambda e: e.setw(2, '((%s & 0x8000) ? 0xffffu : 0u)' % e.w(0)))
    if op in (0x9A,):
        t, s = f16(), f16(); done(9, None, stack=True); I.kind = 'callf'; I.target = (s, t); I.reset = True; I.ret = ip(); return I
    if op in (0xA0, 0xA1): d = f16(); w = op & 1; o = I.mrm = ('m', seg if seg is not None else DS0, [], d); return done(5, lambda e: e.put(('r', 0), w, e.get(o, w)))
    if op in (0xA2, 0xA3): d = f16(); w = op & 1; o = I.mrm = ('m', seg if seg is not None else DS0, [], d); return done(3, lambda e: e.put(o, w, e.get(('r', 0), w)))
    if op in (0xA8, 0xA9):
        w = op & 1; v = f16() if w else f8()
        return done(2, lambda e: e.alu('and', w, e.get(('r', 0), w), str(v)), '', 'cozs')
    if op in (0xAA, 0xAB):
        w = op & 1
        def g(e): e.put(('m', DS1, [IY], 0), w, e.get(('r', 0), w)); e.setw(IY, '(uint16_t)(%s + (c.m_DF ? -%d : %d))' % (e.w(IY), 1 + w, 1 + w))
        return done(3, g)
    if op in (0xAC, 0xAD):
        w = op & 1; s = seg if seg is not None else DS0
        def g(e): e.put(('r', 0), w, e.get(('m', s, [IX], 0), w)); e.setw(IX, '(uint16_t)(%s + (c.m_DF ? -%d : %d))' % (e.w(IX), 1 + w, 1 + w))
        return done(3, g)
    if 0xB0 <= op < 0xB8: r = op & 7; v = f8(); return done(2, lambda e: e.put(('r', r), 0, str(v)))
    if 0xB8 <= op < 0xC0 and op != 0xBC: r = op & 7; v = f16(); return done(2, lambda e: e.setw(r, str(v)))
    if op in (0xC0, 0xC1, 0xD0, 0xD1):
        w = op & 1; m, k, rm = modrm(); one = op >= 0xD0; n = 1 if one else f8()
        bits = 16 if w else 8
        if k == 6 or n >= bits or n == 0 or (k in (2, 3) and n != 1): raise Stop
        c = (7 if mem(rm) else 2) if one else (6 if mem(rm) else 2)
        c += n if k >= 4 else (0 if one else n)
        def g(e): e.put(rm, w, e.shift(k, w, e.get(rm, w), n, one))
        return done(c, g, 'c' if k in (2, 3) else '', 'c' + ('o' if one else '') + ('zs' if k >= 4 else ''))
    if op == 0xC2: n = f16(); done(10, None, stack=True); I.kind = 'ret'; I.pop = n; I.reset = True; return I
    if op == 0xC3: done(10, None, stack=True); I.kind = 'ret'; I.pop = 0; I.reset = True; return I
    if op == 0xCB: done(16, None, stack=True); I.kind = 'retf'; I.reset = True; return I
    if op in (0xC4, 0xC5):
        m, reg, rm = modrm()
        if not mem(rm): raise Stop
        s = DS1 if op == 0xC4 else DS0
        def g(e): v, h = e.pair(rm); e.setw(reg, v); e.setsreg(s, h)
        return done(10, g)
    if op in (0xC6, 0xC7):
        w = op & 1; m, reg, rm = modrm(); v = f16() if w else f8()
        return done((15 if w else 11) if mem(rm) else 4, lambda e: e.put(rm, w, str(v)))
    if op == 0xC9:
        raise Stop
    if op == 0xD7:
        s = seg if seg is not None else DS0
        def g(e): t = e.tmp('(uint16_t)(%s + (uint8_t)%s)' % (e.w(BW), e.w(0))); e.put(('r', 0), 0, e.rdb(s, t))
        return done(5, g)
    if op in (0xE2, 0xE3):
        d = s8(f8()); done(3, None); I.kind = 'loop'; I.target = (ip() + d) & 0xFFFF; I.clk2 = clk + 6; I.cond = op; return I
    if op in (0xE5, 0xE7):               # the sound chip's own ports: called with the clock as the interpreter would have it
        port = f8()
        if port >= 0x10 or port & 1: raise Stop
        if op == 0xE7:
            def g(e): v = e.w(0); e.clock(); e.out('c.io_write_word(%d, (uint16_t)%s);' % (port, v))
            return done(3, g)
        def g(e): e.clock(); e.setw(0, 'c.io_read_word(%d)' % port)
        return done(5, g)
    if op == 0xE8: d = f16(); done(24, None, stack=True); I.kind = 'call'; I.ret = ip(); I.target = (ip() + d) & 0xFFFF; I.reset = True; return I
    if op == 0xE9: d = f16(); done(15, None); I.kind = 'jmp'; I.target = (ip() + d) & 0xFFFF; I.reset = True; return I
    if op == 0xEB: d = s8(f8()); done(12, None); I.kind = 'jmp'; I.target = (ip() + d) & 0xFFFF; return I
    if op in (0xF6, 0xF7):
        w = op & 1; m, k, rm = modrm(); M = mem(rm); T = 'uint32_t'
        if k == 0:
            v = f16() if w else f8()
            return done(11 if M else 4, lambda e: e.alu('and', w, e.get(rm, w), str(v)), '', 'cozs')
        if k == 1: raise Stop
        if k == 2: return done(16 if M else 2, lambda e: e.put(rm, w, '(uint%d_t)~%s' % (16 if w else 8, e.get(rm, w))))
        if k == 3: return done(16 if M else 2, lambda e: e.put(rm, w, e.alu('sub', w, '0u', e.get(rm, w))), '', 'cozs')
        if k in (4, 5):
            def g(e):
                v = e.get(rm, w)
                if w:
                    r = e.tmp('(uint32_t)%s * %s' % (e.w(0), v) if k == 4 else '(uint32_t)((int32_t)(int16_t)%s * (int16_t)%s)' % (e.w(0), v))
                    e.setw(0, '(uint16_t)%s' % r); e.setw(2, '%s >> 16' % r)
                    f = '(%s >> 16)' % r if k == 4 else '(uint32_t)((int32_t)%s != (int16_t)%s)' % (r, r)
                else:
                    r = e.tmp('(uint8_t)%s * %s' % (e.w(0), v) if k == 4 else '(uint32_t)((int8_t)%s * (int8_t)%s)' % (e.w(0), v))
                    e.setw(0, '(uint16_t)%s' % r)
                    f = '(%s >> 8)' % r if k == 4 else '(uint32_t)((int32_t)%s != (int8_t)%s)' % (r, r)
                e.flag('c', f); e.flag('o', f)
            return done(((16 if w else 12) if M else (12 if w else 8)), g, '', 'co')
        if k in (6, 7):
            def g(e):
                v = e.tmp(e.get(rm, w)); lim = '0xffffu' if w else '0xffu'
                if k == 6:
                    n = e.tmp('(%s << 16) | %s' % (e.w(2), e.w(0)) if w else e.w(0))
                    e.guard('%s == 0' % v); q = e.tmp('%s / %s' % (n, v)); e.guard('%s > %s' % (q, lim)); r = e.tmp('%s - %s * %s' % (n, q, v))
                else:
                    n = e.tmp('(int32_t)((%s << 16) | %s)' % (e.w(2), e.w(0)) if w else '(int32_t)(int16_t)%s' % e.w(0), 'int32_t')
                    d = e.tmp('(int%d_t)%s' % (16 if w else 8, v), 'int32_t')
                    e.guard('%s == 0 || %s == INT32_MIN' % (d, n)); q = e.tmp('%s / %s' % (n, d), 'int32_t')
                    L = '0x7fff' if w else '0x7f'
                    e.guard('%s > %s || %s < -%s' % (q, L, q, L)); r = e.tmp('(uint32_t)(%s - %s * %s)' % (n, q, d)); q = '(uint32_t)' + q
                if w: e.setw(0, '(uint16_t)(%s)' % q); e.setw(2, '(uint16_t)%s' % r)
                else: e.setw(0, '((uint8_t)(%s) | (uint32_t)(uint8_t)%s << 8)' % (q, r))
            c = {(6, 0): (11, 15), (7, 0): (17, 20), (6, 1): (19, 23), (7, 1): (24, 28)}[(k, w)][1 if M else 0]
            return done(c, g)
    if op == 0xF8: return done(2, lambda e: e.flag('c', '0u'), '', 'c')
    if op == 0xF9: return done(2, lambda e: e.flag('c', '1u'), '', 'c')
    if op == 0xFC: return done(2, lambda e: e.out('c.m_DF = 0;'))
    if op == 0xFD: return done(2, lambda e: e.out('c.m_DF = 1;'))
    if op in (0xFE, 0xFF):
        w = op & 1; m, k, rm = modrm(); M = mem(rm)
        if k < 2: return done(7 if M else 2, lambda e: e.put(rm, w, e.incdec(w, e.get(rm, w), k)), '', 'ozs')
        if not w: raise Stop
        if k == 6 and not (rm == ('r', SP)): return done(4, lambda e: e.push(e.tmp(e.get(rm, 1))), stack=True)
        if k == 4: done(13, None); I.kind = 'jmpr'; I.rm = rm; I.reset = True; return I
        if k == 2: done(20 if M else 16, None, stack=True); I.kind = 'callr'; I.rm = rm; I.reset = True; I.ret = ip(); return I
    raise Stop

# ---- find the blocks ---------------------------------------------------------------------------
ins, stops = {}, set(); leaders = set()
work = [(a, cs_of[a]) for a in cs_of]
known = dict(cs_of)
def lin(cs, ip): return ((cs << 4) + ip) & 0xFFFFF
def reach(a, cs, lead=False):
    if lead: leaders.add(a)
    if a not in known: known[a] = cs; work.append((a, cs))
while work:
    a, cs = work.pop()
    if a in ins or a in stops or a >= 0xF0000: continue
    base = cs << 4
    try: i = decode(cs, a)
    except Stop: stops.add(a); continue
    ins[a] = i; nxt = a + i.n
    if i.kind in ('jcc', 'loop'): reach(lin(cs, i.target), cs, True); reach(nxt, cs, True)
    elif i.kind == 'jmp': reach(lin(cs, i.target), cs, True)
    elif i.kind == 'call': reach(lin(cs, i.target), cs, True); reach(nxt, cs, True)
    elif i.kind == 'callf': reach(lin(*i.target), i.target[0], True); reach(nxt, cs, True)
    elif i.kind == 'callr': reach(nxt, cs, True)
    elif i.kind == '': reach(nxt, cs)
# whatever ran without being anyone's successor (interrupt handlers, tables, after an interpreted instruction)
succ = set()
for a, i in ins.items():
    if i.kind == '': succ.add(a + i.n)
for a in cs_of:
    if a in ins and a not in succ: leaders.add(a)
blocks = {}
for l in sorted(leaders):
    if l not in ins: continue
    b, a = [], l
    while a in ins and len(b) < 40:
        b.append(ins[a])
        if ins[a].kind: break
        a += ins[a].n
        if a in leaders: break
    else: a = a
    blocks[l] = b
    if len(b) == 40 and not b[-1].kind and a not in leaders and a in ins:
        leaders.add(a)
        # (rare) a very long straight run: the rest becomes a block of its own
        rest = a; q = []
        while rest in ins and rest not in blocks:
            q = []; x = rest
            while x in ins and len(q) < 40:
                q.append(ins[x])
                if ins[x].kind: break
                x += ins[x].n
                if x in leaders: break
            blocks[rest] = q
            if q[-1].kind or x in leaders: break
            rest = x
def b_succ(l):
    b = blocks[l]; i = b[-1]; cs = known[l]; end = i.a + i.n
    if i.kind in ('jcc', 'loop'): return [lin(cs, i.target), end]
    if i.kind == 'jmp': return [lin(cs, i.target)]
    if i.kind == '': return [end]
    return []
# regions: blocks joined by jumps
parent = {l: l for l in blocks}
def find(x):
    while parent[x] != x: parent[x] = parent[parent[x]]; x = parent[x]
    return x
for l in blocks:
    for t in b_succ(l):
        if t in blocks and known[t] == known[l]: parent[find(t)] = find(l)
regions = collections.defaultdict(list)
for l in sorted(blocks): regions[find(l)].append(l)
# flags alive at the start of each block
ALL = set('cozs'); live_in = {l: set() for l in blocks}
def flow(l, upto=0):
    b = blocks[l]; i = b[-1]
    if i.kind in ('', 'jcc', 'loop', 'jmp'):
        live = set()
        for t in b_succ(l): live |= live_in[t] if t in blocks and known[t] == known[l] else ALL
    else: live = set(ALL)
    after = [None] * len(b)
    for k in range(len(b) - 1, -1, -1):
        after[k] = set(live); live = (live - b[k].sets) | b[k].reads
    return live, after
changed = True
while changed:
    changed = False
    for l in blocks:
        n, _ = flow(l)
        if n != live_in[l]: live_in[l] = n; changed = True

# ---- clocks --------------------------------------------------------------------------------------
def clocks(b, last_clk, pc):
    cost = 0
    for k, i in enumerate(b):
        clk = i.clk if (k < len(b) - 1 or last_clk is None) else last_clk
        cur = clk; cost += clk; pc -= i.n
        if pc < 0:
            need = -pc; fr = max(0, min(need, cur - 1)); cur -= fr; cost += need - fr; pc = 0
        if i.reset: pc = 0
        else: f = max(0, min(6 - pc, cur)); pc += f
    return cost, pc
tables = {}
def account(b, last_clk=None):
    t = [clocks(b, last_clk, p) for p in range(7)]
    if len(set(t)) == 1: return 'ic -= %d; pc = %d;' % t[0], t[0][0]
    m = max(x[0] for x in t)
    if len({x[1] for x in t}) == 1:
        if len({x[0] for x in t}) == 1: return 'ic -= %d; pc = %d;' % t[0], m
    key = tuple(x[0] << 3 | x[1] for x in t)
    n = tables.setdefault(key, len(tables))
    return '{ const uint32_t t_ = T_[%d][pc]; ic -= t_ >> 3; pc = t_ & 7; }' % n, m

# ---- C++ -----------------------------------------------------------------------------------------
class Emit:
    def __init__(s): s.lines = []; s.have = {}; s.dirty = []; s.nt = 0; s.fl = {}; s.k = 0; s.sp_ok = False; s.exits = []
    def out(s, t): s.lines.append('        ' + t)
    def tmp(s, x, ty='uint32_t'): s.nt += 1; s.out('const %s t%d = %s;' % (ty, s.nt, x)); return 't%d' % s.nt
    # registers live in C variables while a block runs
    def _load(s, n, src):
        if n not in s.have: s.nt += 1; v = 'v%d' % s.nt; s.out('const uint32_t %s = %s;' % (v, src)); s.have[n] = v
        return s.have[n]
    def w(s, r): return s._load('w%d' % r, 'c.m_regs.w[%d]' % r)
    def _set(s, n, x):
        s.nt += 1; v = 'v%d' % s.nt; s.out('const uint32_t %s = %s;' % (v, x)); s.have[n] = v
        if n not in s.dirty: s.dirty.append(n)
    def setw(s, r, x):
        s._set('w%d' % r, x)
        if r == SP: s.sp_ok = False
    def sreg(s, r): return s._load('s%d' % r, 'c.m_sregs[%d]' % r)
    def setsreg(s, r, x): s._set('s%d' % r, x)
    def b(s, r): return '(uint8_t)%s' % s.w(r) if r < 4 else '(%s >> 8)' % s.w(r - 4)
    def setb(s, r, x):
        if r < 4: s.setw(r, '(%s & 0xff00u) | (uint8_t)(%s)' % (s.w(r), x))
        else: s.setw(r - 4, '(uint8_t)%s | (uint32_t)(uint8_t)(%s) << 8' % (s.w(r - 4), x))
    def store(s, flags):
        o = []
        for n in s.dirty: o.append('c.m_%s[%s] = (uint16_t)%s;' % ('regs.w' if n[0] == 'w' else 'sregs', n[1], s.have[n]))
        for f, m in (('c', 'Carry'), ('o', 'Over'), ('z', 'Zero'), ('s', 'Sign')):
            if f in flags and f in s.fl: o.append('c.m_%sVal = %s;' % (m, s.fl[f]))
        return ' '.join(o)
    def guard(s, cond):                      # leave before this instruction, to the interpreter
        acc, _ = account(s.blk[:s.k]) if s.k else ('', 0)
        live = (s.after[s.k] - s.blk[s.k].sets) | s.blk[s.k].reads
        body = '%s %s ip = 0x%X; goto out;' % (s.store0(live), acc, (s.blk[s.k].a - (s.cs << 4)) & 0xFFFF)
        s.out('if (__builtin_expect(%s, 0)) { %s }' % (cond, body))
    def clock(s):                            # what V53A::now() needs, as it is when this instruction begins
        acc, _ = account(s.blk[:s.k]) if s.k else ('', 0)
        if '{ const' in acc: s.out('c.m_icount = ic - (int32_t)(%s >> 3);' % acc.split('t_ = ')[1].split(';')[0])
        elif acc: s.out('c.m_icount = ic - %s;' % acc.split('ic -= ')[1].split(';')[0])
        else: s.out('c.m_icount = ic;')
        s.out('c.m_instr_elapsed = c.m_slice_len - c.m_icount;')
    def store0(s, live):                     # state as it was before this instruction
        save = s.dirty, s.have, s.fl; s.dirty, s.have, s.fl = s.snap
        r = s.store(live); s.dirty, s.have, s.fl = save; return r
    # memory
    def eo(s, o):
        _, _, regs, d = o
        if not regs: return '%du' % (d & 0xFFFF)
        x = ' + '.join(s.w(r) for r in regs)
        if d or len(regs) > 1: return '(uint16_t)(%s + %d)' % (x, d)
        return x
    def ptr(s, o, w):
        if s.ea and s.ea[0] == o: return s.ea[1]
        e = s.tmp(s.eo(o)) if o[2] else s.eo(o)
        if w and o[2]: s.guard('%s & 1' % e)
        elif w and o[3] & 1: raise Stop
        p = s.addr(o[1], e, w); s.ea = (o, p, e); return p
    def addr(s, seg, e, w):
        g = s.sreg(seg); s.nt += 1; s.out('%s* const p%d = c.xl_%s((%s << 4) + %s);' % ('XlWord' if w else 'uint8_t', s.nt, 'pw' if w else 'pb', g, e)); return 'p%d' % s.nt
    def rdb(s, seg, e): return '*' + s.addr(seg, e, 0)
    def pair(s, o):
        p = s.ptr(o, 1); v = s.tmp('xl_swap(*%s)' % p); e = s.ea[2]
        a = s.tmp('(%s << 4) + %s' % (s.sreg(o[1]), e))
        return v, s.tmp('xl_swap(*c.xl_pw((%s & 0xf0000u) | ((%s + 2) & 0xffffu)))' % (a, a))
    def get(s, o, w):
        if o[0] == 'i': return '%du' % o[1]
        if o[0] == 'r': return s.w(o[1]) if w else s.b(o[1])
        p = s.ptr(o, w); return s.tmp('xl_swap(*%s)' % p if w else '*' + p)
    def put(s, o, w, x):
        if o[0] == 'r': return s.setw(o[1], x) if w else s.setb(o[1], x)
        p = s.ptr(o, w); s.out('*%s = %s;' % (p, 'xl_swap(%s)' % x if w else '(uint8_t)(%s)' % x))
    def spchk(s):
        if not s.sp_ok: s.guard('%s & 1' % s.w(SP)); s.sp_ok = True
    def push(s, x):
        s.spchk(); x0 = x; s.setw(SP, '(uint16_t)(%s - 2)' % s.w(SP)); s.sp_ok = True
        p = s.addr(SS, s.w(SP), 1); s.out('*%s = xl_swap(%s);' % (p, x0))
    def pop(s):
        s.spchk(); p = s.addr(SS, s.w(SP), 1); v = s.tmp('xl_swap(*%s)' % p)
        s.setw(SP, '(uint16_t)(%s + 2)' % s.w(SP)); s.sp_ok = True; return v
    # flags
    def flag(s, f, x):
        if f in s.after[s.k]:
            s.nt += 1; s.out('const %s f%d = %s;' % ('int32_t' if f == 's' else 'uint32_t', s.nt, x)); s.fl[f] = 'f%d' % s.nt
        else: s.fl.pop(f, None)
    def szp(s, w, r):
        al = s.after[s.k]
        if 'z' in al or 's' in al:
            t = s.tmp('(int32_t)(int%d_t)%s' % (16 if w else 8, r), 'int32_t')
        for f in 'zs':
            if f in al: s.fl[f] = t
            else: s.fl.pop(f, None)
    def rf(s, f):
        if f in s.fl: return s.fl[f]
        return 'c.m_%sVal' % {'c': 'Carry', 'o': 'Over', 'z': 'Zero', 's': 'Sign'}[f]
    def alu(s, name, w, d, x):
        top = '0x8000u' if w else '0x80u'; cy = '0x10000u' if w else '0x100u'
        if name in ('or', 'and', 'xor'):
            r = s.tmp('%s %s %s' % (d, {'or': '|', 'and': '&', 'xor': '^'}[name], x)); s.flag('c', '0u'); s.flag('o', '0u'); s.szp(w, r); return r
        c = ' %s (%s != 0)' % ('+' if name == 'adc' else '-', s.rf('c')) if name in ('adc', 'sbb') else ''
        sub = name in ('sub', 'sbb', 'cmp')
        d, x = s.tmp(d), s.tmp(x)
        r = s.tmp('%s %s %s%s' % (d, '-' if sub else '+', x, c))
        s.flag('c', '%s & %s' % (r, cy))
        s.flag('o', '(%s ^ %s) & (%s ^ %s) & %s' % ((d, x, d, r, top) if sub else (r, x, r, d, top)))
        s.szp(w, r); return '(uint%d_t)%s' % (16 if w else 8, r)
    def incdec(s, w, v, dec):
        v = s.tmp(v); r = s.tmp('%s %s 1' % (v, '-' if dec else '+'))
        s.flag('o', '%s == %s' % (v, ('0x8000u' if dec else '0x7fffu') if w else ('0x80u' if dec else '0x7fu'))); s.szp(w, r)
        return '(uint%d_t)%s' % (16 if w else 8, r)
    def shift(s, k, w, v, n, one):
        B = 16 if w else 8; mask = '0x%Xu' % ((1 << B) - 1); sign = '0x%Xu' % (1 << (B - 1)); v = s.tmp(v)
        if k == 0: r = s.tmp('((%s << %d) | (%s >> %d)) & %s' % (v, n, v, B - n, mask)); cy = '%s & 1' % r
        elif k == 1: r = s.tmp('((%s >> %d) | (%s << %d)) & %s' % (v, n, v, B - n, mask)); cy = '%s & %s' % (r, sign)
        elif k == 2: r = s.tmp('((%s << 1) | (%s != 0)) & %s' % (v, s.rf('c'), mask)); cy = '%s & %s' % (v, sign)
        elif k == 3: r = s.tmp('(%s >> 1) | (%s != 0 ? %s : 0u)' % (v, s.rf('c'), sign)); cy = '%s & 1' % v
        elif k == 4: r = s.tmp('(%s << %d) & %s' % (v, n, mask)); cy = '(%s >> %d) & 1' % (v, B - n)
        elif k == 5: r = s.tmp('%s >> %d' % (v, n)); cy = '(%s >> %d) & 1' % (v, n - 1)
        else: r = s.tmp('(uint32_t)((int32_t)(int%d_t)%s >> %d) & %s' % (B, v, n, mask)); cy = '(%s >> %d) & 1' % (v, n - 1)
        s.flag('c', cy)
        if one: s.flag('o', '0u' if k == 7 else '(%s ^ %s) & %s' % (v, r, sign))
        if k >= 4: s.szp(w, r)
        return r
    def cond(s, c):
        for ch, t in (('C', '(%s != 0)' % s.rf('c')), ('Z', '(%s == 0)' % s.rf('z')), ('S', '(%s < 0)' % s.rf('s')), ('O', '(%s != 0)' % s.rf('o'))): c = c.replace(ch, '@' + ch)
        for ch, t in (('C', '(%s != 0)' % s.rf('c')), ('Z', '(%s == 0)' % s.rf('z')), ('S', '(%s < 0)' % s.rf('s')), ('O', '(%s != 0)' % s.rf('o'))): c = c.replace('@' + ch, t)
        return c

def emit_block(l, region):
    cs = known[l]; b = blocks[l]
    while True:
        try: return _emit_block(l, b, cs, region)
        except Stop: raise SystemExit('odd constant word address in block %X' % l)
def _emit_block(l, b, cs, region):
    e = Emit(); e.blk, e.cs = b, cs; _, e.after = flow(l); worst = 0
    for k, i in enumerate(b):
        e.k = k; e.ea = None; e.snap = (list(e.dirty), dict(e.have), dict(e.fl))
        if i.gen: i.gen(e); continue
        if not i.kind: continue
        live = e.after[k]
        go = lambda ip: ('goto L%X;' % lin(cs, ip)) if lin(cs, ip) in region else 'ip = 0x%X; goto out;' % ip
        end_ip = (i.a + i.n - (cs << 4)) & 0xFFFF
        if i.kind == 'jcc':
            acc, worst = account(b); cd = e.cond(i.cond); cd = e.tmp(cd, 'bool')
            e.out(e.store(live)); e.out(acc); e.out('if (%s) { %s }' % (cd, go(i.target))); e.out(go(end_ip))
        elif i.kind == 'loop':
            if i.cond == 0xE2: e.setw(CW, '(uint16_t)(%s - 1)' % e.w(CW)); cd = '%s != 0' % e.w(CW)
            else: cd = '%s == 0' % e.w(CW)
            a1, m1 = account(b, i.clk2); a2, m2 = account(b); worst = max(m1, m2); cd = e.tmp(cd, 'bool')
            e.out(e.store(live)); e.out('if (%s) { %s %s }' % (cd, a1, go(i.target))); e.out(a2); e.out(go(end_ip))
        elif i.kind == 'jmp':
            acc, worst = account(b); e.out(e.store(live)); e.out(acc); e.out(go(i.target))
        else:
            tgt = None
            if i.kind == 'jmpr': tgt = e.tmp(e.get(i.rm, 1))
            elif i.kind == 'callr': tgt = e.tmp(e.get(i.rm, 1)); e.push('%du' % i.ret)
            elif i.kind == 'call': e.push('%du' % i.ret); tgt = '0x%Xu' % i.target
            elif i.kind == 'callf': e.push(e.sreg(PS)); e.push('%du' % i.ret); e.setsreg(PS, '%du' % i.target[0]); tgt = '0x%Xu' % i.target[1]
            elif i.kind == 'ret':
                tgt = e.pop()
                if i.pop: e.setw(SP, '(uint16_t)(%s + %d)' % (e.w(SP), i.pop))
            elif i.kind == 'retf': tgt = e.pop(); e.setsreg(PS, e.pop())
            acc, worst = account(b); e.out(e.store(live)); e.out(acc); e.out('ip = %s; goto out;' % tgt)
    if not b[-1].kind:
        acc, worst = account(b); nxt = b[-1].a + b[-1].n
        e.out(e.store(e.after[-1])); e.out(acc)
        e.out('goto L%X;' % nxt if nxt in region else 'ip = 0x%X; goto out;' % ((nxt - (cs << 4)) & 0xFFFF))
    ip = (l - (cs << 4)) & 0xFFFF
    head = ['    L%X:   // %d instructions' % (l, len(b)), '    if (__builtin_expect(ic <= %d, 0)) { ip = 0x%X; goto out; }' % (worst, ip), '    {']
    return head + e.lines + ['    }']

entries = []; body = []; order = sorted(regions.values(), key=lambda r: -sum(count[l] for l in r))
for n, reg in enumerate(order):
    S = set(reg); L = []
    for l in reg: L += emit_block(l, S)
    body.append('static void xl_r%d(V53A& c, uint32_t entry) {' % n)
    body.append('    int32_t ic = c.m_icount; uint32_t pc = (uint32_t)c.m_prefetch_count, ip;')
    if len(reg) > 1:
        body.append('    switch (entry) {')
        for k, l in enumerate(reg[1:], 1): body.append('    case %d: goto L%X;' % (k, l))
        body.append('    default: break;\n    }')
    body += L
    body.append('out:\n    c.m_icount = ic; c.m_prefetch_count = (int32_t)pc; c.m_ip = (uint16_t)ip;\n}')
    for k, l in enumerate(reg): entries.append((l, known[l], n, k))
entries.sort()
lo, hi = min(e[0] for e in entries), max(e[0] for e in entries)
covered = sorted({x for b in blocks.values() for i in b for x in range(i.a, i.a + i.n)})
runs = []
for x in covered:
    if runs and x - runs[-1][1] <= 1: runs[-1][1] = x
    else: runs.append([x, x])
h = 2166136261
for a, z in runs:
    for x in range(a, z + 1): h = ((h ^ rb(x)) * 16777619) & 0xFFFFFFFF
with open(OUT, 'w') as f:
    f.write('// Generated by scripts/v53_translate.py from the player\'s own ROMs. Do not edit, do not share.\n')
    f.write('static constexpr uint16_t T_[%d][7] = {\n' % max(1, len(tables)) + ''.join('    {%s},\n' % ', '.join(map(str, t)) for t in tables) + '};\n')
    f.write('\n'.join(body) + '\n')
    f.write('static constexpr uint32_t XL_IDLE = 0xA0D8;      // once in every turn of the main loop\n')
    f.write('static constexpr uint32_t XL_LO = 0x%X, XL_N = %d, XL_HASH = 0x%08Xu;\n' % (lo, hi - lo + 1, h))
    f.write('typedef void (*XlFn)(V53A&, uint32_t);\nstatic constexpr XlFn xl_fn[%d] = {%s};\n' % (len(order), ', '.join('xl_r%d' % n for n in range(len(order)))))
    f.write('struct XlEntry { uint32_t at; uint16_t cs, region, entry; };\nstatic constexpr XlEntry xl_entries[%d] = {\n' % len(entries) + ''.join('    {0x%X, 0x%X, %d, %d},\n' % e for e in entries) + '};\n')
    f.write('static constexpr uint32_t xl_code[%d][2] = {%s};\n' % (len(runs), ', '.join('{0x%X, 0x%X}' % tuple(r) for r in runs)))
tot = sum(count.values()); inb = {i.a for b in blocks.values() for i in b}
print('%d instructions in %d blocks, %d functions; %d left to the interpreter' % (len(inb), len(blocks), len(order), len([a for a in stops if a in cs_of])))
print('share of executed instructions translated: %.2f%%' % (100 * sum(n for a, n in count.items() if a in inb) / tot))
miss = collections.Counter({a: count[a] for a in cs_of if a not in inb}); print('top untranslated:', [(hex(a), '%02X' % rb(a), '%.2f%%' % (100 * n / tot)) for a, n in miss.most_common(12)])
