/* STM32 (Cortex-M) retained section. `KEEP` prevents gc-sections
 * dropping it; NOLOAD prevents startup zero-init. Place in RAM after
 * .bss; do not clear in Reset_Handler. NOT hardware-tested. */
.noinit (NOLOAD) :
{
    . = ALIGN(8);
    __noinit_start = .;
    KEEP(*(.noinit))
    KEEP(*(.noinit.*))
    . = ALIGN(8);
    __noinit_end = .;
} > RAM
/* Ensure stack does not overlap retained region; put stack at top. */