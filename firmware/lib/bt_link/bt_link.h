#pragma once

/* What Fox One advertises over Bluetooth LE, and which bonded peers are HID
 * hosts. Portable: the board (NimBLE) and the host build use the same rules.
 *
 * Fox One has up to two links: the phone (the serial service that carries the
 * whole user interface) and, while an app runs the HID profile, a computer,
 * tablet or phone using Fox One as a keyboard and mouse (the "HID host").
 * One advertisement serves both: it carries the serial service's UUID while
 * the phone is away, so the phone app's scan (filtered on that UUID) finds
 * it, and the HID service's UUID and the keyboard appearance while a HID
 * host is wanted, so computers list it as a keyboard. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Legacy advertising and scan response payloads. */
#define BT_ADV_MAX_SIZE 31

/** AD types (Bluetooth Assigned Numbers, "Common Data Types"). */
#define BT_AD_FLAGS 0x01
#define BT_AD_UUID16_COMPLETE 0x03
#define BT_AD_UUID128_COMPLETE 0x07
#define BT_AD_NAME_SHORT 0x08
#define BT_AD_NAME_COMPLETE 0x09
#define BT_AD_APPEARANCE 0x19

/** LE General Discoverable, BR/EDR not supported. */
#define BT_AD_FLAGS_VALUE 0x06

#define BT_UUID_HID_SERVICE 0x1812
#define BT_APPEARANCE_KEYBOARD 0x03C1

/** A HID name is "<prefix> <device name>"; Flipper limits the prefix to 7 characters. */
#define BT_HID_PREFIX_MAX 7

/** What the links are doing, as the advertising decision needs it. */
typedef struct {
    bool phone_linked; /* one link is the phone */
    bool hid_started; /* an app runs the HID profile */
    bool hid_advertise; /* and wants to be found (furi_hal_bt_start/stop_advertising) */
    bool hid_linked; /* one link is the HID host */
    uint8_t links; /* links up, whatever they are */
    uint8_t max_links;
} BtAdvState;

/** What one advertisement offers. Neither: do not advertise. */
typedef struct {
    bool phone; /* the serial service: the phone app can find and link */
    bool hid; /* the HID service and keyboard appearance: a computer can */
} BtAdvContent;

/** The phone is wanted whenever it is away; a HID host while the profile
 * runs, the app asked to be found and none is linked; and only while a link
 * is free. */
BtAdvContent bt_adv_plan(const BtAdvState* state);

bool bt_adv_content_equal(BtAdvContent a, BtAdvContent b);

/** The advertisement: flags, then the HID UUID if content.hid, the serial
 * service UUID (16 bytes, little endian) if content.phone, then the
 * appearance if content.hid. Returns its size (at most 29 bytes). */
size_t bt_adv_build(BtAdvContent content, const uint8_t serial_uuid128[16], uint8_t out[BT_ADV_MAX_SIZE]);

/** The scan response: the complete name, or its first 29 bytes as a shortened name. */
size_t bt_adv_build_scan_response(const char* name, uint8_t out[BT_ADV_MAX_SIZE]);

/** The name shown while the HID profile runs: "<prefix> <name>", or the
 * name alone when there is no prefix. The prefix is cut to BT_HID_PREFIX_MAX. */
void bt_adv_hid_name(char* out, size_t size, const char* prefix, const char* name);

/* ---- Bonded peers that are HID hosts ---- */

#define BT_PEER_LIST_MAX 8

/** A peer's identity address: its type (public or static random) and the six bytes, as NimBLE stores them. */
typedef struct {
    uint8_t type;
    uint8_t val[6];
} BtPeerAddr;

/** Oldest first. Kept as a whole in non-volatile storage. */
typedef struct {
    uint8_t count;
    BtPeerAddr peers[BT_PEER_LIST_MAX];
} BtPeerList;

void bt_peer_list_clear(BtPeerList* list);
bool bt_peer_list_contains(const BtPeerList* list, const BtPeerAddr* peer);
/** Add a peer as the newest. When full the oldest is dropped. True if the list changed. */
bool bt_peer_list_add(BtPeerList* list, const BtPeerAddr* peer);
/** True if the peer was there. */
bool bt_peer_list_remove(BtPeerList* list, const BtPeerAddr* peer);
/** Repair a list read back from storage (a short or corrupt record): false if it had to be cleared. */
bool bt_peer_list_validate(BtPeerList* list);

#ifdef __cplusplus
}
#endif
