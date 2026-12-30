#!/usr/bin/env python3
"""Run the real 3DS program on a CPU emulator with a stand-in SD card.

usage: run.py <ss64.elf> <sd-folder> [seconds]

Screens, buttons and the app service are stubbed out; memory set-up and every SD card
call go through the program's own libraries down to the system-call level."""
import os, struct, sys, time
from unicorn import *
from unicorn.arm_const import *
from elftools.elf.elffile import ELFFile

ELF, SD = sys.argv[1], os.path.abspath(sys.argv[2])
LIMIT = float(sys.argv[3]) if len(sys.argv) > 3 else 600
MB = 1 << 20
TLS, CFG, SHARED, STACK_TOP = 0x1FF82000, 0x1FF80000, 0x1FF81000, 0x10000000

uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
uc.ctl_set_cpu_model(UC_CPU_ARM_11MPCORE)

with open(ELF, 'rb') as fh:
    elf = ELFFile(fh)
    segs = [(s['p_vaddr'], s['p_memsz'], s.data()) for s in elf.iter_segments() if s['p_type'] == 'PT_LOAD']
    syms = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols() if s.name}
    entry = elf['e_entry']
end = max(a + n for a, n, _ in segs)
uc.mem_map(0x100000, ((end - 0x100000) + 0xFFFF) & ~0xFFFF)
for a, n, d in segs:
    uc.mem_write(a, d)
for a in (CFG, SHARED, TLS):
    uc.mem_map(a, 0x1000)
uc.mem_map(STACK_TOP - MB, MB)
APP_MEM = 178 * MB
uc.mem_write(CFG, struct.pack('<I', 0x023A0000))
uc.mem_write(CFG + 0x40, struct.pack('<I', APP_MEM))

uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | (0xF << 20))
uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
uc.reg_write(UC_ARM_REG_C13_C0_3, TLS)
uc.reg_write(UC_ARM_REG_SP, STACK_TOP)

R = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5]
rd = lambda i: uc.reg_read(R[i])
wr = lambda i, v: uc.reg_write(R[i], v & 0xFFFFFFFF)
u32 = lambda a: struct.unpack('<I', uc.mem_read(a, 4))[0]
p32 = lambda a, v: uc.mem_write(a, struct.pack('<I', v & 0xFFFFFFFF))

stop_reason = None
def stop(why):
    global stop_reason
    stop_reason = why
    uc.emu_stop()

# ---- stubs for the screen, buttons and app services -------------------------------------
def ret(v=None):
    def f():
        if v is not None:
            wr(0, v)
    return f
def check_new3ds():
    uc.mem_write(rd(0), b'\x01'); wr(0, 0)
def get_service():
    name = bytes(uc.mem_read(rd(1), 16)).split(b'\0')[0]
    p32(rd(0), 0x100); wr(0, 0)
    print('[emu] service handle asked for:', name.decode())
KEYS = [tuple(int(v, 0) for v in k.split(':')) for k in os.environ.get('EMU_KEYS', '').split(',') if k]; scans = [0, 0, 0]
def scan():
    scans[0] += 1; scans[1] = scans[2]
    for k in KEYS:
        if k[0] == scans[0]:
            scans[2] = k[1]
            if len(k) > 3: TOUCH[0] = k[2] | k[3] << 16            # (scan:keys:x:y)
    if scans[0] in BOTTOM_AT: open('%s.%d' % (os.environ['EMU_BOTTOM'], scans[0]), 'wb').write(bytes(uc.mem_read(0x1F500000, 153600)))
TOUCH = [int(os.environ.get('EMU_TOUCH', '0'), 0)]; BOTTOM_AT = [int(v) for v in os.environ.get('EMU_BOTTOM_AT', '').split(',') if v]
def touch(): p32(rd(0), TOUCH[0])
STUBS = {'srvInit': ret(0), 'srvExit': ret(0), 'aptInit': ret(0), 'aptExit': ret(), 'hidInit': ret(0), 'hidExit': ret(),
         'srvGetServiceHandle': get_service, 'gfxInitDefault': ret(), 'gfxExit': ret(), 'consoleInit': ret(0),
         'consoleSelect': ret(0), 'gfxFlushBuffers': ret(), 'gfxSwapBuffers': ret(), 'osSetSpeedupEnable': ret(),
         'aptSetSleepAllowed': ret(), 'aptMainLoop': ret(1), 'APT_CheckNew3DS': check_new3ds, 'gspWaitForEvent': ret(),
         'hidScanInput': scan, 'hidKeysDown': lambda: wr(0, scans[2] & ~scans[1]), 'hidKeysHeld': lambda: wr(0, scans[2]), 'hidKeysDownRepeat': ret(0), 'gspWaitForVBlank': ret(),
         'hidTouchRead': touch, 'hidSetRepeatParameters': ret()}
