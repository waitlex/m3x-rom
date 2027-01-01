LOCAL_PATH := $(call my-dir)

# Program Binary Service Shim
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    program_binary/program_binary.cpp

LOCAL_SHARED_LIBRARIES := \
    libcutils

LOCAL_MODULE := libshim_program_binary

LOCAL_CFLAGS := -O3 -Wno-unused-variable -Wno-unused-parameter
LOCAL_PROPRIETARY_MODULE := true
include $(BUILD_SHARED_LIBRARY)

# Android 8 generated radio HIDL helpers used by the stock ATCI client.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    atcid_radio/atcid_radio.cpp

LOCAL_SHARED_LIBRARIES := \
    libc++

LOCAL_MODULE := libshim_atcid_radio
LOCAL_MULTILIB := 64
LOCAL_CFLAGS := -O3
include $(BUILD_SHARED_LIBRARY)

# Android 10 aborts when the Oreo GNSS daemon destroys an already-destroyed
# mutex while tearing down its worker threads.  Scope the compatibility rule
# to mnld via LD_PRELOAD instead of weakening bionic globally.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    mnld_mutex/mnld_mutex.cpp

LOCAL_SHARED_LIBRARIES := \
    libdl

LOCAL_MODULE := libshim_mnld_mutex
LOCAL_MULTILIB := 32
LOCAL_CFLAGS := -O3 -Wno-cast-align
LOCAL_PROPRIETARY_MODULE := true
include $(BUILD_SHARED_LIBRARY)

# Android 8 AGPS OpenSSL ABI compatibility.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    agps_ssl/agps_ssl.cpp

LOCAL_SHARED_LIBRARIES := \
    libssl

LOCAL_MODULE := libshim_agps_ssl
LOCAL_MULTILIB := 32
LOCAL_CFLAGS := -O3
LOCAL_PROPRIETARY_MODULE := true
include $(BUILD_SHARED_LIBRARY)

# Android 8 libbase ABI compatibility for the proprietary sensor HAL.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    sensor_log_message/sensor_log_message.cpp

LOCAL_SHARED_LIBRARIES := \
    libbase

LOCAL_MODULE := libshim_sensor_log_message

LOCAL_CFLAGS := -O3 -Wno-unused-parameter
LOCAL_PROPRIETARY_MODULE := true
include $(BUILD_SHARED_LIBRARY)

# AAL Service Shim
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    fake_log_print/fake_log_print.cpp

LOCAL_SHARED_LIBRARIES := \
    liblog

LOCAL_MODULE := libshim_fake_log_print

LOCAL_CFLAGS := -O3 -Wno-unused-variable -Wno-unused-parameter
LOCAL_PROPRIETARY_MODULE := true
include $(BUILD_SHARED_LIBRARY)

# LineageOS 17.1 libaudioflinger references accumulate_float() which is not
# exported by the audio_utils library in this tree; provide it via LD_SHIM_LIBS.
# System partition: audioserver is a system process and cannot load /vendor libs.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    audio_accumulate/audio_accumulate.cpp

LOCAL_MODULE := libshim_audio_accumulate

LOCAL_CFLAGS := -O2
LOCAL_MULTILIB := both
include $(BUILD_SHARED_LIBRARY)

# Flyme Android 6 hwcomposer.mt6757.so blob (32+64) expects pre-Android-10
# libui/libgui entry points (GraphicBuffer::lock/lockAsync, GraphicBufferMapper::lock,
# Fence ctor/dtor, BufferQueue::createBufferQueue 3-arg overload).
# Installed on /system so the blob's own namespace can load it via LD_SHIM_LIBS.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    hwc_gfx/hwc_gfx.c \
    hwc_gfx/hwc_gfx_gb.cpp

LOCAL_C_INCLUDES := \
    frameworks/native/libs/ui/include \
    system/core/libcutils/include \
    system/core/libnativebase/include

LOCAL_SHARED_LIBRARIES := \
    libdl \
    liblog \
    libui \
    libutilscallstack

LOCAL_MODULE := libshim_hwc_gfx

LOCAL_CFLAGS := -O2 -Wno-unused-parameter
LOCAL_MULTILIB := both
include $(BUILD_SHARED_LIBRARY)

# Flyme Android 6 audio.primary.mt6757.so blob (32+64) references AudioSystem
# voice-unlock helpers removed in Android 10; provide inert stubs so the HAL
# can be loaded eagerly by audioserver.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    audio_primary/audio_primary.c

LOCAL_SHARED_LIBRARIES := \
    libdl \
    libutilscallstack

LOCAL_MODULE := libshim_audio_primary

LOCAL_CFLAGS := -O2 -Wno-unused-parameter
LOCAL_MULTILIB := both
include $(BUILD_SHARED_LIBRARY)

# Flyme Android 6 RIL blobs (mtk-ril.so / mtk-rilmd2.so) reference three MTK
# vendor extensions of libnetutils that AOSP 10 libnetutils no longer exports.
# Provide them in a shim and attach it with LD_SHIM_LIBS.
include $(CLEAR_VARS)

LOCAL_SRC_FILES := \
    ril_netutils/ril_netutils.c

LOCAL_MODULE := libshim_ril_netutils

LOCAL_CFLAGS := -O2 -Wno-unused-parameter
LOCAL_MULTILIB := both
include $(BUILD_SHARED_LIBRARY)
