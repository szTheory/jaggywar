OUTPUT_FORMAT("elf32-m68k")
OUTPUT_ARCH(m68k)
ENTRY(_start)
SECTIONS
{
  . = 0x1000;
  .text : { KEEP(*(.text.start)) *(.text*) }
  /DISCARD/ : { *(.comment) *(.note*) }
}
