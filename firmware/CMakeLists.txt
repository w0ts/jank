# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.16)
# ESP-IDF's usb component with third_party/idf-usb-shared-ctrl-chan.patch (control pipes hold a host channel only while a transfer
# runs, docs/usb.md "Host channels"): scripts/patch_idf_usb.sh makes the copy, scripts/build.sh runs it. A component of the same name in
# EXTRA_COMPONENT_DIRS takes the place of ESP-IDF's own.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../third_party/usb")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(jank)
