/* Latch retained (noinit) section fragment.
 *
 * Include INSIDE your existing SECTIONS block, after .bss, in your
 * linker script. LS_NOINIT places retained snapshots + retained-RAM
 * storage in `.noinit`. Mark NOLOAD so the startup code does NOT
 * zero/init it, so it survives a warm reset. NOT cleared on a power
 * cycle. (Not hardware-tested; verify section placement + startup.)
 *
 *   .noinit (NOLOAD) :
 *   {
 *       . = ALIGN(8);
 *       __noinit_start = .;
 *       KEEP(*(.noinit))
 *       KEEP(*(.noinit.*))
 *       . = ALIGN(8);
 *       __noinit_end = .;
 *   } > RAM
 *
 * Your startup C code must NOT clear [__noinit_start, __noinit_end).
 */
.noinit (NOLOAD) :
{
    . = ALIGN(8);
    __noinit_start = .;
    KEEP(*(.noinit))
    KEEP(*(.noinit.*))
    . = ALIGN(8);
    __noinit_end = .;
} > RAM