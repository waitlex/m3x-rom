#
# Copyright (C) 2026 The LineageOS Project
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

# Inherit from the device makefile.
$(call inherit-product, device/meizu/m3x/device.mk)

# Microtrust TEEI + Goodix GF318M mBack native daemon and init service.
$(call inherit-product, device/meizu/m3x/mback/mback.mk)

# MTK OMX hardware video decoder stack (configs, seccomp policy, Vcodec perms).
$(call inherit-product, device/meizu/m3x/vdec/vdec.mk)

# Inherit some common LineageOS stuff.
$(call inherit-product, vendor/lineage/config/common_full_phone.mk)

PRODUCT_NAME := lineage_m3x
PRODUCT_DEVICE := m3x
PRODUCT_BRAND := Meizu
PRODUCT_MODEL := M3X
PRODUCT_MANUFACTURER := Meizu

PRODUCT_GMS_CLIENTID_BASE := android-meizu

# Fingerprint: Flyme 5.2.8.3A (Android 6.0.1, MMB29U)
BUILD_FINGERPRINT := Meizu/meizu_M3X/M3X:6.0.1/MMB29U/1491465729:user/release-keys
