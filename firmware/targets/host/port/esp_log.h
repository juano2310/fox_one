#pragma once

/* Host build only: stands in for ESP-IDF's logger so furi/core/log.h works unchanged. */

#include <stdio.h>

#define FOX_HOST_LOG(level, tag, format, ...) fprintf(stderr, level " %s: " format "\n", tag, ##__VA_ARGS__)

#define ESP_LOGE(tag, format, ...) FOX_HOST_LOG("E", tag, format, ##__VA_ARGS__)
#define ESP_LOGW(tag, format, ...) FOX_HOST_LOG("W", tag, format, ##__VA_ARGS__)
#define ESP_LOGI(tag, format, ...) FOX_HOST_LOG("I", tag, format, ##__VA_ARGS__)
#define ESP_LOGD(tag, format, ...) ((void)0)
#define ESP_LOGV(tag, format, ...) ((void)0)
