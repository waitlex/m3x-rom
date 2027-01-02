# m3x_bootguard: boot-stall watchdog, built into the ROM and started from
# init.m3x_bootguard.rc at early-init. If sys.boot_completed never becomes 1
# within persist.m3x.bootguard.timeout seconds (default 240), it snapshots
# logcat/dmesg to /cache/m3x_bootguard/ and reboots into recovery.
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE       := m3x_bootguard
LOCAL_MODULE_TAGS  := optional
LOCAL_MULTILIB     := 64
LOCAL_SRC_FILES    := m3x_bootguard.c
LOCAL_CFLAGS       := -Wall -Wextra -Werror
include $(BUILD_EXECUTABLE)
