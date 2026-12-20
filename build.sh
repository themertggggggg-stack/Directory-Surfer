#!/bin/bash
# Build Directory Surfer in Ubuntu WSL (run from this folder)
TC=$HOME/arosbuilds/toolchain-core-x86_64/x86_64-aros-gcc
D=$HOME/arosbuilds/core-pc-x86_64/bin/pc-x86_64/AROS/Development
FLAGS="-std=gnu99 -O2 -Wall -Wno-pointer-sign -Wno-unused -Wno-misleading-indentation -B$D/lib/ -I. -I$D/include -I$D/include/aros/stdc -I$D/include/aros/posixc"
cd "$(dirname "$0")"
mkdir -p obj
sed -i 's/\r$//' *.c *.h 2>/dev/null
fail=0
for f in ui gfx_soft gfx_aros fs_aros wallcol settings_zune proginfo_zune arc_zune tools_zune imgdec hash main_aros arc; do
  if ! $TC $FLAGS -c $f.c -o obj/$f.o 2>obj/$f.err; then echo "FAILED: $f.c"; cat obj/$f.err; fail=1; fi
done
[ $fail = 1 ] && { echo "Compile errors above."; exit 1; }
for L in "-lm -lmui" "-lm -licon -ldiskfont -lkeymap -lmui" "-lmui"; do
  if $TC $FLAGS obj/*.o $L -o DirectorySurfer 2>obj/link.err; then echo "OK -> DirectorySurfer (libs: $L)"; exit 0; fi
done
echo "LINK FAILED:"; cat obj/link.err; exit 1
