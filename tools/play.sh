#!/bin/sh
# play.sh KICKSTART OUTDIR [fs-uae options] : boots, inserts a coin, starts, walks right shooting; screenshots
K=$1; O=$2; shift 2; mkdir -p $O; D=$(cd "$(dirname "$0")" && pwd)
$D/uae.sh $K $O 50 "$@" & P=$!; export DISPLAY=${DISP:-:77}; sleep 13
k(){ xdotool keydown $1; sleep $2; xdotool keyup $1; sleep .5; }
k 5 1; k 1 1; sleep 3; k 1 1; sleep 6; xdotool keydown Right
for i in 1 2 3 4 5 6 7 8 9; do xdotool keydown Control_L; sleep .3; import -window root $O/f$i.png; xdotool keyup Control_L; sleep 1.5; done
xdotool keyup Right; wait $P
montage $O/f[1-9].png -tile 3x -geometry 720x+2+2 $O/m.jpg
