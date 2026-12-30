#!/bin/bash
# Cross-builds the New 3DS 3D test (no picture) with Ubuntu's arm-none-eabi-gcc. Run port/libs.sh first.
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
BOTH=""; [ -f $R/build/t2/recomp/generated/func_table.cpp ] && BOTH="-DSS64_BOTH"      # Warriors Rage too, when it has been translated
RT=$R/game/recomp/runtime; GEN=$R/build/translate/recomp; B=$R/build/3ds; O=$B/obj; mkdir -p $O
SYS=$R/sysroot/arm-none-eabi; C=$R/third_party/libctru/libctru; CRT=$R/third_party/devkitarm-crtls
ARCH="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mfpu=vfpv2 -mtp=soft"
CF="$ARCH -U__INT32_TYPE__ -D__INT32_TYPE__=int -U__UINT32_TYPE__ -D__UINT32_TYPE__=unsigned -mword-relocations -ffunction-sections -fdata-sections -fno-strict-aliasing -D__3DS__ -DSS64_3DS -DSS64_NOPICTURE -DSS64_XLATE $BOTH -DSS64_GPU3D -D_fseeki64=fseek -D_ftelli64=ftell"
HDR=$(ls -t $R/game/recomp/runtime/*.h $R/game/recomp/runtime/audiocpu/*.h* $R/game/recomp/runtime/iomcu/*.h $R/build/gen/* $R/port/*.h 2>/dev/null | head -1)
INC="-isystem $C/include -isystem $R/third_party/citro3d/include -I$R/port -I$R/port/stubinc -I$RT -I$GEN/gen_runtime -I$GEN/generated -I$R/build/gen"
( for f in $GEN/generated/funcs_*.c; do echo "gen_$(basename $f .c) $f -O2"; done
  [ "$BOTH" ] && for f in $R/build/t2/recomp/generated/funcs_*.c; do echo "gen_w2_$(basename $f .c) $f -O2"; done
  [ "$BOTH" ] && echo "w2_func_table $R/build/t2/recomp/generated/func_table.cpp -O2"; echo "rt_games $RT/games.cpp -O2"; [ "$BOTH" ] && echo "port_kernel2 $R/port/kernel2.cpp -O2"; true
  echo "func_table $GEN/gen_runtime/func_table.cpp -O2"
  for f in hw sound io_board kernel stubs input romfs; do echo "rt_$f $RT/$f.cpp -O2"; done
  echo "rt_l7a1045 $RT/l7a1045.cpp -O2"; echo "rt_video3d $RT/video3d.cpp -O3"
  for f in stubs_common stubs_video_host stubs_novideo main_3ds audio_3ds gpu3d_3ds gpu2d art2d packed practice drills practice_screen moves_screen menu_screen; do echo "port_$f $R/port/$f.cpp -O2"; done
  echo "port_gpu3d $R/port/gpu3d.cpp -O2"
  for f in $RT/audiocpu/*.cpp $RT/iomcu/*.cpp; do echo "rt_$(basename $f .cpp) $f -O2"; done
) > $B/units.txt
cat $B/units.txt | xargs -P 2 -n 3 sh -c 'o='"$O"'/$0.o; case $0 in gen_*|func_table) h='$R/game/recomp/runtime/hw_mem.h';; *) h='"$HDR"';; esac; [ $o -nt $1 -a $o -nt $h ] || arm-none-eabi-g++ -x c++ -std=gnu++20 '"$CF"' $2 -w -isystem '"$SYS"'/include '"$INC"' -I$(dirname $1) -c $1 -o $o'
arm-none-eabi-gcc $ARCH -x assembler-with-cpp -c $CRT/3dsx_crt0.s -o $B/3dsx_crt0.o
rm -f $O/x.o
WRAP="-Wl,--wrap=io_board_run,--wrap=video3d_dl_upload"
lib() { arm-none-eabi-g++ $ARCH -print-file-name=$1; }
arm-none-eabi-g++ $ARCH -nostdlib -T $CRT/3dsx.ld -Wl,-d,--emit-relocs,--use-blx,--gc-sections,-Map,$B/ss64.map $WRAP \
  $B/3dsx_crt0.o $(lib crti.o) $(lib crtbegin.o) $O/*.o \
  -L$SYS/lib -L$R/build -Wl,--start-group -lstdc++ -lsupc++ -lcitro3d -lctru -lsysbase -lc -lm -lgcc -Wl,--end-group \
  $(lib crtend.o) $(lib crtn.o) -o $B/ss64.elf
$R/build/tools/3dsxtool $B/ss64.elf $B/ss64.3dsx
ls -la $B/ss64.elf $B/ss64.3dsx; arm-none-eabi-size $B/ss64.elf
# .cia (178 MB memory mode, 804 MHz, L2 cache), installed with FBI
T=$R/build/tools
$T/bannertool makesmdh -s "Samurai Shodown 64 1+2" -l "Samurai Shodown 64 and Warriors Rage" -p "fan port, private build" -i $R/cia/icon.png -o $B/icon.smdh >/dev/null
$T/bannertool makebanner -i $R/cia/banner.png -a $R/cia/silent.wav -o $B/banner.bnr >/dev/null
$R/third_party/Project_CTR/makerom/bin/makerom -f cia -o $B/ss64.cia -elf $B/ss64.elf -rsf $R/cia/ss64.rsf -icon $B/icon.smdh -banner $B/banner.bnr -exefslogo -target t
ls -la $B/ss64.cia
