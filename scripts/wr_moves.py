"""Reads the Warriors Rage move list (data/movelist_sams64_2.ini) with its English (data/sams64_2_en.txt, and the first game's names)."""
import re
def load(root='.', jp=None):
    T = {}
    jp = jp or root + '/data'
    for a, b in (('/jp.txt', '/port/move_names_en.txt'), ('/jp_extra.txt', '/port/move_names_en2.txt')):
        T.update(zip(open(jp + a, encoding='utf-8').read().split('\n')[:-1], [x for l in open(root + b, encoding='utf-8') for x in l.rstrip('\n').split('|')]))
    N, I = {}, {}
    for l in open(root + '/data/sams64_2_en.txt', encoding='utf-8'):
        f = l.rstrip('\n').split('\t')
        if f[0] == 'name': T[f[1]] = f[2]
        elif f[0] == 'note': N[f[1]] = f[2]
        elif f[0] == 'input': I[f[1]] = f[2]
    out, sec, group = {}, None, ''
    for l in open(root + '/data/movelist_sams64_2.ini', encoding='utf-8-sig'):
        l = l.strip()
        if not l or l[0] == ';': continue
        if l[0] == '[': sec = l.strip('[]').replace('character ', ''); out[sec] = {'en': '', 'moves': []}; group = ''; continue
        k, _, v = l.partition('='); k, v = k.strip(), v.strip()
        if k == 'en': out[sec]['en'] = v
        elif k == 'kind': group = v
        elif k == 'group': group = v.split('|')[0].strip()
        elif k in ('move', 'normal', 'command', 'special', 'super'):
            v = re.sub(r'\{([^{}|]*)\|[^{}]*\}', r'{\1}', v)
            f = [x.strip() for x in v.split('|')] + [''] * 6
            m = re.match(r'^(>+)\s*', f[0] or f[1]); d = len(m[1]) if m else 0
            en, ja = re.sub(r'^>+\s*', '', f[0]), re.sub(r'^>+\s*', '', f[1])
            mine = not en
            if mine: en = T.get(ja, ja)
            m = re.match(r'^(>+)\s*', en)
            if m: d = max(d, len(m[1])); en = en[m.end():]
            inp, note = f[2], f[3]
            if inp in N and not note: inp, note = '', inp              # (two lines of the list have a note in the input's place)
            for a in sorted(I, key=len, reverse=True): inp = inp.replace(a, I[a])
            if len(f) > 3 and f[3] in N: note = N[f[3]]
            elif note in N: note = N[note]
            if en[:1] in '→↓←↘↙': en = 'Next part'
            for t in (en, inp, note): assert not any(ord(c) > 0x2fff for c in t), (sec, t)
            out[sec]['moves'].append(dict(kind=k if k != 'move' else group, depth=d, en=re.sub(r'\s+', ' ', en), ja=ja, mine=mine, inp=re.sub(r'\s+', ' ', inp), note=note, height=f[4], cancel=f[5]))
    return out
