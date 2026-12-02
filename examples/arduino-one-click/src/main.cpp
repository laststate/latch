// Latch Arduino one-click: crash + print decoded envelope. NOT
// hardware-tested. See latch/examples. Build with Arduino + latch in
// lib/ (copy latch/ to lib/latch, add -I lib/latch/src).
#include <Arduino.h>
#include "laststate/latch.h"
#include "laststate/board.h"
#include "laststate/fault_handler.h"

static ls_identity_t id = {
    .project_id = "arduino", .device_id = "ard-001", .firmware_build_id = "ard-0001"};
static uint8_t spool[16 * 1024];
static ls_retained_storage_t retained;
static ls_sink_transport_t serial_tx;

// byte sink -> Arduino Serial
static ls_result_t serial_write(void *ctx, const uint8_t *data, size_t len) {
    (void)ctx;
    Serial.write(data, len);
    return LS_OK;
}
static uint32_t now_ms(void *ctx) {
    (void)ctx;
    return (uint32_t)millis();
}

void setup() {
    Serial.begin(115200);
    ls_platform_t p = {0};
    p.timestamp_ms = now_ms;
    p.architecture = ls_board_platform(ls_board_detect()).architecture;
    ls_arch_install_fault_handler(); // one-call fault entry (no-op where N/A)
    ls_config_t cfg;
    ls_default_config(&cfg, &id, &p);
    if (ls_init(&cfg) != LS_OK)
        return;
    if (ls_retained_ram_storage(&retained, spool, sizeof spool) == LS_OK)
        ls_storage_register(&retained.backend);
    if (ls_uart_transport(&serial_tx, serial_write, NULL) == LS_OK)
        ls_transport_register(&serial_tx.backend); // ready transport
    ls_capture_minimal_prepare();
    ls_boot();
    // guided self-test + what's missing:
    //   ls_verify_first_crash(&r); ls_diagnose(d, 8);
}

void loop() {
    static bool crashed = false;
    if (!crashed) {
        crashed = true;
        ls_capture_message("arduino one-click crash", LS_SEVERITY_FATAL); // inject
        ls_flush();                                                       // spool + deliver
        // print decoded envelope hint:
        Serial.println("# pipe captured bytes to: latch-dump --explain -");
        // ...crash...
        while (1) {
        } // simulate crash; on real boards call abort()/force fault
    }
}