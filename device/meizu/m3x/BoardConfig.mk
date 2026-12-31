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

DEVICE_PATH := device/meizu/m3x

# Inherit the shared MT6757 board configuration.
# Forked from JBWKZ2099/android_device_sony_mt6757-common (lineage-17.1-teak),
# paths rewritten to device/mediatek/mt6757-common. Every M3X-specific value
# below overrides the common defaults.
include device/mediatek/mt6757-common/BoardConfigCommon.mk

# Platform (MT6757 / Helio P20, Mali-T880 MP2)
TARGET_BOARD_PLATFORM := mt6757
TARGET_BOARD_PLATFORM_GPU := mali-t880mp2
TARGET_BOOTLOADER_BOARD_NAME := mt6757

# Architecture (MT6757: 4x Cortex-A53 @2.3GHz + 4x Cortex-A53 @1.6GHz)
TARGET_ARCH := arm64
TARGET_ARCH_VARIANT := armv8-a
TARGET_CPU_ABI := arm64-v8a
TARGET_CPU_ABI2 :=
TARGET_CPU_VARIANT := cortex-a53

TARGET_2ND_ARCH := arm
TARGET_2ND_ARCH_VARIANT := armv8-a
TARGET_2ND_CPU_ABI := armeabi-v7a
TARGET_2ND_CPU_ABI2 := armeabi
TARGET_2ND_CPU_VARIANT := cortex-a53
TARGET_USES_64_BIT_BINDER := true

# Assert
TARGET_OTA_ASSERT_DEVICE := M3X,m3x,M682Q,M6826

# Kernel / boot image.
# base, offsets and page size parsed from the stock Flyme 5.2.8.3A boot.img
# (device M92QACPTWY3CB, 2026-12-20):
#   kernel_addr 0x40080000 ramdisk_addr 0x45000000
#   second_addr 0x40f00000 tags_addr 0x44000000 page_size 2048
BOARD_KERNEL_BASE := 0x40078000
BOARD_KERNEL_PAGESIZE := 2048
BOARD_KERNEL_OFFSET := 0x00008000
BOARD_RAMDISK_OFFSET := 0x04f88000
BOARD_SECOND_OFFSET := 0x00e88000
BOARD_TAGS_OFFSET := 0x03f88000
BOARD_MKBOOTIMG_ARGS := \
    --kernel_offset $(BOARD_KERNEL_OFFSET) \
    --ramdisk_offset $(BOARD_RAMDISK_OFFSET) \
    --second_offset $(BOARD_SECOND_OFFSET) \
    --tags_offset $(BOARD_TAGS_OFFSET)

# Stock system partition is mmcblk0p29 (no separate vendor partition).
# skip_initramfs + root=/dev/mmcblk0p29 mirrors the scheme the MT6757 common
# tree uses on the XA1; on the Flyme 3.18 kernel this is 未验证 until first boot.
BOARD_KERNEL_CMDLINE := \
    bootopt=64S3,32N2,64N2 \
    androidboot.selinux=permissive audit=0 \
    skip_initramfs root=/dev/mmcblk0p29 rootwait ro init=/init

BOARD_KERNEL_IMAGE_NAME := Image.gz-dtb
TARGET_KERNEL_SOURCE := kernel/mediatek/mt6757
TARGET_KERNEL_ARCH := arm64
TARGET_KERNEL_CONFIG := tk6757_66_n1_defconfig

# Kernel: the boot image ships the kernel-318 branch's CI-built Image.gz-dtb
# (device/meizu/m3x/prebuilt/, charging i2c3, touch, m3b/mBack, TEEI, VOLUMEUP,
# KEY_HOME, perf) instead of the LCM-MTK cm-14.1 kernel.  TARGET_PREBUILT_KERNEL
# is deliberately set in device/meizu/m3x/Android.mk (Android.mk phase), not
# here: setting it in BoardConfig makes vendor/lineage BoardConfigKernel.mk
# clear TARGET_KERNEL_SOURCE before BoardConfigSoong.mk exports it to Soong,
# which breaks vendor/lineage/build/soong:generated_kernel_includes
# (`make -C  ...` with an empty dir).  See the long comment in Android.mk.

