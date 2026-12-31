# m3x_wifid: native WiFi connection-repair service (replaces m3x_wifi_fix.sh +
# m3x_wifictl.dex). Built into the ROM and started by init.m3x_wifid.rc.
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE       := m3x_wifid
LOCAL_MODULE_TAGS  := optional
LOCAL_SRC_FILES    := m3x_wifid.cpp
LOCAL_CPPFLAGS     := -std=c++17 -Wall -Wextra -Werror
include $(BUILD_EXECUTABLE)
