"""Finds where every function starts in a compiled MIPS program (big-endian), without Ghidra.
A function starts at a jal target, at a code address kept in data or built by lui/addiu, or right after the one before it has ended.
usage: find_functions.py <ram image> <base> <lo:hi,...> <entry,...> <out.txt> [tables found by hand]   (out: start end, one per line)"""
import struct, sys
img = open(sys.argv[1], 'rb').read(); base = int(sys.argv[2], 16)
ranges = [tuple(int(v, 16) for v in r.split(':')) for r in sys.argv[3].split(',')]
W = struct.unpack('>%dI' % (len(img) // 4), img)
word = lambda a: W[(a - base) >> 2]
inside = lambda a: next((r for r in ranges if r[0] <= a < r[1]), None)
s16 = lambda v: v - 65536 if v & 0x8000 else v
def branch(a, x):
    op, rt = x >> 26, x >> 16 & 31
    if op in (4, 5, 6, 7, 20, 21, 22, 23) or (op == 1 and rt in (0, 1, 2, 3, 16, 17, 18, 19)) or (op in (17, 18) and (x >> 21 & 31) == 8): return a + 4 + s16(x & 0xffff) * 4
KNOWN = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20, 21, 22, 23, 24, 25, 26, 27, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 49, 53, 55, 57, 61, 63}
BADF = {5, 14, 21, 40, 41, 53, 55, 57, 61}
def valid(x): return (x >> 26) in KNOWN and not ((x >> 26) == 0 and (x & 63) in BADF)
CALLED = set()
for r_ in ranges:
    for a_ in range(r_[0], r_[1], 4):
        x_ = word(a_)
        if x_ >> 26 == 3 and inside(0x80000000 | (x_ & 0x3ffffff) << 2): CALLED.add(0x80000000 | (x_ & 0x3ffffff) << 2)
import bisect
CL = sorted(CALLED)
def own(start, t):                        # a jump to t: still in the function that begins at start?
    if word(t) >> 16 == 0x27BD and word(t) & 0x8000: return False
    i = bisect.bisect_right(CL, start); lo, hi = start, CL[i] if i < len(CL) else 1 << 32
    return lo <= t < hi
def walk(start):                          # follows the code of one function; its reach, and what it calls
    r = inside(start); seen = set(); todo = [start]; calls = set(); far = start; tables = []; ok = True
    while todo:
        a = todo.pop()
        while a not in seen and r[0] <= a < r[1]:
            x = word(a); seen.add(a); op = x >> 26
            if not valid(x):
                ok = False
                if len(BADS) < 12: BADS.append("%X in %X: %08X" % (a, start, x))
                break
            far = max(far, a)
            t = branch(a, x)
            if t is not None:
                far = max(far, a + 4); todo.append(t); seen.add(a + 4)
                if op in (4, 20) and (x >> 21 & 31) == (x >> 16 & 31): break                    # always
                a += 8; continue
            if op == 3: calls.add((a & 0xf0000000) | (x & 0x3ffffff) << 2)
            if op == 2:
                far = max(far, a + 4); seen.add(a + 4); t = (a & 0xf0000000) | (x & 0x3ffffff) << 2
                if inside(t) and own(start, t): todo.append(t)
                else: tables.append(('j', t))
                break
            if op == 0 and (x & 63) == 8:
                far = max(far, a + 4); seen.add(a + 4)
                if (x >> 21 & 31) != 31:                                                       # a switch: its table is found from the code just before
                    T = switch(a)
                    if T: todo += T
                    else: tables.append(('jr', a))
                break
            a += 4
    SEEN[start] = seen
    return far + 4, calls, tables, ok
SEEN = {}; BADS = []
MANUAL = {}
if len(sys.argv) > 6:
    for l in open(sys.argv[6]):
        l = [int(v, 16) for v in l.split('#')[0].split()]
        if l: MANUAL[l[0]] = l[1:]
def switch(a):
    if a in MANUAL: return MANUAL[a]
    n = None; hi = {}; at = None; jr = word(a) >> 21 & 31; p = a
    regs = {}; tests = []
    for b in range(max(a - 600, ranges[0][0]), a, 4):
        if not inside(b): continue
        x = word(b); op = x >> 26
        if op == 11: n = x & 0xffff; tests.append((x >> 21 & 31, n))                                                            # sltiu
        if op == 15: regs[x >> 16 & 31] = (x & 0xffff) << 16
        if op == 9 and (x >> 21 & 31) in regs: regs[x >> 16 & 31] = (regs[x >> 21 & 31] + s16(x & 0xffff)) & 0xffffffff
        if op == 0 and (x & 63) == 33:                                                         # addu keeps the table's address
            for q, o in ((x >> 21 & 31, x >> 16 & 31), (x >> 16 & 31, x >> 21 & 31)):
                if q in regs: regs[x >> 11 & 31] = regs[q]; break
        d = x >> 11 & 31 if op == 0 and (x & 63) not in (8, 33) else x >> 16 & 31 if op in (8, 10, 11, 12, 13, 14, 32, 33, 34, 36, 37, 38, 39, 55) or (op == 9 and (x >> 21 & 31) not in regs) else None
        if d is not None: regs.pop(d, None)
        if op == 35 and (x >> 16 & 31) == jr and (x >> 21 & 31) in regs: at = (regs[x >> 21 & 31] + s16(x & 0xffff)) & 0xffffffff
    if at is None or not n or n > 2048 or not base <= at < base + len(img) - 4 * n: return None
    n = max(v for q, v in tests[-3:] if q == tests[-1][0])         # (the test may have been made before another one)
    if n > 2048: n = tests[-1][1]
    T = [word(at + 4 * k) for k in range(n)]
    if not all(inside(t) and not t & 3 for t in T): n = tests[-1][1]; T = T[:n]
    return T if all(inside(t) and not t & 3 for t in T) else None
starts, ends = {}, {}
todo = [int(e, 16) for e in sys.argv[4].split(',')]; odd = []
def take(todo):
    while todo:
        f = todo.pop()
        if f in starts or not inside(f) or f & 3: continue
        end, calls, tab, ok = walk(f)
        starts[f] = end; todo += [c for c in calls if c not in starts]
        for k, t in tab:
            if k == 'jr': odd.append((f, t))
            elif k == 'j' and inside(t): todo.append(t)                                 # (a tail call)
take(todo)
def pointers():                           # code addresses in data, and lui + addiu pairs
    out = set()
    for i, x in enumerate(W):
        if x >> 28 == 8 and not x & 3 and inside(x) and not inside(base + i * 4): out.add(x)
    for r in ranges:
        up = {}
        for a in range(r[0], r[1], 4):
            x = word(a); op = x >> 26
            if op == 15: up[x >> 16 & 31] = (x & 0xffff) << 16
            elif op == 9 and (x >> 21 & 31) in up:
                v = (up[x >> 21 & 31] + s16(x & 0xffff)) & 0xffffffff
                if inside(v) and not v & 3: out.add(v)
    return out
def prologue(a): return word(a) >> 16 == 0x27BD and word(a) & 0x8000
P = pointers()
for turn in range(5000):                    # fill the gaps: what follows a function's end is the next one
    before = len(starts); L = sorted(starts); more = []
    for i, f in enumerate(L):
        e = starts[f]; r = inside(f); nx = L[i + 1] if i + 1 < len(L) else r[1]
        if nx > r[1]: nx = r[1]
        while e < nx and word(e) == 0: e += 4
        if e < nx and (walk(e)[3]): more.append(e)
    take(more)
    if len(starts) == before: break
inner = sorted(p for p in P if p not in starts and any(True for _ in [0]))
L = sorted(starts)
for p in inner:                           # pointed at, inside what looked like one function, straight after a return: its own function
    i = bisect.bisect(L, p) - 1
    if i >= 0 and p < starts[L[i]] and p - 8 >= L[i] and p not in SEEN[L[i]] and valid(word(p)): starts.setdefault(p, starts[L[i]])
L = sorted(starts)
with open(sys.argv[5], 'w') as f:
    for i, s in enumerate(L):
        e = starts[s]
        if i + 1 < len(L): e = min(e, L[i + 1])
        f.write('%08X %08X\n' % (s, e))
print(BADS); print(len(L), 'functions;', len(odd), 'jumps through a register that are not a known switch', [('%X' % a, '%X' % b) for a, b in odd[:20]])
