#!/bin/sh
# usage: snd.sh OUTDIR FRAMES group:slot:code ... ; logs (and .wav) of each sound command, 4 at a time
T=$(cd "$(dirname "$0")" && pwd); O=$1; export SND_END=$2; shift 2; mkdir -p $O; cd ${RT2:-/home/user/rt2}
for c in "$@"; do echo $c; done | xargs -P4 -I{} sh -c 'n=$(echo {} | tr : _); mkdir -p '$O'/x_$n; SND_CMD={} SND_OUT='$O'/$n.log SDL_VIDEODRIVER=dummy timeout -k 2 ${LIMIT:-50} /usr/games/mame rthun2 -rompath ${MAMEROMS:-roms} -video none -sound none '"${WAV:+-wavwrite $O/\$n.wav}"' -seconds_to_run 9999 -nothrottle -skip_gameinfo -nvram_directory '$O'/x_$n -cfg_directory '$O'/x_$n -autoboot_script '"$T"'/snd.lua -autoboot_delay 0 2>&1 | head -c 20000 >'$O'/$n.out'
