#include "bt_link.h"

#include <stdio.h>
#include <string.h>

BtAdvContent bt_adv_plan(const BtAdvState* state) {
    BtAdvContent content = {0};
    if(state->links >= state->max_links) {
        return content; /* nobody else could link */
    }
    content.phone = !state->phone_linked;
    content.hid = state->hid_started && state->hid_advertise && !state->hid_linked;
    return content;
}

bool bt_adv_content_equal(BtAdvContent a, BtAdvContent b) {
    return a.phone == b.phone && a.hid == b.hid;
}

size_t bt_adv_build(BtAdvContent content, const uint8_t serial_uuid128[16], uint8_t out[BT_ADV_MAX_SIZE]) {
    size_t n = 0;
    out[n++] = 2;
    out[n++] = BT_AD_FLAGS;
    out[n++] = BT_AD_FLAGS_VALUE;
    if(content.hid) {
        out[n++] = 3;
        out[n++] = BT_AD_UUID16_COMPLETE;
        out[n++] = BT_UUID_HID_SERVICE & 0xFF;
        out[n++] = BT_UUID_HID_SERVICE >> 8;
    }
    if(content.phone) {
        out[n++] = 17;
        out[n++] = BT_AD_UUID128_COMPLETE;
        memcpy(&out[n], serial_uuid128, 16);
        n += 16;
    }
    if(content.hid) {
        out[n++] = 3;
        out[n++] = BT_AD_APPEARANCE;
        out[n++] = BT_APPEARANCE_KEYBOARD & 0xFF;
        out[n++] = BT_APPEARANCE_KEYBOARD >> 8;
    }
    return n; /* 3 + 4 + 18 + 4 = 29 at most */
}

size_t bt_adv_build_scan_response(const char* name, uint8_t out[BT_ADV_MAX_SIZE]) {
    size_t length = name ? strlen(name) : 0;
    uint8_t type = BT_AD_NAME_COMPLETE;
    if(length > BT_ADV_MAX_SIZE - 2) {
        length = BT_ADV_MAX_SIZE - 2;
        type = BT_AD_NAME_SHORT;
    }
    if(length == 0) {
        return 0;
    }
    out[0] = (uint8_t)(length + 1);
    out[1] = type;
    memcpy(&out[2], name, length);
    return length + 2;
}

void bt_adv_hid_name(char* out, size_t size, const char* prefix, const char* name) {
    if(size == 0) {
        return;
    }
    if(!name) {
        name = "";
    }
    if(prefix && prefix[0]) {
        snprintf(out, size, "%.*s %s", BT_HID_PREFIX_MAX, prefix, name);
    } else {
        snprintf(out, size, "%s", name);
    }
}

static bool bt_peer_equal(const BtPeerAddr* a, const BtPeerAddr* b) {
    return a->type == b->type && memcmp(a->val, b->val, sizeof(a->val)) == 0;
}

void bt_peer_list_clear(BtPeerList* list) {
    memset(list, 0, sizeof(*list));
}

static int bt_peer_list_find(const BtPeerList* list, const BtPeerAddr* peer) {
    for(int i = 0; i < list->count; i++) {
        if(bt_peer_equal(&list->peers[i], peer)) {
            return i;
        }
    }
    return -1;
}

bool bt_peer_list_contains(const BtPeerList* list, const BtPeerAddr* peer) {
    return bt_peer_list_find(list, peer) >= 0;
}

static void bt_peer_list_drop(BtPeerList* list, int index) {
    memmove(&list->peers[index], &list->peers[index + 1], (size_t)(list->count - index - 1) * sizeof(BtPeerAddr));
    list->count--;
    memset(&list->peers[list->count], 0, sizeof(BtPeerAddr));
}

bool bt_peer_list_add(BtPeerList* list, const BtPeerAddr* peer) {
    const int index = bt_peer_list_find(list, peer);
    if(index == list->count - 1 && index >= 0) {
        return false; /* already the newest */
    }
    if(index >= 0) {
        bt_peer_list_drop(list, index);
    } else if(list->count == BT_PEER_LIST_MAX) {
        bt_peer_list_drop(list, 0);
    }
    list->peers[list->count++] = *peer;
    return true;
}

bool bt_peer_list_remove(BtPeerList* list, const BtPeerAddr* peer) {
    const int index = bt_peer_list_find(list, peer);
    if(index < 0) {
        return false;
    }
    bt_peer_list_drop(list, index);
    return true;
}

bool bt_peer_list_validate(BtPeerList* list) {
    if(list->count > BT_PEER_LIST_MAX) {
        bt_peer_list_clear(list);
        return false;
    }
    return true;
}
