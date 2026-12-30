# The move list for the 3DS bottom screen as pictures and words (port/moves_screen.cpp draws it).
# usage: make_moves_gfx.py <movelist.ini> <names_en.txt> <out.h> <jp dir>      (data: see make_movelist.py)
import re, sys, os, io, contextlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw, ImageFont
here = os.path.dirname(os.path.abspath(__file__)); out = sys.argv[3]
src = open(here + '/make_movelist.py', encoding='utf-8').read().split('def render(sec)')[0]
src = src.replace("sections[sec].append(('move', depth, plain(name), mine, inputs(inp)))", "sections[sec].append(('move', depth, plain(name), mine, inputs(inp), (f + [''] * 4)[3], ja))")
exec(compile(src, 'make_movelist.py', 'exec'))
DIR = {'db': '1', 'd': '2', 'df': '3', 'b': '4', 'n': '5', 'f': '6', 'ub': '7', 'u': '8', 'uf': '9'}
TOK = re.compile(r'\([^)]*\)|\[[^\]]*\]|\+|,|(?<![A-Za-z])[ABCD]+(?![A-Za-z])|[^\s,+(\[]+')
WORD = {'air': 'AIR', '[gc]': 'GUARD CANCEL', '[unblockable]': 'UNBLOCKABLE', '[ex]': 'EX', 'close': 'CLOSE', '(crouch)': 'CROUCH'}
def words(t): return ''.join('(' + w.replace('(', '').replace(')', '') + ')' for w in t.split() if w)
def code(t):
    r = ''
    for m in TOK.finditer(t):
        w = m[0]
        if w in DIR: r += DIR[w]
        elif w in '+,' or re.fullmatch('[ABCD]+', w): r += w
        elif w in WORD: r += words(WORD[w])
        elif w[0] == '(': r += words(re.sub(r'^\(|\)$', '', w))
        else: r += words(w.strip(')'))
    return r
BTN = {'A': 'light slash', 'B': 'medium slash', 'AB': 'strong slash', 'C': 'kick', 'D': 'step', 'BC': 'medium slash + kick', 'BD': 'medium slash + step', 'AD': 'light slash + step', 'CD': 'kick + step', 'AC': 'light slash + kick', 'ABC': 'all but step', 'ABCD': 'all buttons'}
DW = {'d': 'down', 'df': 'down-forward', 'db': 'down-back', 'f': 'forward', 'b': 'back', 'N': 'neutral', 'n': 'neutral', 'u': 'up', 'uf': 'up-forward', 'ub': 'up-back'}
def human(n):                                  # "Down-forward A" -> "Down-forward light slash"
    w = n.split(' ')
    r = []
    for i, x in enumerate(w):
        y = BTN.get(x) or DW.get(x) or x
        if x in DW and i + 1 < len(w) and w[i + 1] in DW: y += ','
        r.append(y)
    s = ' '.join(r)
    return s[0].upper() + s[1:]
ORDER = ['SPECIAL', 'SUPER', '', 'COMBIN', 'S.C.S', 'NORMAL']
def rank(h):
    for i, o in enumerate(ORDER):
        if o and h.startswith(o): return i
    return 2
NOTE = {'レバーで発射角度変更（斜め上・水平・斜め下）': 'Up, level, or down on the pad aims it.', '影の真下で押す': 'Press it right under the shadow.',
  'レバーで移動': 'The pad moves you while you hold.', '上段G不能 or 上段G不能 or 中段': 'The first two cannot be blocked standing.',
  '3つまでストック可能': 'You can store up to three.', '氷の華を発動': 'Sets off the ice flower.',
  '立ち中はオート立ちガード・屈中はオート屈ガード 通常技と非削り技をガードしても削られるデメリットあり（KOにはならず） 登場演出が変化 対戦で1勝（初心者モード相手では2勝）すると解除': 'Blocks by itself, but blocked hits still hurt a little. Ends after one win against another player.',
  '腕を極める Throw escape: B.': 'Arm lock. Throw escape: B.', '背後から関節 Throw escape: A.': 'From behind. Throw escape: A.', 'のど元切り': 'Cuts the throat.', '踏みつけ': 'Stomp.',
  '投げ飛ばし Throw escape: C.': 'Throw. Throw escape: C.', '首 Throw escape: C.': 'Neck. Throw escape: C.', 'つり天井固め': 'Hanging hold.', '腕 Throw escape: D.': 'Arm. Throw escape: D.',
  '首 Throw escape: A.': 'Neck. Throw escape: A.', '腕 Throw escape: B.': 'Arm. Throw escape: B.', '飛びつき腕を極める': 'Jumping arm lock.', '飛びつき首をへし折る': 'Jumping neck breaker.',
  '上・上・上 or 中・上': '', '上・上・（上・上） ×・×・（○・○）': ''}
