#include "check.h"

#include <stdlib.h>

#include "esp_log.h"

void __furi_crash(const char* file, int line, const char* message) {
    ESP_LOGE("furi", "CRASH %s:%d: %s", file ? file : "?", line, message ? message : "");
    abort();
}
