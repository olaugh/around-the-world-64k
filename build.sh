#!/usr/bin/env bash
# Build ATW.EXE from source: build/ATW.EXE.
# Needs Open Watcom 2 (wcc386, wlink and its PMODE/W stub), NASM and Python 3.
#   WATCOM=/path/to/open-watcom ./build.sh
set -euo pipefail
cd "$(dirname "$0")"
: "${WATCOM:?set WATCOM to an Open Watcom 2 installation}"
for d in armo64 bino64 binl64 binl binnt64 binnt; do [[ -x $WATCOM/$d/wcc386 || -x $WATCOM/$d/wcc386.exe ]] && { export PATH="$WATCOM/$d:$PATH"; break; }; done
export INCLUDE="$WATCOM/h"
root=$PWD
mkdir -p build && cd build
objs=(file front.obj)
# the picture
for unit in chyron dance fig lampprog pal rast scene show stage vmath; do
    wcc386 -q -bt=dos -mf -6r -fp6 -fpi87 -os -om -s -zp1 -w3 -dATW_ASM "$root/visuals/src/$unit.c" -fo="$unit.obj"
done
nasm -f obj "$root/visuals/dos/rt.asm" -o rt.obj
nasm -f obj "$root/visuals/dos/spans.asm" -o spans.obj
for unit in chyron dance fig lampprog pal rast rt scene show spans stage vmath; do objs+=(file "$unit.obj"); done
# the music and the player
nasm -f obj "$root/visuals/music/front.asm" -o front.obj
wcc386 -q -bt=dos -mf -6r -fp6 -fpi87 -os -om -s -zp4 -w3 "$root/visuals/music/synth.c" -fo=synth.obj
objs+=(file synth.obj)
# linked flat at two bases, packed, and put behind the loader
wlink option quiet format raw bin option nodefaultlibs option map=flat0.map name flat0.bin "${objs[@]}"
wlink option quiet format raw bin option nodefaultlibs option offset=0x1000000 name flat1.bin "${objs[@]}"
python3 "$root/visuals/pack/pack.py" flat0.bin flat1.bin 1000000 flat0.map
nasm -f obj "$root/visuals/pack/loader.asm" -o loader.obj
wcc386 -q -bt=dos -mf -6r -os -s -zp1 -w3 "$root/visuals/pack/unlzma.c" -fo=unlzma.obj
wlink option quiet system dos32a option stub="$WATCOM/binw/pmodew.exe" option nodefaultlibs option start=_cstart_ name ATW.EXE file loader.obj file unlzma.obj
python3 -c "
import os; n=os.path.getsize('ATW.EXE'); print('build/ATW.EXE: %d bytes, %d %s 65536' % (n, abs(65536-n), 'under' if n<=65536 else 'OVER'))"
