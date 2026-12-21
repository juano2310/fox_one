/* Host tests for the Bluetooth advertising rules and the HID host list.
 * Built and run by `make -C targets/host unit`. */
#include <stdio.h>
#include <string.h>

#include <bt_link/bt_link.h>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                \
    do {                                                                \
        checks++;                                                       \
        if(!(condition)) {                                              \
            failures++;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                               \
    } while(0)

/* 6e400001-b5a3-f393-e0a9-e50e24dcca9e, little endian, as the firmware has it. */
static const uint8_t serial_uuid[16] = {
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e};

static BtAdvContent plan(bool phone, bool started, bool advertise, bool hid, uint8_t links) {
    const BtAdvState state = {
        .phone_linked = phone,
        .hid_started = started,
        .hid_advertise = advertise,
        .hid_linked = hid,
        .links = links,
        .max_links = 2,
    };
    return bt_adv_plan(&state);
}

static void test_plan(void) {
    BtAdvContent c;
    /* No HID profile: advertise for the phone only while it is away, as before. */
    c = plan(false, false, false, false, 0);
    CHECK(c.phone && !c.hid);
    c = plan(true, false, false, false, 1);
    CHECK(!c.phone && !c.hid);
    /* A stranger linked (a scanner, a phone still setting up): the phone can still come. */
    c = plan(false, false, false, false, 1);
    CHECK(c.phone && !c.hid);

    /* HID profile, phone linked, no host: advertise as a keyboard only. */
    c = plan(true, true, true, false, 1);
    CHECK(!c.phone && c.hid);
    /* Host linked too: both links taken, nothing. */
    c = plan(true, true, true, true, 2);
    CHECK(!c.phone && !c.hid);
    /* Phone away, host linked: for the phone again. */
    c = plan(false, true, true, true, 1);
    CHECK(c.phone && !c.hid);
    /* Both away: one advertisement for both. */
    c = plan(false, true, true, false, 0);
    CHECK(c.phone && c.hid);
    /* The app stopped advertising: the phone is still looked for. */
    c = plan(false, true, false, false, 0);
    CHECK(c.phone && !c.hid);
    c = plan(true, true, false, false, 1);
    CHECK(!c.phone && !c.hid);
    /* Two links that are neither (cannot happen for long): no room, nothing. */
    c = plan(false, true, true, false, 2);
    CHECK(!c.phone && !c.hid);

    CHECK(bt_adv_content_equal((BtAdvContent){true, false}, (BtAdvContent){true, false}));
    CHECK(!bt_adv_content_equal((BtAdvContent){true, false}, (BtAdvContent){true, true}));
}

static void test_payloads(void) {
    uint8_t adv[BT_ADV_MAX_SIZE];

    /* Phone only: byte for byte what the firmware advertised before HID existed. */
    size_t n = bt_adv_build((BtAdvContent){.phone = true}, serial_uuid, adv);
    CHECK(n == 21);
    const uint8_t phone[5] = {0x02, 0x01, 0x06, 0x11, 0x07};
    CHECK(memcmp(adv, phone, sizeof(phone)) == 0);
    CHECK(memcmp(&adv[5], serial_uuid, 16) == 0);

    /* Keyboard only. */
    n = bt_adv_build((BtAdvContent){.hid = true}, serial_uuid, adv);
    const uint8_t keyboard[] = {0x02, 0x01, 0x06, 0x03, 0x03, 0x12, 0x18, 0x03, 0x19, 0xC1, 0x03};
    CHECK(n == sizeof(keyboard));
    CHECK(memcmp(adv, keyboard, sizeof(keyboard)) == 0);

    /* Both fit in one 31-byte advertisement, with the serial UUID whole. */
    n = bt_adv_build((BtAdvContent){.phone = true, .hid = true}, serial_uuid, adv);
    CHECK(n == 29 && n <= BT_ADV_MAX_SIZE);
    const uint8_t both_head[] = {0x02, 0x01, 0x06, 0x03, 0x03, 0x12, 0x18, 0x11, 0x07};
    CHECK(memcmp(adv, both_head, sizeof(both_head)) == 0);
    CHECK(memcmp(&adv[9], serial_uuid, 16) == 0);
    const uint8_t both_tail[] = {0x03, 0x19, 0xC1, 0x03};
    CHECK(memcmp(&adv[25], both_tail, sizeof(both_tail)) == 0);
    /* Every AD structure's length runs exactly to the end. */
    size_t at = 0;
    while(at < n) {
        at += 1 + adv[at];
    }
    CHECK(at == n);

    /* Scan response: the name. */
    uint8_t rsp[BT_ADV_MAX_SIZE];
    n = bt_adv_build_scan_response("Fox One", rsp);
    const uint8_t name[] = {0x08, 0x09, 'F', 'o', 'x', ' ', 'O', 'n', 'e'};
    CHECK(n == sizeof(name) && memcmp(rsp, name, sizeof(name)) == 0);
    /* Too long: cut to 29 bytes and marked shortened. */
    n = bt_adv_build_scan_response("A name much longer than thirty one bytes", rsp);
    CHECK(n == BT_ADV_MAX_SIZE && rsp[0] == 30 && rsp[1] == BT_AD_NAME_SHORT && rsp[2] == 'A');
    CHECK(bt_adv_build_scan_response("", rsp) == 0);
    CHECK(bt_adv_build_scan_response(NULL, rsp) == 0);
}

static void test_hid_name(void) {
    char name[32];
    bt_adv_hid_name(name, sizeof(name), NULL, "Fox One");
    CHECK(strcmp(name, "Fox One") == 0);
    bt_adv_hid_name(name, sizeof(name), "", "Fox One");
    CHECK(strcmp(name, "Fox One") == 0);
    bt_adv_hid_name(name, sizeof(name), "Control", "Fox One");
    CHECK(strcmp(name, "Control Fox One") == 0);
    /* Flipper allows fewer than 8 characters: longer prefixes are cut. */
    bt_adv_hid_name(name, sizeof(name), "KeyboardXYZ", "Fox One");
    CHECK(strcmp(name, "Keyboar Fox One") == 0);
    bt_adv_hid_name(name, 8, "BadUSB", "Fox One");
    CHECK(strcmp(name, "BadUSB ") == 0);
}

static BtPeerAddr peer(uint8_t n) {
    BtPeerAddr a = {.type = 0, .val = {n, 1, 2, 3, 4, 5}};
    return a;
}

static void test_peer_list(void) {
    BtPeerList list;
    bt_peer_list_clear(&list);
    BtPeerAddr a = peer(1);
    BtPeerAddr b = peer(2);
    CHECK(!bt_peer_list_contains(&list, &a));
    CHECK(bt_peer_list_add(&list, &a));
    CHECK(!bt_peer_list_add(&list, &a)); /* already the newest: unchanged, nothing to save */
    CHECK(bt_peer_list_add(&list, &b));
    CHECK(list.count == 2 && bt_peer_list_contains(&list, &a) && bt_peer_list_contains(&list, &b));
    /* Same bytes, other address type: another peer. */
    BtPeerAddr a_random = a;
    a_random.type = 1;
    CHECK(!bt_peer_list_contains(&list, &a_random));
    /* Seen again: moves to the newest place. */
    CHECK(bt_peer_list_add(&list, &a));
    CHECK(list.count == 2 && list.peers[1].val[0] == 1 && list.peers[0].val[0] == 2);

    CHECK(bt_peer_list_remove(&list, &b));
    CHECK(!bt_peer_list_remove(&list, &b));
    CHECK(list.count == 1 && list.peers[0].val[0] == 1);

    /* Full: the oldest goes. */
    bt_peer_list_clear(&list);
    for(uint8_t i = 0; i < BT_PEER_LIST_MAX + 2; i++) {
        BtPeerAddr p = peer(10 + i);
        bt_peer_list_add(&list, &p);
    }
    CHECK(list.count == BT_PEER_LIST_MAX);
    BtPeerAddr first = peer(10);
    BtPeerAddr third = peer(12);
    BtPeerAddr last = peer(10 + BT_PEER_LIST_MAX + 1);
    CHECK(!bt_peer_list_contains(&list, &first));
    CHECK(bt_peer_list_contains(&list, &third) && list.peers[0].val[0] == 12);
    CHECK(bt_peer_list_contains(&list, &last));

    /* A corrupt record from storage is cleared. */
    CHECK(bt_peer_list_validate(&list));
    list.count = 200;
    CHECK(!bt_peer_list_validate(&list));
    CHECK(list.count == 0);
}

int main(void) {
    test_plan();
    test_payloads();
    test_hid_name();
    test_peer_list();
    printf("bt_link: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
