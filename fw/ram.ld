/* SPDX-License-Identifier: GPL-3.0-only
 * The firmware in RAM: code, data and .bss from 0x01C30000, where m-bootloader puts a RAM app (SPEC 11.8), plus the
 * RAM below it that m-bootloader used before it started us (its stage-2 and loader slots, SPEC 11.8): the firmware
 * never returns to it, so it is ours. .lowbss (the sequencer's patterns) is cleared by whoever uses it.
 * .bootbss: m-bootloader's own RAM (SPEC 11.8: from 0x01C02000, its code, data and stack while it runs). It called
 * us on that stack, and the firmware never returns: once app_main runs on our stack, nothing there is used again.
 * Only buffers whose contents are written before they are read go there: the project's bytes for a save or a
 * load, the audio halves and mix buses (written each block), the screen's tile (drawn whole each time).
 * The LXR engine's wavetables and transients (100 KB) are read from the flash window: PULSE is silent while a save has
 * it off. */
ENTRY(_start)
MEMORY {
  boot (rw)  : ORIGIN = 0x01C02000, LENGTH = 0x9000
  low  (rw)  : ORIGIN = 0x01C0B000, LENGTH = 0x25000
  slot (rwx) : ORIGIN = 0x01C30000, LENGTH = 0x4FD80
  xip  (rx)  : ORIGIN = 0x02000600, LENGTH = 0x6B900   /* the flash window: the area from 0x600 (to SMP_BANK_AT; tools/mkfw.py checks the whole) */
}
SECTIONS {
  /* the interface's code and its tables, run and read from the flash window: never while a save has the
   * window off (fw/main.c). The image: the stub at 0x120, this at 0x600, then the RAM image (fw/xip.ld) */
  .xtext : {
    */ui.o(.text* .rodata*) */gfx.o(.text* .rodata*) */fonts.o(.text* .rodata*) */presets.o(.text* .rodata*)
    */preset_data.o(.text* .rodata*) */engdesc.o(.text* .rodata*) */project.o(.text* .rodata*) */harmony.o(.text* .rodata*) */harp.o(.text* .rodata*) */riff.o(.text* .rodata*) */strum.o(.text* .rodata*) */starter.o(.text* .rodata*)
    */main.o(.rodata*) */usersnd.o(.text* .rodata*) */xbank.o(.text* .rodata*) */vis.o(.text* .rodata*) */slice_scan.o(.text* .rodata*) */love_pads.o(.rodata*)
    */sound.o(.xtext*)                                              /* (first of the code: it calls the slot's start, 2 MB away) */
    /* PULSE's settings: what the LXR engine does with a hit's values (its CC table, its parameters, its modulation
     * targets), 9 KB of the slot given back to the engines. Run when a sound is struck or a kit loaded, only while the
     * window is on (engine/drum.c lxr_start), never by the samples: llxr_render reaches none of it */
    */lxr_love_lxr.o(.text.llxr_play)
    */lxr_tack_lxr_core.o(.text* .rodata*) */lxr_Src_Soundengine_MIDI_MidiParser.o(.text* .rodata*)
    */lxr_Src_Soundengine_MIDI_ParameterArray.o(.text* .rodata*) */lxr_Src_Soundengine_MIDI_MidiVoiceControl.o(.text* .rodata*)
    */lxr_Src_Soundengine_DSPAudio_modulationNode.o(.text* .rodata*) */lxr_Src_Parameters.o(.text* .rodata*)
    */lxr_Src_menu_Cc2Text.o(.text* .rodata*) */lxr_Src_Preset_initKit.o(.text* .rodata*)
    *(.xtext*)
    /* the LXR's parameter table, built once at its start (llxr_init, only while the window is on): its room in
     * the RAM goes to the voices' code */
    */lxr_Src_Soundengine_MIDI_ParameterArray.o(.text.parameterArray_init)
    /* last: tables only, so the code above stays within a call's reach of the RAM (+-2 MB on this core) */
    */lxr_Src_Soundengine_DSPAudio_wavetable.o(.rodata*) */lxr_Src_Soundengine_DSPAudio_transientTables.o(.rodata*)
    *(.starter_bin)
    . = ALIGN(4);
  } > xip
  .entry : { KEEP(*(.entry)) } > slot
  /* (the LXR's samples first: nothing in the window calls them but the code above, while the end of the window is only
   * within a call's reach of what comes later here) */
  .text : { */lxr_*.o(.text* .rodata*) *(.text*) *(.rodata*) . = ALIGN(4); } > slot
  .data : { *(.data*) *(.sdata*) . = ALIGN(4); } > slot
  __image_end = .;
  __text_end = ADDR(.data);                                      /* (the code's end: BOOT_DIAG compares up to it) */
  .bss (NOLOAD) : { . = ALIGN(8); __bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(8); __bss_end = .; } > slot
  /* kept over a restart (the loader writes only the image; our start clears .bss only): fw/main.c's crumb */
  .noinit (NOLOAD) : { . = ALIGN(4); *(.noinit*) . = ALIGN(4); } > slot
  .lowbss (NOLOAD) : { . = ALIGN(8); *(.lowbss*) } > low
  /* the stacks, in the low RAM (the slot's room goes to the code): the interrupts' first, 512 bytes (ssp:
   * hal/fm1/ramapp_start.S; the tick's deepest is ~140 bytes), then the main one, 7 KB (their deepest paths:
   * build/fw/stack.txt, by tools/stackcheck.py) */
  .stack (NOLOAD) : { . = ALIGN(8); __sstack_low = .; . += 0x200; __sstack_top = .; __stack_low = .; . += 0x1C00; __stack_top = .; } > low
  .bootbss (NOLOAD) : { . = ALIGN(8); *(.bootbss*) } > boot
  ASSERT(ADDR(.noinit) + SIZEOF(.noinit) <= 0x01C7FD80, "the firmware does not fit its slot")
}
