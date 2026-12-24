# make ROMDIR=/path/to/rthun2 -> build/{engine,low,assets}.bin
ROMDIR ?= /home/user/rt2/rom
X = m68k-linux-gnu-
CF = -m68020 -msoft-float -O2 -fomit-frame-pointer -ffreestanding -fno-pic -fno-builtin -fno-strict-aliasing -fno-tree-loop-distribute-patterns -w
all: build/low.bin
build/engine.elf: src/start.S src/engine.c src/c2p.S src/native.c src/sound.c src/link.ld src/settings.bin
	mkdir -p build
	$(X)gcc $(CF) $(DEF) -c src/engine.c -o build/engine.o
	$(X)gcc -m68020 -Isrc -Wa,-Isrc -c src/start.S -o build/start.o
	$(X)gcc -m68020 -c src/c2p.S -o build/c2p.o
	$(X)ld -q -T src/link.ld build/start.o build/engine.o build/c2p.o -o $@
	$(X)objcopy -O binary -j .text $@ build/engine.bin
	$(X)nm $@ > build/engine.sym
build/low.bin: build/engine.elf tools/build.py
	python3 -I tools/build.py $(ROMDIR) build
clean:
	rm -rf build
VASM ?= /home/user/rt2/vasm/vasmm68k_mot
disk: build/low.bin src/loader.asm
	mkdir -p build/disk/s
	$(VASM) -quiet -Fhunkexe -nosym -o build/disk/rthun2 src/loader.asm
	cp build/assets.bin build/reloc.bin build/engine.bin build/low.bin build/sound?.bin build/disk/
	python3 -I tools/icon.py build/disk/rthun2.info
	echo rthun2 > build/disk/s/startup-sequence
