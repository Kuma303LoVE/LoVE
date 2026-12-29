/* the bench's ELF (fm1cost.sh): one after the other in fm1sim's memory */
ENTRY(bench_start)
SECTIONS
{
  . = 0x10000;
  .text : { *(.text .text.* .hot* .entry* .xtext* .stubc*) }
  . = ALIGN(16);
  .rodata : { *(.rodata .rodata.* .xrodata*) }
  . = ALIGN(16);
  .data : { *(.data .data.*) }
  . = ALIGN(16);
  .bss (NOLOAD) : { *(.bss .bss.* COMMON .lowbss* .bootbss* .noinit*) }
  /DISCARD/ : { *(.comment .note* .eh_frame*) }
}
