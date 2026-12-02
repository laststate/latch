#ifndef LASTSTATE_ESP_IDF_H
#define LASTSTATE_ESP_IDF_H
#include "laststate/event.h"
#include "laststate/board.h"
ls_reset_info_t ls_esp_idf_reset_info(void *context);
/* ready-made ESP32 ls_platform_t (see esp32_platform.c; not hardware-tested). */
ls_platform_t ls_esp32_platform(void);
#endif
