/* nRF52/53 (Cortex-M4/M33) retained section. NOT hardware-tested. */
.noinit (NOLOAD) :
{
    . = ALIGN(8);
    __noinit_start = .;
    KEEP(*(.noinit))
    KEEP(*(.noinit.*))
    . = ALIGN(8);
    __noinit_end = .;
} > RAM