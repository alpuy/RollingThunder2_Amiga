# Rolling Thunder 2 (Namco System 2) para Amiga 1200

Port que ejecuta el código 68000 original del arcade y sustituye vídeo, controles y temporización por rutinas de Amiga.
No incluye la ROM del juego ni el Kickstart: hay que aportarlos.

**Requisitos:** A1200 (AGA) con 2 MB de chip y 8 MB de fast en `$200000-$9FFFFF`, Kickstart 3.x. El sistema solo puede ocupar los primeros 1,25 MB de fast (`$200000-$33FFFF`).

## Compilar

1. `make ROMDIR=/ruta/a/rthun2`
2. `tools/sound.sh /ruta/a/rthun2 /carpeta/de/trabajo /ruta/a/ymfm` (una sola vez, unos 10 minutos): genera `build/sound1-4.bin`.
   Necesita MAME (`MAMEROMS` = su carpeta de ROM) y el código de [ymfm](https://github.com/aaronsgiles/ymfm).
3. `make disk ...`, como se explica a continuación.

`make disk ROMDIR=/ruta/a/rthun2 VASM=/ruta/a/vasmm68k_mot` crea `build/disk`, un directorio arrancable (necesita
binutils/gcc `m68k-linux-gnu`, Python 3 con `capstone` y `numpy`). En FS-UAE: `amiga_model = A1200`, `chip_memory = 2048`,
`fast_memory = 8192`, `hard_drive_0 = build/disk`. Los datos generados contienen gráficos y código del juego: no distribuirlos.

## Controles

Joystick en el puerto 2 (segundo jugador en el 1) o teclado: cursores, Ctrl/Z disparo, Alt/X salto, 5 moneda, 1/2 inicio.

## Dibujado

- `src/native.c`, fases: doble playfield de 4+4 planos con scroll por hardware; el copper da 15+15 colores a cada banda
  de 16 líneas; personajes con 4 parejas de sprites de 64 píxeles; marcador, objetos con zoom y camión con el blitter.
- `src/engine.c`, intro, título y escenas con rotación o zoom de plano: dibujado por CPU a 256 colores.

## Sonido

El 6809, el YM2151 y el C140 no se emulan. `tools/snd.sh` registra en MAME qué hace el programa de sonido con cada comando,
`tools/sndconv.py` lo convierte en secuencias a 60 Hz con las cuatro notas más fuertes de cada momento, y `src/sound.c` las toca
en los 4 canales de Paula leyendo las muestras de fast RAM. Los efectos quitan un canal (2 o 3) a la música mientras suenan.
`tools/sndcheck.py` compara el resultado con una grabación de MAME.

## Estado

- Probado: intro, título, demo y fase 1. Resto de fases sin probar.
- Música y efectos: todos convertidos. Comprobados en FS-UAE solo los del principio de la fase 1.
- Pruebas: `tools/bench.sh` (banco en PC con Musashi), `tools/play.sh` (FS-UAE), `make DEF=-DMETER` + `tools/meter.py` (velocidad).
