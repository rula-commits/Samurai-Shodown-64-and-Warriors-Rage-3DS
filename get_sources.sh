#!/bin/bash
# Downloads the open-source parts at the versions this was built with, and builds the tools.
set -e
cd "$(dirname "$0")"; R=$PWD; mkdir -p third_party build/tools build/obj/ctru build/gen
get() { [ -d "$2" ] || { git clone -q --filter=blob:none "$1" "$2"; git -C "$2" checkout -q "$3"; git -C "$2" submodule update -q --init --recursive; }; }
get https://github.com/QuietClubGames/ReSho64.git game 6b07ff6
git -C game apply --check "$R/patches/resho64-3ds.patch" 2>/dev/null && git -C game apply "$R/patches/resho64-3ds.patch" || true
[ -f game/recomp/runtime/audiocpu/v53a_xlate.h ] || { echo "the patch did not apply"; exit 1; }
cd third_party
get https://github.com/N64Recomp/N64Recomp.git N64Recomp 598ce20
get https://github.com/devkitPro/libctru.git libctru b6a1487
get https://github.com/devkitPro/citro3d citro3d 9f21cf7
get https://github.com/devkitPro/picasso picasso d522455
get https://github.com/devkitPro/3dstools.git 3dstools 718d6f2
get https://github.com/devkitPro/general-tools.git general-tools 4608660
get https://github.com/devkitPro/devkitarm-crtls.git devkitarm-crtls 1c0c102
get https://github.com/devkitPro/buildscripts.git buildscripts 610b2a0
get https://github.com/3DSGuy/Project_CTR Project_CTR c0488dc
get https://github.com/diasurgical/bannertool bannertool 16d8c5a
get https://github.com/RTEMS/sourceware-mirror-newlib-cygwin.git newlib 8ba4275
cd "$R"
[ -x third_party/N64Recomp/build/N64Recomp ] || { cmake -S third_party/N64Recomp -B third_party/N64Recomp/build -DCMAKE_BUILD_TYPE=Release && cmake --build third_party/N64Recomp/build -j4 --target N64RecompCLI; }
[ -x build/tools/picasso ] || g++ -O2 -w -std=gnu++17 -DPACKAGE_STRING='"picasso"' -DHAVE_CONFIG_H=0 -o build/tools/picasso third_party/picasso/source/*.cpp
[ -x third_party/Project_CTR/makerom/bin/makerom ] || make -C third_party/Project_CTR/makerom deps program
[ -x build/tools/bannertool ] || { make -C third_party/bannertool || true; find third_party/bannertool -name bannertool -type f -perm -u+x -exec cp {} build/tools/ \; ; }
# the C library, with devkitPro's changes
if [ ! -f sysroot/arm-none-eabi/lib/libsysbase.a ]; then
  (cd third_party/newlib && patch -p1 -N < ../buildscripts/patches/newlib-4.6.0.20260123-5.patch || true)
  mkdir -p build/newlib && cd build/newlib
  CFLAGS_FOR_TARGET="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mfpu=vfpv2 -mtp=soft -mword-relocations -O2 -ffunction-sections -fdata-sections -DCUSTOM_MALLOC_LOCK" ../../third_party/newlib/configure --disable-newlib-supplied-syscalls \
    --enable-newlib-mb --disable-newlib-wide-orient --enable-newlib-register-fini --disable-multilib --target=arm-none-eabi --prefix="$R/sysroot"
  make -j4 MAKEINFO=true
  make install MAKEINFO=true
  cd "$R"
fi
bash port/libs.sh; bash port/libs_citro3d.sh
echo "Ready. Now: ./build.sh"
