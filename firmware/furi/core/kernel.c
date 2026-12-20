#include "kernel.h"

#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

bool furi_kernel_is_irq(void) {
    return xPortInIsrContext();
}

uint32_t furi_get_tick(void) {
    return (uint32_t)(esp_timer_get_time() / 1000);
}

uint32_t furi_ms_to_ticks(uint32_t milliseconds) {
    if(milliseconds == FuriWaitForever) {
        return portMAX_DELAY;
    }
    uint32_t ticks = pdMS_TO_TICKS(milliseconds);
    if(milliseconds > 0 && ticks == 0) {
        ticks = 1;
    }
    return ticks;
}

void furi_delay_ms(uint32_t milliseconds) {
    vTaskDelay(furi_ms_to_ticks(milliseconds));
}

void furi_delay_us(uint32_t microseconds) {
    esp_rom_delay_us(microseconds);
}
