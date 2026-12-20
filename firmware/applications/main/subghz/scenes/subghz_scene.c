#include "subghz_scene.h"

#define ADD_SCENE(prefix, name, id) prefix##_scene_##name##_on_enter,
static const AppSceneOnEnterCallback subghz_scene_on_enter_handlers[] = {
#include "subghz_scene_config.h"
};
#undef ADD_SCENE

#define ADD_SCENE(prefix, name, id) prefix##_scene_##name##_on_event,
static const AppSceneOnEventCallback subghz_scene_on_event_handlers[] = {
#include "subghz_scene_config.h"
};
#undef ADD_SCENE

#define ADD_SCENE(prefix, name, id) prefix##_scene_##name##_on_exit,
static const AppSceneOnExitCallback subghz_scene_on_exit_handlers[] = {
#include "subghz_scene_config.h"
};
#undef ADD_SCENE

const SceneManagerHandlers subghz_scene_handlers = {
    .on_enter_handlers = subghz_scene_on_enter_handlers,
    .on_event_handlers = subghz_scene_on_event_handlers,
    .on_exit_handlers = subghz_scene_on_exit_handlers,
    .scene_num = SubGhzSceneNum,
};
