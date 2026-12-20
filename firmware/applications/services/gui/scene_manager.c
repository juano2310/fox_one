#include "scene_manager.h"

#define SCENE_MANAGER_STACK_MAX 16

struct SceneManager {
    const SceneManagerHandlers* handlers;
    void* context;
    uint32_t stack[SCENE_MANAGER_STACK_MAX];
    size_t depth;
    uint32_t* state;
};

SceneManager* scene_manager_alloc(const SceneManagerHandlers* app_scene_handlers, void* context) {
    furi_check(app_scene_handlers && app_scene_handlers->scene_num > 0);
    SceneManager* scene_manager = calloc(1, sizeof(SceneManager));
    furi_check(scene_manager);
    scene_manager->handlers = app_scene_handlers;
    scene_manager->context = context;
    scene_manager->state = calloc(app_scene_handlers->scene_num, sizeof(uint32_t));
    furi_check(scene_manager->state);
    return scene_manager;
}

void scene_manager_free(SceneManager* scene_manager) {
    furi_check(scene_manager);
    free(scene_manager->state);
    free(scene_manager);
}

void scene_manager_set_scene_state(SceneManager* scene_manager, uint32_t scene_id, uint32_t state) {
    furi_check(scene_manager && scene_id < scene_manager->handlers->scene_num);
    scene_manager->state[scene_id] = state;
}

uint32_t scene_manager_get_scene_state(const SceneManager* scene_manager, uint32_t scene_id) {
    furi_check(scene_manager && scene_id < scene_manager->handlers->scene_num);
    return scene_manager->state[scene_id];
}

static uint32_t scene_manager_current(const SceneManager* scene_manager) {
    return scene_manager->stack[scene_manager->depth - 1];
}

static bool scene_manager_send(SceneManager* scene_manager, SceneManagerEvent event) {
    if(scene_manager->depth == 0) {
        return false;
    }
    return scene_manager->handlers->on_event_handlers[scene_manager_current(scene_manager)](scene_manager->context, event);
}

bool scene_manager_handle_custom_event(SceneManager* scene_manager, uint32_t custom_event) {
    furi_check(scene_manager);
    const SceneManagerEvent event = {.type = SceneManagerEventTypeCustom, .event = custom_event};
    return scene_manager_send(scene_manager, event);
}

bool scene_manager_handle_back_event(SceneManager* scene_manager) {
    furi_check(scene_manager);
    const SceneManagerEvent event = {.type = SceneManagerEventTypeBack, .event = 0};
    if(scene_manager_send(scene_manager, event)) {
        return true; /* the scene dealt with it */
    }
    return scene_manager_previous_scene(scene_manager);
}

void scene_manager_handle_tick_event(SceneManager* scene_manager) {
    furi_check(scene_manager);
    const SceneManagerEvent event = {.type = SceneManagerEventTypeTick, .event = 0};
    scene_manager_send(scene_manager, event);
}

void scene_manager_next_scene(SceneManager* scene_manager, uint32_t next_scene_id) {
    furi_check(scene_manager && next_scene_id < scene_manager->handlers->scene_num);
    furi_check(scene_manager->depth < SCENE_MANAGER_STACK_MAX);
    if(scene_manager->depth > 0) {
        scene_manager->handlers->on_exit_handlers[scene_manager_current(scene_manager)](scene_manager->context);
    }
    scene_manager->stack[scene_manager->depth++] = next_scene_id;
    scene_manager->handlers->on_enter_handlers[next_scene_id](scene_manager->context);
}

bool scene_manager_previous_scene(SceneManager* scene_manager) {
    furi_check(scene_manager);
    if(scene_manager->depth == 0) {
        return false;
    }
    scene_manager->handlers->on_exit_handlers[scene_manager_current(scene_manager)](scene_manager->context);
    scene_manager->depth--;
    if(scene_manager->depth == 0) {
        return false;
    }
    scene_manager->handlers->on_enter_handlers[scene_manager_current(scene_manager)](scene_manager->context);
    return true;
}

bool scene_manager_search_and_switch_to_previous_scene(SceneManager* scene_manager, uint32_t scene_id) {
    furi_check(scene_manager);
    if(scene_manager->depth < 2) {
        return false;
    }
    size_t target = scene_manager->depth - 1;
    bool found = false;
    while(target > 0) {
        target--;
        if(scene_manager->stack[target] == scene_id) {
            found = true;
            break;
        }
    }
    if(!found) {
        return false;
    }
    scene_manager->handlers->on_exit_handlers[scene_manager_current(scene_manager)](scene_manager->context);
    scene_manager->depth = target + 1;
    scene_manager->handlers->on_enter_handlers[scene_id](scene_manager->context);
    return true;
}

void scene_manager_stop(SceneManager* scene_manager) {
    furi_check(scene_manager);
    if(scene_manager->depth > 0) {
        scene_manager->handlers->on_exit_handlers[scene_manager_current(scene_manager)](scene_manager->context);
        scene_manager->depth = 0;
    }
}
