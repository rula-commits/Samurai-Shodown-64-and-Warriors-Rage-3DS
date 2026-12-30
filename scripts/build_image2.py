"""Warriors Rage (sams64_2): its program as the game's own loader leaves it in memory.   usage: build_image2.py <roms dir> <out ram.bin>
  cart 0x200    -> 0x80001000  0x1000    the loader (copied by the board's BIOS)
  cart 0x510    -> 0x802F2B10  0xB040    data
  cart 0xB550   -> 0x80100000  0xC7130   the program (code to 0x8019ECEC, then data)"""
import array, struct, sys
d = sys.argv[1] + '/sams64_2/'
def pair(lo, hi):
    a = array.array('H', open(d + lo, 'rb').read()); b = array.array('H', open(d + hi, 'rb').read())
    o = array.array('H', bytes(len(a) * 4)); o[0::2] = a; o[1::2] = b
    w = array.array('I', o.tobytes()); w.byteswap(); return w.tobytes()
be = pair('005pr01a.81', '005pr02a.82')
if be[0x60:0x6E] != b'HYPER NEOGEO64' or struct.unpack('>4I', be[0x50:0x60]) != (0x04000200, 0x1000, 0x400, 0x80001000): sys.exit('not the program this was made for')
ram = bytearray(0x400000); ram[0x1000:0x2000] = be[0x200:0x1200]
for s, a, n in ((0x510, 0x2F2B10, 0xB040), (0xB550, 0x100000, 0xC7130)): ram[a:a + n] = be[s:s + n]
ram[0x800:0x814] = ram[0x12F8:0x130C]; ram[0x806:0x808] = b'\x80\x10'; ram[0x80A:0x80C] = b'\0\0'
open(sys.argv[2], 'wb').write(ram)
