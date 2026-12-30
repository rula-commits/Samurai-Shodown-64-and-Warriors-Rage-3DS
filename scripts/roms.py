# Finds the ROM files in your own zips by checksum.  usage: roms.py <data/roms.txt> <folder to unpack to> <zips_table.h> <sams64.zip> <hng64.zip>
import os, sys, zipfile
lst, out, table = sys.argv[1:4]
want = [l.split() for l in open(lst) if not l.startswith('#')]
found = {}
for p in sys.argv[4:]:
    z = zipfile.ZipFile(p)
    for i in z.infolist(): found.setdefault((i.file_size, i.CRC), (p, z, i))
lines, missing = [], []
for folder, name, size, crc in want:
    hit = found.get((int(size), int(crc, 16)))
    if not hit: missing.append(folder + '/' + name); continue
    p, z, i = hit
    lines.append(f'{folder}/{name}\t{os.path.basename(p)}\t{i.filename}\n')
    os.makedirs(os.path.join(out, folder), exist_ok=True)
    open(os.path.join(out, folder, name), 'wb').write(z.read(i))
os.makedirs(os.path.dirname(table), exist_ok=True)
open(table, 'w').write('static const char ZIPS_TXT[] = R"Z(' + ''.join(lines) + ')Z";\n')
print(len(lines), 'ROM files found;', 'missing: ' + ', '.join(missing) if missing else 'none missing')
sys.exit(1 if any('sams64/' in m for m in missing) else 0)
