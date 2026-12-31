# Meizu M3X hardware video decoding (MTK OMX video decoder stack)
#
# Everything the OMX.MTK.VIDEO.DECODER.* components need is baked into the
# ROM image; no /data scripts or bind mounts are involved:
#   - libMtkOmxVdecEx.so / libClearMotionFW.so / librc.so / libm3xfence.so /
#     libmtkshim_gfx.so / libperfservicenative.so are packaged as prebuilts
#     from vendor/meizu/m3x/proprietary (see m3x-vendor.mk).
#   - media_codecs_mediatek_video.xml / media_codecs_performance.xml enable
#     the MTK hardware decoders (packaged by device.mk).
#   - seccomp additional policy, mtk_omx_core.cfg and the /dev/Vcodec
#     permissions are installed here.

PRODUCT_PACKAGES += \
    init.m3x_vdec.rc

PRODUCT_COPY_FILES += \
    device/mediatek/mt6757-common/seccomp/mediacodec.policy:system/vendor/etc/seccomp_policy/mediacodec.policy \
    device/mediatek/mt6757-common/configs/media/mtk_omx_core.cfg:system/etc/mtk_omx_core.cfg \
    device/mediatek/mt6757-common/rootdir/etc/init.mt6757.rc:system/vendor/etc/init/hw/init.mt6757.rc \
    device/mediatek/mt6757-common/rootdir/etc/ueventd.mt6757.rc:system/vendor/ueventd.rc
