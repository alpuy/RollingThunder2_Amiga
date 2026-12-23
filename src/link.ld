ENTRY(_start)
SECTIONS { . = 0x910000;
 .text : { *(.start) *(.text*) *(.rodata*) *(.data*) }
 . = ALIGN(16);
 .bss : { __bss = .; *(.bss*) *(COMMON) . = ALIGN(16); __ebss = .; }
 ASSERT(. <= 0x91f000, "engine too big") }
