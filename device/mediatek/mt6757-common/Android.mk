#
# Copyright 2020 The LineageOS Project.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#

LOCAL_PATH := $(call my-dir)

ifneq ($(filter hinoki redwood teak,$(TARGET_DEVICE)),)
include $(call all-makefiles-under,$(LOCAL_PATH))
include $(CLEAR_VARS)
endif

# Meizu M3X: only the platform-generic pieces are reused. Sony-only modules
# (radio_bridge, tools, libhidl re-wrappers, Sony rootdir/init packaging and
# the McTee keystore/gatekeeper symlinks) are intentionally left out.
ifeq ($(TARGET_DEVICE),m3x)
# Save the root: included makefiles overwrite LOCAL_PATH with their own dir.
MTK_COMMON_ROOT := $(LOCAL_PATH)
include $(MTK_COMMON_ROOT)/libshims/Android.mk
include $(MTK_COMMON_ROOT)/memtrack/Android.mk
include $(MTK_COMMON_ROOT)/omx/Android.mk
include $(MTK_COMMON_ROOT)/wifi_hal/Android.mk
include $(MTK_COMMON_ROOT)/wpa_supplicant_8_lib/Android.mk
include $(MTK_COMMON_ROOT)/vndk/Android.mk
include $(CLEAR_VARS)
endif
