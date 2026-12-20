#pragma once

#include <furi.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A stack of scenes, as on a Flipper. A scene is three functions (on_enter,
 * on_event, on_exit); it configures a view and reacts to what happens there.
 */
typedef enum {
    SceneManagerEventTypeCustom,
    SceneManagerEventTypeBack,
    SceneManagerEventTypeTick,
} SceneManagerEventType;

typedef struct {
    SceneManagerEventType type;
    uint32_t event;
} SceneManagerEvent;

typedef void (*AppSceneOnEnterCallback)(void* context);
typedef bool (*AppSceneOnEventCallback)(void* context, SceneManagerEvent event);
typedef void (*AppSceneOnExitCallback)(void* context);

typedef struct {
    const AppSceneOnEnterCallback* on_enter_handlers;
    const AppSceneOnEventCallback* on_event_handlers;
    const AppSceneOnExitCallback* on_exit_handlers;
    const uint32_t scene_num;
} SceneManagerHandlers;

typedef struct SceneManager SceneManager;

SceneManager* scene_manager_alloc(const SceneManagerHandlers* app_scene_handlers, void* context);
void scene_manager_free(SceneManager* scene_manager);

/** A 32-bit value each scene can keep between visits (for example the selected item). */
void scene_manager_set_scene_state(SceneManager* scene_manager, uint32_t scene_id, uint32_t state);
uint32_t scene_manager_get_scene_state(const SceneManager* scene_manager, uint32_t scene_id);

bool scene_manager_handle_custom_event(SceneManager* scene_manager, uint32_t custom_event);
bool scene_manager_handle_back_event(SceneManager* scene_manager);
void scene_manager_handle_tick_event(SceneManager* scene_manager);

void scene_manager_next_scene(SceneManager* scene_manager, uint32_t next_scene_id);

/** Leave the current scene. Returns false when it was the last one. */
bool scene_manager_previous_scene(SceneManager* scene_manager);

/** Go back to a scene further down the stack. Returns false if it is not there. */
bool scene_manager_search_and_switch_to_previous_scene(SceneManager* scene_manager, uint32_t scene_id);

/** Leave the current scene without entering another one. Call before freeing. */
void scene_manager_stop(SceneManager* scene_manager);

#ifdef __cplusplus
}
#endif
