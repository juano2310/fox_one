#pragma once

#include "esp_log.h"

/* Same macros as Flipper's furi log; they go to the ESP-IDF logger (USB serial). */
#define FURI_LOG_E(tag, format, ...) ESP_LOGE(tag, format, ##__VA_ARGS__)
#define FURI_LOG_W(tag, format, ...) ESP_LOGW(tag, format, ##__VA_ARGS__)
#define FURI_LOG_I(tag, format, ...) ESP_LOGI(tag, format, ##__VA_ARGS__)
#define FURI_LOG_D(tag, format, ...) ESP_LOGD(tag, format, ##__VA_ARGS__)
#define FURI_LOG_T(tag, format, ...) ESP_LOGV(tag, format, ##__VA_ARGS__)
