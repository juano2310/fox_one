/* Host tests for the HID report library. Built and run by `make -C targets/host unit`. */
#include <stdio.h>
#include <string.h>

#include <hid/hid_report.h>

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

static size_t build(const HidState* state, HidReportId id, uint8_t* out) {
    memset(out, 0xEE, HID_REPORT_MAX_SIZE);
    return hid_report_build(state, id, out, HID_REPORT_MAX_SIZE);
}

static void test_keyboard(void) {
    HidState state;
    uint8_t report[HID_REPORT_MAX_SIZE];
    hid_state_reset(&state);

    CHECK(build(&state, HidReportIdKeyboard, report) == HID_KEYBOARD_REPORT_SIZE);
    const uint8_t idle[8] = {0};
    CHECK(memcmp(report, idle, sizeof(idle)) == 0);

    /* Shift+A: the modifier goes in byte 0, the key in the first slot. */
    CHECK(hid_keyboard_press(&state, HID_KEYBOARD_A | KEY_MOD_LEFT_SHIFT));
    build(&state, HidReportIdKeyboard, report);
    const uint8_t shift_a[8] = {0x02, 0x00, HID_KEYBOARD_A, 0, 0, 0, 0, 0};
    CHECK(memcmp(report, shift_a, sizeof(shift_a)) == 0);

    /* Pressing a held key again does not take a second slot. */
    CHECK(hid_keyboard_press(&state, HID_KEYBOARD_A));
    CHECK(state.keys[1] == HID_KEYBOARD_NONE);

    /* A bare modifier (no key) only sets the modifier. */
    CHECK(hid_keyboard_press(&state, KEY_MOD_LEFT_CTRL));
    CHECK(state.mods == 0x03);
    CHECK(state.keys[1] == HID_KEYBOARD_NONE);

    /* Releasing Shift+A clears the key and the shift, not the control. */
    hid_keyboard_release(&state, HID_KEYBOARD_A | KEY_MOD_LEFT_SHIFT);
    CHECK(state.mods == 0x01);
    CHECK(state.keys[0] == HID_KEYBOARD_NONE);

    /* Six keys fit; a seventh is refused and changes nothing. */
    hid_keyboard_release_all(&state);
    const uint16_t keys[] = {HID_KEYBOARD_1, HID_KEYBOARD_2, HID_KEYBOARD_3, HID_KEYBOARD_4, HID_KEYBOARD_5, HID_KEYBOARD_6};
    for(size_t i = 0; i < 6; i++) {
        CHECK(hid_keyboard_press(&state, keys[i]));
    }
    CHECK(!hid_keyboard_press(&state, HID_KEYBOARD_7));
    for(size_t i = 0; i < 6; i++) {
        CHECK(state.keys[i] == keys[i]);
    }
    /* A released slot is reused. */
    hid_keyboard_release(&state, HID_KEYBOARD_3);
    CHECK(hid_keyboard_press(&state, HID_KEYBOARD_7));
    CHECK(state.keys[2] == HID_KEYBOARD_7);

    hid_keyboard_release_all(&state);
    build(&state, HidReportIdKeyboard, report);
    CHECK(memcmp(report, idle, sizeof(idle)) == 0);

    /* The host's LEDs, from its output report. */
    const uint8_t leds[] = {0xFF};
    hid_report_set_leds(&state, leds, sizeof(leds));
    CHECK(state.leds == (HID_KB_LED_NUM | HID_KB_LED_CAPS | HID_KB_LED_SCROLL));
}

