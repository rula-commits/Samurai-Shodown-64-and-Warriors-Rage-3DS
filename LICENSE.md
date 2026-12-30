# Licenses

This repository contains no game data and nothing made from the game. Samurai Shodown and Hyper Neo Geo 64 are
trademarks of their owners. This is an unofficial fan project.

- **`patches/resho64-3ds.patch`** changes [ReSho 64](https://github.com/QuietClubGames/ReSho64) (MIT), including files
  ported from MAME. Each changed file keeps its own license: MIT, BSD-3-Clause, or LGPL-2.1-or-later. The full list is in
  [licenses/ReSho64-LICENSE.md](licenses/ReSho64-LICENSE.md).
- **`port/patch_int128.py`, `port/patch_idle.py`, `port/patch_idle2.py`, `port/patch_div.py`, `port/translate.sh`, `port/translate2.sh`** work on the output of
  [N64Recomp](https://github.com/N64Recomp/N64Recomp) (MIT: [licenses/N64Recomp-MIT.txt](licenses/N64Recomp-MIT.txt)).
- **`port/gpu2d.cpp`, `port/gpu3d.cpp`** follow how ReSho 64 and MAME draw the arcade board's picture. They are offered under
  LGPL-2.1-or-later ([licenses/LGPL-2.1.txt](licenses/LGPL-2.1.txt)), like the parts they follow.
- **`data/movelist_sams64.ini`, `data/movelist_sams64_2.ini`** come from Sixty-Four Samurai (MIT:
  [licenses/Sixty-FourSamurai-LICENSE.md](licenses/Sixty-FourSamurai-LICENSE.md)). Their command lists were made from
  samuraispirits-command.qrac.jp. Warriors Rage's memory addresses for settings and fighters come from the same project.
- **Letters on the bottom screen:** drawn at build time from the Inter font (SIL Open Font License), if it is installed.
- **Everything else:** MIT License, as below.

`get_sources.sh` downloads other projects at build time, each under its own license: libctru, citro3d, picasso, 3dstools,
devkitarm-crtls, newlib, Project_CTR, and bannertool.

## MIT License

Copyright (c) 2026 The Samurai Shodown 64 for New 3DS contributors

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
