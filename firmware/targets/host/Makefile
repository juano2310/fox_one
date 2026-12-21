# The firmware on a PC, for tests (see firmware/README.md).
#
#   make -C targets/host          build build_host/fox_one_host
#   make -C targets/host test     unit tests, then the end-to-end test
#   make -C targets/host run      start it and leave it running on 127.0.0.1:7341
#
# Same services and applications as the board; furi runs on POSIX threads
# (port/furi_port.c) and the hardware is simulated (furi_hal/). Linux, macOS
# or WSL, with a C compiler, make and python3.

ROOT := $(abspath ../..)
HOST := $(ROOT)/targets/host
BUILD := $(ROOT)/build_host
CARD := $(BUILD)/ext

CC ?= cc
PYTHON ?= python3
SANITIZE ?= -fsanitize=address,undefined -fno-omit-frame-pointer

CFLAGS := -std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-parameter -pthread $(SANITIZE) \
	-include $(HOST)/port/compat.h \
	-DFURI_HAL_SD_MOUNT_POINT='"$(CARD)"' \
	-DLOADER_UNLINKED_EXIT_MS=3000 \
	-I$(HOST)/port \
	-I$(ROOT)/furi \
	-I$(ROOT)/lib \
	-I$(ROOT)/targets/furi_hal_include \
	-I$(ROOT)/applications \
	-I$(ROOT)/applications/services \
	-I$(ROOT)/applications/main \
	-I$(ROOT)/applications/settings
LDFLAGS := -pthread $(SANITIZE)

# furi: the parts that do not touch the RTOS; port/furi_port.c is the rest.
FURI_SOURCES := $(ROOT)/furi/core/string.c $(ROOT)/furi/core/record.c $(ROOT)/furi/core/pubsub.c \
	$(ROOT)/furi/furi.c $(ROOT)/furi/flipper.c $(HOST)/port/furi_port.c
# furi without flipper.c (the app registry), so a lib unit test can link the
# libraries that now use furi (strings, check, threads) without the firmware.
FURI_TEST_SOURCES := $(ROOT)/furi/core/string.c $(ROOT)/furi/core/record.c \
	$(ROOT)/furi/core/pubsub.c $(ROOT)/furi/furi.c $(HOST)/port/furi_port.c
# Each lib/**/test/test_<name>.c is a unit test, built with every library into build_host/test_<name>.
LIB_SOURCES := $(shell find $(ROOT)/lib -name '*.c' -not -path '*/test/*')
LIB_TESTS := $(filter-out %/test_toolbox.c,$(shell find $(ROOT)/lib -path '*/test/test_*.c'))
LIB_TEST_BINARIES := $(patsubst %.c,$(BUILD)/%,$(notdir $(LIB_TESTS)))
APP_SOURCES := $(shell find $(ROOT)/applications -name '*.c')
APP_MANIFESTS := $(shell find $(ROOT)/applications -name application.fam)
HAL_SOURCES := $(wildcard $(HOST)/furi_hal/*.c)
REGISTRY := $(BUILD)/applications.c

FIRMWARE_SOURCES := $(FURI_SOURCES) $(LIB_SOURCES) $(APP_SOURCES) $(HAL_SOURCES) $(HOST)/main.c
FIRMWARE_OBJECTS := $(patsubst $(ROOT)/%.c,$(BUILD)/obj/%.o,$(FIRMWARE_SOURCES)) $(BUILD)/obj/applications_registry.o

.PHONY: all test unit run card clean

all: $(BUILD)/fox_one_host

$(BUILD)/obj/%.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(REGISTRY): $(APP_MANIFESTS) $(ROOT)/scripts/fam.py
	@mkdir -p $(BUILD)
	$(PYTHON) $(ROOT)/scripts/fam.py --applications $(ROOT)/applications --output $@

$(BUILD)/obj/applications_registry.o: $(REGISTRY)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/fox_one_host: $(FIRMWARE_OBJECTS)
	$(CC) $^ $(LDFLAGS) -o $@

# The simulated SD card: a folder, with what the end-to-end test expects to find.
card:
	@mkdir -p $(CARD)/subghz $(CARD)/nfc
	@printf 'Fox One host build: this folder is the SD card.\n' > $(CARD)/readme.txt

$(BUILD)/test_toolbox: $(ROOT)/lib/toolbox/test/test_toolbox.c $(wildcard $(ROOT)/lib/toolbox/*.c)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT)/lib/toolbox $^ $(LDFLAGS) -o $@

vpath test_%.c $(sort $(dir $(LIB_TESTS)))

$(BUILD)/test_%: test_%.c $(LIB_SOURCES) $(FURI_TEST_SOURCES)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $^ $(LDFLAGS) -o $@

unit: $(BUILD)/test_toolbox $(LIB_TEST_BINARIES)
	$(BUILD)/test_toolbox
	cd $(BUILD) && for test in $(notdir $(LIB_TEST_BINARIES)); do ./$$test || exit 1; done

test: unit all card
	$(PYTHON) $(ROOT)/scripts/host_test.py $(BUILD)/fox_one_host

run: all card
	ASAN_OPTIONS=detect_leaks=0 $(BUILD)/fox_one_host

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD)/obj -name '*.d' 2>/dev/null)
