# sheet.py out.png ref_dir gpu_dir N N N ...: original above, ours below
import sys
from PIL import Image
o,r,g=sys.argv[1:4]; ns=sys.argv[4:]
im=Image.new('RGB',(len(ns)*384,672))
for i,n in enumerate(ns):
    im.paste(Image.open(f'{r}/frame_{n}.bmp').convert('RGB').resize((384,336)),(i*384,0)); im.paste(Image.open(f'{g}/gpu_{n}.ppm').resize((384,336)),(i*384,336))
im.save(o)
