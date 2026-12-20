#pragma once

#include "furi.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * One entry of the application registry. The tables are generated from the
 * application.fam manifests by scripts/fam.py (see applications/CMakeLists.txt).
 */
typedef struct {
    const FuriThreadCallback app;
    const char* name;
    const char* appid;
    const size_t stack_size;
    const char* icon;
    const int order;
} FlipperInternalApplication;

/** Services: started once at boot, in order, and never stopped. */
extern const FlipperInternalApplication FLIPPER_SERVICES[];
extern const size_t FLIPPER_SERVICES_COUNT;

/** Main applications: shown in the phone launcher, started by the loader. */
extern const FlipperInternalApplication FLIPPER_APPS[];
extern const size_t FLIPPER_APPS_COUNT;

/** Settings applications: shown in the launcher's "System" section. */
extern const FlipperInternalApplication FLIPPER_SETTINGS_APPS[];
extern const size_t FLIPPER_SETTINGS_APPS_COUNT;

/** Debug applications: test tools, listed after the settings ones. */
extern const FlipperInternalApplication FLIPPER_DEBUG_APPS[];
extern const size_t FLIPPER_DEBUG_APPS_COUNT;

/** Start every service. */
void flipper_init(void);

#ifdef __cplusplus
}
#endif