import ctypes
pica = ctypes.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'libpica.so'))
pica.pica_init.argtypes = [ctypes.c_void_p] * 2; pica.pica_run.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
VRAM = (ctypes.c_uint8 * (6 * MB))(); uc.mem_map_ptr(0x1F000000, 6 * MB, UC_PROT_ALL, ctypes.addressof(VRAM))
HANG = int(os.environ.get('EMU_HANG', 0)); SHOTS = os.environ.get('SHOTS'); pics = [0]
def host(a): return ctypes.addressof(LIN) + a - 0x30000000 if a >= 0x30000000 else ctypes.addressof(VRAM) + a - 0x1F000000
def gx_list():
    if not os.environ.get('EMU_NODRAW'): pica.pica_run(host(rd(0)), rd(1))
    wr(0, 0)
def phys(a): return a - 0x30000000 + 0x20000000 if a >= 0x30000000 else a - 0x1F000000 + 0x18000000
def gx_fill():
    sp = uc.reg_read(UC_ARM_REG_SP); a = rd(0); b = u32(sp)
    pica.pica_clear(phys(a), rd(1), phys(b) if b else 0, u32(sp + 4)); wr(0, 0)
def gx_show():
    side = ''
    if is3d[0]:                                                        # two for each picture: the right eye comes first
        is3d[1] ^= 1; side = 'R' if is3d[1] else 'L'
    if side != 'L': pics[0] += 1
    if SHOTS and pics[0] % int(SHOTS.split(':')[1]) == 0:
        pica.pica_save(('%s/3ds_%05d%s.ppm' % (SHOTS.split(':')[0], pics[0], side)).encode(), phys(rd(0)))
        g = lambda n: ctypes.c_long.in_dll(pica, n).value
        print('[emu] picture %d: draws %d triangles %d dots %d (so far)' % (pics[0], g('g_draws'), g('g_tris'), g('g_frags')), flush=True)
    if os.environ.get('EMU_BOTTOM') and pics[0] % 100 == 0:
        b = bytes(uc.mem_read(0x1F500000, 153600)); open(os.environ['EMU_BOTTOM'], 'wb').write(b)
    wr(0, 0)
is3d = [0, 0]
def set3d(): is3d[0] = rd(0) & 1; is3d[1] = 0; print('[emu] 3D', 'on' if is3d[0] else 'off', flush=True)
import struct as _st; uc.mem_write(SHARED + 0x80, _st.pack('<f', float(os.environ.get('EMU_SLIDER', '0'))))      # the 3D slider
def framebuffer(): wr(0, 0x30000000 + APP_FB)
STUBS.update({'GX_ProcessCommandList': gx_list, 'GX_MemoryFill': gx_fill, 'GX_DisplayTransfer': gx_show, 'gxCmdQueueWait': lambda: wr(0, 0 if 0 < HANG <= pics[0] else 1),
              'gxCmdQueueRun': ret(), 'gxCmdQueueStop': ret(), 'gxCmdQueueClear': ret(), 'C3D_FrameSync': ret(), 'gspSetEventCallback': ret(),
              'GSPGPU_FlushDataCache': ret(0), 'GSPGPU_InvalidateDataCache': ret(0), 'gspWaitForAnyEvent': ret(0), 'ndspInit': ret(-1), 'ndspExit': ret(),
              'gfxScreenSwapBuffers': ret(), 'gfxGetFramebuffer': ret(0x1F500000), 'gfxSetScreenFormat': ret(), 'gfxSetDoubleBuffering': ret(), 'gfxSet3D': set3d,
              'aptHook': ret(), 'aptUnhook': ret(), 'gfxIs3D': lambda: wr(0, is3d[0]), 'gfxIsWide': ret(0), 'gspHasGpuRight': ret(1)})
def stub_hook(uc_, addr, size, fn):
    fn()
    uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
for name, fn in STUBS.items():
    if name in syms:
        uc.hook_add(UC_HOOK_CODE, stub_hook, fn, begin=syms[name], end=syms[name])

# ---- the SD card ------------------------------------------------------------------------
NOT_FOUND, EXISTS = 0xC8804470, 0xC82044BE
handles, next_handle = {}, 0x200
class Folder:
    def __init__(self, path): self.path, self.names = path, sorted(os.listdir(path))
