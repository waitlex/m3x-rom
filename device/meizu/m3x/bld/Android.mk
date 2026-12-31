# M3X native backlight bridge daemon (replaces m3x_bl_keepalive.sh).
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE       := m3x_bld
LOCAL_MODULE_TAGS  := optional
LOCAL_SRC_FILES    := m3x_bld.cpp
LOCAL_CPPFLAGS     := -std=c++17 -O2 -Wall -Wextra
include $(BUILD_EXECUTABLE)