static void test_mouse(void) {
    HidState state;
    uint8_t report[HID_REPORT_MAX_SIZE];
    hid_state_reset(&state);

    hid_mouse_press(&state, HID_MOUSE_BTN_LEFT);
    hid_mouse_move(&state, -5, 127);
    CHECK(build(&state, HidReportIdMouse, report) == HID_MOUSE_REPORT_SIZE);
    CHECK(report[0] == HID_MOUSE_BTN_LEFT);
    CHECK((int8_t)report[1] == -5);
    CHECK((int8_t)report[2] == 127);
    CHECK(report[3] == 0);

    /* Motion is sent once; the button stays down. */
    hid_mouse_motion_sent(&state);
    hid_mouse_scroll(&state, -1);
    build(&state, HidReportIdMouse, report);
    CHECK(report[0] == HID_MOUSE_BTN_LEFT && report[1] == 0 && report[2] == 0 && (int8_t)report[3] == -1);

    hid_mouse_press(&state, HID_MOUSE_BTN_RIGHT);
    hid_mouse_release(&state, HID_MOUSE_BTN_LEFT);
    CHECK(state.mouse_buttons == HID_MOUSE_BTN_RIGHT);
    hid_mouse_release_all(&state);
    CHECK(state.mouse_buttons == 0);
}

static void test_consumer(void) {
    HidState state;
    uint8_t report[HID_REPORT_MAX_SIZE];
    hid_state_reset(&state);

    CHECK(hid_consumer_press(&state, HID_CONSUMER_VOLUME_INCREMENT));
    CHECK(hid_consumer_press(&state, 0x029D /* Fn/Globe, a usage beyond 0xFF */));
    CHECK(!hid_consumer_press(&state, HID_CONSUMER_MUTE));
    CHECK(build(&state, HidReportIdConsumer, report) == HID_CONSUMER_REPORT_SIZE);
    /* Little-endian 16-bit usages. */
    CHECK(report[0] == 0xE9 && report[1] == 0x00);
    CHECK(report[2] == 0x9D && report[3] == 0x02);

    hid_consumer_release(&state, HID_CONSUMER_VOLUME_INCREMENT);
    CHECK(hid_consumer_press(&state, HID_CONSUMER_MUTE));
    CHECK(state.consumer[0] == HID_CONSUMER_MUTE);
    hid_consumer_release_all(&state);
    build(&state, HidReportIdConsumer, report);
    CHECK(report[0] == 0 && report[1] == 0 && report[2] == 0 && report[3] == 0);
}

/* Walk the report descriptor: items must be well formed, collections must
 * close, and the bits each report declares must match the bytes we send. */
static void test_descriptor(void) {
    size_t bits[4][2] = {{0}}; /* [report id][input, output] */
    unsigned report_size = 0, report_count = 0, report_id = 0;
    int depth = 0;
    size_t i = 0;
    bool well_formed = true;
    while(i < hid_report_descriptor_size) {
        const uint8_t prefix = hid_report_descriptor[i];
        size_t size = prefix & 0x03;
        if(size == 3) size = 4;
        if(i + 1 + size > hid_report_descriptor_size) {
            well_formed = false;
            break;
        }
        unsigned value = 0;
        for(size_t b = 0; b < size; b++) {
            value |= (unsigned)hid_report_descriptor[i + 1 + b] << (8 * b);
        }
        switch(prefix & 0xFC) {
        case 0xA0: depth++; break;                  /* Collection */
        case 0xC0: depth--; break;                  /* End Collection */
        case 0x74: report_size = value; break;      /* Report Size */
        case 0x94: report_count = value; break;     /* Report Count */
        case 0x84: report_id = value; break;        /* Report ID */
        case 0x80:                                  /* Input */
            if(report_id < 4) bits[report_id][0] += report_size * report_count;
            break;
        case 0x90:                                  /* Output */
            if(report_id < 4) bits[report_id][1] += report_size * report_count;
            break;
        default: break;
        }
        i += 1 + size;
    }
    CHECK(well_formed);
    CHECK(depth == 0);
    CHECK(bits[HidReportIdKeyboard][0] == 8 * HID_KEYBOARD_REPORT_SIZE);
    CHECK(bits[HidReportIdKeyboard][1] == 8);
    CHECK(bits[HidReportIdMouse][0] == 8 * HID_MOUSE_REPORT_SIZE);
    CHECK(bits[HidReportIdConsumer][0] == 8 * HID_CONSUMER_REPORT_SIZE);
}

int main(void) {
    test_keyboard();
    test_mouse();
    test_consumer();
    test_descriptor();
    printf("hid: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