ipc_count, unknown = {}, set()

def host_path(ptr, size):
    s = bytes(uc.mem_read(ptr, size)).decode('utf-16-le').split('\0')[0]
    return s, os.path.join(SD, s.lstrip('/'))

def new_handle(obj):
    global next_handle
    next_handle += 1
    handles[next_handle] = obj
    return next_handle

def ipc(handle):
    cb = TLS + 0x80
    c = [u32(cb + 4 * i) for i in range(12)]
    head = c[0]
    ipc_count[head] = ipc_count.get(head, 0) + 1
    def reply(*vals):
        for i, v in enumerate(vals):
            p32(cb + 4 * (i + 1), v)
    if handle == 0x100:                                      # fs:USER
        if head in (0x08010002, 0x08610042, 0x080E0080):
            reply(0)
        elif head == 0x080C00C2:
            if os.environ.get('EMU_NOCARD'): reply(0xC8804465, 0, 0)
            else: reply(0, 1, 0)
        elif head == 0x080201C2:
            if c[4] == 3: name = bytes(uc.mem_read(c[9], c[5])).split(b'\0')[0].decode(); path = os.path.join(SD, name.lstrip('/'))
            else: name, path = host_path(c[9], c[5])
            flags = c[6]
            if os.path.isdir(path) or (not os.path.exists(path) and not flags & 4):
                reply(NOT_FOUND, 0, 0)
            else:
                if not os.path.exists(path):
                    if not os.path.isdir(os.path.dirname(path)):
                        reply(NOT_FOUND, 0, 0); return
                    open(path, 'wb').close()
                f = open(path, 'r+b' if flags & 2 else 'rb')
                reply(0, 0, new_handle(f))
                print('[emu] open %s (flags %d)' % (name, flags))
        elif head == 0x080B0102:
            name, path = host_path(c[6], c[4])
            if os.path.isdir(path):
                reply(0, 0, new_handle(Folder(path)))
            else:
                reply(NOT_FOUND, 0, 0)
        elif head == 0x08040142:
            name, path = host_path(c[7], c[5])
            if os.path.isfile(path): os.remove(path); reply(0)
            else: reply(NOT_FOUND)
        elif head == 0x08050244:
            a = host_path(u32(cb + 44), c[5])[1]; b = host_path(u32(cb + 52), c[9])[1]
            if os.path.isfile(a) and not os.path.exists(b): os.rename(a, b); reply(0)
            else: reply(NOT_FOUND)
        elif head == 0x08090182:
            name, path = host_path(c[8], c[5])
            if os.path.exists(path):
                reply(EXISTS)
            else:
                os.mkdir(path); reply(0); print('[emu] made folder', name)
        else:
            unknown.add(head); print('[emu] unknown fs request %08X' % head); reply(0xD900182F)
        return
    f = handles.get(handle)
    if head == 0x08010042:                                   # folder read
        want, ptr, out = c[1], c[3], 0
        while out < want and f.names:
            name = f.names.pop(0); full = os.path.join(f.path, name); isdir = os.path.isdir(full)
            e = bytearray(0x228)
            e[:2 * len(name)] = name.encode('utf-16-le')
            e[0x21C] = 1 if isdir else 0
            struct.pack_into('<Q', e, 0x220, 0 if isdir else os.path.getsize(full))
            uc.mem_write(ptr + out * 0x228, bytes(e)); out += 1
        reply(0, out); return
    if head == 0x080200C2:                                   # read
        f.seek(c[1] | c[2] << 32)
        d = f.read(c[3])
        uc.mem_write(c[5], d); reply(0, len(d))
    elif head == 0x08030102:                                 # write
        f.seek(c[1] | c[2] << 32)
        f.write(bytes(uc.mem_read(c[6], c[3]))); f.flush(); reply(0, c[3])
    elif head == 0x08040000:
        n = os.fstat(f.fileno()).st_size; reply(0, n & 0xFFFFFFFF, n >> 32)
    elif head == 0x08050080:
        f.truncate(c[1] | c[2] << 32); reply(0)
    elif head == 0x08080000:
        if f and not isinstance(f, Folder): f.close()
        reply(0)
    elif head in (0x08090000, 0x08020000):
        reply(0)
    else:
        unknown.add(head); print('[emu] unknown file request %08X' % head); reply(0xD900182F)

