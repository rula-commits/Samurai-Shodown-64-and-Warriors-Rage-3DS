# compare_2d.py <reference dir of frame_N.bmp> <dir of gpu_N.ppm>: whole-picture differences, worst first
import sys,glob,os,re
from PIL import Image
import numpy as np
r,g=sys.argv[1:3]; out=[]
for f in sorted(glob.glob(g+'/gpu_*.ppm')):
    n=re.search(r'(\d+)\.ppm',f)[1]; b=r+'/frame_'+n+'.bmp'
    if not os.path.exists(b): continue
    a=np.asarray(Image.open(b).convert('RGB')).astype(int); c=np.asarray(Image.open(f)).astype(int)
    d=np.abs(a-c).max(axis=2); out.append((100*(d>32).mean(),d.mean(),n))
out.sort(reverse=True)
print(len(out),'pictures; off by >32: average %.2f%%, worst:'%(sum(o[0] for o in out)/max(1,len(out))))
print('  '.join('%s %.1f%%'%(o[2],o[0]) for o in out[:24]))
