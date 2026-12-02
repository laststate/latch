/* ESP32: retained across warm reset. ESP-IDF provides RTC slow memory
 * + RTC_NOINIT_ATTR/RTC_DATA_ATTR. Latch LS_NOINIT targets `.noinit`;
 * map it into RTC slow mem (not cleared by bootloader). NOT
 * hardware-tested; see the ESP32 example (RTC_DATA_ATTR).
 *
 * Option A (ESP-IDF native): use RTC_NOINIT_ATTR instead of LS_NOINIT
 *   for app retained vars; Latch capture uses .noinit -> alias:
 * .rtc_noinit (NOLOAD) : { KEEP(*(.noinit)) KEEP(*(.noinit.*)) } > rtc_slow
 * Option B (.noinit in internal RAM preserved across SW reset):
 * .noinit (NOLOAD) : { KEEP(*(.noinit)) KEEP(*(.noinit.*)) } > RAM
 */
.rtc_noinit (NOLOAD) :
{
    . = ALIGN(8);
    __noinit_start = .;
    KEEP(*(.noinit))
    KEEP(*(.noinit.*))
    KEEP(*(.rtc_noinit))
    . = ALIGN(8);
    __noinit_end = .;
} > rtc_slow