# ---- system calls -----------------------------------------------------------------------
tick = 0
allocated = []
threads = [{'regs': None, 'dead': False, 'handle': 0x900}]; turn = [0]; want_switch = [False]; retry = [False]
ALLREGS = [getattr(sys.modules['unicorn.arm_const'], 'UC_ARM_REG_' + r) for r in ['R%d' % i for i in range(13)] + ['SP', 'LR', 'CPSR', 'FPSCR', 'C13_C0_3'] + ['D%d' % i for i in range(16)]]
def switch(): want_switch[0] = True; uc.emu_stop()
def do_switch():
    want_switch[0] = False
    cur = threads[turn[0]]
    cur['regs'] = [uc.reg_read(r) for r in ALLREGS]; cur['pc'] = uc.reg_read(UC_ARM_REG_PC) - (4 if retry[0] else 0); retry[0] = False
    i = turn[0]
    while True:
        i = (i + 1) % len(threads)
        if not threads[i]['dead']: break
    turn[0] = i; t = threads[i]
    if t['regs'] is None:
        fn, arg, stack, tls = t['start']
        uc.reg_write(UC_ARM_REG_SP, stack); uc.reg_write(UC_ARM_REG_R0, arg); uc.reg_write(UC_ARM_REG_C13_C0_3, tls); return fn
    for r, v in zip(ALLREGS, t['regs']): uc.reg_write(r, v)
    return t['pc']

def svc(uc_, intno, _):
    global tick
    pc = uc.reg_read(UC_ARM_REG_PC)
    if intno != 2:
        stop('CPU exception %d at %08X' % (intno, pc)); return
    n = u32(pc - 4) & 0xFFFFFF
    if n == 0x01:
        op, addr0, size = rd(0), rd(1), rd(3)
        if op & 0xFF == 3 and size:
            addr = 0x30000000 if op & 0x10000 else addr0
            if op & 0x10000:
                global LIN; LIN = (ctypes.c_uint8 * size)(); uc.mem_map_ptr(addr, size, UC_PROT_ALL, ctypes.addressof(LIN))
                pica.pica_init(ctypes.addressof(LIN), ctypes.addressof(VRAM))
            else: uc.mem_map(addr, size)
            allocated.append(size)
            print('[emu] memory: %s %.1f MB at %08X' % ('linear' if op & 0x10000 else 'normal', size / MB, addr))
            wr(1, addr)
        wr(0, 0)
    elif n == 0x03:
        stop('program exited')
    elif n == 0x08 and not os.environ.get('EMU_NOTHREAD'):     # a second thread, taking turns with the first
        prio, fn, arg, stack, core = rd(0), rd(1), rd(2), rd(3), uc.reg_read(UC_ARM_REG_R4)
        tls = 0x1FF83000 + 0x1000 * len(threads); uc.mem_map(tls, 0x1000)
        threads.append({'regs': None, 'start': (fn, arg, stack, tls), 'dead': False, 'handle': 0x900 + len(threads)})
        print('[emu] thread on core %d' % (core if core < 8 else -1))
        wr(1, 0x900 + len(threads) - 1); wr(0, 0)
    elif n == 0x08:
        wr(0, 0xD8E007ED)
    elif n == 0x09:
        threads[turn[0]]['dead'] = True; switch()
    elif len(threads) > 1 and (n == 0x0A or (n == 0x22 and rd(2) in (1, 3, 2, 4)) or (n == 0x24 and rd(0) >= 0x900)):
        if n == 0x24 and next(t for t in threads if t['handle'] == rd(0))['dead']: wr(0, 0)
        else:
            wr(0, 0x09401BFE if n == 0x22 and rd(2) in (3, 4) else 0)
            if n == 0x24: retry[0] = True
            switch()
    elif n in (0x23, 0x22, 0x24, 0x0A, 0x14, 0x18, 0x19, 0x1F, 0x20):
        wr(0, 0)
    elif n == 0x37:
        wr(1, turn[0] + 1); wr(0, 0)
    elif n in (0x17, 0x21, 0x38, 0x35):
        wr(1, 0x500 + n); wr(0, 0)
    elif n == 0x28:
        tick += 268111856 // 60
        wr(0, tick & 0xFFFFFFFF); wr(1, tick >> 32)
    elif n == 0x32:
        ipc(rd(0)); wr(0, 0)
    elif n in (0x39, 0x3A):
        code = ((end - 0x100000 + 0xFFF) & ~0xFFF) + MB
        uc.mem_write(rd(0), struct.pack('<q', APP_MEM if n == 0x39 else code)); wr(0, 0)
    elif n == 0x3C:
        stop('program panicked (svcBreak) at %08X lr %08X' % (pc, uc.reg_read(UC_ARM_REG_LR)))
    elif n == 0x3D:
        print('[emu] debug:', bytes(uc.mem_read(rd(0), rd(1))).decode(errors='replace'))
    else:
        stop('unhandled system call %02X at %08X' % (n, pc))
