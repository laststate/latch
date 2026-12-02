/* RP2040 (Cortex-M0+) retained section. NOT hardware-tested. */
.noinit (NOLOAD) :
{
    . = ALIGN(8);
    __noinit_start = .;
    KEEP(*(.noinit))
    KEEP(*(.noinit.*))
    . = ALIGN(8);
    __noinit_end = .;
} > RAM