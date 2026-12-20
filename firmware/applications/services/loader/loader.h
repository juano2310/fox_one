#pragma once

#include <furi.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The loader: starts applications from the registry (the tables generated
 * from application.fam) and tells the phone which one is running. The phone's
 * launcher is a listing of this registry.
 */
#define RECORD_LOADER "loader"

typedef struct Loader Loader;

typedef enum {
    LoaderStatusOk,
    LoaderStatusErrorAppStarted, /* another application is running */
    LoaderStatusErrorUnknownApp,
} LoaderStatus;

/** Start an application by its appid. `args` is passed to its entry point and may be NULL. */
LoaderStatus loader_start(Loader* loader, const char* appid, const char* args);

/** True while an application is running. */
bool loader_is_locked(Loader* loader);

/** Ask the running application to close. False if none is running or it has no GUI. */
bool loader_signal_exit(Loader* loader);

#ifdef __cplusplus
}
#endif
