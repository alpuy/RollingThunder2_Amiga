# Rolling Thunder 2 (Namco System 2) → Amiga 1200: análisis

> Notas del análisis inicial. El plan de reubicar el programa principal se descartó: se ejecuta en `$0`. Ver README.md.

Estado: **solo análisis estático**. Todavía no hay ejecutable de Amiga ni pruebas en emulador.

## CPU
| | Maestro | Esclavo |
|---|---|---|
| Código trazado | 59.950 bytes | 4.774 bytes |
| Papel | lógica, objetos, entradas | fundidos de paleta, mapas de tiles, listas de sprites |
| RAM privada | `$100000-$10FFFF` | `$100000-$13FFFF` (misma dirección, otra RAM) |

- Ambos programas empiezan en `$000000`, así que en una sola CPU hay que reubicar al menos uno.
- Comunicación por RAM compartida en `$409000` y siguientes.
- Objetos: 128 ranuras de `$8A` bytes en `$1001B2`; bucle en `$4AC2`, tabla de tipos en `$6FA`.
- Estados: `movea.w T(a0),a0` + `jmp H(pc,a0.w)`. `T` es una dirección de ROM usada como
  desplazamiento de 16 bits: al reubicar la ROM esas instrucciones deben reescribirse (no basta sumar una base).

## Hardware que hay que sustituir
| Bloque | Dirección | Destino en Amiga |
|---|---|---|
| Interrupciones C148 | `$1C0000-$1FFFFF` | VBlank |
| Tiles C123, 6 capas de 8 bpp | `$400000`, `$420000` | dibujado chunky + conversión a planar |
| Paleta C116 | `$440000` | 256 colores AGA, con reducción de paleta |
| Sprites con zoom, 128 | `$C00000`, `$C40000` | dibujado chunky |
| ROZ | `$C80000`, `$CC0000` | dibujado chunky |
| RAM de doble puerto (mandos, sonido) | `$460000` | joystick/CIA, Paula |
| Protección | `$D00000-$D0000F` | responder `$13F` tras escribir `$13EC`; `$D00006` parece azar |
| EEPROM | `$180000` | RAM / archivo |

## Pendiente del trazado
Saltos sin resolver en el maestro: `$599E`, `$7CE2`, `$E344`, `$14CC8`; varios destinos marcados
`bad` (posible lectura más allá del final de una tabla).

Regenerar: `python3 -I tools/analyze.py` (requiere `capstone` y las ROM entrelazadas en `/home/user/rt2/work`).
