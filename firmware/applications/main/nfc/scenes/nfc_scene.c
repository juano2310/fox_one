#include "nfc_scene.h"

#define ADD_SCENE(prefix, name, id) prefix##_scene_##name##_on_enter,
static const AppSceneOnEnterCallback nfc_scene_on_enter_handlers[] = {
#include "nfc_scene_config.h"
};
#undef ADD_SCENE

#define ADD_SCENE(prefix, name, id) prefix##_scene_##name##_on_event,
static const AppSceneOnEventCallback nfc_scene_on_event_handlers[] = {
#include "nfc_scene_config.h"
};
#undef ADD_SCENE

#define ADD_SCENE(prefix, name, id) prefix##_scene_##name##_on_exit,
static const AppSceneOnExitCallback nfc_scene_on_exit_handlers[] = {
#include "nfc_scene_config.h"
};
#undef ADD_SCENE

const SceneManagerHandlers nfc_scene_handlers = {
    .on_enter_handlers = nfc_scene_on_enter_handlers,
    .on_event_handlers = nfc_scene_on_event_handlers,
    .on_exit_handlers = nfc_scene_on_exit_handlers,
    .scene_num = NfcSceneNum,
};
