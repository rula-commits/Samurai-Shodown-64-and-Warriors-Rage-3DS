#!/bin/bash
# Builds libctru, libsysbase glue and the packing tools with Ubuntu's arm-none-eabi-gcc.
# Needs third_party/{libctru,3dstools,devkitarm-crtls,general-tools} and sysroot/ (newlib with devkitPro's patch).
set -e
R=$(cd "$(dirname "$0")/.." && pwd)
TP=$R/third_party; B=$R/build; SYS=$R/sysroot/arm-none-eabi
ARCH="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mfpu=vfpv2 -mtp=soft"
CF="$ARCH -O2 -mword-relocations -ffunction-sections -fdata-sections -D__3DS__ -isystem $SYS/include"
gcc -O2 -DPACKAGE_STRING=\"bin2s\" -o $B/tools/bin2s $TP/general-tools/bin2s.c
(cd $B/gen && $B/tools/bin2s -H default_font_bin.h $TP/libctru/libctru/data/default_font.bin > default_font_bin.s)
C=$TP/libctru/libctru
rm -f $B/libctru.a
for f in $(find $C/source -name '*.c' -o -name '*.s' -o -name '*.cpp') $B/gen/default_font_bin.s; do
  o=$B/obj/ctru/$(echo ${f#$R/} | tr '/.' '__').o
  case $f in *.s) X="-x assembler-with-cpp";; *.cpp) X="-fno-rtti -fno-exceptions -std=gnu++17";; *) X="";; esac
  arm-none-eabi-gcc $CF -I$C/include -I$B/gen $X -c "$f" -o "$o"
done
arm-none-eabi-ar rcs $B/libctru.a $B/obj/ctru/*.o
g++ -O2 -w -o $B/tools/3dsxtool $TP/3dstools/src/3dsxtool.cpp $TP/3dstools/src/romfs.cpp
