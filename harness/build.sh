#!/bin/sh
# builds the PC test bench against a Musashi checkout: build.sh MUSASHI_DIR
M=$1; mkdir -p build
F="-O2 -w -I$M -DM68K_INSTRUCTION_HOOK=1"
[ -f build/m68kcpu.o ] || { gcc $F -c $M/m68kcpu.c -o build/m68kcpu.o & gcc $F -c $M/m68kops.c -o build/m68kops.o & gcc $F -c $M/m68kdasm.c -o build/m68kdasm.o & wait; }
gcc $F harness/harness.c build/m68kcpu.o build/m68kops.o build/m68kdasm.o $M/softfloat/*.o -lm -o build/harness
