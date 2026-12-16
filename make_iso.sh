#!/bin/bash
# Builds Directory Surfer and makes the install ISO next to this drawer (and copies it to $SANPOS_ISO_DIR, default your home).   Usage: bash make_iso.sh [isoname]
cd "$(dirname "$0")"
sed -i 's/\r$//' *.c *.h *.sh InstallSurfer 2>/dev/null
bash build.sh || exit 1
T=$(date +%H%M%S)
N=${1:-SanpOS_Surfer_$T}
rm -rf ../surfer_out && mkdir ../surfer_out
cp DirectorySurfer DirectorySurfer.info InstallSurfer README.txt ../surfer_out/
genisoimage -quiet -V SURFER$T -J -R -o ../$N.iso ../surfer_out || exit 1
D=${SANPOS_ISO_DIR:-$HOME}; [ -d "$D" ] && cp ../$N.iso "$D/$N.iso" && echo "ISO copied to $D: $N.iso   volume SURFER$T" || echo "ISO: $N.iso (next to the surfer drawer)"
echo "On SanpOS: open the ISO drawer in a Shell and run  Execute InstallSurfer"
