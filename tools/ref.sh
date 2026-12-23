#!/bin/sh
# usage: ref.sh outdir ; env REF_STEP REF_END ...
cd /home/user/rt2; mkdir -p "$1"; REF_OUT="$1"; export REF_OUT
SDL_VIDEODRIVER=dummy exec timeout 110 /usr/games/mame rthun2 -rompath roms -video none -sound none -seconds_to_run 9999 -nothrottle -skip_gameinfo -snapshot_directory "$1" -snapname %i -nvram_directory "$1/nv" -cfg_directory "$1/cfg" -autoboot_script /home/user/rollingthunder2_amiga/tools/ref.lua -autoboot_delay 0