ARC = {'A': 'light slash', 'B': 'medium slash', 'C': 'kick', 'D': 'step'}
# checked in the running game or in two strategy sources (samuraispirits64 wiki, SNK's own list)
EXTRA = {'風林火山': 'Press nothing after the command: a slash cuts it short. Misses at the end if you hit from behind.',
         '鉄砕連轟丸': 'Slow to start. No more buttons are needed.',
         '月昇 水柱波': 'One command, no follow-ups. His long chain is a Bust special move, under Water Demon Awakening.',
         '水邪覚醒': 'Uses up the rage gauge and ends when it is empty, so do it at MAX. Then the chain below works.',
         '炎邪覚醒': 'Uses up the rage gauge and ends when it is empty, so do it at MAX. Then the chain below works.',
         '蓮華水舞・死': 'The time to enter it is short.'}
def note_of(n, ja):
    n = NOTE.get(n, n)
    n = re.sub(r'Throw escape: ([ABCD])', lambda m: 'Throw escape: ' + ARC[m[1]], n)
    n = n.replace('Also 2+D, A.', '').replace('Also 6+AB and AD.', '').replace('Press 9 just before A, or', 'Press the pad just before the slash, or').replace('Press 7 just before A, or', 'Press the pad just before the slash, or')
    n = re.sub(r'\bB somersaults', 'The medium one somersaults', n).replace('A is lightest, AB heaviest', 'light slash is the lightest, strong the heaviest').replace('the crouching AB', 'the crouching strong slash').replace('the crouching A', 'the crouching light slash').replace('the crouching B', 'the crouching medium slash')
    n = re.sub(r"Shiki's [^ ]*[^\x00-\x7f][^.]*\.", '', n).replace('hold Start and press A or B', 'hold START and press a slash')
    assert all(ord(c) < 0x3000 for c in n), n
    n = ''.join(c for c in n if ord(c) < 127)
    x = EXTRA.get(ja, '')
    return re.sub(r'\s+', ' ', (n + ' ' + x)).strip()
def entries(sec, common=False):
    groups = []
    for e in sections[sec]:
        if e[0] == 'head': groups.append((e[1], [])); continue
        if not groups: groups.append(('MOVES', []))
        groups[-1][1].append(e)
    if not common: groups.sort(key=lambda g: rank(g[0]))
    else: groups = [(h, m if not h.startswith('S.C.S') else [e for e in m if 'deflect' in e[2]]) for h, m in groups]
    r = []
    for h, moves in groups:
        r.append((0, 0, 0, 0, h, '', ''))
        awake = inside = False; r0 = len(r)
        plainish = h.startswith(('NORMAL', 'BUTTON', 'COMMON'))
        for _, depth, name, mine, inp, note, ja in moves:
            if h.startswith('NORMAL'): name = {'A': 'Light slash', 'B': 'Medium slash', 'AB': 'Strong slash', 'C': 'Kick', 'D': 'Step'}.get(name) or human(name)
            if h.startswith('BUTTON'): name = {'A': 'Light slash', 'B': 'Medium slash', 'C': 'Throw or kick', 'D': 'Step'}.get(inp, name)
            elif name == 'CD': name = 'Combination starter'
            elif re.search(r'(?<![A-Za-z])[ABCD]+(?![A-Za-z])', name) and code(name) == code(inp): name = 'Continue' if depth else human(name)
            elif depth and re.match(r'Forward [ABCD]', name): name = 'Continue forward'
            elif ':' not in name and any(x in BTN for x in name.split(' ')): name = human(name)
            name = re.sub(r'&(\w+);\s*', lambda m: {'ub': 'Unblockable ', 'gc': 'Guard cancel ', 'ex': 'EX ', 'air': 'Air '}.get(m[1], ''), name).strip()
            c = code(inp)
            if h.startswith('SUPER'): c = '(RAGE)(MAX)' + c.replace('(max)', '')
            c = c.replace('(max)', '(RAGE)(MAX)')
            if not depth: inside = awake and '(awakened)' in c
            if ja in ('水邪覚醒', '炎邪覚醒'): awake = True
            if not c and depth and ja in ('放り捨て', '地面転がし投げ'): c = '(by)(itself)'
            r.append((1, min(depth + (1 if inside else 0), 6), int(mine), int(plainish), name, c, note_of(note, ja)))
        if h.startswith('COMBIN'):            # a chain that goes on from a shorter one is shown inside it
            top = [m for m in r[r0:]]; done = []
            def put(m, d):
                done.append(m[:1] + (d,) + m[2:])
                for k in top:
                    if k is not m and k[5].startswith(m[5] + ',') and not any(o is not m and o is not k and k[5].startswith(o[5] + ',') and len(o[5]) > len(m[5]) for o in top): put(k, min(d + 1, 6))
            for m in top:
                if not any(o is not m and m[5].startswith(o[5] + ',') for o in top): put(m, 0)
            assert len(done) == len(top), (sec, len(done), len(top))
            r[r0:] = done
    return r
