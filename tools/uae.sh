#!/bin/sh
# AUDIO=file.wav records the sound. FAST=0: no Zorro II RAM.
# uae.sh KICKSTART OUTDIR SECONDS [extra fs-uae options] : boots the build and takes a screenshot every 5 s
K=$1; O=$2; T=$3; shift 3; mkdir -p $O; D=${DISK:-$(cd "$(dirname "$0")/.." && pwd)/build/disk}
Xvfb ${DISP:-:77} -screen 0 800x600x24 >/dev/null 2>&1 & X=$!; sleep 1
if [ -n "$AUDIO" ]; then printf '[general]\ndrivers=wave\nfrequency=44100\n[wave]\nfile=%s\n' "$AUDIO" > $O/alsoft.conf; export ALSOFT_CONF=$O/alsoft.conf; fi
DISPLAY=${DISP:-:77} SDL_AUDIODRIVER=dummy fs-uae --amiga-model=A1200 --kickstart-file=$K --chip-memory=2048 --fast-memory=${FAST:-8192} \
 --hard-drive-0=$D --hard-drive-0-label=RT2 --window-width=720 --window-height=568 --video-sync=0 --base-dir=$O/base --stdout "$@" > $O/log 2>&1 & U=$!
i=0; while [ $i -lt $T ]; do sleep 5; i=$((i+5)); DISPLAY=${DISP:-:77} import -window root $O/$(printf %03d $i).png 2>/dev/null; done
kill $U $X; wait 2>/dev/null
