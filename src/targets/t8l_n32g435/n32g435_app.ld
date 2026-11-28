/* LiteTX app image for the RadioMaster T8L (N32G435, 128 KB flash / 32 KB SRAM).
 *   0x08000000  24 KB  factory bootloader (kept, not touched)
 *   0x08006000  88 KB  LiteTX app (this image)
 *   0x0801C000  14 KB  settings storage  (N32_FLASH_STORAGE_BASE)
 *   0x0801F800   2 KB  DFU flag page     (N32_FLASH_DFU_FLAG_PAGE)
 */

ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08006000, LENGTH = 88K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 32K
}

_estack     = ORIGIN(RAM) + LENGTH(RAM);
_min_stack  = 0x800;  /* fail the link if less than 2 KB is left for the stack */

SECTIONS
{
    .isr_vector :
    {
        KEEP(*(.isr_vector))
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text*)
        *(.rodata*)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
    } > FLASH

    .ARM.exidx :
    {
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    } > FLASH

    .init_array :
    {
        KEEP(*(.preinit_array*))
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        . = ALIGN(4);
    } > FLASH

    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    /* Survives soft / watchdog resets so fault traps can report their cause on next boot */
    .noinit (NOLOAD) :
    {
        . = ALIGN(4);
        *(.noinit*)
        . = ALIGN(4);
        _enoinit = .;
    } > RAM

    ASSERT(_estack - _enoinit >= _min_stack, "LiteTX: not enough RAM left for the stack")
}
