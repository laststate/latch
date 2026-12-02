// Latch PlatformIO one-click. NOT hardware-tested. latch via lib_deps.
#include <Arduino.h>
#include "laststate/latch.h"
#include "laststate/board.h"
#include "laststate/fault_handler.h"
static ls_identity_t id = {
    .project_id = "pio", .device_id = "pio-001", .firmware_build_id = "pio-0001"};
static uint8_t spool[16 * 1024];
static ls_retained_storage_t retained;
static ls_sink_transport_t tx;
static ls_result_t serial_write(void *c, const uint8_t *d, size_t n) {
    (void)c;
    Serial.write(d, n);
    return LS_OK;
}
static uint32_t now_ms(void *c) {
    (void)c;
    return (uint32_t)millis();
}
void setup() {
    Serial.begin(115200);
    ls_platform_t p = {0};
    p.timestamp_ms = now_ms;
    p.architecture = ls_board_platform(ls_board_detect()).architecture;
    ls_arch_install_fault_handler();
    ls_config_t cfg;
    ls_default_config(&cfg, &id, &p);
    if (ls_init(&cfg) != LS_OK)
        return;
    if (ls_retained_ram_storage(&retained, spool, sizeof spool) == LS_OK)
        ls_storage_register(&retained.backend);
    if (ls_uart_transport(&tx, serial_write, NULL) == LS_OK)
        ls_transport_register(&tx.backend);
    ls_capture_minimal_prepare();
    ls_boot();
}
void loop() {
    static bool once = false;
    if (!once) {
        once = true;
        ls_capture_message("pio crash", LS_SEVERITY_FATAL);
        ls_flush();
        Serial.println("latch-dump --explain -");
        while (1) {
        }
    }
}