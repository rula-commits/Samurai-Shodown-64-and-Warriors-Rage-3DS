# Samurai Shodown 64 and Warriors Rage for New Nintendo 3DS


https://github.com/user-attachments/assets/cdbe493d-ba0c-429a-8add-d0bb1e62e5a1


Builds one native New 3DS program with two Hyper Neo Geo 64 arcade games, *Samurai Shodown 64* (1997) and *Samurai Shodown 64:
Warriors Rage* (1998), from **your own ROMs**. A picker at the start asks which one to play. The second game is optional.

This repository holds only the port's own code. It contains no ROMs, no game art or sound, and no translated game code, and
none can be requested here. The `.cia` you build contains the translated games, so keep it for your own console.

## What works

- *Samurai Shodown 64* runs at full speed in fights on a New 3DS XL, with up to 30 pictures per second. It drops to 15 for a
  moment when a scene is heavy. *Warriors Rage* has been played on the same console too.
- The 3D slider gives the 2D art depth: far scenery behind the screen, life bars and text a little in front.
- The arcade's 3D and 2D, drawn by the 3DS graphics chip.
- Sound, on processor cores of its own.
- English or Japanese text, high scores and arcade settings saved on the SD card.
- The move list of your current fighter on the bottom screen, with button icons. Tap a move to see its follow-ups and notes.
- Practice: every special move, super move, and combination of your fighter, one at a time, against an idle opponent.
- An options menu (SELECT, or MENU on the touch screen): buttons, difficulty, rounds, free play, blood, and more.

An old 3DS or 2DS is far too slow. One player only.

## What you need

- A New Nintendo 3DS, New 3DS XL, or New 2DS XL with custom firmware and FBI, and `dspfirm.cdc` in `3ds/` for sound.
- Your own `sams64.zip` and `hng64.zip`, and `sams64_2.zip` for Warriors Rage (MAME sets, checked by `data/roms.txt`).
- About 6 GB free, on Windows 10 or 11, or on Linux. On Ubuntu or Debian:

```
sudo apt install git build-essential cmake python3 python3-pil gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib fonts-inter
```

## Build

**Windows**

1. Once: open PowerShell as administrator, run `wsl --install -d Ubuntu-24.04`, and restart if it asks you to.
2. Put `sams64.zip`, `hng64.zip`, and `sams64_2.zip` (optional) in a folder named `roms` here.
3. Double-click `build.bat`. It installs what it needs inside WSL. The first time takes a while. The result is `out\ss64.cia`.

GitHub checks on Windows that all the tools build. The last part needs the ROMs, so it has only been tested on Linux.

**Linux**

1. Put `sams64.zip`, `hng64.zip`, and `sams64_2.zip` (optional) in a folder named `roms` here.
2. Run `./get_sources.sh` once. It downloads and builds the tools.
3. Run `./build.sh`. The result is `build/3ds/ss64.cia`.

## Install

1. Install `ss64.cia` with FBI.
2. Copy the same zips to `3ds/ss64` on the SD card.
3. Start it and pick a game. Each game's first start is slower, because it packs its art on the card: 25 MB for the first game
   (about half a minute), 77 MB for Warriors Rage (a few minutes). Each game has its own save file.

## Buttons

| Arcade | 3DS |
|---|---|
| A, light slash | Y |
| B, medium slash | X |
| A+B, strong slash, and super moves in the first game | ZL, or Y+X |
| C, kick and throw | B |
| D, step (hold to run) | A |
| C+D, combination starter | ZR, or B+A |
| B+C, medium slash and kick, and super moves in Warriors Rage | R, or X+B |
| A+B+C, rage explosion | L, or Y+X+B |
| Menu, which also pauses | SELECT |

In the move list, tap a section or a move with a triangle to open or close it. Drag to scroll.

"Change game, play or practice" in the menu goes back to the picker.

Every button can be changed in the menu.

## Practice

Pick a game, then "Practice". Choose your fighter, then the opponent, who only stands there. The clock stands still and health
refills. The bottom screen shows one move, and its inputs light up as you enter them. Enter it once and the next move comes up.

- Moves in several parts: "Wait..." and "Now!" say when to begin the next part. "Correct!" comes when the game itself does the
  move, and otherwise a hint says whether to be a little later, a little sooner, or closer.
- Moves with "hold": keep holding the button from the first press. Hanma picks up his ball first when a move needs it.
- Next, Back: another move. List: tap any move to practice it. Show me: the program walks up if it has to and does the move once.
- Moves that need the rage gauge get it filled.
- For all other moves, "Correct!" means the command was entered in order and in time. It does not mean that the move hit.
- Left out: moves that need the opponent to attack, crouch, turn around, or lie down.
- "Change fighter" in the menu starts practice again.

## How it works

- **Game program:** N64Recomp turns the arcade's MIPS program into C. ReSho 64's runtime plays the part of the arcade board.
- **Warriors Rage's program:** `scripts/find_functions.py` finds its functions, and `port/translate2.sh` translates them. Its
  names start with `w2_`, so both games fit in one program.
- **Memory:** `port/packed.cpp` keeps Warriors Rage's program, textures, and art packed (176 MB in 72 MB).
- **Sound and controls:** `scripts/v53_translate.py` and `scripts/mcu_translate.py` turn those two chips' programs into C++.
  They run on the console, clock for clock like the originals.
- **3D:** `port/gpu3d*.cpp` turns each model into triangles once, then only sends where things are.
- **2D:** `port/gpu2d.cpp` keeps the pieces on screen in two shared textures. `port/art2d.cpp` packs 64 MB of art into about 23 MB.
- **Follow-up timing:** `port/follow_ups.h` was measured by trying each follow-up with many different waits in the two games.
- **Practice:** `port/practice.cpp` starts a two-player fight and holds player 2 still. `port/drills.cpp` builds the moves from the
  list and checks what you press. The addresses come from Sixty-Four Samurai's notes.
- **Checks:** a file named `test.txt` in `3ds/ss64` starts a fixed test fight (put a `2` in it for Warriors Rage). It compares memory and every sound sample with
  the PC version. `emu/` runs the real console program on a PC, with a stand-in for the graphics chip.

## Known differences from the arcade

- Shadows made of alternating dots are drawn as see-through gray, and the "mosaic" effect is not drawn.
- The picture is shrunk smoothly from 512x448 to 320x240.

## Thanks

[ReSho 64](https://github.com/QuietClubGames/ReSho64), Sixty-Four Samurai, [MAME](https://www.mamedev.org/),
[N64Recomp](https://github.com/N64Recomp/N64Recomp), and [devkitPro](https://devkitpro.org/) (libctru, citro3d, picasso).
Licenses are in [LICENSE.md](LICENSE.md).
