#!/bin/bash
# Translates Samurai Shodown 64: Warriors Rage (sams64_2) to C. Its names start with w2_, so both games fit in one program.
set -e
R=$(cd "$(dirname "$0")/.." && pwd); T=$R/build/t2; D=$T/recomp; mkdir -p $T/tools $T/work $D/gen_runtime
python3 $R/scripts/build_image2.py $R/roms/unpacked $T/work/ram.bin
cp $R/roms/unpacked/hng64/brom1.bin $T/work/bios_9fc00000.bin
cp $R/game/tools/{make_symbols,find_kernel_funcs,make_func_table,make_recomp_header,fix_generated}.py $R/data/wr/manual_jump_tables.txt $T/tools/
python3 $R/scripts/find_functions.py $T/work/ram.bin 80000000 80001000:800012E0,80100000:8019ECEC 80001000,8011D130 $T/work/functions_game.txt $R/data/wr/manual_jump_tables.txt
cat > $T/tools/sections.py <<EOP
w = lambda n: '$T/work/' + n
SECTIONS = [
    dict(name='.text', image=w('ram.bin'), vram=0x80000000, funcs=w('functions_game.txt'), extra=None, ranges=[(0x80001000, 0x800012E0), (0x80100000, 0x8019ECEC)]),
    dict(name='.bios', image=w('bios_9fc00000.bin'), vram=0x9FC00000, funcs='$R/game/tools/data/functions_bios.txt', extra=None, ranges=[(0x9FC08100, 0x9FC0C000)],
         only={0x9FC08100, 0x9FC09300, 0x9FC09B04, 0x9FC09B24}),
]
COMBINED_ROM = w('recomp_rom.bin')
EOP
cat > $D/sams64_2.toml <<'EOP'
[input]
symbols_file_path = "sams64_2.syms.toml"
rom_file_path = "../work/recomp_rom.bin"
output_func_path = "generated"
functions_per_output_file = 100
recomp_include = "#include \"recomp.h\"\n#include \"kernel.h\""
trace_mode = true
uses_mips3_float_mode = true
[patches]
# low-level functions, written by hand in port/kernel2.cpp (80100D3C is the crash screen)
ignored = ["func_80107A30", "func_80107AB8", "func_80107ADC", "func_80107B3C", "func_80107B80", "func_80107BC4", "func_80100D3C", "func_9FC08100", "func_9FC09300", "func_9FC09B04", "func_9FC09B24"]
EOP
cd $D; rm -rf generated
python3 ../tools/make_symbols.py sams64_2.syms.toml
python3 ../tools/find_kernel_funcs.py sams64_2.syms.toml kernel_funcs.txt
python3 ../tools/make_func_table.py sams64_2.syms.toml gen_runtime/func_table.cpp
python3 ../tools/make_recomp_header.py $R/third_party/N64Recomp/include/recomp.h $R/game/recomp/runtime/recomp_mem_section.txt gen_runtime/recomp.h
$R/third_party/N64Recomp/build/N64Recomp sams64_2.toml > n64recomp.log 2>&1 || { tail -20 n64recomp.log; exit 1; }
python3 ../tools/fix_generated.py generated
python3 $R/port/patch_int128.py gen_runtime/recomp.h
python3 $R/port/patch_div.py generated/funcs_*.c
sed -i 's/\bfunc_\([0-9A-F]\{8\}\)/w2_\1/g' generated/*.c generated/*.h gen_runtime/func_table.cpp
sed -i 's/\bg_func_table/w2_func_table/g' gen_runtime/func_table.cpp
sed -i 's/#include "kernel.h"/#include "kernel2.h"/' generated/*.c gen_runtime/func_table.cpp; mv gen_runtime/func_table.cpp generated/
python3 $R/port/patch_idle2.py generated
python3 $R/port/patch_practice.py generated w2_80175514 801755FC
ls generated | wc -l
