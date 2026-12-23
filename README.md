# Meizu M3X (m3x / M682Q) — LineageOS 17.1 (Android 10) bring-up

A LineageOS 17.1 device tree + vendor blob extraction for the Meizu M3X
(MT6757 / Helio P20, Flyme 5.2.8.3A / Android 6.0.1), assembled by reusing the
existing community trees and tools instead of writing anything from zero.

**State: trees, blobs and build scripts are in place; the ROM has not been
compiled or booted yet** (this Mac has no Linux/x86_64 build environment and
52 GB free disk, AOSP 10 needs ~200 GB). Everything below marked 未验证 needs a
first build on a Linux host / the CI workflow.

## Bring-up status — 2026-12-23: boots (sys.boot_completed=1)

- CI ROM build (`run 50815776966`, commit `100fac5`) + self-built 3.18.31
  kernel `boot-k318b.img` (p25) + custom initramfs (watchdog / SELinux load /
  ELOOP + charger-mode fixes) + injected system image (p29) boot to the
  LineageOS 17.1 setup wizard. Screenshot: `/private/tmp/m3x-loop/boot13/screen.png`.
- Key HAL fixes that got it there: A10 audio policy libs rebuilt from
  LineageOS 17.1 (`mods3`), `libaudiopolicyservice` etc. restored to AOSP
  versions, graphics/binder shims (`libmtkshim_gfx/aud/ion`), memtrack stubs,
  `libvcodecdrv.so` `__pthread_gettid` -> `gettid` symbol redirect (32-bit
  EGL load), and `libandroid_servers.so` `IGnss::getService` PLT stub returning
  null (no MTK GNSS HIDL service yet — GPS is non-functional, boot no longer
  blocks on it).
- Known gaps: `/system/bin/sdcard` aborts (sdcardfs/FUSE), GPS, camera
  provider, OMX service symbol, thermal HAL crashes -> next round.
- Working images/scripts live outside the repo in `/private/tmp/m3x-loop/`
  (`auto_flash.sh`, `watch_boot*.sh`, `fix20`/`fix25`, `mods3`).

## Layout

```
device/mediatek/mt6757-common/   fork of JBWKZ2099 XA1 lineage-17.1-teak common tree
device/meizu/m3x/                M3X device tree (LOS 17.1)
vendor/meizu/m3x/                extracted blobs + generated makefiles (213 MB, 640 files)
local_manifests/m3x.xml          repo local manifest (kernel)
build.sh                         Linux build driver (repo sync + overlay + mka bacon)
.github/workflows/lineage-17.1-m3x.yml          GitHub Actions build workflow (ubuntu-22.04)
tools/gen_proprietary_files.py   regenerates proprietary-files.txt from the live phone
tools/pull_device_blobs.py       pulls the listed blobs via `su -c cat` into build/dump
tools/lineage/extract_utils.sh   LineageOS 17.1 extraction helper (vendored, used as-is)
refs/                            shallow clones of the upstream trees we borrowed from
device-info/                     probe outputs + stock boot.img / fstab / init rc / kernel image
```

## Reused upstream work

