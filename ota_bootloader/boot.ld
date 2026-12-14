/* Linker script for the Gevino .sketch_boot OTA bootloader.
   Produces a standalone 16 KB image at 0x00002000 with a RAM-resident copy
   routine. Mirrors the Arduino SAMD core's .sketch_boot reservation. */

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x00002000, LENGTH = 0x4000
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x8000
}

ENTRY(Reset_Handler)

SECTIONS
{
  .text :
  {
    KEEP(*(.vectors))
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
    _etext = .;
  } > FLASH

  .ramfunc : AT (_etext)
  {
    _sramfunc = .;
    *(.ramfunc*)
    . = ALIGN(4);
    _eramfunc = .;
  } > RAM

  /DISCARD/ :
  {
    *(.bss*)
    *(.data*)
    *(.ARM.exidx*)
    *(.comment*)
  }
}
