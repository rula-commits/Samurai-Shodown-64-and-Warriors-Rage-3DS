#!/bin/bash
# Started by build.bat, in the Windows folder. The build runs in a copy inside
# Linux, in ~/ss64-3ds: Windows folders are many times slower from here.
set -e
FROM=$PWD; W=$HOME/ss64-3ds; mkdir -p "$W"
rsync -a --exclude=/.git --exclude=/build --exclude=/game --exclude=/third_party --exclude=/sysroot --exclude=/out "$FROM"/ "$W"/
cd "$W"
WANT=$(cat get_sources.sh port/libs.sh port/libs_citro3d.sh patches/* | sha256sum | cut -d' ' -f1)
if [ "$(cat build/tools_ready 2>/dev/null)" != "$WANT" ]; then
  echo "Downloading and building the tools. This takes a while, but only the first time."
  [ ! -d game ] || rm -rf game   # patched again from the original
  bash get_sources.sh
  echo "$WANT" > build/tools_ready
fi
[ "$1" != /tools ] || exit 0
bash build.sh
mkdir -p "$FROM/out"; cp build/3ds/ss64.cia build/3ds/ss64.3dsx "$FROM/out/"
