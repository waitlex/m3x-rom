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
