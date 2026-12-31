# M3X IMS/VoLTE ROM-level stack. Native m3x_mobiled replaces all old
# /data/local/tmp shell boot scripts; binaries/configs are packaged here.
LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE       := m3x_mobiled
LOCAL_MODULE_TAGS  := optional
LOCAL_SRC_FILES    := m3x_mobiled.cpp
LOCAL_CPPFLAGS     := -std=c++17 -O2 -Wall -Wextra
include $(BUILD_EXECUTABLE)

include $(CLEAR_VARS)
LOCAL_MODULE       := imspa_cli_new
LOCAL_MODULE_TAGS  := optional
LOCAL_MODULE_CLASS := EXECUTABLES
LOCAL_SRC_FILES    := prebuilt/imspa_cli_new
LOCAL_MODULE_PATH  := $(TARGET_OUT)/bin
include $(BUILD_PREBUILT)

# Prebuilt APKs must be BUILD_PREBUILT modules: LineageOS core/Makefile
# rejects any *.apk entry in PRODUCT_COPY_FILES.
include $(CLEAR_VARS)
LOCAL_MODULE       := M3xImsService
LOCAL_MODULE_TAGS  := optional
LOCAL_MODULE_CLASS := APPS
LOCAL_MODULE_SUFFIX := $(COMMON_ANDROID_PACKAGE_SUFFIX)
LOCAL_CERTIFICATE  := PRESIGNED
LOCAL_DEX_PREOPT   := false
LOCAL_SRC_FILES    := apk/M3xImsService.apk
LOCAL_MODULE_PATH  := $(TARGET_OUT_APPS)/M3xImsService
include $(BUILD_PREBUILT)

# Runtime resource overlay (same target path the tree used before:
# /system/product/overlay/M3xImsOverlay/M3xImsOverlay.apk).
include $(CLEAR_VARS)
LOCAL_MODULE       := M3xImsOverlay
LOCAL_MODULE_TAGS  := optional
LOCAL_MODULE_CLASS := APPS
LOCAL_MODULE_SUFFIX := $(COMMON_ANDROID_PACKAGE_SUFFIX)
LOCAL_CERTIFICATE  := PRESIGNED
LOCAL_DEX_PREOPT   := false
LOCAL_SRC_FILES    := apk/M3xImsOverlay.apk
LOCAL_MODULE_PATH  := $(TARGET_OUT)/product/overlay/M3xImsOverlay
include $(BUILD_PREBUILT)
