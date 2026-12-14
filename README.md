# Z-Pong 3D

![Z-Pong 3D](docs/screenshot.png)

Z-Pong started in 2001 as a Pong clone written in five hours on SDL 1.2
("a never ending project with a very ugly source code", as the old README
said). This is the 2026 version: the same game and the same hand-made art,
rebuilt in 3D on SDL3.

It is free software under the GPL v2, see `COPYING`. Take it, change it,
fork it.

Made by Ferhat Ziba: [ferhatziba.com](https://ferhatziba.com)

## What is in it

- One player against the computer (easy / normal / hard) or two players on
  one keyboard. First to 7 wins.
- A 3D table with three cameras: side, chase (behind your paddle) and top
  (looks like the 2001 game).
- Lit paddles and ball, shadows, reflections on the table, ball trail,
  sparks, screen shake, and synthesised sound effects.
- Runs in a resizable window or fullscreen at any resolution.
- The original 2001 pictures are still there: the background is now the
  table top, the paddle picture wraps the paddles, the old bitmap font does
  all the text and the ball is the menu cursor again.

## Keys

| Key | Does |
| --- | --- |
| `W` / `S` | player 1 (in a one player game the arrow keys work too) |
| `Up` / `Down` | player 2 |
| `A` `D`, `Left` `Right` | same as up / down, handy with the chase camera |
| `C` | next camera |
| `P` | pause |
| `F` or `F11` | fullscreen |
| `M` | sound on / off |
| `Esc` | back to the menu, quit from the menu |

## Build

You need a C compiler and **SDL 3.4 or newer** (3.4 is the first version
that loads PNG files without SDL_image). Nothing else.

macOS / Linux, quick way:

    brew install sdl3 pkg-config        # or your distribution's SDL3 dev package
    make run

Any platform, with CMake:

    cmake -S . -B build
    cmake --build build
    ./build/zpong

`make test` (or `ctest` in the CMake build folder) plays a few hundred games
without a window and checks the rules, the collision handling and that the
three computer levels are really ordered by strength.

## How the 3D works

There is no OpenGL, no shaders and no depth buffer. `src/r3d.c` projects
everything on the CPU and hands plain triangles to `SDL_RenderGeometry`, so
the game runs on whatever SDL3's 2D renderer runs on (Metal, Direct3D,
Vulkan, OpenGL, software). The scene is drawn back to front, every solid is
convex with its back faces culled, and reflections are the same solids drawn
again mirrored under the table. Edges are smoothed by drawing at twice the
window size and scaling down.

| File | What |
| --- | --- |
| `src/game.c` | the rules: paddles, ball, scoring, computer player. No SDL video in here. |
| `src/r3d.c` | camera, projection, lit boxes and spheres, clipping |
| `src/main.c` | window, input, menu, cameras, effects, HUD |
| `src/text.c` | the bitmap font |
| `src/audio.c` | beeps made at run time |
| `tools/convert_assets.py` | turns the 2001 PCX/BMP art in `legacy/Data` into `assets/*.png` |
| `legacy/` | the untouched 2001 source and art, for the record |

To change the look, edit the PNG files in `assets/` (or the originals in
`legacy/Data` and run the converter again).

For screenshots without a window:

    ./build/zpong --shot shot.png --state play --cam 1 --autoplay --frames 300

`./build/zpong --help` lists the other options.

## The 2001 wish list

- [x] Code clean up
- [x] Points shown on the screen (they used to go to `stdout.txt`)
- [x] Better AI
- [x] Better gameplay
- [x] Rename files
- [ ] Play pong over network
- [ ] Easy skin loading and a config file for skins
