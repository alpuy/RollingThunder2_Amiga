# Rolling Thunder 2 (Namco System 2) para Amiga 1200

Port que ejecuta el código 68000 original del arcade y sustituye vídeo, controles y temporización por rutinas de Amiga.
No incluye la ROM del juego ni el Kickstart: hay que aportarlos.

**Requisitos:** A1200 (AGA) con 2 MB de chip y 8 MB de fast seguidos, en cualquier dirección (Zorro II, Zorro III o tarjeta
aceleradora), Kickstart 3.x. De esos 8 MB, 6,75 tienen que estar libres. CPU 68020 o 68030; no hace falta MMU ni se usa. 68040: funciona en
FS-UAE, también a toda velocidad con JIT; en una PiStorm32 real arranca, pero con fallos gráficos aún sin explicar. 68060 no: se
para al arrancar, porque el juego usa `movep`.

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
El disparo es el botón 1 y el salto el botón 2: con uno solo, el botón dispara y también salta si se pulsa a la vez que
arriba (subir de piso), diagonal arriba (salto adelante) o diagonal abajo (bajar de piso); abajo + botón es disparo agachado. En
cuanto se usa el segundo botón, ese puerto pasa al modo de dos. Moneda e inicio, siempre con el teclado. Los dos puertos están probados en FS-UAE con joystick emulado, no con uno real.

## Cargador

`src/loader.asm` busca los 8 MB en la lista de memoria del sistema, carga ahí los ficheros y suma la distancia a `$200000` a cada
dirección de `reloc.bin`. Esa lista la hace `tools/build.py`: las del motor salen del enlazador (todo lo que usa el símbolo `FB`) y las
del juego, de sus instrucciones y tablas. Para probarla, `FBASE=40080000` en el banco pone la RAM en esa dirección y avisa
(`OLD ADDRESS`) de cualquier acceso a la antigua.

Desde el Workbench: copiar el contenido de `build/disk`, menos la carpeta `s`, a un cajón y doble clic en `rthun2`. El icono
(`tools/icon.py`, dibujo propio) va con el programa. El cargador trabaja entonces en el directorio del icono y, si algo falla, lo
dice en una ventana y vuelve al Workbench. Desde el Shell: `cd` a la carpeta y `rthun2`. Una vez en marcha, no se vuelve al sistema.

## Dibujado

- `src/native.c`, fases: doble playfield de 4+4 planos con scroll por hardware; el copper da 15+15 colores a cada banda
  de 16 líneas; personajes con 4 parejas de sprites de 64 píxeles; marcador, objetos con zoom y camión con el blitter.
  Las capas con otra velocidad de scroll y la capa fija del fondo se funden con el blitter en el playfield trasero, trayendo
  en cada trozo solo las capas que se ven (`merge_back`; `make DEF="-DCHECK -Os"` lo compara en el banco con el método simple). Los blits
  van en una cola por interrupción (`blit`, y `int3` en `src/start.S`), así la CPU sigue trabajando mientras tanto.
  El scroll vertical también es por hardware y exacto a la línea: cada playfield es un anillo de 256 líneas y al subir o bajar solo
  se dibujan las filas nuevas. Las paletas de los dos playfields van por separado, cada una con su propia posición, y el copper las
  cambia en la línea que toque (`native_copper`). Si el playfield trasero se mueve sobre una capa fija, usa una sola paleta (`flat`).
  El camión se guarda convertido en una lámina continua (`sheet_*`): copia directa donde es macizo y con máscara en los bordes.
  Triple búfer: una imagen en pantalla, otra terminada en espera y otra dibujándose, así no se espera al barrido.
  Pantalla a 50 Hz (PAL) y juego a sus 60 pasos por segundo, contados por un temporizador del CIA-B (`int6`); así una de cada cinco
  imágenes avanza dos pasos. Teclas (`display_keys`): F1, todas las imágenes que se pueda
  (al arrancar); F2, ritmo estable, una imagen cada dos refrescos (25 por segundo, 30 a 60 Hz); F3, pantalla a 50 Hz; F4, a 60 Hz,
  donde cada refresco es un paso del juego. `make DEF="-DHZ60 -DSTEADY"` arranca directamente así.
  Las grandes explosiones, que en el arcade tapan la pantalla un cuadro sí y otro no, se hacen mezclando las paletas a la mitad.
  Prioridades, como en la placa: entre los objetos gana el último de la lista, y después una capa los tapa si su prioridad es mayor.
  Como los sprites por hardware van delante de todo, se les recorta lo que quede detrás de casillas, marcador, camión u otros
  objetos (`behind`, `over`). Cuando el plano de rotación va al fondo (sala de control de la fase 4) hace de capa 0 (`plane_map`).
- `src/engine.c`, intro, título y escenas con rotación o zoom de plano: dibujado por CPU a 256 colores.

- `src/start.S`, tres bucles del programa original reescritos con el mismo resultado, porque gastaban una quinta parte del 68020 a
  14 MHz: copia de dibujos al mapa del plano (`hook_roz`), recorrido de los 128 objetos (`hook_objects`) y de la lista de sprites
  (`hook_sprites`).

