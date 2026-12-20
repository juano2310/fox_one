cmake_minimum_required(VERSION 3.16)

# Hardware target: a directory under targets/. fox1 is the board. (targets/host
# is the PC build and has its own Makefile, it is not an ESP-IDF target.)
if(NOT DEFINED FOX_TARGET)
    set(FOX_TARGET "fox1")
endif()

set(EXTRA_COMPONENT_DIRS
    "furi"
    "lib"
    "applications"
    "targets/${FOX_TARGET}/furi_hal"
)

# Build only what main depends on (keeps the build short).
set(COMPONENTS main)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(fox_one)
