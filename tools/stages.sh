#!/bin/sh
# stages.sh OUT FRAMES STEP "stage:checkpoint ..." [cycles]: plays each from its checkpoint on the bench (4 at a time), walking right and firing
O=$1; F=$2; N=$3; L=$4; C=${5:-3000000}
K="300-310/40/8:5,340-350/40/8:1,440-450/40/8:1,560-9000/200/150:4e,560-9000/22/3:63,560-9000/170/3:64"
for x in $L; do echo "${x%:*} ${x#*:}"; done | xargs -P4 -n2 sh -c 'd='$O'/s$0c$1; mkdir -p $d; STAGE=$0 CHECKP=$1 STAGEAT=${AT:-0} PROF=1 timeout ${TMO:-50} build/harness build $d '"$F $N $C"' '"'${KEYS:-$K}'"' >$d/log 2>&1'
