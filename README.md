# Around the World · a 64K intro for MS-DOS

One DOS program, `ATW.EXE`, 63,350 bytes. The picture and the music are both made by the code in it; no recording and no video is stored in the file or in this repository.

[![The intro running in DOSBox-X: click for the full capture with sound](preview.gif)](atw-dosbox.mp4)

**[Watch the full capture with sound](atw-dosbox.mp4)** (4 min 16 s). It is a recording from DOSBox-X: the directory listing, the intro from start to finish with the sound it plays through the emulated Sound Blaster 16, and the prompt again. The picture above is a silent excerpt.

## Running it

A Pentium-class PC with VGA, 16 MB and a Sound Blaster 16 at port 220, IRQ 7, high DMA 5, or DOSBox / DOSBox-X set up the same way:

    ATW.EXE

Esc stops it. It has only been run in DOSBox-X.

## Building it

Needs [Open Watcom 2](https://github.com/open-watcom/open-watcom-v2), [NASM](https://www.nasm.us) and Python 3.

    WATCOM=/path/to/open-watcom ./build.sh

writes `build/ATW.EXE` and prints its size. With the tools used here it comes out byte for byte the same as the `ATW.EXE` in this repository.

## What is where

| | |
|---|---|
| `visuals/src/` | the picture: software renderer, stage, dancers, choreography, lamp wall, credits (C89) |
| `visuals/dos/` | inner loops and the small runtime in assembly |
| `visuals/music/` | the synth, the player that drives the Sound Blaster and takes the picture's clock from it, and `events.h`, the score as compiled event data |
| `score/vocoder.c` | the decoder for the robot voice |
| `visuals/pack/` | the packer and the unpacking loader |

`events.h` is generated; the authoring scripts that produce it are not in this repository.
