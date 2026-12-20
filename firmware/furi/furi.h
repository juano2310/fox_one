#pragma once

/* Furi: the small OS layer every service and application is written against.
 * Same idea and mostly the same names as Flipper's furi, on top of FreeRTOS
 * as shipped with ESP-IDF. */

#include <stdlib.h>

#include "core/base.h"
#include "core/check.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/message_queue.h"
#include "core/mutex.h"
#include "core/pubsub.h"
#include "core/record.h"
#include "core/stream_buffer.h"
#include "core/string.h"
#include "core/thread.h"
#include "core/timer.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Set up furi itself. Call once, before anything else. */
void furi_init(void);

#ifdef __cplusplus
}
#endif
