#!/bin/sh
# bench.sh OUTDIR FRAMES STEP CYCLES [KEYS] : build, run the PC bench, compare with the reference renderer
O=$1; mkdir -p "$O"; make > "$O/make.log" 2>&1 || { grep -iE 'error|undefined|Assert' "$O/make.log"; exit 1; }
harness/build.sh ${MUSASHI:-/home/user/rt2/musashi} || exit 1
PROF=${PROF-1} timeout 55 build/harness build "$O" $2 $3 $4 "$5" > "$O/log" 2>&1; cut -c1-${W:-420} "$O/log" | head -${N:-60}; python3 tools/cmp.py "$O" 4 | sed 's/clip.*//'
