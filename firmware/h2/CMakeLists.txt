cmake_minimum_required(VERSION 3.16)

# Firmware for the ESP32-H2 on the Fox One board: an 802.15.4 radio that the
# main processor drives with text commands over a UART. See README.md.
set(COMPONENTS main)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(fox_h2)
