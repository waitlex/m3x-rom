LOCAL_PATH := $(call my-dir)

# Android 10 memtrack@1.0 passthrough service needs a legacy
# /vendor/lib(64)/hw/memtrack.<variant>.so.  Without it the service exits and
# system_server blocks in Debug.getMemoryInfo() long enough for Watchdog to
# kill it (boot loop at the boot animation).
include $(CLEAR_VARS)

LOCAL_SRC_FILES := memtrack.c

LOCAL_C_INCLUDES := \
    hardware/libhardware/include

LOCAL_MODULE := memtrack.mt6757
LOCAL_MODULE_RELATIVE_PATH := hw
LOCAL_VENDOR_MODULE := true
LOCAL_MULTILIB := both

LOCAL_CFLAGS := -O2 -Wno-unused-parameter
include $(BUILD_SHARED_LIBRARY)
