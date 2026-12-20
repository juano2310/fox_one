#pragma once

#include <gui/scene_manager.h>

/* The scene list lives in subghz_scene_config.h; everything here is generated from it. */

/* Scene ids */
#define ADD_SCENE(prefix, name, id) SubGhzScene##id,
typedef enum {
#include "subghz_scene_config.h"
    SubGhzSceneNum,
} SubGhzScene;
#undef ADD_SCENE

extern const SceneManagerHandlers subghz_scene_handlers;

/* on_enter handlers */
#define ADD_SCENE(prefix, name, id) void prefix##_scene_##name##_on_enter(void* context);
#include "subghz_scene_config.h"
#undef ADD_SCENE

/* on_event handlers */
#define ADD_SCENE(prefix, name, id) bool prefix##_scene_##name##_on_event(void* context, SceneManagerEvent event);
#include "subghz_scene_config.h"
#undef ADD_SCENE

/* on_exit handlers */
#define ADD_SCENE(prefix, name, id) void prefix##_scene_##name##_on_exit(void* context);
#include "subghz_scene_config.h"
#undef ADD_SCENE
