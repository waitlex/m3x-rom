# mt6757-common fork for Meizu M3X (m3x)

Upstream: [`JBWKZ2099/android_device_sony_mt6757-common`](https://github.com/JBWKZ2099/android_device_sony_mt6757-common),
branch `lineage-17.1-teak` (Sony Xperia XA1 / XA1 Plus MT6757 Android 10 bring-up,
known-working base).

Kept as a fork because the upstream tree hardcodes `device/sony/mt6757-common`,
`vendor/sony/mt6757-common`, `kernel/sony/mt6757` and only builds for the three
Sony codenames (`hinoki`, `redwood`, `teak`). All changes are mechanical:

- `device/sony/mt6757-common`  -> `device/mediatek/mt6757-common`
- `vendor/sony/mt6757-common`  -> `vendor/mediatek/mt6757-common`
- `kernel/sony/mt6757`         -> `kernel/mediatek/mt6757`
- `Android.mk`: `TARGET_DEVICE` filter now also accepts `m3x`

Deliberately **not** changed (still Sony-specific, still harmless to compile):

- `radio_bridge/` (only compiled for `hinoki`/`teak`, skipped for `m3x`)
- `rootdir/etc/init.sony-*.rc`, `rootdir/sbin/*` Sony boot hooks, `sepolicy/vendor/*` Sony TEE/secd types
- `mt6757.mk` is Sony's product makefile; `device/meizu/m3x/device.mk` is the
  Meizu product and does **not** inherit `mt6757.mk` (it reuses the board
  config, overlays, configs, shims, wifi_hal, wpa_supplicant_8_lib and the
  audio/camera/display compat bits)

## What the M3X bring-up still has to replace (higher-level, see ../../README.md)

- `rootdir/` boot flow (Sony's `bootbridge` hardcodes mmcblk0p38/p39; M3X
  system = p29, data = p31, metadata = p10 - see `device/meizu/m3x/rootdir/etc/fstab.mt6757`)
- Blobs are Android 6 (Flyme 5.2.8.3A) whereas upstream shims were written
  against Sony's Android 8 blobs. The shims and `configs/` remain the right
  starting point but each one must be re-validated against the M3X blob set.

## Current state (2027-01-02)

The tree is now a live LineageOS 17.1 (Android 10) device tree for M3X, built by GitHub Actions
(`.github/workflows/lineage-17.1-m3x.yml`, latest successful full ROM `ci59`) with a prebuilt
kernel-318 (`device/meizu/m3x/prebuilt/Image.gz-dtb`). Besides the original Sony→MTK path
renames, mt6757-common carries these M3X-specific pieces:

- **`libshims/`** — additional A10 compatibility shims compiled into `/system/lib(64)` and wired via
  `TARGET_LD_SHIM_LIBS` in `BoardConfigCommon.mk`:
  - `audio_accumulate/` (`libshim_audio_accumulate`): `accumulate_float` for AOSP `libaudioflinger`.
  - `audio_primary/` (`libshim_audio_primary`): stub for 8 removed A10 AudioSystem voice-unlock
    symbols + ICU `_55` → `libandroidicu` `_android` forwards; links `libutilscallstack`.
  - `hwc_gfx/` (`libshim_hwc_gfx`): old libui/libgui symbols for A6 `hwcomposer.mt6757.so`
    (`GraphicBuffer::lock/lockAsync`, legacy `GraphicBuffer` ctors in `hwc_gfx_gb.cpp`,
    `GraphicBufferMapper::lock`, `Fence`, `BufferQueue::createBufferQueue`, `IDumpTunnel::asInterface`,
    `SurfaceComposerClient::getBuiltInDisplay`, `GLConsumer::getCurrentBuffer`, plus
    `__pthread_gettid` for 32-bit `libvcodecdrv.so`/`libmtkjpeg.so`).
  - `ril_netutils/` (`libshim_ril_netutils`): `ifc_ccmni_md_cfg` / `ifc_set_txq_state` /
    `ifc_ipv6_trigger_rs` for `mtk-ril.so` / `mtk-rilmd2`.
  - Existing upstream shims (`agps_ssl`, `atcid_radio`, `fake_log_print`, `mnld_mutex`,
    `program_binary`, `sensor_log_message`) remain.
- **`memtrack/`** — `memtrack.mt6757` vendor HAL stub (32+64, returns 0 records) so
  `MemtrackProxy` / `Debug.getMemoryInfo` does not block system_server; added
  `device/meizu/m3x/device.mk` `PRODUCT_PACKAGES`.
- **`omx/MtkOMXPlugin.cpp`** — `isBrokenComponent()` no longer rejects `OMX.MTK.VIDEO.DECODER.*`
  / `OMX.MTK.VIDEO.ENCODER.AVC`, so the stock MTK OMX hardware decoders are enumerated.
- **`configs/media/`, `seccomp/`, `rootdir/etc/init.mt6757.rc`, `ueventd.mt6757.rc`** — MTK OMX
  codec XMLs / `mtk_omx_core.cfg`, appended 38-syscall `mediacodec.policy`, `/dev/Vcodec` 0666
  rules; packaged from `device/meizu/m3x/vdec/vdec.mk`.
- **Overlay** — `overlay/frameworks/base/core/res/res/values/config.xml` disables the doze dream
  (`config_dozeComponent` empty); M3X product-specific overlays (e.g. NetworkStack captive-portal
  URLs, light HAL service) live under `device/meizu/m3x/`.
- **Kernel** — `TARGET_PREBUILT_KERNEL` is set in `device/meizu/m3x/Android.mk` (not
  `BoardConfig.mk`; see README 2027-01-01 CI notes) and points at the kernel-318 prebuilt image.
  Kernel/DTB sources (k351 perf, mBack/TEEI/Goodix, DWS touch/charger/VOLUMEUP/KEY_HOME fixes)
  are tracked on branch `kernel-318` and in `kernel/patches/kernel-3.18-treble-ambient.patch` +
  `kernel/patches/m3x-perf-kernel.patch`.
