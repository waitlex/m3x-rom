LOCAL_PATH := $(call my-dir)

ifneq ($(filter m3x,$(TARGET_DEVICE)),)

# Kernel: ship the kernel-318 branch's CI-built Image.gz-dtb (charging i2c3,
# touch, m3b/mBack, TEEI, VOLUMEUP, KEY_HOME, perf) instead of compiling the
# LCM-MTK cm-14.1 kernel (that tree stays synced at kernel/mediatek/mt6757 and
# still provides headers_install for Soong's generated_kernel_headers).
#
# These two lines must live in the Android.mk phase (after config.mk has
# dumped soong.variables, before build/make/core/Makefile includes
# vendor/lineage/build/tasks/kernel.mk).  Putting TARGET_PREBUILT_KERNEL in
# BoardConfig.mk breaks the build in an unrelated place:
#   - vendor/lineage/config/BoardConfigKernel.mk does
#         ifneq ($(TARGET_PREBUILT_KERNEL),)
#         TARGET_KERNEL_SOURCE :=
#         endif
#     and BoardConfigSoong.mk immediately exports TARGET_KERNEL_SOURCE to
#     Soong; with an empty value vendor/lineage/build/soong's
#     generated_kernel_includes runs `make -C  O=... headers_install`, which
#     dies with "make: *** O=...: No such file or directory" (run 53005261350).
#   - vendor/lineage/build/tasks/kernel.mk (included later from
#     core/Makefile) only copies TARGET_PREBUILT_KERNEL when
#     $(wildcard $(TARGET_KERNEL_SOURCE)) is empty, so TARGET_KERNEL_SOURCE
#     has to be cleared here as well.
TARGET_PREBUILT_KERNEL := device/meizu/m3x/prebuilt/Image.gz-dtb
TARGET_KERNEL_SOURCE :=

include $(call all-makefiles-under,$(LOCAL_PATH))
endif
