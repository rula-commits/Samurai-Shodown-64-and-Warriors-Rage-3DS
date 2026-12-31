#!/bin/bash
# Builds the game from your own ROMs: put sams64.zip, hng64.zip, and (for the second game) sams64_2.zip in roms/, run
# get_sources.sh once, then this.
set -e
cd "$(dirname "$0")"; R=$PWD; mkdir -p build/gen build/3ds build/hist/fight build/hist/demo build/hist/w2fight build/hist/w2demo
step() { echo; echo "== $*"; }
[ -f roms/sams64.zip ] && [ -f roms/hng64.zip ] || { echo "Put your own sams64.zip and hng64.zip in roms/ first."; exit 1; }
step "1. ROM files"; python3 scripts/roms.py data/roms.txt roms/unpacked build/gen/zips_table.h roms/sams64.zip roms/hng64.zip $([ -f roms/sams64_2.zip ] && echo roms/sams64_2.zip)
TWO=; [ -f roms/unpacked/sams64_2/005pr01a.81 ] && TWO=1; [ "$TWO" ] || echo "(no sams64_2.zip: building without Warriors Rage)"
step "2. Move list and drawing program"
python3 scripts/make_moves_gfx.py data/movelist_sams64.ini port/move_names_en.txt build/gen/moves_gfx.h data
build/tools/picasso -o build/gen/model_shbin.bin port/model.v.pica; python3 scripts/bin2h.py build/gen/model_shbin.bin build/gen/model_shbin.h model_shbin
step "3. The game's program to C"; [ -d build/translate/recomp/generated ] || bash port/translate.sh
[ -z "$TWO" ] || [ -f build/t2/recomp/generated/func_table.cpp ] || bash port/translate2.sh
if [ ! -f build/gen/v53_xlate.inc ]; then
  step "4. The sound and controls programs to C++ (runs the game twice on this PC to see which parts are used)"
  bash port/build_hist.sh
  S="1800=coin1;1806=;1900=p1start;1906=;2100=p1b1;2106=;2300=p1b1;2306=;2500=p1b1;2506=;2700=p1b1;2706="
  (cd build/hist/fight && HIST_RAM=1 HIST_FROM=1 HIST_COUNT=4190 ../probe "$R/roms/unpacked" 4200 "$S" > log.txt 2>&1)
  (cd build/hist/demo && HIST_RAM=1 HIST_FROM=1 HIST_COUNT=11990 ../probe "$R/roms/unpacked" 12000 "" > log.txt 2>&1)
  python3 scripts/mcu_translate.py build/gen/mcu_xlate.inc roms/unpacked/hng64/tmp87ph40an.bin build/hist/fight/mcu_1.txt build/hist/demo/mcu_1.txt
  python3 scripts/v53_translate.py build/gen/v53_xlate.inc build/hist/fight build/hist/demo
fi
# (translated by an older version of this: again)
[ build/gen/mcu_xlate.inc -nt scripts/mcu_translate.py ] || python3 scripts/mcu_translate.py build/gen/mcu_xlate.inc roms/unpacked/hng64/tmp87ph40an.bin build/hist/fight/mcu_1.txt build/hist/demo/mcu_1.txt
if [ "$TWO" ] && [ ! -f build/gen/v53_xlate2.inc ]; then
  step "4b. Warriors Rage's sound program"
  bash port/build_hist.sh
  S="2400=coin1;2406=;2500=p1start;2506=;2700=p1b1;2706=;2900=p1b1;2906=;3100=p1b1;3106=;3300=p1b1;3306=;4300=p1b1;4306=;4500=p1b1,p1b2;4506=;4700=p1b3;4706="
  (cd build/hist/w2fight && SS64_GAME=1 HIST_RAM=1 HIST_FROM=1 HIST_COUNT=8990 ../probe "$R/roms/unpacked" 9000 "$S" > log.txt 2>&1)
  (cd build/hist/w2demo && SS64_GAME=1 HIST_RAM=1 HIST_FROM=1 HIST_COUNT=17990 ../probe "$R/roms/unpacked" 18000 "" > log.txt 2>&1)
  python3 scripts/v53_translate.py build/gen/v53_xlate2.inc build/hist/w2fight build/hist/w2demo
fi
# (already there when translated by this version; a folder translated by an older one gets it now)
python3 port/patch_practice.py build/translate/recomp/generated func_800E3618 800E3620
[ -z "$TWO" ] || python3 port/patch_practice.py build/t2/recomp/generated w2_80175514 801755FC
step "5. The 3DS program"; bash port/build_3ds.sh
echo; echo "Done: build/3ds/ss64.cia  (for your own console only: it contains the translated game)"