uc.hook_add(UC_HOOK_INTR, svc)

# what the two screens would print (standard output)
def screen(uc_, addr, size, _):
    if uc.reg_read(UC_ARM_REG_R1) == 1:
        d = bytes(uc.mem_read(uc.reg_read(UC_ARM_REG_R2), uc.reg_read(UC_ARM_REG_R3)))
        sys.stdout.write(d.decode(errors='replace').replace('\x1b', '<esc>')); sys.stdout.flush()
uc.hook_add(UC_HOOK_CODE, screen, begin=syms['_write_r'], end=syms['_write_r'])

def bad_memory(uc_, access, addr, size, value, _):
    stop('bad memory access at %08X (pc %08X, lr %08X)' % (addr, uc.reg_read(UC_ARM_REG_PC), uc.reg_read(UC_ARM_REG_LR)))
    return False
uc.hook_add(UC_HOOK_MEM_UNMAPPED, bad_memory)

# instruction and cache profile: PROFILE=first:count,first:count (screen refreshes) -> emu/profile_<first>.txt
PROF = os.environ.get('PROFILE')
if PROF:
    import ctypes
    from unicorn.unicorn_py3.unicorn import uclib
    HERE = os.path.dirname(os.path.abspath(__file__))
    plib = ctypes.CDLL(os.path.join(HERE, 'libprof.so'))
    windows = sorted(tuple(map(int, w.split(':'))) for w in PROF.split(','))
    frames = [0]; live = []; who = {}
    def add(kind, fn):
        h = ctypes.c_size_t()
        err = uclib.uc_hook_add(uc._uch, ctypes.byref(h), ctypes.c_int(kind), ctypes.cast(fn, ctypes.c_void_p),
                                None, ctypes.c_uint64(1), ctypes.c_uint64(0))
        assert err == 0, err
        return h
    def on_frame(uc_, addr, size, _):
        frames[0] += 1
        n = frames[0]
        if n % 240 == 0: print('[emu] frame', n, 'at %.0f s' % (time.time() - t0), flush=True)
        if not windows: return
        first, count = windows[0]
        if n == first:
            plib.prof_reset()
            live[:] = [add(UC_HOOK_BLOCK, plib.prof_block), add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, plib.prof_mem)]
            if os.environ.get('CALLERS'):
                sy = os.environ['CALLERS']; who.clear()
                live_c = uc.hook_add(UC_HOOK_CODE, lambda u, a, z, d: who.__setitem__(u.reg_read(UC_ARM_REG_LR), who.get(u.reg_read(UC_ARM_REG_LR), 0) + 1), begin=syms[sy], end=syms[sy])
            uc.ctl_flush_tb()
        if n == first + count:
            for lr, k in sorted(who.items(), key=lambda kv: -kv[1])[:12]:
                f = max((v, nm) for nm, v in syms.items() if v <= lr and not nm.startswith('$'))[1]; print('[callers] %.0f/step from %s' % (k * 2 / count, f))
            plib.prof_write(os.path.join(HERE, 'profile_%d.txt' % first).encode())
            for h in live: uclib.uc_hook_del(uc._uch, h)
            uc.ctl_flush_tb()
            print('[emu] profile %d written at %.0f s' % (first, time.time() - t0), flush=True)
            windows.pop(0)
            if not windows: stop('profiles written')
    pf = syms.get('platform_frame') or syms['_Z14platform_framev']
    uc.hook_add(UC_HOOK_CODE, on_frame, begin=pf, end=pf)
    # the timer calls only feed the on-screen report: turn them into no-ops so the run is quicker
    uc.mem_write(syms['svcGetSystemTick'], struct.pack('<I', 0xE1A00000))

t0 = time.time()
try:
    at = entry
    while True:
        uc.emu_start(at, 0xFFFFFFFF, timeout=max(1, int((LIMIT - (time.time() - t0)) * 1e6)))
        if not want_switch[0] or stop_reason: break
        at = do_switch()
except UcError as e:
    stop_reason = stop_reason or 'emulator error: %s at pc %08X' % (e, uc.reg_read(UC_ARM_REG_PC))
pc = uc.reg_read(UC_ARM_REG_PC)
print('[emu] stopped after %.0f s: %s; pc %08X' % (time.time() - t0, stop_reason or 'time limit', pc))
print('[emu] requests:', {'%08X' % k: v for k, v in sorted(ipc_count.items())})
