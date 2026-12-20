#include "loading.h"

struct Loading {
    View* view;
    FuriString* text;
};

static void loading_serialize(JsonWriter* json, void* context) {
    Loading* loading = context;
    json_object_begin(json);
    json_kv_string(json, "type", "loading");
    json_kv_string(json, "text", furi_string_get_cstr(loading->text));
    json_object_end(json);
}

Loading* loading_alloc(void) {
    Loading* loading = calloc(1, sizeof(Loading));
    furi_check(loading);
    loading->text = furi_string_alloc();
    loading->view = view_alloc();
    view_set_context(loading->view, loading);
    view_set_serialize_callback(loading->view, loading_serialize);
    return loading;
}

void loading_free(Loading* loading) {
    furi_check(loading);
    furi_string_free(loading->text);
    view_free(loading->view);
    free(loading);
}

View* loading_get_view(Loading* loading) {
    furi_check(loading);
    return loading->view;
}

void loading_set_text(Loading* loading, const char* text) {
    furi_check(loading);
    furi_string_set(loading->text, text);
    view_commit(loading->view);
}