# System-as-root, non-Treble: the system image is the root filesystem and the
# MTK vendor tree keeps living in /system/vendor.
BOARD_BUILD_SYSTEM_ROOT_IMAGE := true
TARGET_COPY_OUT_VENDOR := system/vendor

# Partitions (blockdev --getsize64 on the live M3X, 2026-12-20)
BOARD_BOOTIMAGE_PARTITION_SIZE := 16777216
BOARD_RECOVERYIMAGE_PARTITION_SIZE := 31457280
BOARD_SYSTEMIMAGE_PARTITION_SIZE := 2684354560
BOARD_CACHEIMAGE_PARTITION_SIZE := 452984832
BOARD_USERDATAIMAGE_PARTITION_SIZE := 27258748928
BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_CACHEIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := ext4
BOARD_HAS_LARGE_FILESYSTEM := true
TARGET_USERIMAGES_USE_EXT4 := true
TARGET_USES_MKE2FS := true
BOARD_FLASH_BLOCK_SIZE := 131072
BOARD_USES_METADATA_PARTITION := true

# Recovery
TARGET_RECOVERY_FSTAB := $(DEVICE_PATH)/rootdir/etc/recovery.fstab
TARGET_RECOVERY_PIXEL_FORMAT := "RGBA_8888"
TARGET_RECOVERY_DEVICE_DIRS += $(DEVICE_PATH)

# Display: 5.5" 1080x1920 IPS (Sharp FT8716, lcm=1-ft8716_fhd_vdo_sharp)
TARGET_SCREEN_HEIGHT := 1920
TARGET_SCREEN_WIDTH := 1080
TARGET_BOOTANIMATION_HALF_RES := true

# Audio
BOARD_USES_ALSA_AUDIO := true

# Bluetooth / WiFi (MTK consys, /dev/wmtWifi)
BOARD_HAVE_BLUETOOTH := true
BOARD_BLUETOOTH_DOES_NOT_USE_RFKILL := true

# RIL: build the AOSP rild + libril (HIDL IRadio bridge) so a standard
# Radio HAL can be served from mtk-ril.so via libm3xrilshim.so (see
# rilshim/).  mtk-ril.so is the stock Flyme A6 vendor RIL (RIL_InitSocket).
# ENABLE_VENDOR_RIL_SERVICE must be EMPTY (not "false"): hardware/ril/rild
# is guarded with `ifndef ENABLE_VENDOR_RIL_SERVICE`.  The old stock
# mtkrild + Sony ril-proxy pair stays in the tree only until this path works.
BOARD_PROVIDES_LIBRIL := false
ENABLE_VENDOR_RIL_SERVICE :=

# SELinux
BOARD_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/vendor

# Properties
TARGET_SYSTEM_PROP := $(DEVICE_PATH)/system.prop

# Seccomp (BoardConfigCommon points at $(DEVICE_PATH)/seccomp; ours lives in the common tree)
BOARD_SECCOMP_POLICY := $(COMMON_PATH)/seccomp

# Legacy blob tree copies stock MTK binaries to system/bin paths that also carry
# AOSP module install rules (pppd, uiautomator, ...). Let the later copy rule
# win instead of chasing every collision one CI run at a time.
BUILD_BROKEN_DUP_RULES := true

# Disk + time budget on the free 14 GB-SSD runner: only preopt the boot image
# and system server (same mode eng builds use). Other apps JIT at runtime,
# which is fine for bring-up and saves several GB of odex/vdex in out/.
WITH_DEXPREOPT_BOOT_IMG_AND_SYSTEM_SERVER_ONLY := true
