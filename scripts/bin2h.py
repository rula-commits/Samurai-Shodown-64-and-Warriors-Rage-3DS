import sys
d=open(sys.argv[1],'rb').read()
open(sys.argv[2],'w').write('alignas(4) static const unsigned char %s[] = {%s};\nstatic const unsigned int %s_len = %d;\n'%(sys.argv[3],','.join(map(str,d)),sys.argv[3],len(d)))
