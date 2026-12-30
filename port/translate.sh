#!/bin/bash
# Translates the game's MIPS code to C with N64Recomp (same steps as ReSho 64's tools/install/build_from_rom.py).
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
G=$R/game; T=$G/tools; X=$R/roms/unpacked; D=$R/build/translate
rm -rf $D; mkdir -p $D/work $D/recomp/gen_runtime
export SAMS64_WORK=$D/work PYTHONPATH=$T
cp $G/recomp/sams64.toml $D/recomp/
python3 $T/build_image.py $X $D/work
cp $X/hng64/brom1.bin $D/work/bios_9fc00000.bin
cd $D/recomp
python3 $T/make_symbols.py sams64.syms.toml
python3 $T/find_kernel_funcs.py sams64.syms.toml kernel_funcs.txt
python3 $T/make_func_table.py sams64.syms.toml gen_runtime/func_table.cpp
python3 $T/make_recomp_header.py $R/third_party/N64Recomp/include/recomp.h $G/recomp/runtime/recomp_mem_section.txt gen_runtime/recomp.h
$R/third_party/N64Recomp/build/N64Recomp sams64.toml > n64recomp.log 2>&1 || { tail -20 n64recomp.log; exit 1; }
grep -c Error n64recomp.log || true
python3 $T/fix_generated.py generated
python3 $R/port/patch_int128.py gen_runtime/recomp.h
python3 $R/port/patch_idle.py generated/funcs_0.c
ls generated | wc -l; cat generated/funcs_*.c | wc -lc
python3 $R/port/patch_div.py generated/funcs_*.c
python3 $R/port/patch_practice.py generated func_800E3618 800E3620
