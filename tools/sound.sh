#!/bin/sh
# sound.sh ROMDIR WORKDIR YMFMDIR : builds build/sound1-4.bin. Captures what the arcade sound CPU does (MAME; env MAMEROMS = its
# rom path, containing rthun2.zip or rthun2/ and namcoc65) and converts it. About 10 minutes; logs already in WORKDIR are reused.
set -e; export RT2=$2 MAMEROMS=${MAMEROMS:-$1}
R=$(cd "$1" && pwd); mkdir -p "$2/b00" "$2/b80"; W=$(cd "$2" && pwd); Y=$(cd "$3" && pwd); H=$(cd "$(dirname "$0")" && pwd); B=$H/../build
[ -f $B/slave.bin ] || { echo "run make first"; exit 1; }
g++ -O2 -std=c++17 -I$Y/src -o $W/ymrender $H/ymrender.cpp $Y/src/ymfm_opm.cpp
LIST=$(python3 -I -c "
import sys;sys.path.insert(0,'$H')
from sndconv import commands
print(' '.join('%x:%x:%x'%c for c in commands('$B/slave.bin')))")
for bank in 0 80; do
  D=$W/b$(printf %02d $bank); fx=; mus=
  for c in $LIST; do
    [ -s $D/$(echo $c | tr : _).log ] && continue
    case $c in 400:0:*|200:7:*) mus="$mus $c";; *) fx="$fx $c";; esac
  done
  [ -n "$fx" ] && SND_BANK=$bank $H/snd.sh $D 900 $fx
  [ -n "$mus" ] && LIMIT=300 SND_BANK=$bank $H/snd.sh $D 26000 $mus
done
python3 $H/sndconv.py $R $B $W/ymrender $W/b00 $W/b80
