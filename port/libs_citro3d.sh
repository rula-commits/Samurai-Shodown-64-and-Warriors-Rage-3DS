#!/bin/bash
# citro3d (zlib licence), the graphics library
set -e
R=$(cd "$(dirname "$0")/.." && pwd); C=$R/third_party/citro3d; B=$R/build; mkdir -p $B/obj/c3d; rm -f $B/libcitro3d.a $B/obj/c3d/*
CF="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mfpu=vfpv2 -mtp=soft -O2 -mword-relocations -ffunction-sections -fdata-sections -D__3DS__ -isystem $R/sysroot/arm-none-eabi/include -I$C/include -I$R/third_party/libctru/libctru/include"
for f in $(find $C/source -name '*.c' -o -name '*.s'); do case $f in *.s) X="-x assembler-with-cpp";; *) X="-std=gnu11 -w";; esac; arm-none-eabi-gcc $CF $X -c $f -o $B/obj/c3d/$(basename $f | tr . _).o; done
arm-none-eabi-ar rcs $B/libcitro3d.a $B/obj/c3d/*.o
