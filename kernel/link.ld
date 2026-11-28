ENTRY(_start)
SECTIONS {
 . = 0x100000;
 .text : { *(.entry) *(.text*) }
 .rodata : { *(.rodata*) }
 .data : { *(.data*) }
 .bss ALIGN(4096) (NOLOAD) : { bstart = .; *(.bss*) *(COMMON) . = ALIGN(4096); bend = .; }
 /DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
