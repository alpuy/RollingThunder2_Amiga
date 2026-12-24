ENTRY(_start)
FB = 0;
SECTIONS { . = 0x910000;
 .text : { *(.start) *(.text*) *(.rodata*) *(.data*) }
 ASSERT(. <= 0x920000, "engine too big")
 . = 0x420800;
 .bss : { __bss = .; *(.bss*) *(COMMON) . = ALIGN(16); __ebss = .; }
 ASSERT(. <= 0x42a000, "engine data too big") }
