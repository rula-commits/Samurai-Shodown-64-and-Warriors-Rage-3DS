import sys, re, bisect, subprocess, collections
from elftools.elf.elffile import ELFFile
with open(__import__('os').environ.get('ELF', '../build/3ds/ss64.elf'), 'rb') as fh:
    elf = ELFFile(fh)
    funcs = sorted((s['st_value'] & ~1, s['st_size'], s.name) for s in elf.get_section_by_name('.symtab').iter_symbols()
                   if s['st_info']['type'] == 'STT_FUNC' and s['st_value'])
starts = [f[0] for f in funcs]
names = subprocess.run(['arm-none-eabi-c++filt'], input='\n'.join(f[2] for f in funcs), capture_output=True, text=True).stdout.split('\n')
def group(n):
    if re.match(r'(static_\w*)?func_[0-9A-Fa-f]{8}|static_\d', n): return 'game code (translated)'
    if 'v53' in n: return 'sound processor (V53)'
    if 'L7A1045' in n: return 'sound chip mixer'
    if 'Tlcs870' in n or 'io_board' in n or 'ioport' in n: return 'controls chip'
    if re.search(r'video3d|command3d|recoverPolygon|record_hd|extend_stage|setCamera|setLighting|matmul|vecmatmul|drawShaded|HdTri|recoverStandard|frustum|polygon', n): return '3D math'
    if re.match(r'sound_|dsp_update|io_[wr]16|sr8|sw8', n) or 'sound' in n: return 'sound glue'
    return 'other'
for path in sys.argv[1:]:
    tot = collections.defaultdict(lambda: [0, 0, 0, 0]); per = collections.defaultdict(lambda: [0, 0, 0, 0]); calls = {}
    for line in open(path):
        a, size, cnt, im, dm, l2 = line.split(); a = int(a, 16); size, cnt, im, dm, l2 = map(int, (size, cnt, im, dm, l2))
        i = bisect.bisect_right(starts, a) - 1
        n = names[i] if i >= 0 else '?'
        if a == starts[i]: calls[n] = calls.get(n, 0) + cnt
        for d in (per[n], tot[group(n)]):
            d[0] += cnt * size // 4; d[1] += im; d[2] += dm; d[3] += l2
    frames = int(sys.argv[0] and re.search(r'_(\d+)\.txt', path).group(1))
    nframes = 60 if frames == 2800 else 20
    steps = nframes / 2
    cyc = lambda v: v[0] + 10 * (v[1] + v[2]) + 80 * v[3]
    allc = sum(map(cyc, tot.values()))
    print('=== %s: per game step (millions); est. cycles = instr + 10*L1 miss + 80*L2 miss' % path)
    print('%-28s %7s %7s %7s %7s %8s %6s' % ('part', 'instr', 'I-miss', 'D-miss', 'L2-miss', 'est.cyc', 'share'))
    for g, v in sorted(tot.items(), key=lambda kv: -cyc(kv[1])):
        print('%-28s %7.2f %7.3f %7.3f %7.3f %8.2f %5.1f%%' % (g, *(x / steps / 1e6 for x in v), cyc(v) / steps / 1e6, 100 * cyc(v) / allc))
    print('total est. %.1f M cycles/step = %.0f ms at 804 MHz' % (allc / steps / 1e6, allc / steps / 804e3))
    print('--- top functions (instr M/step, est.cyc M/step, calls/step)')
    for n, v in sorted(per.items(), key=lambda kv: -cyc(kv[1]))[:40]:
        print('%7.3f %7.3f %9.0f  %s' % (v[0] / steps / 1e6, cyc(v) / steps / 1e6, calls.get(n, 0) / steps, n[:110]))
    for key in ('__wrap_sound_main_read', '__wrap_sound_main_write', '__wrap_io_board_run', '__wrap_sound_run', '__wrap_video3d_dl_upload', 'io_board_run', 'sound_run'):
        if key in calls: print('calls/step %s: %.0f' % (key, calls[key] / steps))