- Colores (`choose` en `src/native.c`): cambiar los 15 de una franja obliga a redibujarla entera, así que los nuevos solo se usan
  si mejoran el error total más de un 25 % o si alguno de los actuales queda claramente mal (`GAIN`, `MOK`, `WOK`).
  El juego cambia colores sin avisar al motor (al perder una vida), así que cada imagen se repasa alguna franja (`stale`).
- Plano que no sigue al mapa en vertical (ascensor de la fase 7): cruza las franjas de color todo el tiempo, así que se le eligen
  8 colores (`NFIX`, `plane_moves`) que ocupan el mismo sitio en todas y lo ya convertido vale en cualquiera.
- Peleas: las posturas nuevas se convierten de 4 en 4 píxeles (`hw_strip`), las piezas que no se pisan se juntan sin leer lo que
  hay debajo (`compose_or`), un bloque recortado que no cambia no se rehace (suma en `hw_sprites`), los recortes del decorado fijo
  se guardan entre imágenes (`cut_find`) y los objetos con zoom usan `zoom_row`.

## Sonido

El 6809, el YM2151 y el C140 no se emulan. `tools/snd.sh` registra en MAME qué hace el programa de sonido con cada comando,
`tools/sndconv.py` lo convierte en secuencias a 60 Hz con las cuatro notas más fuertes de cada momento, y `src/sound.c` las toca
en los 4 canales de Paula leyendo las muestras de fast RAM. Los efectos quitan un canal (2 o 3) a la música mientras suenan.
`tools/sndcheck.py` compara el resultado con una grabación de MAME.

## Estado

- Las 8 fases arrancan, se dibujan con el motor nativo y terminan: en el banco se ha visto el final de cada una, el paso a la
  siguiente, los jefes y el final del juego con los créditos. Es con ayudas (vida infinita, arranque cerca de la salida; en la 7 y
  en parte de las otras, sin enemigos vivos): nadie ha jugado una partida entera de principio a fin.
- Parones: una capa del mapa que se vacía, reaparece junto a otra o cambia de orden sin verse ya no obliga a dibujar la pantalla entera.
  Quedan algunos de medio segundo al reaparecer tras perder una vida y cuando entra el fondo fijo de la fase 4 (68020 a 14 MHz).
- Probado y descartado porque no ganaba nada: limitar las casillas animadas por imagen (el trabajo solo se aplaza) y conservar los
  colores de los personajes al elegirlos de nuevo. Las posturas nuevas son un 5 % del tiempo de las imágenes lentas.
- Velocidad en FS-UAE con fast RAM, 9 lecturas por fase andando y disparando. "Dibujados" son los cuadros que se ven por segundo
  (la pantalla va a 50, el arcade a 60); la lógica va aparte, porque el motor se salta dibujos para no frenar el juego:

  | CPU | Dibujados/s, media (mín-máx) | Pasos de lógica/s, media (mín) |
  |---|---|---|
  | 68020 a 14 MHz | 32 (7-50) | 58 (35) |
  | 68030 a ~30 MHz | 45 (23-50) | 60 (57) |

  Ascensor de la fase 7 con el 030 (no entra en la tabla): de unos 11 a 16-18 dibujados/s mientras sube.
  Lo más lento es el camión de la fase 1: en los peores momentos, 6-8 con el 020. FS-UAE no modela la caché de datos del 030.
  Opciones: `tools/play.sh KICK SALIDA --uae_cpu_model=68030 --uae_cpu_multiplier=0 --uae_cpu_frequency=27000000` (el emulador
  redondea: medido con un bucle de registros, son 30,7 MHz).
- Ritmo estable (F2) en el banco con el 030, parte del tiempo clavada a 25: fases 1, 5 y 8 100 %, fase 2 96-98 %, puertas de la 4 85 %,
  ascensor de la 7 84 %; el resto son imágenes que tardan más de dos refrescos. Con el 020, 52-75 %.
- El cargador se ha probado en FS-UAE con la fast RAM en `$200000`, `$08000000` y `$40000000`, no en una tarjeta real.
- Música y efectos: todos convertidos. Comprobados en FS-UAE solo los del principio de la fase 1.
- Pruebas: `tools/bench.sh` (banco en PC con Musashi), `tools/play.sh` (FS-UAE), `make DEF=-DMETER` + `tools/meter.py` (velocidad).
- Fases sueltas: `make disk DEF="-DSTAGE=4 -DCHECKP=1"` arranca en la fase 5, segundo punto de control (`STAGE` 0-7); borrar antes
  `build/engine.elf`. En el banco, `tools/stages.sh SALIDA CUADROS PASO "fase:punto ..."`; `THEN=236000` mide como a 14 MHz.
- Ayudas del banco (variables de entorno, en `harness/harness.c`): `GOD=1`, `XPOS`/`YPOS` (punto de arranque; altura = suelo + 32),
  `RNDKEYS=semilla` con `TARGET=x` (piloto aleatorio), `CLEARAT=cuadro` y `EXITY=y` (dar la salida por despejada),
  `PTRLOG=fichero` (punteros que lee el juego), `RAMDUMP=2` (volcado de toda la memoria).
