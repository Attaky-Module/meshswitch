# Build with ESP-IDF v4.4.7, the version both firmwares are built with.
cmake_minimum_required(VERSION 3.16)
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(meshswitch_bootloader)
