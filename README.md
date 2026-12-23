# Rolling Thunder 2 (Namco System 2) para Amiga 1200

Port que ejecuta el código 68000 original del arcade y sustituye vídeo, controles y temporización por rutinas de Amiga.
No incluye la ROM del juego ni el Kickstart: hay que aportarlos.

**Requisitos:** A1200 (AGA) con 2 MB de chip y 8 MB de fast en `$200000-$9FFFFF`, Kickstart 3.x.

## Compilar

`make disk ROMDIR=/ruta/a/rthun2 VASM=/ruta/a/vasmm68k_mot` crea `build/disk`, un directorio arrancable (necesita
binutils/gcc `m68k-linux-gnu`, Python 3 con `capstone` y `numpy`). En FS-UAE: `amiga_model = A1200`, `chip_memory = 2048`,
`fast_memory = 8192`, `hard_drive_0 = build/disk`. Los datos generados contienen gráficos y código del juego: no distribuirlos.

## Controles

Joystick en el puerto 2 (segundo jugador en el 1) o teclado: cursores, Ctrl/Z disparo, Alt/X salto, 5 moneda, 1/2 inicio.

## Dibujado

- `src/native.c`, fases: doble playfield de 4+4 planos con scroll por hardware; el copper da 15+15 colores a cada banda
  de 16 líneas; personajes con 4 parejas de sprites de 64 píxeles; marcador, objetos con zoom y camión con el blitter.
- `src/engine.c`, intro, título y escenas con rotación o zoom de plano: dibujado por CPU a 256 colores.

## Estado

- Probado: intro, título, demo y fase 1. Resto de fases sin probar.
- Sin sonido.
- Pruebas: `tools/bench.sh` (banco en PC con Musashi), `tools/play.sh` (FS-UAE), `make DEF=-DMETER` + `tools/meter.py` (velocidad).
