# Practice: a line in each game's damage function, so that nobody is knocked out while practising.
# usage: patch_practice.py <generated dir> <function> <address of the instruction to put it before>
import sys, glob
d, fn, at = sys.argv[1:4]
for p in glob.glob(d + '/funcs_*.c'):
    s = open(p).read(); i = s.find('RECOMP_FUNC void %s(' % fn)
    if i < 0: continue
    if 'game_damage_hook' in s: sys.exit(0)
    j = s.index('    // 0x%s:' % at, i); assert j < (s.find('RECOMP_FUNC', i + 20) + 1 or len(s) + 1)
    s = s[:j] + '    if (__builtin_expect(g_practice_on, 0)) game_damage_hook(ctx);\n' + s[j:]
    s = s.replace('#include "funcs.h"', '#include "funcs.h"\nextern "C" int g_practice_on; extern "C" void game_damage_hook(recomp_context* ctx);', 1)
    open(p, 'w').write(s); print('practice line added'); break
else: sys.exit('function not found')