esc = lambda s: s.replace('\\', '\\\\').replace('"', '\\"')

# ---- the pictures, drawn 8 times larger and shrunk --------------------------------------------------------
S, N = 8, 18
def shrink(im): return im.resize((im.width // S, im.height // S), Image.LANCZOS)
def arrow(angle):
    big = Image.new('L', (N * S, N * S), 0); d = ImageDraw.Draw(big)
    pts = [(1.2, 6), (9, 6), (9, 1.4), (17, 9), (9, 16.6), (9, 12), (1.2, 12)]
    p = [(x * S, y * S) for x, y in pts]
    d.line(p + [p[0], p[1]], fill=255, width=int(1.9 * S), joint='curve')
    m = big.rotate(angle, resample=Image.BICUBIC, center=(N * S / 2, N * S / 2))
    c = Image.new('RGB', m.size); q = c.load()
    for y in range(m.height):
        for x in range(m.width):
            t = (x + y) / (2 * N * S)
            q[x, y] = (int(150 * (1 - t) + 40 * t) , int(130 * (1 - t) + 235 * t), int(255 * (1 - t) + 215 * t))
    c.putalpha(m); return shrink(c)
def disc(draw):
    im = Image.new('RGBA', (N * S, N * S), (255, 255, 255, 0)); d = ImageDraw.Draw(im)
    d.ellipse((S * .5, S * .5, (N - .5) * S, (N - .5) * S), fill=(255, 255, 255, 255)); draw(d, im); return shrink(im)
K = (16, 16, 24, 255)
def sword(d, x0, y0, x1, y1, w):                # blade from the hilt (x0,y0) to the tip
    import math
    a = math.atan2(y1 - y0, x1 - x0); c, s = math.cos(a), math.sin(a); L = math.hypot(x1 - x0, y1 - y0)
    P = lambda u, v: ((x0 + u * c - v * s) * S, (y0 + u * s + v * c) * S)
    d.polygon([P(L * .3, -w), P(L * .82, -w), P(L, w), P(L * .3, w)], fill=K)
    d.polygon([P(0, -w * .8), P(L * .26, -w * .8), P(L * .26, w * .8), P(0, w * .8)], fill=K)
    d.polygon([P(L * .24, -w * 2.6), P(L * .32, -w * 2.6), P(L * .32, w * 2.6), P(L * .24, w * 2.6)], fill=K)
def b_light(d, im): sword(d, 3.4, 13.2, 15, 5.2, .95)
def b_medium(d, im): sword(d, 4, 14, 14.2, 3.8, .95); sword(d, 14, 14, 3.8, 3.8, .95)
def b_kick(d, im):                              # a leg and foot
    p = [(5.2, 3), (9.2, 3), (9.4, 8.6), (11, 10.4), (14.4, 11.4), (14.8, 13.8), (5.4, 13.8), (4.6, 11), (5.6, 8)]
    d.polygon([(x * S, y * S) for x, y in p], fill=K)
def b_step(d, im):
    for o in (0, 4.6): d.line([((4.2 + o) * S, 4.6 * S), ((8.6 + o) * S, 9 * S), ((4.2 + o) * S, 13.4 * S)], fill=K, width=int(2.3 * S), joint='curve')
def neutral():
    im = Image.new('RGBA', (N * S, N * S), (120, 190, 235, 0)); d = ImageDraw.Draw(im)
    d.ellipse((5 * S, 5 * S, 13 * S, 13 * S), outline=(120, 190, 235, 255), width=int(1.9 * S)); return shrink(im)
ang = {1: 225, 2: 270, 3: 315, 4: 180, 6: 0, 7: 135, 8: 90, 9: 45}
icons = [neutral() if i == 5 else arrow(ang[i]) for i in range(1, 10)] + [disc(f) for f in (b_light, b_medium, b_kick, b_step)]
def font_path():
    for p in ('/usr/share/fonts/opentype/inter/Inter-Bold.otf', '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'):
        if os.path.exists(p): return p
fonts = []
for size in (13, 10):
    f = ImageFont.truetype(font_path(), size); asc = f.getmetrics()[0]; h = size + 4; g = []
    for c in range(32, 127):
        w = max(1, round(f.getlength(chr(c))))
        im = Image.new('L', (w + 2, h), 0); ImageDraw.Draw(im).text((1, asc), chr(c), font=f, fill=255, anchor='ls'); g.append((w, im))
    fonts.append((h, g))

def entries2(moves):                             # Warriors Rage (scripts/wr_moves.py); same words, other commands
    COND = {'crouch': 'CROUCH', 'rage': 'RAGE MAX', 'turned': 'BACK TURNED', 'down': 'Opponent down', 'back': 'From behind', 'far': 'FAR', 'run': 'While dashing', 'hit': 'On hit', 'max': 'RAGE MAX'}
    def code2(t):
        ex = '&ex;' in t; t = t.replace('&ex;', '')
        for a, b in (('&air;', '{AIR}'), ('&ub;', '{UNBLOCKABLE}'), ('&gc;', '{GUARD CANCEL}'), ('&close;', '{CLOSE}'), ('/', ' or ')): t = t.replace(a, b)
        o = ''
        for p in re.split(r'(\{[^{}]*\})', t):
            if p[:1] == '{': o += words(COND.get(p[1:-1], p[1:-1]))
            else:
                for w in re.findall(r'[1-9]+(?![a-z])|[ABCD]+(?![A-Za-z])|[+,]|[A-Za-z\'-]+', p): o += w if re.fullmatch('[1-9]+|[ABCD]+|[+,]', w) else words(w)
        return o + ('(or)(RAGE)(MAX)AB' if ex else '')
    HEAD = {'special': 'SPECIAL MOVES', 'super': 'SUPER MOVES', 'command': 'UNIQUE MOVES', 'normal': 'NORMAL MOVES'}
    kinds = list(dict.fromkeys(m['kind'] for m in moves)); first = [k for k in ('special', 'super') if k in kinds]; last = [k for k in ('command', 'normal') if k in kinds]
    r = []
    for k in first + [k for k in kinds if k not in first + last] + last:
        r.append((0, 0, 0, 0, HEAD.get(k, k.upper()), '', '')); plainish = k in ('normal', 'Buttons', 'Common actions')
        for m in moves:
            if m['kind'] != k: continue
            n = m['en']
            if k == 'Buttons': n = {'A': 'Weak slash', 'B': 'Strong slash', 'C': 'Kick or throw', 'D': 'Step'}[m['inp']]
            elif k == 'normal': n = {'A': 'Weak slash', 'B': 'Strong slash', 'C': 'Kick', 'D': 'Step'}.get(n) or human(n).replace('light slash', 'weak slash').replace('medium slash', 'strong slash')
            elif re.fullmatch('[ABCD, ]+', n): n = 'Continue'
            elif 'n wake-up' in n and k == 'command': n = 'Get-up combo' + (' (back turned)' if 'ack' in n else '')
            n = n.replace('→→', 'dash,').replace('←←', 'back dash,')
            for q, w in zip('↙↓↘←→↖↑↗', ('down-back', 'down', 'down-forward', 'back', 'forward', 'up-back', 'up', 'up-forward')): n = n.replace(q, w)
            n = re.sub(r'(?<![A-Za-z])(AB|[ABCD])(?![A-Za-z])', lambda q: {'A': 'weak slash', 'B': 'strong slash', 'C': 'kick', 'D': 'step', 'AB': 'both slashes'}[q[1]], n) if k == 'command' else n
            c = code2(m['inp'])
            if k == 'super' and not m['depth']: c = '(RAGE)(MAX)' + c
            note = re.sub(r'Throw escape: ([ABCD]+)', lambda q: 'Throw escape: ' + {'A': 'weak slash', 'B': 'strong slash', 'C': 'kick', 'D': 'step', 'AB': 'both slashes'}[q[1]], m['note'])
            note = note.replace('(rage version: AB)', '(rage version: both slashes)').replace('↘+D', 'down-forward + step').replace('↙+D', 'down-back + step').replace('↖ or ↑', 'up-back or up').replace('BD version', 'strong slash + step version').replace('A hits high, B mid, C low, AB high', 'Weak slash hits high, strong mid, kick low, both slashes high')
            r.append((1, min(m['depth'], 6), int(m['mine']), int(plainish), n.replace('→', '').strip(), c, note))
            assert all(ord(q) < 127 for q in n + c + note), (n, c, note)
    return r
import wr_moves
WR = wr_moves.load(here + '/..', sys.argv[4])
with open(out, 'w', encoding='ascii') as o:
    o.write('// generated by scripts/make_moves_gfx.py (letters: Inter, SIL Open Font License)\n#pragma once\n#include <stdint.h>\n')
    o.write('struct MEntry { uint8_t move, depth, mine, oneline; const char *name, *in, *note; };\nstruct MList { int id; const char* name; const MEntry* e; int count; };\n')
    o.write('struct MGlyph { uint8_t w; uint16_t at; };\nstatic const uint8_t k_icon_rgba[13][18 * 18 * 4] = {\n' + ',\n'.join('{' + ','.join(map(str, i.convert('RGBA').tobytes())) + '}' for i in icons) + '};\n')
    for n, (h, g) in enumerate(fonts):
        at, data, tab = 0, [], []
        for w, im in g: tab.append(f'{{{w},{at}}}'); data += im.tobytes(); at += (w + 2) * h
        o.write(f'enum {{ FONT{n}_H = {h} }};\nstatic const MGlyph k_font{n}[95] = {{{",".join(tab)}}};\nstatic const uint8_t k_font{n}_px[] = {{{",".join(map(str, data))}}};\n')
    def block(name, r): o.write(f'static const MEntry {name}[] = {{\n' + ''.join(f'{{{a},{b},{c},{d},"{esc(n)}","{esc(i)}","{esc(t)}"}},\n' for a, b, c, d, n, i, t in r) + '};\n'); return len(r)
    nc = block('k_common', entries('common', True)); ls = []
    for sec in sections:
        if sec.startswith('character '):
            i = int(sec.split()[1], 16); ls.append((i, names_of.get(sec, sec), block(f'k_m{i:02X}', entries(sec))))
    nc2 = block('k_common2', entries2([m for m in WR['common']['moves'] if m['depth'] < 9]))
    for sec, v in WR.items():                  # their numbers start at 0x40
        if sec != 'common' and v['moves']: i = 0x40 | int(sec, 16); ls.append((i, v['en'] + (' (Bust)' if sec in ('16', '17') else ''), block(f'k_m{i:02X}', entries2(v['moves']))))
    o.write(f'enum {{ COMMON2_COUNT = {nc2} }};\n')
    o.write(f'enum {{ COMMON_COUNT = {nc} }};\nstatic const MList k_lists[] = {{\n' + ''.join(f'{{0x{i:02X},"{esc(n)}",k_m{i:02X},{c}}},\n' for i, n, c in ls) + '};\n')
print(len(ls), 'characters')
