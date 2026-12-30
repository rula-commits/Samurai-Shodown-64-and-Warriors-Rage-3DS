#!/bin/bash
# Linux build of the translated game + the board's non-graphics and graphics runtime, for checking only.
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
BOTH=""; [ -f $R/build/t2/recomp/generated/func_table.cpp ] && BOTH="-DSS64_BOTH"      # Warriors Rage too, when it has been translated
RT=$R/game/recomp/runtime; GEN=$R/build/translate/recomp; O=$R/build/host/obj; mkdir -p $O
HDR=$(ls -t $R/game/recomp/runtime/*.h $R/game/recomp/runtime/audiocpu/*.h* $R/game/recomp/runtime/iomcu/*.h $R/build/gen/* $R/port/*.h 2>/dev/null | head -1)
INC="-D_fseeki64=fseek -D_ftelli64=ftell -DSS64_XLATE $BOTH -I$R/build/gen -I$R/port -I$R/port/stubinc -I$RT -I$GEN/gen_runtime -I$GEN/generated"
# name:source:opt
( for f in $GEN/generated/funcs_*.c; do echo "gen_$(basename $f .c) $f -O1"; done
  [ "$BOTH" ] && for f in $R/build/t2/recomp/generated/funcs_*.c; do echo "gen_w2_$(basename $f .c) $f -O1"; done
  [ "$BOTH" ] && echo "w2_func_table $R/build/t2/recomp/generated/func_table.cpp -O1"; echo "rt_games $RT/games.cpp -O2"; [ "$BOTH" ] && echo "port_kernel2 $R/port/kernel2.cpp -O2"; true
  echo "func_table $GEN/gen_runtime/func_table.cpp -O1"
  for f in hw sound l7a1045 io_board kernel stubs video video3d input romfs; do echo "rt_$f $RT/$f.cpp -O2"; done
  for f in stubs_common stubs_video_host main_host practice; do echo "port_$f $R/port/$f.cpp -O2"; done
  for f in $RT/audiocpu/*.cpp $RT/iomcu/*.cpp; do echo "rt_$(basename $f .cpp) $f -O2"; done
) > $R/build/host/units.txt
cat $R/build/host/units.txt | xargs -P 3 -n 3 sh -c 'o='"$O"'/$0.o; case $0 in gen_*|func_table) h='$R/game/recomp/runtime/hw_mem.h';; *) h='"$HDR"';; esac; [ $o -nt $1 -a $o -nt $h ] || g++ -x c++ -std=c++20 $2 -w '"$INC"' -I$(dirname $1) -c $1 -o $o'
g++ $O/*.o -o $R/build/host/probe -lpthread