| Source | What was reused |
|---|---|
| [`JBWKZ2099/android_device_sony_mt6757-common`](https://github.com/JBWKZ2099/android_device_sony_mt6757-common) (`lineage-17.1-teak`) | The complete MT6757 Android 10 BoardConfig (kernel offsets, Mali/display/audio/wifi flags), HIDL compatibility matrix + manifest, libshims, wifi_hal, wpa_supplicant_8_lib, vndk, configs, overlays, patches. Forked to `device/mediatek/mt6757-common` with only path rewrites (`sony` → `mediatek`) and an `m3x` build guard. |
| [`Zaheer-P/android_device_mt6757_common`](https://github.com/Zaheer-P/android_device_mt6757_common) | Cross-checked MT6757 generic tree (referenced in `refs/`). |
| [`meizucustoms/android_device_meizu_m3s`](https://github.com/meizucustoms/android_device_meizu_m3s) | Meizu sibling (MT6755) tree: the curated blob list used as the seed for `proprietary-files.txt`, camera feature XML, keylayout/partition conventions. |
| [`meizucustoms/android_device_meizu_m1721`](https://github.com/meizucustoms/android_device_meizu_m1721) + `proprietary_vendor_meizu_17.1` | Modern Meizu tree layout reference. |
| [`meizucustoms/rbuild`](https://github.com/meizucustoms/rbuild), `lmdw`, `prfgen` | Reference for build/local-manifest/blob-list workflow. |
| [`LineageOS/android_vendor_lineage`](https://github.com/LineageOS/android_vendor_lineage) `lineage-17.1` `build/tools/extract_utils.sh` | Used unmodified to generate `vendor/meizu/m3x/{Android.bp,Android.mk,m3x-vendor.mk,BoardConfigVendor.mk}` and to copy/pin blobs. |
| [`LCM-MTK/android_kernel_mediatek_mt6757`](https://github.com/LCM-MTK/android_kernel_mediatek_mt6757) (`cm-14.1`) | Kernel source referenced by `local_manifests/m3x.xml` (defconfigs `tk6757_66_n1_defconfig`, `tk6757_66_n1_debug_defconfig`). Not cloned locally yet (1.1 GB repo, 未验证). |

## Facts taken from the live phone (M92QACPTWY3CB, probed 2026-12-20)

- Platform `mt6757`, GPU Mali-T880 MP2, arm64 + arm, 3 GB RAM, 1080×1920 @ 480 dpi
  (panel `ft8716_fhd_vdo_sharp`), Android 6.0.1 / Flyme 5.2.8.3A, kernel 3.18.31.
- **Boot image header** (parsed from the pulled stock `boot.img`): page_size 2048,
  kernel base `0x40078000` (loaded `0x40080000`), ramdisk `0x45000000`, second
  `0x40f00000`, tags `0x44000000`, stock cmdline `bootopt=64S3,32N2,64N2`,
  kernel `3.18.31-user-g27f105c` Image.gz + appended DTB.
- **Partitions** (`blockdev --getsize64`): boot 16 MB, recovery 30 MB,
  system 2.5 GB (`mmcblk0p29`), cache 432 MB (`p30`), userdata 25.4 GB (`p31`),
  metadata `p10`, custom `p3`, frp `p7`, nvdata `p9`, nvcfg `p8`, persist `p14`,
  protect1/2 `p11`/`p12`, tee1/2 `p27`/`p28`. No separate vendor partition.
- **Vendor layout**: non-Treble Android 6 style — `/system/vendor` (46 MB, 11
  files: gralloc, libGLES_mali, dirac, libLifevibes, clearkey), `/system/etc/firmware`
  (23 modem/WiFi/power files), 537 32-bit + 491 64-bit libs, 380 binaries,
  HALs in `/system/lib(64)/hw` (`audio.primary.mt6757`, `camera.mt6757`,
  `gralloc.mt6757`, `hwcomposer.mt6757`, `lights.mt6757`, `gps.mt6757`,
  `sensors.mt6757`, `fingerprint.default`, `gatekeeper.mt6757`, `keystore.mt6757`).
- No `/proc/config.gz`, no embedded IKCONFIG in the kernel → kernel `.config` on
  the device is 未验证.

## What was produced

- `device/meizu/m3x/`: `BoardConfig.mk` (M3X partitions/boot header/cmdline),
  `lineage_m3x.mk`, `device.mk` (HIDL HAL package set + config copies, adapted
  from the common product makefile, `PRODUCT_SHIPPING_API_LEVEL := 23` for the
  legacy non-Treble path), `AndroidProducts.mk`, `extract-files.sh`,
  `setup-makefiles.sh`, `system.prop`, `rootdir/{Android.mk,etc/fstab.mt6757,etc/init.m3x.rc}`,
  `overlay/` (config.xml, power_profile.xml with the real little-cluster
  frequencies), `sepolicy/vendor/` (minimal wmtWifi/ccci contexts), `configs/`.
- `device/meizu/m3x/proprietary-files.txt`: 642 entries (640 extracted, 2 were
  0-byte placeholders in stock firmware and were dropped).
- `vendor/meizu/m3x/`: 640 blobs (213 MB) + Lineage-generated `Android.bp`,
  `Android.mk`, `m3x-vendor.mk`, `BoardConfigVendor.mk`.
- `build/dump/system/`: the 211 MB pulled dump that `extract-files.sh` consumed.

## Build

Android 10 only builds on **x86_64 Linux** (~150 GiB free disk, 16 GB RAM).
This Mac (M4, macOS, 52 GB free) cannot compile it locally — all the ways to
get a build host without owning an x86_64 Linux box (hourly cloud VM, GitHub
Actions, WSL2, why UTM VMs don't work) are written up in
[`docs/BUILD-OPTIONS.md`](docs/BUILD-OPTIONS.md).

```sh
# fresh Ubuntu 20.04/22.04 x86_64 host (cloud VM / WSL2):
./build.sh --setup-deps     # or: bash scripts/provision_ubuntu.sh
./build.sh                  # repo init/sync, overlay trees, mka bacon
```

`build.sh` flags: `--setup-deps`, `--sync-only`, `--no-sync`,
`--allow-small-disk`; env: `LINEAGE_SRC`, `JOBS`, `SYNC_JOBS`.
It refuses non-Linux / non-x86_64 hosts, root sessions, <150 GiB free disk
and <6 GiB RAM+swap up front instead of dying three hours in.

Zero-cost alternative: push this folder to a GitHub repo (it is already
`git init`-ed with a first commit; `build/` and `refs/` are ignored) and run
`.github/workflows/lineage-17.1-m3x.yml` via workflow_dispatch — ubuntu-22.04 runner with
aggressive disk cleanup; the runner's 14 GB SSD makes a full `bacon` a long
shot, see the doc.

Re-extracting blobs from the phone after editing the list:

```sh
python3 tools/gen_proprietary_files.py --serial <SERIAL>   # optional refresh
python3 tools/pull_device_blobs.py --serial <SERIAL>       # -> build/dump/system
cd tree && bash device/meizu/m3x/extract-files.sh "$PWD/../build/dump/system"
# copy tree/vendor/meizu/m3x -> ../vendor/meizu/m3x
```

## 未验证 / expected first-build work

Everything below is the honest delta between an Android 8-blob Sony tree and
an Android 6-blob Meizu phone; the tree is structured for it but it is not
proven until a build runs:

1. **Compile pass** — no build has been attempted; the fork may still pull in
   a module that only exists for Sony (guards are in `device/mediatek/mt6757-common/Android.mk`,
   `radio_bridge/`, `rootdir/`).
2. **Kernel** — kernel source is `kernel/mediatek/mt6757` (`LCM-MTK`, cm-14.1);
   defconfig name `tk6757_66_n1_defconfig` is from the repo listing but the
   kernel has not been compiled against the LOS 17.1 build system, and
   `skip_initramfs root=/dev/mmcblk0p29` on the Flyme 3.18 kernel is untested
   (fallback: use a normal Android 10 first-stage-init ramdisk).
3. **HAL glue** — the Sony shims/patches (`bootbridge`, `radio_bridge`, TEE
   `secd`/`idd`, `libaudiocompensation*` copies in common `mt6757.mk`) are
   Sony-specific and are not used by the m3x product; Meizu equivalent bits
   (rild/telephony with `mediatek-telephony-common.jar`, trustonic TEE for
   gatekeeper/keymaster, MTK camera HAL1) still need porting on top of the
   Android 6 blobs.
4. **Vendor blobs vs Android 10** — 640 blobs are from API 23; several will
   need `libhidl` shims / namespace fixes / fixes akin to the common tree's
   `audio-compat`, `camera-compat`, `ril-compat` (those compat libs are the
   Sony ones, re-check against the M3X blobs).
5. **SELinux** — build runs `androidboot.selinux=permissive`; the M3X policy is
   minimal (wmtWifi/ccci types only).
