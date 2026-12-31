LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE       := m3x_mbackd
LOCAL_MODULE_TAGS  := optional
LOCAL_MULTILIB     := 64
LOCAL_SRC_FILES    := m3x_mbackd.c
LOCAL_SHARED_LIBRARIES := liblog libdl
include $(BUILD_EXECUTABLE)

include $(CLEAR_VARS)
LOCAL_MODULE       := m3x_mback.rc
LOCAL_MODULE_TAGS  := optional
LOCAL_MODULE_CLASS := ETC
LOCAL_SRC_FILES    := m3x_mback.rc
LOCAL_MODULE_PATH  := $(TARGET_OUT_ETC)/init
include $(BUILD_PREBUILT)
