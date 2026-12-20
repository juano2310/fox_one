#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The single status LED. */
void furi_hal_light_set(bool on);

#ifdef __cplusplus
}
#endif
