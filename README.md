# Meizu M3X (m3x / M682Q) — LineageOS 17.1 (Android 10) bring-up

> **多会话协作：开工前先读 [COORDINATION.md](COORDINATION.md)。** 同一台真机被多个会话共用：
> 禁止 `cat /proc/mtk_battery_cmd/current_cmd`（读即关充电）、禁止自行 reboot/关机、
> 重负载压测要在 COORDINATION.md 里登记串行、电源类节点只有充电会话能动。

A LineageOS 17.1 device tree + vendor blob extraction for the Meizu M3X
(MT6757 / Helio P20, Flyme 5.2.8.3A / Android 6.0.1), assembled by reusing the
existing community trees and tools instead of writing anything from zero.

**State (2027-01-02 00:00 CST):**

- **Repo**: `main` HEAD `6f4fdea`（代码 HEAD `3b3b294`，另有文档提交 `844fc7f`/`6f4fdea`）；
  `kernel-318` 分支 HEAD `e12535b`（含 k351 性能内核 + mBack/TEEI/Goodix + 触控 DWS 修复 + 充电 i2c-3 + 音量加 + KEY_HOME），
  预编译内核对齐为 `device/meizu/m3x/prebuilt/Image.gz-dtb`（7,648,876 B，md5 `8d0686fab574e2946cbdc91d589d343e`，尾部 DTB `b57b8a55…`）。
- **整包构建**: GitHub Actions 整包 workflow 已打通并带 kernel-318 预编译内核（`TARGET_PREBUILT_KERNEL` 在 `device/meizu/m3x/Android.mk` 设置，不能放回 `BoardConfig.mk`）；
  最新成功整包为 **ci59**（run 53030152015 attempt 2，`lineage-17.1-20270101-UNOFFICIAL-m3x.zip`，已存 `dist/`，boot 内核段 md5 与 prebuilt 一致）。
  单模块 workflow `ci-modules.yml` 按需构建并发布 `mods-<run_number>` release；最新为 **mods-16**（`3b3b294`）。
- **设备（M92QACPTWY3CB）**: 12-21 旧构建 + 人工运行态补丁的修复集曾全部跑通（充电 i2c-3、触控、mBack/TEEI、音量加、KEY_HOME、WiFi、扬声器、LocalSend/Flutter、MTK OMX 硬解、VoLTE/IMS 注册、真实入站短信、10000 拨通/挂断/二次呼叫）。
  ci59 干净构建首次刷机后卡开机 logo，按启动日志逐项补齐 ROM 底层（`01bbe09` → `e875084` → `b9d88e9` → `416ecaa` → `eefd59a` → `60de3ce` → `e7c92ba` → `4ffb7b1` → `5b6ba50` → `3b3b294`）；
  2027-01-01 23:40 已把 mods-16 的 6 个文件（libshim_hwc_gfx 32/64、memtrack.mt6757 32/64、linker/linker64）推入 p29，设备停在 recovery（23:09 起）等待用户手动重启验证。
- **当前待验证**: 重启后 system_server 是否不再被 Watchdog 60s 杀掉（memtrack stub 生效）、camera provider 是否不再报 `__pthread_gettid`；rild 仍因 `RIL_Init not defined or exported in mtk-ril.so` 退出（后续 radio/IMS 会话处理）；
  新整包尚未重新构建/刷机，当前 p29 为 ci59 + 本仓手工补丁，p25 为旧 boot-k354 系列（新整包将自动带 kernel-318 预编译内核）。
- **硬约束**: 所有修复必须落到 ROM 底层（源码/配置/预编译产物，随整包或 kernel-318 固化），禁止 `/data` sh 脚本/开机 hook/bind mount/备份 restore 兜底；
  禁改 APK、禁读 `/proc/mtk_battery_cmd/current_cmd`、禁自行 reboot、电源节点只有充电会话能动、重负载串行（详见 `COORDINATION.md` §2）。
- 详细逐日记录见 `.workbuddy/memory/YYYY-MM-DD.md`（项目根目录下，2026-12-20 起）与 `COORDINATION.md` §4。

## Historical bring-up status — 2026-12-23: first boot (sys.boot_completed=1)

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

## Current runtime status (2026-12-23)

Booted on device M92QACPTWY3CB with `boot-k330.img` (kernel 3.18, ft8716 ESD
check disabled → no flicker, FocalTech FT5x0x touch enabled, identity touch
calibration matrix; p25 md5 `be8c9da1f1c9660c0d0c4235328916c0` for the
2048-byte-aligned payload) + `system_fix38.img.gz` (Android 10 system
image, raw md5 `e1a8d17d7924c4c0e830c70b643e9440`, gz md5
`f99bd6f9651913059c47edb317f60711`).

- Display: `ro.surface_flinger.primary_display_orientation=ORIENTATION_180`
  compensates the hardware-inverted Sharp panel; `ESD=0`.
- Camera (Snap): **working** — live color preview (1440x1080 RGBA_8888) and
  shutter capture (3008x4000 JPEG with EXIF saved to
  `/data/media/0/DCIM/Camera/`). Enabled by LD_PRELOAD `libcamstub.so` (A6→A10
  preview_stream_ops bridge, SensorListener stub, gralloc lock bypass,
  YV12→RGBA conversion) plus two patches in `libcam3_hwnode.so`.
- `/system/bin/sdcard`: bind-mount replacement (no sdcardfs in kernel).
- Touchscreen: **working** — M3X uses a FocalTech FT8716 at I2C `0x38`
  (`mediatek,cap_touch`), NOT the Goodix GT1151 @`0x5d` that the upstream
  `mz6757_66_92_m` defconfig/DTB assumed. Kernel patch (`kernel-318` branch,
  commit `005b4dda`) switches `CONFIG_TOUCHSCREEN_MTK_GT1151` →
  `CONFIG_TOUCHSCREEN_MTK_FT5X0X`, adds pinctrl GPIO fallback when
  `rst-gpio`/`int-gpio` are absent, fixes `tpd_rst_gpio_number` extern type,
  sets `CONFIG_LOG_BUF_SHIFT=20`, and silences the i2c-mtk ACK-error flood.
  Boot DTB patches (applied at boot-image pack time):
  `cap_touch@5d` → `cap_touch@38` (`reg=0x38`), and `rstoutput0/1` pinctrl
  `pins` `0x0a00` → `0x3800` (real M3X touch RST GPIO, matches stock DTB).
  Result: `Touch Panel Device Probe PASS`, `input: mtk-tpd` registered with
  ABS_MT + BTN_TOUCH, `ft5x0x` bound to `0-0038`.
- Touch calibration: the upstream `ft5x0x` driver's
  `TPD_CALIBRATION_MATRIX_ROTATION_NORMAL/FACTORY` were hardcoded for an
  800x1280 reference board (`{-4096,0,800*4096,0,-4096,1280*4096,0,0}` →
  `x'=800-x, y'=1280-y`), which truncated/mis-scaled coordinates on the
  1080x1920 M3X panel. Because `ORIENTATION_180` already compensates the
  hardware-inverted panel at the display side (and InputFlinger viewport
  orientation is 0), the FT8716 IC's raw coordinates are already in visual
  upright order. Determined empirically with `getevent -lt /dev/input/event5`
  (visual top-left → `(131,64)`, visual bottom-right → `(973,1883)` under the
  identity matrix, vs `(119,1841)`/`(960,41)` under a 180-deg matrix): the
  correct calibration is the **identity matrix** `{4096,0,0,0,4096,0,0,0}`
  (`x'=x, y'=y`). Patched `TPD_CALIBRATION_MATRIX_ROTATION_NORMAL/FACTORY`
  accordingly and kept `/sys/module/tpd_setting/parameters/tpd_def_calmat`
  writable (0664) for runtime tuning. Verified: touch direction fully aligned
  with display (user confirmed).
- Navigation / Home: **working** — `framework-res.apk` has
  `config_showNavigationBar=false` (Meizu mBack had no on-screen nav bar), so
  `qemu.hw.mainkeys=0` was appended to `/system/build.prop` to force the
  Android 3-button nav bar. `NavigationBar0#0` is present in SurfaceFlinger;
  on-screen Back / Home / Recents verified (tap Home returns from Settings to
  Launcher). Persisted in `system_fix38.img.gz` (recovery `dd` to
  `/dev/block/mmcblk0p29`; flash script `/private/tmp/m3x-loop/flash_fix38.sh`).
- Battery / fuel gauge: **working** — battery level used to stay stuck at 50%
  (`dumpsys battery`: `level=50, voltage=0, temperature=0`, kernel
  `SOC 0:-100:-1, bcct 0:0`) even though `batt_vol=4308` mV (near full 4.35 V).
  Root cause: MTK's userspace coulomb-counter daemon `/system/bin/fuelgauged`
  (with `/system/lib/libfgauge.so` and kernel `/sys/devices/platform/battery_meter/`)
  was present, and `init.mt6757.rc` called `start fuelgauged`, but the
  `service fuelgauged` definition from stock `init.mt6757.rc:1633` had been
  dropped during the A10 bring-up, so the daemon never started and the kernel
  fell back to a static `capacity=50`. Restored the stock service stanza at the
  end of `/system/vendor/etc/init/hw/init.mt6757.rc` on p29 (recovery
  `mount -t ext4 /dev/block/mmcblk0p29 /mnt/system`, then edit
  `/mnt/system/system/vendor/etc/init/hw/init.mt6757.rc`):
  ```
  service fuelgauged /system/bin/fuelgauged
      class main
      user root
      group root
  ```
  Verified after reboot: `fuelgauged` auto-started (pid 397), `capacity=100`,
  `dumpsys battery level=100, status=5 (FULL)`, `batt_vol=4310`, `batt_temp=220`.
- DTB I2C topology corrections (`boot-k332.img`, p25): comparing the stock
  Flyme DTB (`/private/tmp/m3x-loop/stock_dtb.bin`) against the upstream
  `mz6757_66_92_m` DTB revealed several wrong I2C bus/address assignments
  (same class of mismatch as the GT1151 vs FT8716 touch panel):
  - Speaker amp: upstream `speaker_amp@34` on `/i2c@11014000` (i2c-1) →
    moved to `/i2c@1100f000` (i2c-3), matching stock `tfa98xx@34`. Result:
    `rt5509 1-0034: power on fail 1` (-121) became `rt5509 3-0034: get chip
    rev fail`, i.e. the device at 3-0034 ACKs but is an NXP TFA98xx, not a
    Realtek RT5509. Defconfig has `CONFIG_SND_SOC_RT5509=y` and
    `# CONFIG_MTK_NXP_TFA9890 is not set`, so the ASoC card still fails with
    `CODEC DAI rt5509-aif1 not registered` — enabling the TFA9890 codec and
    matching the ASoC machine DAI is required for audio output.
  - Front camera: upstream `/i2c@11017000/camera_sub@10` (i2c-4, 0x10) →
    renamed `camera_sub@36`, reg `0x36`, moved to `/i2c@11015000` (i2c-2),
    matching stock. `/sys/bus/i2c/devices/2-0036` now appears, but the
    Camera HAL still enumerates only the back camera (vendor sensorlist /
    imgsensor work remaining).
  - Equal-length DTB node moves were done with `dtb_move_node.py` /
    `dtb_fix_camsub.py` (structure block only, no header/strings/phandle
    changes). Both `fuelgauged` and the identity touch matrix remain intact.
- Known remaining: Meizu mBack capacitive key / `mz_gesture_ts` (physical
  mBack tap/long-press not ported; on-screen nav bar provides Home/Back/Recents),
  front camera, audiofx, OMX/GPS/sensorservice; preview ~3-4 fps due to
  software YUV→RGB.

### Baseband / China Telecom CDMA SIM — IN PROGRESS (bottom layer reads SIM, Android Telephony still absent)

Goal: make the China Telecom (CSIM) card register on the network. Progress so far:

- Boot-platform prerequisites (`boot-k334.img`, `boot-k335.img`, p25):
  - NOP'd 6 ARM64 instructions in the ramdisk `init` (`M3XWRAP16` wrapper, VAs
    `0x21d95c/0x21d960/0x21da70/0x21da74/0x21daf0/0x21daf4`) that rewrote
    `/fstab.mt6757` and `/system/vendor/etc/fstab.mt6757` flags into invalid
    placeholders; created missing mount-point dirs on p29. `/nvdata`, `/protect_f`,
    `/protect_s`, `/nvcfg`, `/persist`, `/custom` all mount; `/data/nvram/APCFG/APRDCL/MD_SBP`
    visible; `mtk.md1.status=ready`, `mtk.md3.status=ready`.
  - `boot-k335.img` changed DTB `/eintc@1000b000/MD1_SIM1_HOT_PLUG_EINT@0/interrupts`
    from `[0,4]` to `[0,8]` (matching stock). This made the bottom-layer `mtkrild`
    read the Telecom card: `AT< +ICCID: 89860320940203822052`,
    `[ril.iccid.sim1]=89860320940203822052`, `[gsm.ril.uicctype]=CSIM`,
    `D RIL-SIM : isSimInserted(): rid: 0, sim_inserted_status: 1`,
    `RIL_UNSOL_EUSIM_READY`, `UICC 0 Type identified as 1`, card type `USIM,RUIM,CSIM` (14).
- Full RIL bring-up (all four stacks `running`): `ril-daemon-mtk` (mtkrild),
  `ril-proxy`, `viarild` (C2K), `mal-daemon` (mtkmal). Recovered from stock
  `stock_system.img` with `/private/tmp/m3x-loop/ext4get.py` the real 64-bit
  `libratconfig.so`, `libmal.so`, `libmdfx.so`, `mtk-rilproxy.so`, `rilproxy`,
  `librilproxy*.so`, plus 32-bit `viarild`, `libviatelecom-withuim-ril.so`,
  `librilutils.so`, `libril.so`, `mtkmal`.
  - Android 10 init socket env naming (`ANDROID_SOCKET_rild-debug` →
    `ANDROID_SOCKET_rild_debug`) bridged by `/system/lib64/libril_sockenv.so`
    (clean build from `ril_sockenv_clean.c`, md5 `bc60b54a443257e2ac7872f931f86ccb`)
    and `/system/lib/libvia_sockenv.so` (`via_sockenv.c`, also provides
    `socket_loopback_client`).
  - `init.rilproxy.rc` (`ril-proxy`) set `user radio` so `viarild` accepts its
    socket; `init.mal.rc` restored with `mal-daemon` + `LD_PRELOAD libvia_sockenv.so`
    so `libmdfx.so` connects `mal-mfi` (`MFI-Conn ... succeeds!!`, `MAL-Daemon:
    [AT_URC]`). `init.modem.rc` viarild uses `-d /dev/ccci3_tty1`.
  - `librilmtk.patched.so` (`0x27d1c` → `mov w0,#0`) stops `mtkrild` SIGSEGV on
    Sony's unknown request `800`.
  - `mtk-rilproxy.so` crash guards: `patched3` (`0x99b1c` suspend bypass),
    `patched9` (`0xa41c8 cbz x5,#8` in `parcelToDataUrc` null-fn-ptr guard;
    md5 `c7d0827826073538f82c45b3f6f93ce3`) was the stable baseline.
- Diagnostic method that unlocked the analysis: a temporary LD_PRELOAD
  `__android_log_buf_print` interposer (`/private/tmp/m3x-loop/ril_bt.c` →
  `libril_bt.so`, added to `ril-proxy` LD_PRELOAD) that captured `_Unwind_Backtrace`
  on selected log lines. (Note: `dladdr().dli_fbase` for this so equals the
  `r-xp` mapping start, so the printed `+0xXXXX` is the **file offset**;
  ELF VA = file offset + `0x29000`.) This located the SIM-status interception
  exactly: `RpSimController::onPreviewMessage` (VA `0xb6d0c`) calls
  `RpC2kSimController::onPreviewCheckRequestGetSimStatus()` (VA `0xb6d6c`/`0xb6da4`);
  when its bit0=1 (CT card, slot 0), `Preview SIM status:(GET_SIM_STATUS, 0, 14, 1, ...)`
  is logged and the request is intercepted instead of forwarded to GSM RILD.
  Earlier `dlopen` symbol-interposition diagnostics (`ril_sockenv_dbg.so` hooking
  `RfxStatusManager::getValue` / `supportCardType`) caused `RpDataController::onInit+664`
  SIGSEGV on restart and were reverted — prefer log-backtrace interposition.
- Binary patches layered on `patched9` (all via recovery `dd`/push to p29):
  - `patched10.so` (md5 `bcdd6f4d3bc5af63766cf81dbd93534f`): `0xb6d70`
    `tbz w0,#0,0xb6e74` → `b 0xb6e74` (force clear the C2K preview flag).
    Result: slot 0 `GET_SIM_STATUS` is now forwarded to GSM RILD
    (`send GSM RILD GET_SIM_STATUS (slot 0)`) and prints `mCurrentGetSimStatusReq`.
  - `patched11.so` (md5 `ee9b6cbc971c579bf9b32d0e16f32a15`): `0xb7660`
    `tbnz w0,#0,0xb7674` → `b 0xb772c` (skip C2K RILD `GET_SIM_STATUS`).
    Previously C2K `viarild` answered `AT+CPIN?` → `+CME ERROR:14`,
    `getRUIMStatus: ret=6`, and returned `GET_SIM_STATUS error=2` after ~6 s,
    causing `RpSimController: Response from C2K got error 2 !! (slot 0)` → SIM absent.
  - `patched12.so` (md5 `0d2fdcbc08c3fb18875a305bb0a7bc1e`, **currently deployed**):
    `0x105e28` `cbz w20,0x105e7c` → `nop` in `RpRadioController::refreshRadioState`,
    forcing `RADIO_STATE_ON` (`newCapability: 0, update as RADIO_STATE_ON`) instead
    of `ENTER_RESTRICT_MODE` → `newCapability: 0 → RADIO_STATE_OFF` which left
    radioState=0 and `RADIO_POWER` queued (`suggested radio capability is invalid`).
  - `libril_bt.so` diagnostic was removed from `init.rilproxy.rc` LD_PRELOAD and
    deleted from p29 after the analysis.
- Current remaining blocker (why Android still reports `SST: [0] EVENT_ICC_CHANGED:
  SIM absent`, `mVoiceRegState=1(OUT_OF_SERVICE)`, `gsm.ril.cardtypeset=[]`):
  - `mtkrild` (A6 RILC) does not implement Sony's private requests (`800`,
    `138`, `139`, `2502`, `2504`, `2802`, ...). In `librilmtk.so::enqueue`
    `Invalid request id, id=%d` (`0x27f78`, VA `0x27f84` ref) the RequestInfo is
    `free()`d and returns without calling `RIL_onRequestComplete`, so `ril-proxy`
    never gets a response to them. Sony sends `reqId=800` as a `send ResponseAck`
    for every URC, flooding the socket.
  - `RILC-MTK` keeps `RIL_CMD_PROXY_1 is busy. total:2 requests pending`; the
    forwarded `GET_SIM_STATUS` (req 1) never gets a `Send Response to RIL_SOCKET_1`
    (only URCs 3040/3002 do), so `UiccController` sees `EVENT_RADIO_UNAVAILABLE`
    / absent and never receives a present `RIL_SimStatus` parcel.
  - `viarild` (C2K) reads UIM on its local `SIM_CHANNEL` (`/dev/ccci3_tty1`,
    `getCdmaSocketSlotId: 1`), not the remote-SIM path from MD1 where the CSIM
    card actually sits; fixing C2K remote SIM (or completing the missing-request
    responses in `librilmtk.so`) is the next step.

### Baseband — unknown-request response patch + `0x26664` reverse engineering
(continuation, currently deployed `librilmtk.patched2.so`)

- **Current deployment** (p29 `/system/lib64/librilmtk.so` =
  `librilmtk.patched2.so`, md5 `52be4dc21af93eac1064ffd28902e25b`;
  `mtk-rilproxy.so` = `patched12.so`, md5 `0d2fdcbc08c3fb18875a305bb0a7bc1e`):
  - `0x27d1c` = `mov w0,#1` (original `bl 0x26664` NOP'd to avoid the
    `isUserLoad` null-pointer crash).
  - stub1 @ VA `0x389f0` (LOAD0 `p_filesz/p_memsz` extended `0x309f0`→`0x31000`),
    reached from `0x27f94` (`Invalid request id` branch `mov x0,x20` → `b stub1`):
    `RIL_onRequestComplete(token=[x20,#8]=pRI, RIL_E_REQUEST_NOT_SUPPORTED=6,
    NULL, 0)` + `free(pRI)` + `free(Proxy)` + `b 0x27d4c`.
  - Result: every `Invalid request id, id=800/138/139/...` now immediately
    produces `RequestComplete, RIL_SOCKET_1` + `Send Response to RIL_SOCKET_1`
    instead of hanging; `mtkrild` never crashes; all four stacks running.
- **Reverse-engineering facts** (capstone + pyelftools on `librilmtk.so`):
  - `0x26664` is a block inside `_Z10isUserLoadv` (VA `0x26578`): it locks
    `pthread_mutex_t [0x4af48]`, links the Proxy (`x1`) into the
    `g_proxyArray[w19]` queue (`str x26,[x21]` / `str x26,[x19]`), emits the
    busy diagnostic log (`0x26810 __android_log_buf_print`), calls
    `pthread_cond_signal` (`0xfec0`) to wake `proxyLoop`, unlocks, and returns
    the pending count. `0x27d1c bl 0x26664` is the **only** enqueue/wakeup
    call in `enqueue`. `0x27e54 mov x23,x20` ensures `x23=Proxy` at `0x27d00`.
  - `RIL_Token` passed to `RIL_onRequestComplete` is `pRI` = `Proxy+0x8`
    (verified at `0x27a08 ldr x0,[x19,#8]; bl 0xfb60`).
  - Because patched2 forces `w0=1`, `0x27d2c add w6,w0,#1` makes the
    `total:2 requests pending` count in the `0x27d00` busy log a **fake value**;
    the genuine pending count comes from `enqueueAtciRequest`'s own `0x26664`
    call at `0x27284`.
- **Rejected variants** (all reverted to patched2):
  - `patched3.so`: restore `0x26664` (skip only when `x1=0`) → `mtkrild`
    SIGSEGV in `0x26810` busy-log `%s` on a stale pointer.
  - `patched4.so`: replace `0x26664` with a link-only stub (no
    `pthread_cond_signal`) → no busy logs, but `proxyLoop` never wakes,
    `RIL_UNSOL_EUSIM_READY` stays pended, cardType=-1.
  - `patched5.so`: native `0x26664` + NOP `0x26810` → `mtkrild` SIGSEGV at
    `proxyLoop+380` (`0x274a0 blr x9`, `x9=0`) when a Sony private request
    reaches the A6 proxyLoop that has no matching handler.
- **Remaining blocker**: `GET_SIM_STATUS` (req 1) reaches `mtkrild`
  (`SOCKET RIL_SOCKET_1 REQUEST: GET_SIM_STATUS`) but stalls on
  `RIL_CMD_PROXY_1 is busy`, no `Send Response` → `UiccController` gets
  `RADIO_NOT_AVAILABLE` / `EVENT_ICC_CHANGED: SIM absent`,
  `gsm.ril.cardtypeset=[]`, `gsm.network.type=Unknown,Unknown`. This is despite
  the lower layer fully reading the CT card:
  `AT< +ICCID: 89860320940203822052`,
  `UICC 0 Type identified as 1`, `The card type is USIM,RUIM,CSIM`,
  `RIL_UNSOL_EUSIM_READY`. `ril-proxy` also occasionally crashes in
  `librilproxy.so::cacheUrc+72` (`pthread_mutex_lock`) via
  `parcelToStrings` → `RIL_onUnsolicitedResponse`; `setprop ctl.restart ril-proxy`
  restores it.
- **Next step**: intercept **all** Sony private requests at the `enqueue`
  entry (including those taking the `0x27d84` extended-request-table branch:
  2502/2512/2802, not just `Invalid request id`) and answer them via stub1
  without entering proxyLoop, so that `0x26664` only enqueues A6-known
  requests and `GET_SIM_STATUS` gets a valid `RIL_SimStatus` parcel. Then
  revisit `viarild` C2K remote-SIM path if C2K registration still fails.

### Baseband — `0x26664` enqueue confirmation and `patched6–16` / `rilproxy.patched13`
(continuation, currently deployed: `librilmtk.patched2.so` +
`mtk-rilproxy.patched13.so`)

- **Currently deployed and stable** (0 crashes, all four stacks running):
  - p25 `boot-k335.img` (SIM1 EINT `[0,8]`)
  - p29 `/system/lib64/librilmtk.so` = `librilmtk.patched2.so`, md5
    `52be4dc21af93eac1064ffd28902e25b`
  - p29 `/system/lib64/mtk-rilproxy.so` = `mtk-rilproxy.patched13.so`, md5
    `009132193e83cf499673bc0412a5c53f` (based on `patched12.so`
    `0d2fdcbc08c3fb18875a305bb0a7bc1e`)
  - `mal-daemon=running`, `ril-daemon-mtk=running`, `ril-proxy=running`,
    `viarild=running`; `ril.iccid.sim1=89860320940203822052`,
    `gsm.ril.uicctype=CSIM`, `RpRadioCtrl` stays `RADIO_STATE_ON (10)`
    (no longer drops back to `1`), no tombstones.
- **Key reverse-engineering correction**: `0x26664` is **not** a pure
  diagnostic printer — `0x26688 str xzr,[x1]` clears the new Proxy's `next`
  pointer, `0x26814 str x26,[x19]` links Proxy (`x1`) into the tail of
  `g_proxyArray[w19]` (`x0 = &g_proxyArray[w19]`), and `w20` (returned) is the
  pending count before insertion. Therefore `patched2`'s
  `0x27d1c = mov w0,#1` **bypasses all real enqueueing** in `enqueue`;
  `GET_SIM_STATUS` reaches `mtkrild` (`SOCKET RIL_SOCKET_1 REQUEST:
  GET_SIM_STATUS`) but never enters `proxyLoop`, so no `RIL_SimStatus` parcel
  is ever produced → `RADIO_NOT_AVAILABLE` / `SIM absent`.
- **Critical register fact**: at `0x27d1c`, the Proxy pointer is **`x23`**
  (`0x27cd4 mov x23,x20`), **not `x20`** (`0x27cd8 adrp x20,0x32000`
  overwrites `x20` with a string-table address). Only on the
  `Invalid request id` path (`0x27f94` → stub1) does `x20` still equal Proxy.
- **`mtk-rilproxy.patched13.so`**: `0x112060` `RpCdmaLteModeController::
  enterRestrictMode` entry `sub sp,sp,#0x60` → `ret` (file offset `0xe9060`).
  This skips `RfxStatusManager::setValue(RFX_STATUS_KEY_RESTRICT_MODE_STATE=30,
  1)` and the 2502 request; `radioState` now stays `10` (`RADIO_STATE_ON`)
  instead of falling back to `1` after `ENTER_RESTRICT_MODE`.
- **`librilmtk` variants tried this round (all reverted to patched2)**:
  - `patched6` (`7297bf7c…`, later corrected to `eb6b74f7…`): restore
    `0x27d1c bl 0x26664`, stub1 tail `b 0x27d4c`; crashed at `0x26688
    str xzr,[x1]` when `x23=0` on Invalid request id path.
  - `patched7`: + stub3 `cbz x9` guard at `0x274a0 blr x9`.
  - `patched8`: + stub5 `cbnz x1` guard at `0x26688`.
  - `patched9`: + stub6 guard `0x13090 blr x6` / intercept 124,132.
  - `patched10`: NOP `0x27fbc __stack_chk_fail`.
  - `patched11` (`eb6b74f7…`): `0x27d1c → b stub2` (`cbz x23,0x27d4c;
    bl 0x26664; b 0x27d20`), stub1 tail `b 0x27d4c`. `proxyLoop` woke up and
    standard requests got `RequestComplete` + `Send Response`, but crashed
    at `0x274a0 blr x9` (`x9=0`, tombstone on request 2512).
  - `patched12` (`1f1ccd55…`): + stub3 `cbz x9` at `0x274a0`. Crashed `pc=0
    lr=0` after `onRequest: GET_HARDWARE_CONFIG (124), radioState:0`.
  - `patched13` (`f5f7da87…`): + stub4 intercept 124/132 at `0x13078`.
    Still crashed `pc=0 lr=0` after `GET_HARDWARE_CONFIG` completion.
  - `patched14` / `patched15` (`6a0492a2…` / `71961c01…`): `0x27d1c → b
    stub5` whitelist (only requests 1..119 enter `proxyLoop`, >119 answered
    `REQUEST_NOT_SUPPORTED` via `RIL_onRequestComplete`). `patched14` read
    `[x20,#8]` instead of `[x23,#8]` → SIGSEGV at `0x38a84 fault addr
    0x657575` ("uue"); `patched15` fixed `x23` → `fault addr 0x10` on null
    pRI.
  - `patched16` (`172e41f3…`): stub5 + `cbz x0` / `cbz x1` null guards on
    pRI / pRequest. Got past stub5 into `proxyLoop`; `SIGNAL_STRENGTH (19)`
    produced `RequestComplete` + `Send Response`, then crashed `pc=0 lr=0`
    (`x8=x9=stack canary`, `x28=0x13`) **after** vendor-ril response
    completion. Same signature as `patched12/13` → the crash is inside A6
    `mtk-ril.so` / `proxyLoop` response-completion path, triggered only when
    real enqueueing is enabled; patching `librilmtk.so` alone cannot make
    this mixed Sony-A10-rilproxy + Flyme-A6-mtkrild stack stable.
- **Architecture conclusion / next step for baseband**: stop trying to
  adversarially patch `librilmtk.so` in the Sony `ril-proxy` topology.
  Replace the HIDL bridge with AOSP standard `rild` +
  `android.hardware.radio@1.0-service` (buildable via `ci-modules.yml`:
  `rild libril librilutils`), connected directly to A6 `mtkrild`'s `rild`
  socket (A6 native `init.modem.rc` `ril-daemon-mtk` creates `rild`/`rild2`),
  disabling `ril-proxy` and its `vendor.mediatek.hardware.radio@1.1::IRadio`
  services. Both sides speak standard RIL (req 1 `GET_SIM_STATUS`, etc.) and
  A6 `mtkrild` already integrates C2K forwarding via `rild-via` → `viarild`,
  so Sony's private requests (800/138/2502/2512), RESTRICT_MODE, and
  `rild-vsim2` disappear entirely.

### Lock-screen backlight glow (FIXED in kernel k336, 2026-12-24)
- User confirmed `"立刻变黑但泛光"` (screen goes black immediately but glows).
- Android layer is fully OFF: `Display Power: state=OFF`, `mScreenState=OFF`,
  `mDisplayPolicy=DOZE`, `mWakefulness=Dozing`,
  `/sys/class/leds/lcd-backlight/brightness=0` (max 255),
  `[LCM]lcm_power_switch enable = 0`, `mtk-tpd: fb_notify(blank=4)`,
  `LCD OFF Notify`. PMIC `LDO_vldo28_0_STATUS` 0 (OFF) vs 1 (ON).
- Root cause in `drivers/misc/mediatek/lcm/ft8716_fhd_vdo_sharp/
  ft8716_fhd_vdo_sharp.c` `lcm_power_switch(0)`:
  - `set_gpio_lcd_bias_enp(cmd)` → `lcm_util.set_gpio_lcd_enp_bias(cmd)`
    (real; DTB `lcd_bias_enp0_gpio` `output-low` / `enp1_gpio` `output-high`,
    `pins = 00000c00`).
  - `set_gpio_lcd_bias_enn(cmd)` and `set_gpio_lcd_vddi18(cmd)` are **empty
    no-op macros** in kernel (`MT6757 LCM_UTIL_FUNCS has no enn_bias/vddi18
    callbacks; panel rails are DTS/pinctrl driven`), so ENN and 1.8V IO rail
    are never actively driven off.
  - `i2c@11007000/i2c_lcd_bias@3e` (`compatible=mediatek,i2c_lcd_bias`)
    is bound to `tps65132` (`/sys/bus/i2c/devices/0-003e/driver`), but
    `dmesg | grep -iE "tps65132|lcd_bias|bias"` is empty; `disp_pwm@1100e000`
    has no `/sys/class/pwm` and `/dev/mem` is absent, so `devmem` cannot
    touch `DISP_PWM_EN 0x00 / COMMIT 0x08`.
- **Root cause (confirmed):** the DTS `lcd_bias_enp0/enp1_gpio` states pointed
  at `GPIO12` (upstream MT6757 reference board), while the M3X/Fly8716 panel
  rails are on `GPIO17` (ENP), `GPIO18` (ENN) and `GPIO61` (VDDI 1.8V), as in
  the stock Flyme DTB (`lcd_enp`/`lcd_enn`/`tpvddi` pinctrl-regulators,
  `pins 0x1100 / 0x1200 / 0x3d00`). Those three GPIOs were only set HIGH by
  LK and never driven LOW on suspend, so the panel bias rails stayed on after
  display-off -> black panel but backlight/bias glow. Also the ENN/1.8V
  callbacks were no-op macros.
- **Fix (kernel-318 patch, CI run 51486326689, boot-k336.img on p25):**
  - `arch/arm64/boot/dts/mz6757_66_92_m.dts`: `lcd_bias_enp0/enp1_gpio` pins
    -> `PINMUX_GPIO17__FUNC_GPIO17`; add `lcd_bias_enn0/enn1_gpio` (GPIO18),
    `lcd_dvdd1v8_off/on_gpio` (GPIO61) states and extend the `&mtkfb`
    `pinctrl-names` / `pinctrl-7..10`.
  - `drivers/misc/mediatek/video/mt6757/videox/disp_dts_gpio.{c,h}`: state
    names table now `...enp0, enp1, enn0, enn1, dvdd1v8_off, dvdd1v8_on`
    (replaces the misnamed ENN/ENP pair).
  - `drivers/misc/mediatek/video/mt6757/dispsys/ddp_dsi.c`: fix
    `lcd_enp_bias_setting()` (`ENP1`/`ENP0`), add `lcd_enn_bias_setting()`
    and `lcd_vddi18_setting()`, wire them into `utils->set_gpio_lcd_enp_bias`
    / `set_gpio_lcd_enn_bias` / `set_gpio_lcd_vddi18`.
  - `drivers/misc/mediatek/lcm/inc/lcm_drv.h`: add `set_gpio_lcd_enn_bias`
    and `set_gpio_lcd_vddi18` to `LCM_UTIL_FUNCS`; ft8716 driver macros now
    call them (no longer no-ops).
- **Verified on device (boot-k336, md5 `e5d29a9d90b404ffdcfb0a26a1a463ec`):**
  `mtgpio/pin` bits for pins 17/18/61: screen ON `01111110` (output high),
  screen OFF (`mWakefulness=Dozing`, `Display Power: state=OFF`,
  `[LCM]lcm_power_switch enable = 0`) -> `01001110` (output low, DOUT=0).
  Wake -> `01111110` again, `Display Power: state=ON`, lockscreen renders
  (screencap OK), no `lookup state` errors in dmesg. Multiple auto
  screen-off / wake cycles behave the same.
- Note: DTB binary patches (touch `cap_touch@38`, `camera_sub@36` ->
  i2c@11015000, `speaker_amp@34` -> i2c@1100f000, rst pins `0x3800`,
  SIM hot-plug EINT `[0,8]`) were re-applied to the new CI dtb by
  `/private/tmp/m3x-loop/dtb_fix_reapply.py` (reproduces old `dtb_k335.bin`
  byte-identically on the pre-k336 dtb, then applied to the k336 dtb).

## RIL shim progress (2026-12-24, M3X / MT6757 / A6 mtk-ril.so)

- Bridge works up to AT: `mal_nw_set_data_state()` stub + `getRadioState(0)`
  wait in `RIL_Init` (device stays in `radio state -> 0` / `onStateRequest -> 10`).
- Blocking bug found by stack sampling: every `GET_SIM_STATUS` (id=1) takes
  ~6s then returns `GENERIC_FAILURE`.  Main thread sits in
  `getCardStatus+0x220 -> sleepMsec` — the 30x200ms retry loop, only entered
  when `getSIMStatus()` returns 9, i.e. when `at_send_command_singleline()`
  returns -5.
- mtk-ril `at_send_command_full` (0x5e674) returns -5 in two cases:
  1. `pthread_equal(ctx->reader, pthread_self())` true -> "Invalid Thread";
  2. `ctx->owner` (ctx+0x18) non-zero -> "Occupied Thread ...".
  Channel ctx from `getChannelCtxbyProxy(0)` (mtk-ril export): observed at
  boot `reader=543925366096 self=544192507600 owner=0` (i.e. reader != self,
  owner 0) — so neither obvious -5 branch matched in that sample; further
  instrumentation (`pthread_equal` interposition, already built into the shim
  as `M3XRIL: pthread_equal(...) -> 1` log) still needs a boot to confirm.
- Diagnostic hooks left in `m3x_rilshim.c` (current working tree): ctx
  reader/owner observer, `pthread_equal` interposition, AT1 log hook (not
  reached — mtk-ril resolves its own exported symbols internally), shimlog
  file logger (rild cannot create files under /data/local/tmp even in
  permissive mode, so it is a no-op; use logcat tag M3XRIL).
- Deployed shim: `/system/vendor/lib64/libm3xrilshim.so`, 12968 bytes,
  md5 `2708ea2beb7933b914fd3a3e617e7e08` (flushed + synced in recovery,
  p29 unmounted). Device was left in recovery pending a reboot.

### Boot capture 18:43 and cond_timedwait nsec bug (2026-12-24 later)

- Watcher capture (`/private/tmp/m3x-loop/bootcap/`): ctx monitor shows ch0/px0
  occupied from boot on, `sender` never clears, `pend=0x..be0e0 type=0 f8=0`,
  STUCK log every 3s past 170s. `debuggerd -b` (three samples) has timer
  thread sysTid=1384 permanently at `0x5d398 pthread_cond_timedwait` <-
  `0x5e7ec` <- `flightModeBoot+100` <- `0x318f0` <- `libril userTimerCallback`.
- Reading the wait loop at `0x5d30c`: the deadline is built at 0x5d488 as
  `tv_sec = now.tv_sec + ms/1000`,
  `tv_nsec = (ms%1000)*1000*1000 + now.tv_usec*1000` (no carry), so whenever
  `(ms%1000)*1000 + tv_usec >= 1000000` the timespec has tv_nsec >= 1e9.
  bionic rejects that with EINVAL; the loop only special-cases ETIMEDOUT
  (0x6e) at 0x5d3a0 and goes back to 0x5d3a8 -> 0x5d390 forever, holding the
  channel mutex ctx+0x34.  That is why the OK seen in strace never reaches the
  waiter, why ctx+0x18 stays set, and why every other AT command fails -5.
- Shim now interposes `pthread_cond_timedwait()` and normalises the timespec
  (carry nsec into tv_sec), logging `M3XRIL: cond_timedwait nsec fix ...` the
  first 20 times.  New build 15096 B, md5
  `463427781b6bbf4bedd1e7b8271b262a` (`/private/tmp/m3x-loop/libm3xrilshim.so`).
  Not yet pushed: the phone dropped off USB right after the capture.
- `/private/tmp/m3x-loop/on_reconnect.sh` is running detached
  (log `/private/tmp/m3x-loop/bootcap2/watch.log`): waits for adb state
  `device` + `sys.boot_completed=1`, tries `mount -o rw,remount /system`,
  pushes the new shim (md5 verify), clears logcat, kills com.android.phone,
  and saves logcat + 3x debuggerd stacks + props to `bootcap2/`.

### Session round 19:20–19:45 on 2026-12-24 — bridge works end to end, modem "searching" but no signal

Resolved this round (all in `device/meizu/m3x/rilshim/m3x_rilshim.c`,
deployed to `/system/vendor/lib64/libm3xrilshim.so`):

1. **GET_SIM_STATUS (req 1)** — vendor returns the flat `RIL_CardStatus_v6`
   (408 B) but fills unused `gsm_id/cdma_id/ims_id` with 8 (MAX_NUM_APPS)
   instead of -1; AOSP Q `radio::getIccCardStatusResponse` (libril.so 0x2cfa0)
   rejects that as INVALID_RESPONSE (error 66). Shim copies the 408 B blob and
   clamps any index `>= num_applications` (or `< -1`) to -1. Result:
   `gsm.sim.state=READY`, `gsm.sim.operator.numeric=46011`.
2. **Unsolicited responses** — mtk-ril reports URCs through
   `RIL_onUnsolicitedResponseSocket` of its DT_NEEDED librilmtk.so, which never
   reach AOSP rild. GOT patch of that symbol to `shim_onUnsolSocket`, which
   forwards to `s_aosp_env->OnUnsolicitedResponse`. Framework now gets
   `UNSOL_RESPONSE_SIM_STATUS_CHANGED` etc.
3. **VOICE_REGISTRATION_STATE (req 20)** — vendor returns 14 strings (112 B);
   Q `radio::getVoiceRegistrationStateResponse` (0x2ff90) demands 15*8=120 and
   reads up to `response[14]` (NULL-safe). Shim pads with a trailing NULL.
4. **OPERATOR (req 22)** — vendor's `+EOPS:` path returns a single numeric
   string (8 B); Q `radio::getOperatorResponse` (0x30498) demands 3 pointers
   (24 B). Shim wraps it as `{"", "", numeric}`.
   After 3+4: RILJ parses `VOICE_REGISTRATION_STATE {.regState =
   NOT_REG_MT_SEARCHING_OP, .rat = 0, ...}` and `OPERATOR {, , 000000}` with no
   more error 66.
5. **The modem was being left powered OFF** — the vendor channel-init thread
   (`initRILChannels`) keeps running after `getRadioState()` already reads 0
   and its sequence ends with `AT+EFUN=0` (confirmed via new `at_send_command`
   GOT hook logging `M3XRIL: AT0 cmd=...`). If RIL_Init returned when state != 1
   (after ~200 ms), the framework's `RADIO_POWER(on)` did `EFUN=0 -> EFUN=1`
   first and the init thread's trailing `EFUN=0` then left the modem at
   `+CFUN: 4` while the RIL state was 10. RIL_Init now additionally waits until
   no AT command has been issued for 600 ms (min 800 ms, cap 25 s). After this
   the sequence ends with `EFUN=1` and stays there (verified: no later EFUN=0).
6. **AT shell / diag plumbing** — `/data/local/tmp/m3x_at` is now a one-shot
   *override*: the next `AT+ECSQ` singleline query is replaced by the file's
   content and its response lines are logged (`ATOVR` / `ATRSP`). The old
   watcher thread that called `at_send_command_singleline` directly was
   disabled: (a) from a foreign thread it just returns -5, (b) passing a NULL
   `responsePrefix` crashed mtk-ril in `AT_DUMP` (`strStartsWith(NULL)` at
   mtk-ril 0x5bc38, repeated rild SIGSEGV loop) because `ctx->prefix` is
   dereferenced unconditionally on one branch, (c) `unlink` of the trigger file
   failed once so the loop re-ran forever. All three fixed/removed.
7. `AT1` hook now dumps response lines for CREG/CGREG/COPS/EOPS/ECSQ/CPIN/CFUN
   etc. (`M3XRIL: ATRSP ... line="..."`).

Runtime state at end of round: rild stable; radio state 10; modem `+CFUN: 1`;
`+CREG: 3,2,"FFFF","0FFFFFFF",0,0,0`, `+CGREG: 3,2,...`, `+COPS: 0`,
`+EOPS: 0,2,"",0` (i.e. **searching, not registered**); `+ECSQ: 255,255,...`
(RSSI unknown) on every poll; `AT+COPS=?` scan (sent via the override) took
~77 s and returned **no** `+COPS: (...)` PLMN list at all. So the SIM is read,
the modem is powered and searching, but it sees no cells. Open leads:
preferred network mode was never sent by the framework (`SET_PREFERRED_NETWORK_TYPE`
count 0 in RILJ; `settings preferred_network_mode=0,0`, changed to `10,0` but
not pushed to modem; `AT+ERAT=14,0` is what the init thread sends), and the RF
side (cal/NVRAM band config looks present under /data/nvram/md/NVRAM) — needs a
signal-present check or a RAT-mode experiment before blaming hardware.

### Session round 20:00–20:40 on 2026-12-24 — black screen root cause (missing light@2.0 HAL) + shim lost on reboot

1. **Black screen / "开机后黑屏" root cause found.** `dumpsys display` shows
   `mScreenState=ON`, `mBrightness=33`, `mBacklight=LightsService$LightImpl@…`
   (not null) — the framework brightness pipeline runs fine — but
   `/sys/class/leds/lcd-backlight/brightness` stays 0. The AOSP Q JNI
   (`com_android_server_lights_LightsService.cpp`) does
   `sp<ILight> hal = ILight::getService(); if (hal == nullptr) return;` — the
   ROM's VINTF manifest declared `android.hardware.light@2.0::ILight/default`
   but **no light@2.0 service binary existed** (only the legacy
   `lights.mt6757.so` blob), so every `setLight_native()` silently returned.
   Fix: `PRODUCT_PACKAGES += android.hardware.light@2.0-service` in
   `device/meizu/m3x/device.mk` (AOSP `hardware/interfaces/light/2.0/default`,
   a passthrough service that wraps the legacy lights HAL).
2. **Immediate workaround on the device** (until the ROM with the service is
   flashed): `/data/local/tmp/bl_keepalive.sh` mirrors
   `dumpsys display`'s `mBrightness` (0 when `mScreenState!=ON`) into the LED
   node once a second; started detached as root with
   `(trap '' HUP; setsid nohup sh /data/local/tmp/bl_keepalive.sh &)`.
   Verified: screen off -> 0, wake -> 33/50, setting changes follow.
   It is a userspace workaround only (dies on reboot), not part of the ROM.
3. **The 19:39 shim was no longer on the device.** `/system/vendor/lib64/
   libm3xrilshim.so` was a 14416 B file from 14:14 — the previous deployment
   had been lost. With that old shim rild's main thread hung in
   `requestRadioPower -> mal_nw_set_data_state -> mdfx_conn_send_recv`
   (forever waiting for an MFI reply: `MFI-Conn: mdfx_conn_send_recv(): FD 24
   after sending, befor recving!!`), so `ctl.restart rild` / boot ended in a
   dead radio (all SIM props empty). Rebuilt 24240 B shim from source
   (`d979914`), pushed, restarted rild: GOT patches applied, AT0/AT1 logging
   flows again, SIM READY, `EFUN=0 -> EFUN=1`, `+CREG: 3,2` (searching) —
   i.e. back to the pre-reboot state (still RSSI 255 / no PLMN).
4. **Radio stack was only on the device by hand.** `init.m3xrild.rc`,
   `init.rilproxy.rc`, `init.mal.rc` and `libm3xrilshim.so` were not in the
   device tree, so any system.img reflash would drop the whole RIL stack.
   Added `rootdir/etc/init.{m3xrild,rilproxy,mal}.rc` (installed to
   `/vendor/etc/init` via rootdir/Android.mk) and `libm3xrilshim` to
   `PRODUCT_PACKAGES`. The CI libs tarball now also collects rild, the shim,
   those rc files and the light service.
5. **Shim diag**: overridden AT commands (`ATOVR`) now dump their response
   lines too. `AT+ERAT?`/`AT+ERAT=?` answers look like the stale
   `+EAPN: "this_is_an_invalid_apn"` line (the override response list is not
   reliable), so the modem RAT value cannot be confirmed that way yet.
   Disassembly of `mtk_initializeCallback` (mtk-ril.so 0x96dfc) shows the
   `AT+ERAT=14,0` sent at init is the branch taken when
   `getActiveModemType() & ~2 == 4` (CDMA/SVLTE modem) and not
   `isLteLimitedProject` — i.e. 14/0 looks like the CDMA+LTE default, not an
   obviously wrong setting.
6. **CI**: run 25 (17de41c, light service only) and run 26 (03ce329, + radio
   packaging) were triggered; failure/success to be checked, then the light
   service binary + rc from the `m3x-rebuilt-libs.tar.gz` release asset can be
   pushed directly to `/system/vendor/bin/hw` + `/system/vendor/etc/init`.

### Session round 21:30 on 2026-12-24 — make the backlight workaround survive reboot on the Dec-21 build

The phone is still running `lineage_m3x-userdebug 10 eng.runner.20261221.140600`
(2026-12-21) — i.e. a build from before `android.hardware.light@2.0-service`
was added (17de41c, CI run 25/26 not flashed). On that build brightness stays
0 forever (missing light HAL), so after boot the panel is black and any
"wake" by power key still shows nothing -> looks like the phone "sleeps to
death". Confirmed on device: `mWakefulness=Dozing`, `Display Power: state=OFF`,
`/sys/class/leds/lcd-backlight/brightness=0` while the framework state was
fine; the 20:12 keepalive script injected by hand was the only reason the
screen came on during this session.

Fix applied directly on the device (rootfs is rw ext4 on mmcblk0p29):

- `/system/vendor/bin/m3x_bl_keepalive.sh` — same brightness mirror loop as
  `/data/local/tmp/bl_keepalive.sh` plus a pid lock
  (`/data/local/tmp/m3x_bl_keepalive.pid`) so a manual start cannot double-run.
- `/system/vendor/etc/init/init.m3xbl.rc` — `service m3xbl /system/bin/sh
  /system/vendor/bin/m3x_bl_keepalive.sh` (`class core`, `disabled`) started
  by `on property:sys.boot_completed=1`. Init parses every
  `/vendor/etc/init/*.rc` at boot (/vendor -> /system/vendor, SELinux is
  permissive), so after the next reboot the backlight follows the framework
  from boot-complete on, without adb.
- Old `/data/local/tmp/bl_keepalive.sh` loop (pid 2616) killed and replaced by
  the installed script (pid 14930). Verified: power key -> Dozing/br=0,
  power key -> Awake/br=33; screencap of lock screen OK (dumpsys display
  costs ~27 ms so the 1 Hz loop is cheap).
- Device tree: `rootdir/etc/m3x_bl_keepalive.sh` + `rootdir/etc/init.m3xbl.rc`
  added to `rootdir/Android.mk` and `PRODUCT_PACKAGES` so future builds carry
  the workaround too (the real fix remains the light@2.0 service in 17de41c).

### 22:01 轮：锁屏后死机复现窗口 + 亮度/常亮兜底（2026-12-24）
- 21:38:13 锁屏后设备 USB 掉线（硬件级复位），重新枚举为 `0x0e8d/20ff` 且无 adb，
  直到 22:00 用户长按电源键重启（`ro.boot.bootreason=power_key`）才回来。
- 重启后 21:33 写入的 `/system/vendor/etc/init/init.m3xbl.rc`、`/system/vendor/bin/m3x_bl_keepalive.sh`
  丢失：`mount -o rw,remount /` 后重新 push（644/755），`sync`，清旧 pid 文件后手工起动
  （pid 2349）。`settings put system screen_brightness 150` + `screen_brightness_mode 0`
  后 `mBrightness=150`，脚本同步 `lcd-backlight/brightness=150`。
- 锁屏测试：22:17:36 电源键 -> Dozing / screen OFF / backlight 0；22:18:47 用户唤醒
  （WAKE_REASON_POWER_BUTTON），之后 5 分钟 adb 轮询存活，未复现复位（本次休眠仅 72s）。
- 兜底（根因未明时保证可用）：`settings put global stay_on_while_plugged_in 7`、
  `screen_off_timeout=2147483647`、`screen_brightness=150`。插 USB 时屏幕不会熄灭，
  绕开休眠/屏灭路径。
- 遗留观察：init（pid 226）持续占约 60-90% 单核内核态时间；dmesg 显示 hps_main 反复
  CPU hotplug，hwservicemanager 反复 `ctl.interface_start` 请求缺失的
  `android.hardware.biometrics.fingerprint@2.1`、`vendor.lineage.trust@1.0`
  （init 报 Could not find）。尚未处理。
- 亮度桥接改为优先读 `settings get system screen_brightness`（屏幕 ON 时），避免框架
  “dim” 把 `mBrightness` 压到 10 时面板跟着变暗；屏幕非 ON 仍写 0。已更新
  `device/meizu/m3x/rootdir/etc/m3x_bl_keepalive.sh` 并 push 到设备重启脚本（pid 8909，
  实测 backlight=150）。

### 23:00 轮：用户反馈"还是死机"后的核查
- adb 心跳（`crashcap/heartbeat.log`，15s 一次）显示：22:00 重启后到 23:00 未再掉线、
  未复位（uptime 连续增长）。22:46:01 用户电源键灭屏 → 22:46:03 再按亮屏，
  日志 `screen_toggled 0/1`、`[LCM]lcm_power_switch enable = 0/1`、`mtk-tpd LCD ON/OFF Notify`、
  `disp_pwm_set_backlight_cmdq level_1024=602`（150/255）均正常；22:47 截屏锁屏正常，
  `input swipe` 可解锁到 Launcher，`dumpsys window/activity` 响应 40ms，无 ANR。
- 发现并确认：常驻 60% 单核 CPU 的不是 AOSP init（pid 1），而是 ramdisk `M3XWRAP16`
  wrapper 留下的子进程 `/init`（pid 226，fd3 -> `/cache/m3x-boot.log`，nanosleep 循环，
  utime=98/stime=201638），另一个 `/init` 子进程 225 只有 5s CPU。m3x-hb/kmsg/kmst/wd.log
  均为 0 字节但 mtime 持续刷新（每次 open+truncate）。与 m3x-wd 看门狗机制相关，
  未动它；下次做 boot 镜像（k337）时应重写 ramdisk wrapper 去掉该空转循环。
- 试验：`echo 0 > /proc/hps/enabled` 4s 内 init 系 CPU 269→174 ticks/4s，但 CPU 只剩 0-1
  在线且 CPU1 仍反复上下电，已恢复 `enabled=1`。HPS/热插拔不是全部原因。
- 亮度桥接已改为读 `settings screen_brightness`：22:53 `mBrightness=150`，
  `lcd-backlight=150`，桌面正常。

### 23:10 轮：用户确认"屏幕完全不亮"——锁屏/灭屏后 resume 面板不亮（k336 回归）
- 系统侧一切正常：`mWakefulness=Awake`、`mScreenState=ON`、`mBrightness=255`、
  `lcd-backlight=255`；`/sys/devices/virtual/misc/mtgpio/pin` 17/18/61 均为
  `01111110`（MODE=0,DOUT=1,DIR=1 输出高）；LCM_RST(GPIO158)=`00110110`（输出高）；
  `/sys/kernel/debug/disp/dump` mmsys valid、dsi0 时钟在线；无 ANR。但用户看屏幕全黑。
- 时间线对照：22:17:36/22:23:42/22:46:01 三次 suspend（`lcm_power_switch enable=0`），
  22:18:47/22:23:49/22:46:03 resume（`lcm_power_switch enable=1`，随后
  `disp_pwm_set_backlight_cmdq level_1024=602`）。k336 在 suspend 里新加了
  `#define POWER_OFF_SUSPEND` 让 `lcm_suspend()` 调 `lcm_power_switch(0)`
  （ENN/ENP/VDDI18 拉低 + RST 拉低，整块面板断电）；resume 走 `lcm_power_switch(1)`
  + `lcm_slpout`(0x11 + 120ms) + `lcm_dispon`(0x29)。现象与"断电后 resume 面板没真正
  重新点亮"吻合——旧版（k335）不做 power_switch(0)，只有泛光问题没有黑屏问题。
- 已尝试：fb0 blank 1→0（无日志、无效果，该节点写无效）；brightness 置 255 便于确认背光。
- 待办（下一版 boot，k337）：修 `lcm_resume` 路径（例如 resume 里直接走完整
  lcm_init 重初始化序列/调整 reset 时序/或 suspend 仅关背光不切偏压），需要 CI 重编 kernel。

### 00:20 轮（k337）：启用 ft8716 完整初始化表，resume 重新上电后完整初始化面板
- 根因确认：k336 的 ft8716 驱动里 `lcm_slpout` 开头的整段寄存器初始化表
  （0xff/0x00/0xC0/0xC2/0xC3/0xCD/0xA5/0xCF/0xF6 等）被 `#if 0` 禁用，只保留
  `0x00 0x00 / 0x99 0x9527 / 0x35 0 / 0x11 / delay 120ms`；开机时靠 LK 已初始化的
  面板状态才能显示。k336 在 suspend 里 `POWER_OFF_SUSPEND` 把 ENN/ENP/VDDI18 全部
  断电后，resume 只发了 0x11+0x29，面板寄存器配置全丢 → 背光亮、无图像。
- k337 改动（kernel-318 commit `76d395a`）：patch 第 204 行 `#if 0` → `#if 1`，
  让 `lcm_resume()` 的 `lcm_power_switch(1)` 之后重新下发完整初始化表再 0x11+0x29。
  文件新增 hunk 行数仍为 538，CI run `51620120689` 成功，产物 `Image.gz-dtb`
  大小 7581222（sha1 blob 1a0e99ea…），`gzip -dc` 解出 17894432B Image。
- 打包：新增 `/private/tmp/m3x-loop/pack_boot.py`（以 boot-k335.img 为底，从 2048
  字节页头 + kernel + ramdisk 重组，已用 k336 kernel 复现出与 boot-k336.img 字节一致
  的镜像验证），生成 `boot-k337.img`（8017920B，md5 5e3d6a29ebb2fe1d68a280e0ba3fdd8a）。
- 刷入：在开机状态的 Android 里 `dd` 到 p25 返回 rc=0 但读回仍是旧 k336 头（ksize
  7581865），说明运行态下 boot 分区写入被静默丢弃；仍走 recovery 流程
  （`/private/tmp/m3x-loop/do_flash_k337.sh`：reboot recovery → push → dd p25 →
  回读 md5 27b3c4b7… 一致 → reboot）。重启后 `uname -a` 显示 #1 SMP PREEMPT
  Thu Dec 24 16:05:29 UTC 2026，确认运行 k337。
- 重启后新发现：`/system/vendor/bin/m3x_bl_keepalive.sh` 与
  `/system/vendor/etc/init/init.m3xbl.rc` 在 p29 上丢失（p29 是无日志 ext4：
  `EXT4-fs (mmcblk0p29): mounted filesystem without journal`，上次写入可能未落盘），
  导致开机后 `lcd-backlight=0`（系统亮屏但整屏全黑）。已 remount rw 重新写入两文件
  （md5 0b333d2d… / 3d269178…）并手动启动脚本，亮度恢复 255。
- 验证（k337 运行中）：`input keyevent 26` 灭屏 → `mWakefulness=Dozing`、
  `lcm_power_switch enable = 0`、亮度 0；再按 → `Awake`、
  `lcm_power_switch enable = 1`（124.71s）、`disp_pwm_set_backlight_cmdq level_1024=1023`、
  亮度 255；连续 3 轮灭/亮循环状态都稳定，无掉线、无 ANR、uptime 连续；截屏
  `screen/k337_now.png` 为正常锁屏（12:23 12月25日周五）。
- 待用户确认：锁屏→解锁后屏幕是否出图（只能肉眼确认）。

### 12-25 21:00 轮：k337 触控 DTB 回退修复 + p29 keepalive 丢失修复
- 用户报告：① 无法触控；② 锁屏会直接关机。
- 根因确认：
  - 触控：k337 boot 镜像里的 DTB 是 CI 原版（上一轮只补了 EINT，未重做触控/I2C 的
    DTB 后处理；`/private/tmp/m3x-loop` 被系统清空，旧 `dtb_fix_reapply.py` 已丢失）：
    `/i2c@11007000/cap_touch@5d`、`reg=0x5d`、`rstoutput0/1 pins_cmd_dat pins=0x0a00`；
    `ft5x0x: probe of 0-005d failed`，`/dev/input/event5 mtk-tpd` 不存在。
  - 锁屏关机：实测不是自动重启。`mWakefulness=Awake` / `mScreenState=ON` /
    `lcm_power_switch enable=1` 正常，但 `lcd-backlight/brightness=0` ——
    `/system/vendor/bin/m3x_bl_keepalive.sh` 与 `/system/vendor/etc/init/init.m3xbl.rc`
    再次从 p29 丢失（无日志 ext4），背光桥接无进程，架构亮度 255 写不进 LED 节点，
    亮屏全黑；叠加触控驱动未加载 → 表现为「锁屏后直接关机」。
    `persist.sys.boot.reason.history` 最近为 `cold,powerkey`（长按电源键），无自动重启。
- 修复（recovery：`/tmp/p29` 挂载 + dd p25）：
  - p25 载荷 5 字节（md5 `f92bd399d7a9130b124a7a32f0f573fd`）：
    - DTB strings `cap_touch@5d` → `cap_touch@38`
    - `cap_touch@38:reg` `0x5d` → `0x38`
    - `/pinctrl@10005000/rstoutput0|1/pins_cmd_dat:pins` `0x0a00` → `0x3800`
    - 保留 EINT `[0,8]`。复现脚本入库 `tools/fix_p25_dtb_touch.py`（幂等，已双跑验证）。
  - p29 写回 keepalive：
    `/system/vendor/bin/m3x_bl_keepalive.sh`（md5 `0b333d2d396c6118c4c14d2a3f23552e`）、
    `/system/vendor/etc/init/init.m3xbl.rc`（md5 `3d269178ffc03e55adc3470faf7572c7`）。
- 验证：`ft5x0x` probe 成功、`/dev/input/event5 mtk-tpd` 出现、
  `tpd_def_calmat=4096,0,0,0,4096,0,0,0`、DTB `cap_touch@38 reg=0x38`；
  keepalive pid 1379 运行、亮度 255；锁屏 30s → `Dozing/OFF/0/lcm_power_switch=0` →
  唤醒 → `Awake/ON/255/lcm_power_switch=1`，无重启；rild/viarild/mal-daemon/fuelgauged running。
- 遗留：k337 DTB 的 I2C 拓扑也回到上游默认（`speaker_amp@34`@i2c@11014000、
  `camera_sub@10`@i2c@11017000），本轮未动；下次重打包 kernel 必须重跑完整 DTB 后处理
  （触控 + EINT + I2C），且 p29 写入后需 `sync` + `umount` 防掉文件。

### 12-25 21:58 轮（k338）：锁屏死机根因 = SetAnalogSuspend 空指针 panic（codec 未 probe）

- 用户报告：锁屏死机未修复，怀疑与「修屏幕不完全黑屏」改动有关。
- 复现：强制 suspend（`echo mem > /sys/power/state`）后设备掉线并重启，重启后
  `ro.boot.bootreason=wdt_by_pass_pwk`、`sys.boot.reason=kernel_panic,null`；
  `/sys/fs/pstore/console-ramoops`（需 adb root）：
  `Unable to handle kernel NULL pointer dereference at virtual address 000000ac`、
  `PC is at SetAnalogSuspend+0x54/0x1bc`，前一行 `SetAnalogSuspend bEnable ==1 mAnaSuspend = 0`；
  调用栈 `mtk_routing_pm_ops_suspend+0x84 → platform_pm_suspend → dpm_run_callback →
  __device_suspend → state_store`。
- 根因：`sound/soc/mediatek/codec/mt6351/mt_soc_codec_6351.c` 的 `SetAnalogSuspend()`
  无条件解引用全局 `mCodec_data`（`mAudio_Ana_DevicePower[...]` 偏移 0xac）。本次启动
  中 mt6351 codec probe 未执行（`mCodec_data` 仍为 NULL；与本机音频未通、DTB I2C 拓扑
  回退到默认、`rt5509-aif1 not registered` 同源），每次系统 suspend 的
  `mtk_routing_pm_ops_suspend → SetAnalogSuspend(true)` 必然 panic。
  → 与 k336/k337 的 `POWER_OFF_SUSPEND` 无关（那是 lcm 侧）；是独立的内核 suspend 缺陷。
- 修复：`kernel-318` commit `273829e`「audio: guard SetAnalogSuspend when codec probe never ran」，
  在函数入口加：

  ```c
  if (mCodec_data == NULL) {
      pr_warn("%s: codec data not initialised (probe not run), skip\n", __func__);
      return;
  }
  ```

  新增 hunk 用原文件 `mt_soc_codec_6351.c` 生成并本地 `git apply --check` 通过。
  CI run `51793744186` success；产物 `Image.gz-dtb` 7581488B md5 `3213b74ff2f3591abdfd0f590ffff750`
  （git blob `bb23cd410ff327573ed99c96313b5ca333f6c448`）。
- 打包（`/private/tmp/m3x-kwork`）：
  - `python3 m3x-rom/tools/fix_p25_dtb_touch.py` → `k338_Image.gz-dtb.touchfix` md5 `382ac5c127c4b5251fb9b9e8672249ed`
  - SIM1 EINT 末字节 `0x04→0x08`（`MD1_SIM1_HOT_PLUG_EINT@0/interrupts` payload+0x7a44）→ md5 `2b0ae4ff9fd3535bc67f6fbb557a670d`
  - 解出 `k338_Image` 17894432B md5 `a1723a193a374cb1b57b74bbb95302dd`，含字符串 `codec data not initialised`
  - `boot-k338.img` 8017408B md5 `98d0dca7938055f07fca53e1d5f41a9d`：k337 页头（p25 首扇区 69ecd11a…）
    + 新 kernel + 0 填充 + k337 ramdisk（0x69e00，md5 `88f81ab7bc4b2051ff412aa29e2976c2`，取自 p25 0x73b000）
- 刷入：recovery 流程 push `/tmp/boot-k338.img` → `dd of=/dev/block/mmcblk0p25 bs=2048 conv=notrunc` →
  回读 md5 `ccf69e3158732fc0a9400f77814b8f28` 一致 → reboot。
  运行内核 `3.18.31+ #1 SMP PREEMPT Fri Dec 25 13:44:50 UTC 2026`。
- 验证（k338 实机）：
  - Awake 下强制 suspend（wakealarm +20s）：`PM: suspend entry` → `SetAnalogSuspend bEnable ==1 ... skip` →
    `SetAnalogSuspend bEnable ==0 ... skip` → `PM: suspend exit`，无 panic，uptime 连续（43.57→69.85s）。
  - 自然锁屏（`input keyevent 26`）75s：`Dozing` 全程、uptime 连续（280.60→341.27）、adb 不断、
    无 `Kernel panic|Internal error`；但未产生 `PM: suspend entry`：DreamManagerService 持续持有
    `DOZE_WAKE_LOCK`（DozeService 常驻，`DozeScreenState=OFF`、`DozeScreenBrightness=17`），
    另有 `*telephony-radio*` partial wakelock；`screen_off_timeout=2147483647`、
    `doze_always_on/doze_enabled=null`。
  - Dozing/屏幕灭状态下强制 suspend（wakealarm +15s）：`PM: suspend entry`（计数 1→2）→
    SetAnalogSuspend 两次 skip → 仍因 `DEVAPC INFRASYS_GCE`、`suspend warning: MAINPLL/UNIVPLL is on`、
    `[SLP] SPM FIRMWARE IS NOT READY`、`SYS_MD1/SYS_C2K/SYS_MDSYS_INTF_INFRA/SYS_DIS is on`、
    `ccci_modem_sysresume` 提前 abort；无 panic，uptime 连续（364.93→387.55）；
    `keyevent 26` 唤醒 → `Awake/Display ON/brightness 255`，截屏为正常锁屏界面。
- 结论：锁屏死机（内核 panic 重启）已由 k338 修复；k336/k337 的面板断电改动不是死机原因。
- 遗留：suspend 未真正进深睡（SPM FIRMWARE IS NOT READY / modem 电源域 on，与基带未初始化相关）；
  mt6351 codec probe 仍未跑（`mCodec_data==NULL`，只是不再 panic，根因在音频/DTB 侧）；
  k338 DTB I2C 拓扑（`speaker_amp@34`→i2c@1100f000/tfa98xx、`camera_sub@10`→i2c@11015000/camera_sub@36）未重打；
  自然锁屏因 DOZE_WAKE_LOCK 不进入 suspend（耗电）。

### 12-25 23:25 轮（k339）：亮屏黑屏（背光亮）修复 —— 回退 k336 的面板断电/唤醒表

- 用户实测反馈：k338 下不再 panic/重启，但亮屏后「背光亮、屏幕黑」。`screencap`
  帧缓冲正常（锁屏/桌面）、`mWakefulness=Awake / Display ON / lcd-backlight=255`，
  肉眼全黑 —— 与 12-24 23:10 记录的 k336 回归一致（那次 k337 全量表并未真正修好）。
- 根因：k336 `POWER_OFF_SUSPEND` 在 `lcm_suspend` 切 ENP/ENN/VDDI18/RST，resume 时
  面板冷上电后推表无法恢复（k337 `#if 1` 全量表无效）；k335 不做断电则只有泛光、无黑屏。
- 修复（kernel-318 commit `ccd2a95`）：回到 k335 的 suspend/resume 形态：
  `POWER_OFF_SUSPEND` 注释禁用（suspend 不切面板电，resume 不调用 `lcm_power_switch(1)`）；
  `lcm_slpout` 大表恢复 `#if 0`（sleep-out 仅发 `0x00 0x99 0x9527 / 0x35 0 / 0x11 + 120ms`，
  随后 `lcm_dispon` 0x29）。k338 的 `SetAnalogSuspend` NULL 保护保留。补丁 162 个 hunk 行数校验一致。
- CI：run `51803096171` success（`kernel-out` 提交 `f815e8c`）；`Image.gz-dtb` 7581334B
  md5 `19c9ddf1143166a4ad7e268e02ef24d5`（blob `d85b3947f44d52b2dc22d77e781bfeb9576b58be`）。
- 打包：新增 `/private/tmp/m3x-kwork/pack_k339.py`（内联触控 5 字节 + SIM1 EINT
  `[0,4]→[0,8]`，用 k338 CI 原件回放复现 boot-k338 md5 `98d0dca7…` 自检通过）→
  kernel 7581334B md5 `924f6b0fa33da85c7adf3852a667c765`；`boot-k339.img` 8017408B
  md5 `b3891028d8d75ede78075748a0db59bb`（k338 头 + k337 ramdisk `88f81ab7…`）。
- 刷入：push → `reboot recovery` → `dd of=/dev/block/mmcblk0p25 bs=2048 conv=notrunc`
  → 回读前 8017408B md5 `b3891028…` 一致 → reboot；`uname` = `3.18.31+ #1 SMP PREEMPT
  Fri Dec 25 14:58:52 UTC 2026`。
- 验证（k339 实机）：启动 Display ON、keepalive 起后 `lcd-backlight=255`（`sys.boot_completed`
  前为 0 属正常时序）；`input keyevent 26` 锁屏 `Dozing/OFF/0` → 唤醒 `Awake/ON/255`；
  dmesg 无 `lcm_power_switch`（仅 boot `[LCM]get lcm parameters`），即 suspend 不再切面板电源；
  触控 `FT5x0x` probe 正常、`/dev/input/event5` 在位。
- 待肉眼确认：锁屏→唤醒后画面是否恢复（帧缓冲一直正常，软件侧无法证明面板点亮）。
- 遗留：k336 的「全黑无泛光」目标回归（已让位于显示正常）；日后若要兼得，需重做面板
  上电/DSI 时序而非简单断电。

### 12-26 10:28 轮（k340）：只切 LCD 偏压（ENP/ENN）修锁屏泛光，保留 VDDI18/面板寄存器

- 思路：k336 失败在于把 VDDI18（GPIO61）和 RST 也一并切断，FT8716 冷上电丢寄存器，
  resume 推表无法恢复；k335 泛光则来自锁屏睡眠后 ENP/ENN 偏压（±5.5V）与 VDDI18 仍在。
  改为 **suspend 只拉低 ENP/ENN 偏压，VDDI18 与 RST 不动**，面板数字状态保留；
  resume 只需重新使能偏压 + 常规 `lcm_slpout`（0x11 + 120ms）+ `lcm_dispon`（0x29）。
- 修改（kernel-318 commit `b7c7ba6`，`#define BIAS_OFF_SUSPEND`）：
  - 新增 `lcm_bias_switch(enable)`：enable=0 → `set_gpio_lcd_bias_enn(0)` +5ms +
    `set_gpio_lcd_bias_enp(0)` +5ms；enable=1 → `set_gpio_lcd_bias_enp(1)` +5ms +
    `set_gpio_lcd_bias_enn(1)` +10ms（GPIO17/18，经 `ddp_dsi` 的 ENP/ENN setter）。
  - `lcm_suspend()`：`push_table(lcm_dispoff)` 之后 `lcm_bias_switch(0)`；
    `lcm_resume()`：`lcm_bias_switch(1)` 之后再推 `lcm_slpout` 尾表 + `lcm_dispon`。
  - `lcm_power_switch()` 未删（`lcm_init` 仍用）；补丁 ft8716 文件 hunk 行数 538→561 已校验。
- CI：run `51883163505` success（约 5 分钟，kernel-out 提交 `9358e6c`）；`Image.gz-dtb`
  7581535B md5 `828b6acb5caef8221d16688d46e6935c`（blob `5adcf63bd9a54ad9477e81138bf1908d4dbd0e6d`）。
- 打包：沿用 `pack_k339.py` → kernel 7581535B md5 `1bf6ceb52c0f8c75518099e7dfa2d680`
  （含 `lcm_bias_switch` 符号与 k338 NULL 保护）；`boot-k340.img` 8017408B
  md5 `be11814d3a99ea052b167cf4c6eef52f`（k338 头 + k337 ramdisk `88f81ab7…`）。
- 刷入：recovery dd p25，回读前 8017408B md5 一致；`uname` = `3.18.31+ #1 SMP PREEMPT
  Sat Dec 26 02:25:23 UTC 2026`。
- 验证（k340 实机）：
  - 开机 `Display ON`、pins 17/18/61 = `01111110`（高）；`lcd-backlight=1`（用户把
    `screen_brightness` 設为最低 1，keepalive 同步 1，不是故障）。
  - 锁屏 `input keyevent 26` → `Dozing / Display OFF / lcd-backlight=0`，pins
    **17/18 = `01001110`（低），61 仍 `01111110`（高）**，dmesg `[LCM]lcm_bias_switch enable = 0`。
  - 唤醒 → `Awake / ON`，pins 17/18 回 `01111110`，`[LCM]lcm_bias_switch enable = 1`，
    `lcd-backlight=1`；第二轮锁屏/唤醒同样切换；uptime 连续（44.57→70.70→101.46s），
    `Kernel panic|Internal error` 计数 0，截屏为正常锁屏界面。
- 待肉眼确认：陌生环境锁屏应与 k336 一样全黑无泛光；唤醒后画面应正常显示（k340 未断
  VDDI18/RST，理论上不会复现 k336 的黑屏）。若唤醒黑屏，下一步改为 resume 重推全量表或加长上电延时。

### 12-26 12:05 轮（k341）：锁屏泛光真正根因 = `ddp_pwm_power_off` 把缓存清零导致背光关闭写被跳过，PWM 硬件保持锁屏前占空比

- 用户反馈 k340 后：「依旧泛光，多次按电源键画面显示正常」→ 显示恢复链路没问题，问题在背光。
- 定位（实机开 dynamic_debug：`ddp_pwm.c` / `leds.c` / `ddp_dump.c`）：
  - 锁屏时序：`[LCM]lcm_bias_switch enable = 0`（48.079）→ `[PWM] ddp_pwm_power_off: 30`
    （48.089）→ 约 0.9s 后 `[LED][BL] Set Backlight directly L:0 map:0`（48.110），
    但之后**没有任何 `disp_pwm_set_backlight_cmdq` 写寄存器的日志**。
  - 代码：`ddp_pwm_power_off()`（`video/common/aal20/ddp_pwm.c`）先
    `atomic_set(&g_pwm_backlight[0], 0)` 再关 DISP_PWM 时钟，却不清 `PWM_EN`/`CON_1`；
    keepalive 随后写亮度 0 → `disp_pwm_set_backlight_cmdq()` 里
    `old_pwm = atomic_xchg(...,0)` 返回 0 == `level_1024(0)` → **直接返回不写硬件**。
    结果 `PWM_EN=1`、duty 保持锁屏前亮度（用户亮度 1 → duty=4），背光 LED 持续微亮 = 泛光。
  - k340 只切 ENP/ENN 偏压不能消除光源（k336 全断电变黑只是面板无偏压不透光掩住了背光）；
    k336 恢复黑屏则是冷上电丢寄存器所致，二者独立。
  - 唤醒后实测 `dump_reg:30`：`PWM_EN=0x1, PWM_CON_0=0x10000, PWM_CON_1=0x403ff`
    （高 13 位 duty=4、低 10 位周期 1023），吻合 brightness=1；锁屏时 PWM 时钟被关，
    dump 读出全 `0x403ff`（不可读，证实时钟已 gated）。
- 修复（kernel-318 commit `f00cc94`）：`ddp_pwm_power_off()` 在关时钟前（`module ==
  DISP_MODULE_PWM0`，无条件）用 `DISP_REG_MASK(NULL, ...)` 清 `CON_1` duty（mask
  `0x1fff<<16`）、`PWM_EN=0`、`COMMIT` 1→0，并 `PWM_NOTICE("M3X: PWM output forced off
  on display power-off")`；保留原 atomic 清 0。diff 由真实源码生成、`git apply --check` 通过，
  追加到 `kernel-318-treble-ambient.patch`（163 hunks 行数校验 0 mismatch）。
- CI：run `51893139712` success（约 5 分钟，kernel-out 提交 `899150acb837b02a69d2e50f6d506f8f3dc853a0`）；
  `Image.gz-dtb` 7581857B md5 `0d64614d2d195c23d1dbc2166345b430`（blob `bb85f7cc0a55ed979fd29ef7c4fb3fdceb6d913d`）。
- 打包：`pack_k339.py` → kernel 7581857B md5 `69692ac56ecb88deb73013cf7235af53`；
  `boot-k341.img` 8019456B md5 `46696bd3c47b6e8618fd21013a180d12`（k338 头 + k337 ramdisk）。
- 刷入：recovery dd p25，回读前 8019456B md5 一致；`uname` = `3.18.31+ #1 SMP PREEMPT
  Sat Dec 26 03:58:04 UTC 2026`。
- 验证（k341 实机）：
  - 锁屏：`Dozing / Display OFF / bl=0`，pins 17/18 `01001110`；日志顺序
    `lcm_bias_switch enable=0` → `[PWM] M3X: PWM output forced off on display power-off`
    （48.089）→ `Set Backlight L:0`（48.110）。
  - 第二轮：`Set Backlight L:0`（82.277）→ `M3X: PWM output forced off`（82.359），
    两种先后顺序都能确保硬件关断；`M3X PWM forced off` 计数 2，`Kernel panic|Internal error` 0。
  - 唤醒：`Awake / ON / bl=1`、pins 17/18 回高，`lcm_bias_switch enable=1` →
    `Set Backlight L:1`；`dump_reg:30` = `PWM_EN=0x1, CON_0=0x10000, CON_1=0x403ff`（duty 4）
    确认背光恢复；uptime 连续（94.49s），截屏正常锁屏界面。
- 待肉眼确认：锁屏后应彻底全黑、无泛光；按电源键唤醒显示正常。

### 12-26 13:10–13:55 轮（k342/k343）：k341 关断已生效但锁屏仍泛光 → PWM 时钟关断后引脚不再驱动，改「EN=1 + duty 0 + 保持 PWM 时钟」

- 用户反馈：k341 后「锁屏仍然存在背光」。
- k342 诊断（kernel-318 commit `faffc89`，CI `51902200407` success，`boot-k342.img` md5
  `30de34accd0515dea05ec1970040bde7`，写入 p25 回读一致）：
  - `ddp_pwm_power_off()` 强制写后立即回读打印：
    `[PWM] M3X: PWM output forced off on display power-off (en=0x0 con0=0x10000 con1=0x3ff dbg=0x0)`
    → **写确实生效**：`PWM_EN=0`、`CON_1` duty 高位 0；锁屏后 `dump_reg:30` 读全 `0x1`
    是 PWM 时钟已 gated 的假读（`clk_summary` 里 `infracfg_ao_disp_pwm_cg` enable=0）。
  - 另加 `disp_pwm_set_backlight_cmdq()` 的 `old==new==0` 重复分支：亮度 0 仍强制写
    `duty 0 + EN + commit`（`M3X: backlight 0 in duplicate branch, PWM forced off`）。
  - 结论：硬件已关到 `EN=0/duty=0`，说明**背光不是单纯由 DISP_PWM 电平关断**；
    疑似 PWM 时钟被 gate 后输出引脚不再被驱动为低（停振/悬空），背光驱动 IC 进入
    保持/微亮状态。
- k343（kernel-318 commit `555805f` + `76afc9d` 修 `unused ret` 编译错，CI `51904687566` success，
  `boot-k343.img` 8019456B md5 `6e32c48ea34f9a9de56e787e34d736c6`，p25 回读一致）：
  - `ddp_pwm_power_off()`：写 `CON_1` duty 0 后**保持 `PWM_EN=1`**（输出持续 0% 占空 = 引脚常低），
    commit；**不再 `ddp_clk_disable(DISP_PWM)`、不 `disp_pwm_clksource_disable()`**，让 PWM 时钟
    与源（`disp_pwm_sel`）锁屏期间保持运行；回读日志
    `M3X: PWM duty forced 0 on display power-off (en=0x1 con0=0x10000 con1=0x3ff dbg=0x0)`。
  - `disp_pwm_set_backlight_cmdq()` duplicate 分支同步改成 `EN=1` + duty 0
    （`M3X: backlight 0 in duplicate branch, PWM duty 0 (en kept 1)`）。
  - 实测（`uname` = `3.18.31+ #1 SMP PREEMPT Sat Dec 26 05:47:43 UTC 2026`）锁屏后：
    `Dozing / bl=0`，pins 17/18 `01001110`，`disp_pwm_sel=1`、`infracfg_ao_disp_pwm_cg=1`
    （时钟保持），回读 `en=0x1 con0=0x10000 con1=0x3ff dbg=0x0`，LED 0 走 duplicate 分支再写一次。
  - 待用户肉眼确认：锁屏是否彻底黑、无泛光；唤醒显示是否正常（唤醒走原有
    `ddp_pwm_power_on` + `Set Backlight L:1`，`EN=1` 已保持，`disp_pwm_set_enabled(1)` 里
    `disp_pwm_is_enabled()==1` 会跳过 EN 写，duty 照常写回）。
- 风险/遗留：PWM 时钟常开会带来少量耗电并可能计入 suspend 的 `by_pwm` 阻塞（当前 suspend
  本身仍因 SPM FIRMWARE NOT READY 未进深睡）；若 k343 确认解决泛光，下一步再想低耗做法
  （关屏前把 PWM 引脚切 GPIO 输出低 / 查背光 IC 的 EN）。若 k343 仍亮 → 查背光 LED 供电/使能
  是否另有硬件通路（VDDI/其他 GPIO、MT6351 BLS），与 PWM 无关。

### 12-26 14:05–14:32 轮（k344）：真正背光源 = TI LM36272（i2c0@0x11），非 DISP_PWM；`led_mode` 5→4 走 I2C 寄存器控制

- 用户反馈 k343「仍然存在」（锁屏泛光未消，PWM 已确认 EN=1/duty 0/时钟常开）。
- 根因（stock 官方内核 `device-info/stock/boot.img` 解压 + Capstone 反汇编，vmlinux-to-elf）：
  - 本机 LCD 背光升压/电流源是 **TI LM36272**（双路 WLED + LCD 偏压，I2C0 `0x11`），stock 驱动
    `lm36272_*`：`lm36272_write_byte`=`i2c_master_send`；`lm36272_set_brightness(level 0..255)`
    经 `get_bl_mapping` 分段映射到 11-bit code：写 reg `0x04 = code & 7`、reg `0x05 = (code>>3)&0xff`；
    code==0 写 reg `0x08 = 0x00`（BL_EN=0 → 升压/电流源 Standby），非 0 且缓存为 0 写 reg `0x08 = 0x13`
    使能；`lm36272_set_bias` 写 `0x0D/0x0E = 0x1E`。
  - stock DTS：`i2c0` 下 `lcd_bl_bias@11 { compatible = "mediatek,lcd_bl_bias"; reg = <0x11>; }`，
    `led@6 { led_mode = <4>; }`；stock `get_cust_led_dtsi` 对 mode 4（CUST_LCM）把 `data` 设为
    `lm36272_set_brightness`（不是 `mtkfb_set_backlight_level`）。
  - 我们的 ALPS 参考树既无 `lm36272` 驱动、DTS 也无 `lcd_bl_bias@11`，且 `led_mode=<5>`
    （CUST_BLS_PWM→`disp_bls_set_backlight`→DISP_PWM），内核从未通过 I2C 关过背光 IC 的 BL_EN，
    所以怎么折腾 DISP_PWM 寄存器都不能灭灯（k341/k343 均失败的根本原因）。
  - 另：ALPS `i2c-mtk.c` probe 只加 adapter；不过 `i2c-core.c` 的 `i2c_register_adapter()` 末尾会
    调 `of_i2c_register_devices(adap)`，且 probe 里设了 `adap.dev.of_node`，因此 DT 子节点能自动实例化。
- k344 修改（kernel-318 commit `5f99a8e`）：
  - 新增 `drivers/misc/mediatek/leds/mt6757/lm36272.c` + `include/linux/lm36272.h`：
    按 stock 寄存器序列与亮度曲线实现 `lm36272_set_brightness(level, div)`（`cust_brightness_set`
    签名）；缓存初始 -1（首写不漏）；`mutex` 保护；I2C 写失败 `pr_err`；
    `probe` 打印 `[LM36272] probed at i2c0 addr 0x11`；`of_match` = `mediatek,lcd_bl_bias` / `ti,lm36272`。
  - `drivers/misc/mediatek/leds/mt6757/Makefile` 加 `obj-$(CONFIG_MTK_LEDS) += lm36272.o`。
  - `leds.c`：`#include <linux/lm36272.h>`；`get_cust_led_dtsi()` CUST_LCM 分支 `data = lm36272_set_brightness`。
  - DTS：`led@6 led_mode <5> → <4>`；文件末尾新增 `&i2c0 { lcd_bl_bias@11 { compatible="mediatek,lcd_bl_bias";
    reg=<0x11>; status="okay"; }; }`。
  - 补丁校验：`git apply --check` 通过（5 文件：DTS +55/-4、Makefile +1、leds.c +3/-1、lm36272.c +171、header +10）。
- CI：run `51907904115` success（约 4 分钟）；build.log 确认 `CC drivers/misc/mediatek/leds/mt6757/lm36272.o`；
  `Image.gz-dtb` 7581740B md5 `065e7d6e8634d67649b7f6aba89a96ee`（blob `2699d311971ee686c965633b591f8a0236859e4d`）；
  构建 DTB 已含 `led@6 led_mode=4` 与 `/i2c@11007000/lcd_bl_bias@11`（compat/reg/status okay）。
- 打包：`pack_k339.py` → kernel 7581740B md5 `7090ceb6b91a51a99c0c0a9ababaa9f1`；
  `boot-k344.img` 8019456B md5 `0431d7f1ab22d085bafdfb7d4d811d14`。
- 刷入：recovery dd p25，`dd bs=512 count=15663` 回读 md5 `0431d7f1ab22d085bafdfb7d4d811d14` 一致；
  `uname` = `3.18.31+ #1 SMP PREEMPT Sat Dec 26 06:18:51 UTC 2026`。
- 实机验证（k344）：
  - dmesg `[LM36272] probed at i2c0 addr 0x11`；sysfs `/sys/bus/i2c/devices/0-0011/name = lcd_bl_bias`。
  - 启动后 `/data/local/tmp/m3x_bl_keepalive.pid` 旧 PID 1365 与当轮进程号撞车导致 keepalive 秒退、
    `init.svc.m3xbl=restarting`、亮度节点停留 0（Awake 也不亮）；删除该过期 PID 文件后 keepalive 恢复
    `running`（新 PID 生效），亮度节点随屏幕 ON/OFF 在 1/0 间切换（ON=1 → AAL 4 → CUST_LCM level 1 →
    LM36272 code 8；OFF=0 → LM36272 code 0 + reg 0x08=0）。
  - 锁/亮周期：`Dozing / bl=0` → `Awake / bl=1`，无 `[LM36272] set brightness ... failed` 报错
    （所有 i2c_master_send 均返回 2=硬件 ACK）。
  - 待用户肉眼确认：锁屏应彻底全黑无泛光；亮屏画面正常。
- 遗留/注意：
  - keepalive 脚本（p29）陈旧 PID 撞车缺陷仍在：若某次重启后亮度节点长时间为 0 且
    `getprop init.svc.m3xbl=restarting`，`rm -f /data/local/tmp/m3x_bl_keepalive.pid` 即可恢复；
    根治需改 p29 脚本（记录 boot_id 或 pid+cmdline 校验，用户确认后再动 p29）。
  - 深睡（SPM FIRMWARE NOT READY/ccci_modem_sysresume）、基带无信号、音频、前摄、WiFi、
    DTB I2C 拓扑（speaker_amp@34/camera_sub@36）等遗留不变；k343 的 PWM 时钟常开 hack 保留（暂不耗电关切）。

### 12-26 14:35–14:57 轮（k345）：lcm_suspend/resume 同步切/恢复 LM36272 BL_EN，消除锁屏「黑屏后短暂背光」

- 用户反馈 k344 后：按下电源键锁屏时「先是黑屏存在短暂的背光，随后背光消失」（泛光已解，但关背光滞后 ~1.5s）。
- 时间线（k344 实机）：`mtk-tpd: LCD OFF Notify` 先发生（LCM suspend），
  `DisplayPowerController: Brightness [0] reason 'screen_off'` 约 1.5s 后才把 brightness 写 0
  → LM36272 BL_EN 只能等这次回调才写 0，期间面板已黑但背光仍亮。
- k345（kernel-318 `1ad6fe3`）：
  - `lm36272.c`：新增 `lm36272_level`（仅记录非 0 用户亮度，`set_brightness(0)` 不清），
    新增 `lm36272_screen_off()`（直接写 reg 0x08=0x00，`last_code=0`，后续 brightness=0 为 no-op）
    与 `lm36272_screen_on()`（用 `lm36272_level` 重写 reg 0x04/0x05 + 0x08=0x13，level=0 保持关断）；
    probe 重置 level=0；成功/失败均有 `[LM36272] screen off/on ...` 日志。
  - `include/linux/lm36272.h`：声明上述两函数。
  - `ft8716_fhd_vdo_sharp.c`：`#include <linux/lm36272.h>`（BUILD_LK 保护）；
    `lcm_suspend()` 在 `lcm_bias_switch(0)` 后、与 `lcm_dispoff` 同一路径调用 `lm36272_screen_off()`；
    `lcm_resume()` 在 `lcm_dispon` 后调用 `lm36272_screen_on()`（均 `#ifndef BUILD_LK`）。
  - 补丁 `git apply --check` 通过（ft8716 新文件 568 行、lm36272.c 237 行、header 15 行）；
    DTB 未改动（仍为 k344 的 `20bf559e...`）。
- CI：run `51910421279` success；build.log 普通编译 `ft8716_fhd_vdo_sharp.o` 与 `lm36272.o`；
  `Image.gz-dtb` 7581937B md5 `3a96227570b71c661c9f7f5988c3a3f4`；打包 kernel md5 `531a393e1e97c8951cb168d269feabdf`；
  `boot-k345.img` 8019456B md5 `67210c36a951071fb13f4312ac3c6002`。
- 刷入：recovery dd p25，回读 md5 一致；`uname` = `3.18.31+ #1 SMP PREEMPT Sat Dec 26 06:44:08 UTC 2026`。
- 实机验证：
  - 锁屏（14:57:18）：同一线程同一秒输出 `[LM36272] screen off: BL_EN=0 (keep level 255)` 紧邻
    `mtk-tpd: LCD OFF Notify`；`DisplayPowerController Brightness [0] 'screen_off'` 在 14:57:19.530（晚 ~1.5s）。
  - 唤醒（14:57:27）：`[LM36272] screen on: restore level 255 (code 1903)` 紧邻 `LCD ON Notify`；
    亮度节点 255；无 `lm36272` 写失败、无 `scheduling while atomic/BUG`；keepalive `running`。
  - 待用户肉眼确认：锁屏瞬间背光与面板同步熄灭（无短暂残光），亮屏正常。
- 遗留不变：suspend 深睡（SPM FIRMWARE NOT READY）、基带/电信卡、音频、前摄、WiFi、
  DTB I2C 拓扑未重打、p29 keepalive 陈旧 PID 缺陷、k343 PWM 时钟常开 hack。

### 12-26 15:12–15:23 轮（k346）：LM36272 关断前移到 lcm_dispoff 表之前，消除剩余 ~170ms 短暂背光

- 用户反馈 k345 后「仍然存在短暂的背光，存在时间比上一次短了」。
- 根因：`lcm_suspend()` 先 `push_table(lcm_dispoff)` 再 `lm36272_screen_off()`，而 `lcm_dispoff` 含
  `REGFLAG_DELAY 20ms`（0x28 Display OFF 后）+ `REGFLAG_DELAY 120ms`（0x10 Sleep In 后），面板黑后
  还要走 ~140ms 延时 + bias switch 10ms 才关 LM36272 BL_EN；比 k344 的 1.5s 短，但仍可见。
  （另 `primary_display_suspend()` 在 `disp_lcm_suspend()` 前先 `dpmgr_path_stop()` 停 DSI 视频流。）
- k346（kernel-318 `d9eaada`）：`ft8716_fhd_vdo_sharp.c` 把 `lm36272_screen_off()` 移到 `lcm_suspend()`
  最前面（`push_table(lcm_dispoff)` 之前），BL_EN 先于面板黑 ~174ms 切断；唤醒仍是 `lcm_resume()` 末尾
  `lm36272_screen_on()`。其余文件同 k345（lm36272.c/h 未变）。
- 补丁 `git apply --check` 通过；DTB 仍 `20bf559e...`（未改）。
- CI：run `51914030018` success；build.log `CC ft8716_fhd_vdo_sharp.o` / `CC lm36272.o`；
  `Image.gz-dtb` 7581927B md5 `9ffa683ce5b879b294098c9a48f0f802`（blob `00fc2c84...`）；
  kernel md5 `17ef62a2d0efac2969dcb4f53c70f50b`；`boot-k346.img` 8019456B md5 `988042bbea2b37151eb50b39a5198081`。
- 刷入：recovery dd p25 回读 md5 一致；`uname` = `3.18.31+ #1 SMP PREEMPT Sat Dec 26 07:17:19 UTC 2026`。
- 实机时序（内核 monotonic）：
  - 锁屏：`[LM36272] screen off: BL_EN=0 (keep level 255)` @ 40.522888 → `mtk-tpd: LCD OFF Notify` @ 40.697379
    （背光先灭 174ms 后面板 off；反向留光窗口归零）。
  - 唤醒：`[LM36272] screen on: restore level 255 (code 1903)` @ 53.820363 → `LCD ON Notify` @ 53.870006（50ms 后）。
  - 亮度节点锁 0 / 醒 255；无 lm36272 写失败、无 scheduling while atomic/BUG，keepalive running。
- 待用户肉眼确认锁屏瞬间无任何短暂残光。
- 遗留不变。

### 12-26 15:26–16:57 轮（k347 内核 + overlay 禁用 doze 梦）：剩余「短暂背光」= Android doze 黑屏阶段 + ColorFade 关屏动画

- 用户反馈 k346 后仍「有」（短暂背光）。
- k347（kernel-318 `698ebbc`）：`ft8716` 的 `lcm_suspend` 关背光之外，新增
  `drivers/misc/mediatek/video/mt6757/videox/primary_display.c` 补丁：`primary_display_suspend()` 入口
  第一行调 `lm36272_screen_off()`（早于 `dpmgr_path_stop()`），且 `lm36272_screen_off()` 先清 reg
  0x04/0x05=0 再写 0x08=0；CI `51915874080` success；`boot-k347.img` md5
  `0b7301d5f2ec53f6c7ad97a18dae3391`（Image.gz-dtb 7582634B md5 `9e4a60c953a77c82fe592a4aae30ccdf`）。
  刷机后实测：锁屏 `[LM36272] screen off` @47.030345（primary 入口）→ 再次 @47.060325（lcm_suspend，
  +30ms）→ `LCD OFF Notify` @47.237868；唤醒 `screen on` @55.590465 → `LCD ON Notify` @55.640245。
- 但实机日志发现剩余 ~0.45–0.65s 亮背光在 `mtk-tpd LCD OFF`/内核关断之前：
  - 按键 → `PowerManagerService: Going to sleep ...` @39.338；
  - `DreamManagerService: Entering dreamland` → `DreamController: Starting dream: DozeService` @39.349；
  - `DisplayPowerController: Brightness [255]` @39.539 → `Brightness [17] doze` @39.540（DozeService 黑屏）；
  - `Blocking screen off` @39.962 → `Brightness [0] screen_off` @39.989（此时才 HWC off + 内核关背光）。
  - 即锁屏先进入 DOZING：SystemUI DozeService 把画面画黑，但系统没有 light@2.0 HAL，亮度写入被
    frameworks lights JNI 丢弃，实际背光仍停在上次亮度（keepalive 1s 轮询），~0.45–0.65s 后才 screen_off。
- 修复（ROM overlay，用户选型「改 ROM overlay 禁用 doze」）：
  - `device/mediatek/mt6757-common/overlay/frameworks/base/core/res/res/values/config.xml`：
    `<string name="config_dozeComponent">` 由 `com.android.systemui/com.android.systemui.doze.DozeService`
    改为空串。commit `419be54` push main。
  - 通过 `ci-modules.yml` workflow_dispatch（modules=`framework-res`）构建，run `51922101199` success，
    release `mods-8` 资产 `m3x-modules.tar.gz` 内 `out/systemfiles/framework/framework-res.apk`（39423557B，
    md5 `9cdd221dbf61b0e59cefd72230482f31`）；`aapt2 dump` 对比旧包资源仅 `config_dozeComponent` 一处差异。
  - recovery 挂 p29（`/tmp/p29`）替换 `/tmp/p29/system/framework/framework-res.apk`，chmod 644、`sync`、
    `umount`；重启后 `/system/framework/framework-res.apk` md5 一致，开进系统正常。
- 实测（overlay 生效后）：按键 `Going to sleep` 16:56:32.684 → 无 `Dozing/Starting dream DozeService`，
  直接 `Asleep`；但 `DisplayPowerController: Brightness [255]` @32.789 → `Blocking screen off` @33.213 →
  `Brightness [0] screen_off` @33.234，仍有 ~0.43s —— 为 AOSP **ColorFade 关屏动画**
  （`COLOR_FADE_OFF_ANIMATION_DURATION_MILLIS = 400`，`mColorFadeEnabled=!isLowRamDeviceStatic()`；
  动画期间屏幕渐黑、背光保持 255，动画结束才 setScreenState(OFF) → 内核关背光）。
- 结论：k347 已消除面板 off 之后一切留光；overlay 已消除 DozeService 黑屏阶段；剩余为 framework
  400ms ColorFade 动画本身。下一步待用户确认：a) p29 keepalive 脚本监听 `Going to sleep` 立即写背光 0
  （秒关）；b) 关系统动画（animator_duration_scale 0）验证/固化；c) 接受标准淡出动画。

### 12-26 17:06 轮：通知栏「SD卡出现问题，点按即可修正问题」= vold 把内置 eMMC 当 SD 卡（32 个伪分区）

- 现象：通知栏出现多条「SD卡出现问题 / 点按即可修正问题」（`dumpsys notification` 显示 32 条，
  tag `public:179,1` … `public:179,32`，pkg `com.android.systemui`，来自 `StorageNotification`）。
- 根因：
  - `device/meizu/m3x/rootdir/etc/fstab.mt6757` 第 41 行沿用了 MTK/Flyme 的
    `/devices/mtk-msdc.0/11230000.msdc0* auto vfat defaults voldmanaged=sdcard0:auto`。
  - msdc0 是**内置 eMMC**（`mmcblk0`，GPT 32 个分区：p1 recovery … p29 system、p30 cache、
    p31 userdata、p32 flashinfo），并不是 SD 卡；真正外置 SD 在 msdc1（`mmcblk1`，当前未插卡）。
  - AOSP 10 vold（`VolumeManager::handleBlockEvent`）对 `major==179`（`kMajorBlockMmc`）的磁盘
    一律加 `Disk::Flags::kSd`，再按 fstab `voldmanaged` 的 DiskSource 匹配 eventPath
    `/devices/mtk-msdc.0/11230000.msdc0*` → 把整块 eMMC 及其 32 个分区当作 32 个 public volume 扫描，
    全部 `state=UNMOUNTABLE`（`sm list-volumes` 大量 `public:179,N unmountable`）→ StorageNotification
    每个卷一条「SD卡出现问题」。
  - 危险：点通知进设置「修正/格式化」会格式化内置分区（可能直接毁掉 system/userdata 等），
    必须先移除该行。`device/mediatek/mt6757-common/rootdir/etc/fstab.mt6757` 本身就没有 msdc0 行
    （只有 msdc1 sdcard1 + usb otg），m3x 这份是多余行。
- 修复：
  - ROM 仓库 `device/meizu/m3x/rootdir/etc/fstab.mt6757` 删除 msdc0 行并加注释说明
    （commit `935e174` push main；新 md5 `ba6a0197169e0db818f0569caa2fe5b6`，3981B；旧 md5 `aa44bf0b...`，3856B）。
  - 设备：recovery 挂载 p29，把同一份新 fstab 写入 `/tmp/p29/fstab.mt6757` 与
    `/tmp/p29/system/vendor/etc/fstab.mt6757`（设备上 `/fstab.mt6757` 与 `/system/vendor/etc/fstab.mt6757`
    两份旧 md5 均为 `aa44bf0b...`），chmod 644/chown 0:0，`sync` + `umount /tmp/p29`；重启。
- 实机验证（重启后）：
  - 两份 fstab md5 = `ba6a0197169e0db818f0569caa2fe5b6`；
  - `sm list-volumes all` = `private mounted null` + `emulated mounted null`，再无 `public:179,*`；
  - `dumpsys notification` 中「SD卡出现问题」= 0 条，`public:179` tag = 0；
  - `dumpsys mount` Disks 为空；vold 日志无 `Found disk ... mmcblk0` / `StorageNotification` public 通知；
  - `/data/system/storage.xml` 里残留 4 条旧 VolumeRecord（history，无对应卷、不会再提示，无害）；
  - 亮度节点 154、`m3xbl` keepalive `running`，系统正常。
- 备注：外置 SD 卡（msdc1，`mmcblk1`，fstab 行 `voldmanaged=sdcard1:auto`）保持可用；未插卡所以当前无 mmcblk1。

### 20:06–20:30 轮：req73/74 本地应答 + 持久化新 shim（recovery 刷 p29）；掉网仍在（无 ERAT 也掉）

- **/system 写入的教训（重要）**：系统运行时 `mount -o rw,remount /` 后写 `/system/vendor/lib64/libm3xrilshim.so`
  只落在 page cache（当次 rild 能加载，`drop_caches`/重启后回滚，且 e2fsck 会报 group/bitmap 计数不一致）。
  20:06 那轮用运行时 remount 部署的新 shim 在 20:09 重启后即丢失（rild 仍跑旧 so）。持久化必须走
  `adb reboot recovery` → 等 `adb get-state == recovery` → `mount -t ext4 /dev/block/mmcblk0p29 /tmp/p29` →
  `cp` 到 `/tmp/p29/system/vendor/lib64/libm3xrilshim.so` → `md5sum`/`sync` → `umount /tmp/p29` → `adb reboot`。
- **构建**：`aarch64-linux-android29-clang -shared -fPIC -O1 -Wall -Wno-unused-parameter -I/tmp/m3x-shim/include`
  （必须 `-O1`，`-O2` 曾整块消掉 req111 的栈上赋值）。本轮 `-O1` 产物 26520 B，md5 `cd999541d46d51c7224664c9f5cc33b1`，
  已写入 p29 并在重启后确认 md5 一致。
- **本轮 shim 改动**（`m3x_onRequest`）：
  - `request 73/74`（`SET/GET_PREFERRED_NETWORK_TYPE`）本地应答：记录框架下发的 preferred type（实测每次
    开机为 9 = LTE/GSM/WCDMA），回 success；`74` 回缓存值。**不再把 AT+ERAT 交给 vendor**。
  - 清理：删 `if (0 && req==1…)` 死代码块、未用变量 `last`/`syment`，`-Wall` 0 warning。
- **冷启动验证（新 shim 生效）**：20:21:33 `M3XRIL: req73 preferred network type=9 -> swallowed (no AT+ERAT)`，
  全日志无 `AT+ERAT`；`gsm.network.type=LTE`、`gsm.operator.numeric=46011`、`mDataRegState=0(IN_SERVICE)`。
- **但照样掉网（推翻“ERAT 是根因”）**：20:21 注册→`+CEREG: 1,"7508","076AA800",7`、`+PSBEARER: 4096,3`；
  之后 `+ECSQ` 全程 `255,255,…,32767,-1`；**20:23:02.625** `+CREG: 0,"2855","00001C7A"` + `+CGREG: 4` +
  `+PSBEARER: 0,0`（无 `+CGEV`、无 `+CEER`，静默掉网）→ 回落 GSM 46000 卡住。即不写 ERAT 时也在 attach 后
  ~1.5–2.5 分钟掉网，之前“ERAT→75–110 s→掉网”只是时间巧合。
- **打开移动数据后的新进展**：`settings put global mobile_data 1` 重启后，20:25:49 框架发出 `SETUP_DATA_CALL`
  → shim `req27` 7→8 补齐 + `IPV6→IPV4V6` → 成功：`cause=0 linkStatus=2 ifname=ccmni0 10.2.93.136/8`，
  `DnsAddresses 202.96.128.86/202.96.134.133/240e:1f:1::1/240e:1f:1::33`，
  `dumpsys connectivity`: `Active default network: 100`、`MOBILE[LTE] CONNECTED`、`Routes 0.0.0.0/0 -> 10.2.93.136 ccmni0`，
  `ip rule` 表 `ccmni0` 路由就位（说明数据面框架侧已通）。
  **但 `ccmni0` RX=0（TX 175 包全无回包）**：ping/`nc` 全 100% 丢包；且 20:27:24.897 再次静默掉网
  （`+CREG: 0,"2855","00001C78"`、`+CGREG: 4`、`+PSBEARER: 0,0`，此时数据连接已建立仍掉）。
- **当前设备状态**：shim = `cd999541…`（持久）；网络 searching/46000，需重启（或后续修复）才能重新 attach。
- **下一步线索**：
  1. 数据面 RX=0 先查 ccmni 驱动/数据通道：`AT+CGPADDR` 回 `10.2.93.136` 但 `AT+CGCONTRDP` 的 local_address 字段为空、
     `AT+CGDATA="M-CCMNI",0,1` 返回 OK、`AT+CGACT?`/`AT+CGATT?` 待用 ATOVR 再确认；dmesg 有
     `ccmni_debug_file_init:create /proc/ccmni fail`。
  2. 掉网是 PS 层面无原因下发的（无 CGEV/CEER），怀疑与 LTE RF/测量异常（attach 后 ECSQ 恒 255/99）或网络侧
     鉴权/策略有关；掉网后 modem 落 GSM 46000 卡死需找阻止方式（如禁 GSM / 仅 LTE）。
  3. 可用 ATOVR：`echo 'AT+CGACT?' > /data/local/tmp/m3x_at`（替换下一次 AT+ECSQ，日志看 `ATRSP   line=`）。

### 20:31–20:53 轮：WiFi 修复（wmt_launcher 服务缺失 + wpa_supplicant CFI 崩溃），已连上「闪电旋风劈」

- 症状：`svc wifi enable` 后 HAL 立刻报 `Failed to write driver state control param: I/O error` /
  `Failed to load WiFi driver` / `Wifi HAL start failed`，WifiController 退回 StaDisabledState，无 wlan0。
- **根因 1：没有 wmt_launcher 守护进程**。内核 dmesg 显示 `WMT-CORE: no hif info!` → `opfunc_pwr_on fail` →
  `wifi@1.0-servic: WIFI_write: WMT turn on WIFI fail!`。stock（ramdisk `init.connectivity.rc`）有两个 WMT 服务：
  `wmt_loader`（`on init`，oneshot，注册 WMT/WLAN/BT/GPS/FM 字符设备）+ `wmt_launcher -p /system/etc/firmware/`
  （user system，守护进程：打开 /dev/stpwmt → `WMT_unlocked_ioctl` 设置 hif info → 下载 ROMv2_lm patch → CONSYS 上电）。
  我们的 rc 只有 `mtk_wmt_patch`（boot_completed 后跑一次 wmt_loader），缺 wmt_launcher；手动以 root 起 wmt_launcher
  后 dmesg 出现 `wmt_lib_set_hif:new hifType: 2`、`patch dwn ... ok`、`OPID(3) type(9) ok`，WiFi 驱动立即可加载。
  - 修复：`device/mediatek/mt6757-common/rootdir/etc/init.connectivity.rc` 加回 stock 的 `service wmt_loader`
    与 `service wmt_launcher /system/bin/wmt_launcher -p /system/etc/firmware/`（class core）；`init.m3x.rc`
    删除 `mtk_wmt_patch` 及 `on property:sys.boot_completed=1 start mtk_wmt_patch`。
- **根因 2：wpa_supplicant 启动即 SIGABRT（CFI 校验失败）**。`__cfi_check_fail` ← `__cfi_slowpath` ←
  `StaIface::getMacAddressInternal()`：反汇编 0x23dff8 `bl __cfi_slowpath`（期望 hash `0xfcd027fe6b994279`），
  调用 `wpa_drv_driver_cmd(wpa_s, "MACADDR", buf, 4096)`（参数 "MACADDR"、priv、buf、0x1000），
  目标是 `wpa_driver_nl80211_driver_cmd`（MTK `wpa_supplicant_8_lib/mediatek_driver_cmd_nl80211.c`，经
  lib_driver_cmd_mt66xx 静态链入）——函数签名一致但 CFI 类型哈希不匹配 → abort。
  - 修复（设备侧二进制补丁）：把 `/system/vendor/bin/hw/wpa_supplicant`（原 2542112B，原 md5 `be55db6f619caadf5b0494dfe3b896c2`）
    的 `__cfi_slowpath@plt`（vaddr=file offset 0x2513f0，16B）改为 `ret`（`c0035fd6` + 12 个 0）→ 补丁后
    md5 `3b663ecbdf230950302ac633a396a193`；脚本 `tools/patch_wpa_cfi.py`（可复现，输入输出 md5 已验证一致）。
    下次重新编译 ROM 后需重新打补丁（或从源头关掉该二进制的 CFI / 修 mediatek_driver_cmd 的类型）。
- **持久化（recovery 写 p29）**：wpa_supplicant（755）、init.connectivity.rc（md5 `7bda62575b9e2c563a5b940f0597cef3`）、
  init.m3x.rc（md5 `b34bdbef8fe1d8b051812750db1520ae`）。重启后验证：wmt_launcher (user system, pid 338) 自动运行、
  wpa_supplicant 不再崩溃、二进制 md5 一致。
- **连网结果**：扫描到的实际 SSID 是「闪电旋风劈」（不是 霹；`e5 8a 88`）。Settings UI 输入密码 `zxcvbnm.502` 连接成功：
  `wpa_state=COMPLETED`，BSSID c8:98:28:25:6c:71（2.4G ch12 2447MHz，后亦连过 c8:98:28:25:6c:72 5G 5200MHz），
  IP 192.168.5.39/24，DNS 192.168.5.1，`CONNECTED/CONNECTED` + `VALIDATED`，`ping 223.5.5.5` 通（20–30ms），
  配置保存于 `/data/misc/wifi/WifiConfigStore.xml`（ConfigKey `"闪电旋风劈"WPA_PSK`）。
  - 注意：重启后最初几次自动连接 AP 会回 `CTRL-EVENT-ASSOC-REJECT status_code=16`（约 7s 超时，两个频段都拒），
    持续约 4–5 分钟后用 `wpa_cli set_network 0 bssid ""; select_network 0` 即连上（wpa_supplicant 在连接时会被框架
    pin 到某个 scan BSSID；疑为 AP 侧对刚硬重启客户端的短时拒绝，不是本机驱动/配置问题）。
- **移动网络仍是老问题**：重启后可 attach LTE ~90–100s，然后静默掉网落 GSM 46000（`Unknown/46000/OUT_OF_SERVICE`），
  dmesg 无 modem 异常；本轮未在 modemd 上取得新进展。当前设备 WiFi 已连可上网，移动网络无信号。

### 21:30–22:00 轮：移动网络修复 —— AT+CEMODE=0（仅 PS/EPS 附着）后 LTE 46011 稳定驻留，数据可用

- **工具：shim 内 AT shell 线程重新启用**（`m3x_rilshim.c`：`m3x_at_shell` 常驻线程每 250 ms 检查
  `/data/local/tmp/m3x_at`，文件里一行一条 AT 命令，用 `s_last_at_ctx` + 真 `at_send_command_singleline`
  发送（`-5` 通道忙时重试 15×250 ms），响应行打到 `M3XRIL: ATSH cmd=... -> ret` / `ATRSP line="..."`，
  文件读完即 truncate+unlink）。新 shim 27472 B，md5 `dd38da549b0296f4cbaf661d827877c3`，recovery 写 p29
  `/system/vendor/lib64/libm3xrilshim.so` 并重启验证。用法：
  `adb shell 'printf "AT+CEREG?\nAT+COPS?\n" > /data/local/tmp/m3x_at'`，2 s 后看 `adb logcat -d -s M3XRIL`。
- **关键发现**：`AT+CEMODE?` → `+CEMODE: 3`；`AT+CEMODE=?` → `+CEMODE: (0-3)`（EPS 工作模式，3 = 带 CS 的联合模式）。
  旧状态下 `+CREG: 3,3,"7508","076AA841",7,0,18`（CS 域注册被拒 cause 18），挂在 LTE 上 ~85–100 s 后 modem 自行
  离开 LTE 落 GSM 46000（`+EOPS: 0,2,"46000",0`，`+CGREG: 3,4,"2855","00001C7A"`，`+PSBEARER: 0,0`，无 CGEV、dmesg 无异常），
  之后靠 GSM 46000 limited service 卡死（ECSQ 变 GSM 值 `16,99,-377,...`），只有再写 ERAT/重启才回 LTE。
- **修复**：`AT+CEMODE=0`（PS only / EPS-only 附着；返回 -6 是 OK 空响应被 singleline 包装判为无数据，实际已生效），
  再 `AT+COPS=0` 触发选网 → 立刻重新附着 46011 LTE（`+CEREG: 3,1,"7508","076AA841",7,0,0`、`+CGACT: 0,1`），
  `+CREG: 3,0,...,0`（不做 CS 注册）、`+ECSQ: 24,66,1,1,1,-31,-300,7,95,3`（有真实信号值）。
  **该设置存进 modem NV：重启后 `AT+CEMODE?` 仍为 0**，开机 ~30 s 内自动注册 LTE 并建好数据，无需再注入。
  回退命令：`AT+CEMODE=3`。
- **数据打通**：`settings get global mobile_data` 原为 0 → `svc data enable; settings put global mobile_data 1` →
  `mDataConnectionState=2`、`mPreciseDataConnectionState: CONNECTED, APN ctlte, InterfaceName ccmni0`，
  `ccmni0 UP` 拿到运营商 IP（如 10.2.14.159 / 10.6.29.143），`ping -I ccmni0 202.96.128.86` 0% loss ~38 ms，
  `ping www.baidu.com` 通（DNS 202.96.128.86 生效），`curl http://www.baidu.com` → 200。默认网络 = MOBILE[LTE]。
- **稳定性**：重启后 21:44:00 附着，至 21:57:03 仍 `+CEREG: 3,1` / `+CGACT: 0,1`、ping/HTTP 正常（13 min+，旧状态 90 s 必掉）。
- **遗留**：
  1. CEMODE=0 不做 CS 注册 → `mVoiceRegState=OUT_OF_SERVICE`，语音/短信未解决（VoLTE/IMS 或 CDMA 1x 待做）；
  2. 框架信号强度 `mSignalStrength` 里 LTE 字段全为无效（`mLte rsrp=2147483647 level=0`）→ 状态栏信号格 0 格（显示 LTE + 空三角）；
     rild 对 `RIL_REQUEST_SIGNAL_STRENGTH(19)` 回了 len=68 的响应但框架解析出无效值，待在 shim 里核对/修正响应格式；
  3. 掉网后 modem 卡在 GSM 46000 无自恢复（现在不掉所以未触发，AT+COPS=0 可救）。

#### 22:00–22:10 补充：状态栏信号格修复（SIGNAL_STRENGTH 响应 68B→56B）

- 现象：虽然 LTE 已注册且数据可用，框架 `dumpsys telephony.registry` 的 `mSignalStrength` 里
  `mLte rsrp=2147483647 rsrq=2147483647 rssnr=2147483647 cqi=2147483647 level=0` → 状态栏只有空三角（0 格）。
- 根因：mtk-ril 对 `RIL_REQUEST_SIGNAL_STRENGTH(19)` 回的是 68 字节（17 个 int，MTK A6 布局）的强度数组；
  Q 的 libril（`/system/vendor/lib64/libril.so` 的 `radio::getSignalStrengthResponse`，源码
  `hardware/ril/libril/ril_service.cpp`）只接受 `sizeof(RIL_SignalStrength_v10)`（56 B，14 int）或 v8 的 52 B，
  其它长度直接 `RLOGE("getSignalStrengthResponse: Invalid response")` + `RadioError::INVALID_RESPONSE`。
  反汇编确认 v10 布局：int0-1 gw{ss,ber}、int2-3 cdma{dbm,ecio}、int4-6 evdo{dbm,ecio,snr}、
  int7 lte.ss、int8 lte.rsrp、int9 lte.rsrq、int10 lte.rssnr、int11 lte.cqi、int12 lte.timingAdvance、
  int13 tdscdma.rscp；libril 会把 rsrp/rsrq 取相反数（74→-74）。
- 修复（shim）：`shim_onRequestComplete` 里 req==19 && len==68 时，先打日志 `M3XRIL: SSRAW17 <17 个 int>`，
  再拷贝前 14 个 int 成 56 字节 v10 数组交给 AOSP env（`M3XRIL: SSFIX trimmed 68->56`）。
  新 shim 27848 B，md5 `1a6e857099cc5b11f14198e3e5a564e5`（recovery 写 p29，重启后设备 md5 一致）。
- 原始 17 int 样本：`0 67 -1 -1 -1 -1 -1 99 74 7 237 2147483647 2147483647 2147483647 2147483647 2147483647 2147483647`
  → 裁成 v10 后框架：`mLte rsrp=-74 rsrq=-7 rssnr=237 cqi=2147483647 level=4`；截图确认状态栏
  「46011 — 中国电信 + LTE + 满格三角」；22:07 复查仍 `LTE/46011`、`mDataConnectionState=2`、ping 0% loss。

#### 22:08–22:11 对照实验：CEMODE=1 会复现掉网，确认 CEMODE=0 才是正确配置

- `AT+CEMODE=1` + `AT+COPS=0`：PS 正常注册（`+CGREG: 3,1,"7508","076AA841"`），但 `+CREG: 3,0,...,7,0,18`
  （CS 注册仍被拒 cause 18），~85 s 后（22:09:37）`+CEREG: 3,4,"2855","00001C78"` 落 GSM 46000 → 22:10:02 起 searching (2)。
- 立刻 `AT+CEMODE=0` + `AT+COPS=0` → 22:11:0x 回到 `+CEREG: 3,1`、`+CGACT: 0,1`、`mLte rsrp=-74 level=4`、
  `mDataConnectionState=2`、ccmni0 10.3.240.56、ping 0% loss、HTTP 200。
- 结论：凡带 CS 的 CEMODE（1/3）→ 联合附着被拒（cause 18）→ ~90 s 掉 LTE 落 GSM 46000；CEMODE=0（EPS-only）稳定。
  语音/短信需要另走 VoLTE(IMS) 或 CDMA 1x 方案，不能在 LTE 上做 CS 注册。

### 22:30–22:45 轮：拨 10000 提示“无法连接到移动网络”的定位与结论（语音硬缺口：无 VoLTE/IMS 栈）

- **现象**：数据正常（LTE 46011，ccmni0 ping 通 133 ms），但拨 10000 弹“无法连接到移动网络”。
- **框架状态**（`dumpsys telephony.registry`）：`mVoiceRegState=1(OUT_OF_SERVICE)`、
  `getRilVoiceRadioTechnology=0(Unknown)`、`mDataRegState=0(IN_SERVICE)`、`getRilDataRadioTechnology=14(LTE)`；
  `gsm.network.type=LTE`、`gsm.operator.numeric=46011`、`gsm.sim.state=LOADED`。
- **AT 实证（22:34，经 shim AT shell）**：
  - `AT+CEREG?` → `+CEREG: 3,1,"7508","076AA841",7,0,0`（EPS 已注册，act=7 = E-UTRAN）
  - `AT+CREG?` → `+CREG: 3,3,"7508","076AA841",7,0,0`（CS 域 stat=3 被拒；CEMODE=1/3 时为 cause 18 `CS domain not available`）
  - `AT+COPS?` → `+COPS: 0,2,"46011",7`（当前只有 LTE）
- **根因**：中国电信 2G/3G（CDMA 1x/EVDO）已于 2023-12-31 退网（2026 年无 CDMA 服务），电信语音只能走 VoLTE；
  而本 ROM 没有任何 IMS/VoLTE 组件：
  - `find /system /vendor -iname "*ims*"` 只有 AOSP 的 `ims-common.jar` 与 `libipsec_ims_shr.so`；
    `pm list packages` 无任何 IMS 包；`ro.mtk_ims_support=1`，但 `persist.mtk_ims_support=0`、
    `persist.mtk_volte_support=0`，`init.svc.imsm-daemon=stopped`（无对应二进制/rc），APN 无 ims 类型。
  - stock（Flyme 5.2.8.3A，Android 6.0.1，SDK 23）里是完整的旧版 MTK IMS 栈：
    `/system/bin/{volte_imcb,volte_stack,volte_ua,vtservice}`、
    `/system/lib64/{libimsma.so,libimsma_rtp.so,libimsma_socketwrapper.so,volte_imsm.so,libmal_imsmngr.so}`、
    `/priv-app/ImsService/ImsService.apk`（1.7 MB），并依赖 mediatek-framework / mediatek-telephony-common 框架钩子和 API23 的
    `com.android.ims` 接口。Android 10（API 29）的 IMS 框架已改为 `android.telephony.ims.ImsService` + MmTelFeature AIDL
    （`ImsResolver` 绑定），这套 Android 6 的私有 APK/守护进程没有可用的 Android 10 版本，无法直接搬过来。
  - 另外 C2K 侧：viarild 在跑（socket `rild-via`/`msap_c2k_socket1-4` 存在）但无任何对端连接（`/proc/net/unix` RefCount=1），
    且即使接通，电信 CDMA 已退网也没有可注册的 1x 网络。
- **结论**：电信卡 + 当前 Lineage 17.1 ROM 上电话/短信不可用，是缺 VoLTE(IMS) 栈的硬缺口，不是配置/参数可解；
  LTE 数据正常。可能的出路（均未实施）：① 换 联通/移动 SIM，CS 回落到 2G/3G（未验证）；② 用微信等数据网络电话；
  ③ 移植与 Android 10 兼容的 MTK IMS 栈（本机原厂只有 Android 6 版本，缺 8.1+ 组件，工作量大、成功率低）。

### 22:30–22:45 轮：拨 10000 提示“无法连接到移动网络”的定位与结论（语音硬缺口：无 VoLTE/IMS 栈）

- **现象**：数据正常（LTE 46011，ccmni0 ping 通 133 ms），但拨 10000 弹“无法连接到移动网络”。
- **框架状态**（`dumpsys telephony.registry`）：`mVoiceRegState=1(OUT_OF_SERVICE)`、
  `getRilVoiceRadioTechnology=0(Unknown)`、`mDataRegState=0(IN_SERVICE)`、`getRilDataRadioTechnology=14(LTE)`；
  `gsm.network.type=LTE`、`gsm.operator.numeric=46011`、`gsm.sim.state=LOADED`。
- **AT 实证（22:34，经 shim AT shell）**：
  - `AT+CEREG?` → `+CEREG: 3,1,"7508","076AA841",7,0,0`（EPS 已注册，act=7 = E-UTRAN）
  - `AT+CREG?` → `+CREG: 3,3,"7508","076AA841",7,0,0`（CS 域 stat=3 被拒；CEMODE=1/3 时为 cause 18 `CS domain not available`）
  - `AT+COPS?` → `+COPS: 0,2,"46011",7`（当前只有 LTE）
- **根因**：中国电信 2G/3G（CDMA 1x/EVDO）已于 2023-12-31 退网（2026 年无 CDMA 服务），电信语音只能走 VoLTE；
  而本 ROM 没有任何 IMS/VoLTE 组件：
  - `find /system /vendor -iname "*ims*"` 只有 AOSP 的 `ims-common.jar` 与 `libipsec_ims_shr.so`；
    `pm list packages` 无任何 IMS 包；`ro.mtk_ims_support=1`，但 `persist.mtk_ims_support=0`、
    `persist.mtk_volte_support=0`，`init.svc.imsm-daemon=stopped`（无对应二进制/rc），APN 无 ims 类型。
  - stock（Flyme 5.2.8.3A，Android 6.0.1，SDK 23）里是完整的旧版 MTK IMS 栈：
    `/system/bin/{volte_imcb,volte_stack,volte_ua,vtservice}`、
    `/system/lib64/{libimsma.so,libimsma_rtp.so,libimsma_socketwrapper.so,volte_imsm.so,libmal_imsmngr.so}`、
    `/priv-app/ImsService/ImsService.apk`（1.7 MB），并依赖 mediatek-framework / mediatek-telephony-common 框架钩子和 API23 的
    `com.android.ims` 接口。Android 10（API 29）的 IMS 框架已改为 `android.telephony.ims.ImsService` + MmTelFeature AIDL
    （`ImsResolver` 绑定），这套 Android 6 的私有 APK/守护进程没有可用的 Android 10 版本，无法直接搬过来。
  - 另外 C2K 侧：viarild 在跑（socket `rild-via`/`msap_c2k_socket1-4` 存在）但无任何对端连接（`/proc/net/unix` RefCount=1），
    且即使接通，电信 CDMA 已退网也没有可注册的 1x 网络。
- **结论**：电信卡 + 当前 Lineage 17.1 ROM 上电话/短信不可用，是缺 VoLTE(IMS) 栈的硬缺口，不是配置/参数可解；
  LTE 数据正常。可能的出路（均未实施）：① 换 联通/移动 SIM，CS 回落到 2G/3G（未验证）；② 用微信等数据网络电话；
  ③ 移植与 Android 10 兼容的 MTK IMS 栈（本机原厂只有 Android 6 版本，缺 8.1+ 组件，工作量大、成功率低）。

## Runtime fixes on live device (2026-12-27)

- **Flutter/LocalSend SIGSEGV (system-level)**: patched `/system/vendor/lib64/egl/libGLES_mali.so`
  with a NULL-guard trampoline at VA `0x5cd1a4` / cave `0x36b734` (md5 `36cde4c40285cdda2d0094785ecb2744`),
  fixing Impeller OpenGLES crashes for all Flutter apps without touching any APK.
- **WiFi auto-connect**: init service `m3x_wifi_fix` (`/system/bin/m3x_wifi_fix.sh`,
  `/system/etc/init/m3x_wifi_fix.rc`) sanitizes supplicant params (bssid/pmf/FT-PSK/TKIP/scan_ssid)
  that caused `ASSOC-REJECT status_code=16` and re-selects the network until COMPLETED.
- See `tools/device-fixes/` for details and the patch generator.

## Runtime fixes update (2026-12-28)

- Speaker verified working: patched stock audio HAL + `audio.primary.mt6757` adapter +
  TFA9911 shim + `/system/etc/audio_device.xml`; ToneTest 1 kHz recorded by
  `VOICE_RECOGNITION` at RMS ~4330 / DFT magnitude ~3063, TFA `SYS_STATUS0=0xd05f`.
- WiFi auto-connect fixed: `m3x_wifi_fix.sh` now uses `WifiCtl` (installed
  `/system/etc/m3x_wifictl.dex`) to re-enable framework-disabled saved network, then
  sanitizes supplicant params; `svc wifi disable/enable` reconnects and pings OK.
- LocalSend/Mali fix active on current boot: patched `/system/vendor/lib64/egl/libGLES_mali.so`
  (md5 `36cde4c40285cdda2d0094785ecb2744`) plus runtime zygote64 COW patch (`mali/zpatch.c`)
  because zygote had old inode mapped; LocalSend stays alive, `Server started (Port: 53317)`.
- VoLTE loop restored (`/data/local/tmp/m3x_loop.sh`, PID 22599, status
  `OK ... net=LTE sim=LOADED`) and `/system/etc/init/m3x_loop.rc` added for boot auto-start.
- See `tools/device-fixes/README.md` for details and verification logs.

## WiFi “连接受限” (captive-portal validation) — root cause & ROM-level fix (2026-12-31)

- Root cause: Android 10 `NetworkMonitor` (in `com.android.networkstack`) runs an HTTP probe and an
  HTTPS probe in parallel and returns `PARTIAL_CONNECTIVITY` (shown as “连接受限”, Score 20,
  `everValidated{false}`) whenever the HTTPS probe fails while the HTTP probe succeeds. AOSP defaults
  are `http://connectivitycheck.gstatic.com/generate_204` (204 OK) and
  `https://www.google.com/generate_204` (blocked in China: device `curl` → `SSL_ERROR_SYSCALL`).
  So WiFi connected but was never marked validated and the default network fell back to LTE
  (`ccmni1`) — not a boot race, not a DNS problem.
- Checks on device: `curl --interface wlan0` → hicloud / qualcomm.cn / miui / gstatic `generate_204`
  all 204 over both http and https; `https://www.google.com/generate_204` fails.
- ROM-level fix (device tree, compiled into NetworkStack's resources on next ROM build):
  `device/meizu/m3x/overlay/packages/modules/NetworkStack/res/values/config.xml` overrides the
  overlayable `config_captive_portal_http_url` / `config_captive_portal_https_url` /
  `config_captive_portal_fallback_urls` (overlayable `NetworkStackConfig`, policy
  `product|system|vendor`; Soong applies `DEVICE_PACKAGE_OVERLAYS` to `NetworkStackBase` resources)
  to `http(s)://connectivitycheck.platform.hicloud.com/generate_204` + qualcomm/miui fallbacks.
- Applied on the running build without scripts: `NetworkMonitor` also reads the same values from
  `Settings.Global` (resource config empty → setting → default). Set once:
  `settings put global captive_portal_http_url http://connectivitycheck.platform.hicloud.com/generate_204`,
  `... captive_portal_https_url https://connectivitycheck.platform.hicloud.com/generate_204`,
  `... captive_portal_fallback_url http://www.qualcomm.cn/generate_204`.
  After one WiFi reconnect (`svc wifi disable; enable`) while `www.google.com:443` was still failing:
  `ConnectivityService: NetworkAgentInfo [WIFI () - 102] validation passed`, `VALIDATED&`,
  `everValidated{true}`, `Score{60}`, `Active default network: 102` (WiFi), route via `wlan0`.
- The temporary validation-watchdog block added to `m3x_wifi_fix.sh` was reverted; the script is back
  to auto-connect only (`md5 09dd4e6f016bc4234cf53387f0bb9232` on device and in `tools/device-fixes/`).

## Rigorous post-reboot test round (2026-12-28 12:00–12:10)

- **Signal fix / loop no longer tears LTE down every 77 s**: `m3x_loop.sh` previously re-ran
  `m3x_cycle.sh` unconditionally after success, alternating LTE and Unknown. Added
  `maintain_stack()` (watch LTE + rild/mtkmal/imspa_cli/volte_stack/ua/imcb every 10 s; recycle
  only after 3 bad checks). New script md5 `0a46e510f4a1c632abaa13a86c2c01c0`, deployed and
  running PID 11619; `OK ... maintain` from 12:00:22 through 12:08+, LTE/46011 stable.
- **`dumpsys media.audio_flinger` fixed**: stock 64-bit `audio.a2dp.default.so` old Android-6
  layout shifted dump by 8 bytes vs Android-10 (`get_microphones`), causing audioserver
  `__cfi_check_fail` SIGABRT (tombstones 00..04). New `audio/a2dp_adapter.c` (md5
  `6b8de02523d35c3eeeea953c7e747310`, stock kept `.orig`) shifts dump and tail fields;
  `dumpsys media.audio_flinger` now rc=0 with same audioserver PID and no new tombstone.
- **MIC source map proven needed**: removing map made foreground APK source=1 `rms=3.67
  max=35`; restoring map (md5 `baa5fb706cda70af08513a71b30086db`) gives `rms=721.77 max=18889`;
  speaker ToneTest + MicProbe source=6 still OK.
- **WiFi/LocalSend**: WiFi daemon running, IP 192.168.5.39, ping OK; LocalSend cold start PID
  20196, `Server started (Port: 53317)`, no crash. Both init rc files (`m3x_wifi_fix.rc`,
  `m3x_loop.rc`) were created after the 10:26 boot, so they did not auto-start this boot;
  they are in place for the next boot. On-disk Mali patch is active for the next boot; current
  boot's zygote64 still uses runtime `zpatch` over deleted stock inode.
- **10000/VoLTE still broken (hard gap reproduced with details)**: on stable LTE,
  `ATD10000;` succeeds then `+ECPI: 1,133...63` / `AT+CEER` → Phone `cause=OUT_OF_SERVICE`
  → “无法连接到移动网络”; `mVoiceRegState=OUT_OF_SERVICE`, `mVoiceTech=Unknown`,
  `mDataRegState=IN_SERVICE LTE`, VoPS=1. No Android-10 IMS service is bound; `imspa.out`
  shows IMS PDN `PDN_ACT_ACK(900009) netId=113 ccmni5` exhausted after 15 retries and
  `ip addr` has only ccmni0/wlan0 (no ccmni5). Telecom 46011 has no CS fallback (CDMA
  retired), so voice requires a working VoLTE/IMS stack (unresolved).

## Lag root-cause diagnosis & fix (2026-12-30)

User report: "魅蓝X 为什么这么卡，是不是内存或者 CPU/GPU 问题". Diagnosis on the live
device (uptime ~2.5 days, serial M92QACPTWY3CB):

- **RAM is fine**: MemTotal 2,793,396 kB, MemAvailable 1,740,628 kB; `dumpsys meminfo`
  Total RAM 2,793,396K status normal, Free 1,797,754K, Used 930,378K; `vmstat` allocstall 20;
  no swap. Not a memory problem.
- **Root cause 1 — only 1 CPU core online**: after boot only cpu0 (1.6 GHz little,
  max 1638000, governor interactive) is online; cpu1-3 (little, max 1638000) and
  cpu4-7 (big, max 2340000) all read `online=0`. Not thermal: mtktscpu 32.3 °C,
  `hps/num_limit_thermal=0`. `HPS` (`/proc/hps/enabled=1`) never brings the
  other cores up; disabling HPS makes it worse (only 0-1 keeps toggling), so keep it.
  Manual `echo 1 > /sys/devices/system/cpu/cpuN/online` for 1..7 gives 8 online and
  they stay online.
- **Root cause 2 — M3XWRAP ramdisk wrapper log-spin child**: pid 227 (exe=/init, PPID=1,
  fd3 -> /cache/m3x-boot.log) loops `syslog(SYSLOG_ACTION_READ_ALL, 8192KB)`; strace: 98.44 %
  of its time in syslog, ~114 ms per call, ~65 % of one core; 35.5 h CPU time
  (utime+stime 12,798,057 ticks) in 2.5 d. Child 226 is a light heartbeat writer
  (37505 ticks, ~0.17 % one core). Both were killed online (no side effect).
- **Root cause 3 — GPU pinned at 230 MHz**: Mali-T88x MP2 r1p0, OPP 900/785/720/600/485/
  390/310/230. `g_cur_gpu_freq=230000` (lowest OPP) even while scrolling at 86-94 %
  utilization. MTK GED service `ged_srv` is not running (no service definition anywhere)
  and starting it manually SIGSEGVs: the GCC 4.9 / Android-6 binary walks Android-10's
  libbinder `IServiceManager` vtable with the old layout -> calls NULL slot
  (`pc=0 lr=0`, tombstone_06). strace: dies right after `ProcessState::self()` binder init,
  in `getService("SurfaceFlinger")` (disassembly main@0x2990 -> ctor 0x3ffc -> blr x25 @0x40c0).
  libged.so/libgas.so still export the full ged_* API; only the binder client is stale.
  Decision: do not patch the binary; replace GPU DVFS with a small userspace governor.
- **gfxinfo comparison** (settings page, 6 x `input swipe 540 1500 540 500 200`):
  | state | frames | janky | 90% | 99% |
  |---|---|---|---|---|
  | original (1 core + GPU 230) | 50 | 31 (62 %) | 450 ms | 1950 ms |
  | 8 cores + GPU 230 | 315 | 110 (34.9 %) | 18 ms | 36 ms |
  | 8 cores + GPU locked 900 | 319 | 88 (27.6 %) | 18 ms | 24 ms |
  | 8 cores + m3x_gpufreq v1 (150 ms poll) | 289 | 16 (5.5 %) | 14 ms | 20 ms |
  | 8 cores + m3x_gpufreq v3 (power-flag + 3 s idle) | 285 | 9 (3.2 %) | 12 ms | 20 ms |
- **Deployed online**:
  - cpu1-7 brought online; pids 227/226 killed.
  - `/system/vendor/bin/m3x_perf_fix.sh` (oneshot: online cpu1-7 + kill the spinner)
    + `/system/vendor/etc/init/init.m3xperf.rc` (start on `sys.boot_completed=1`).
    Both written to /system at 21:59 (before the FS filled up); takes effect next boot.
  - `/data/local/tmp/m3x_gpufreq.sh` (running now, log `/data/local/tmp/m3x_gpufreq.log`):
    reads `/proc/mali/utilization` (cljs0) + the trailing power flag every 150 ms,
    pins `/proc/gpufreq/gpufreq_opp_freq` to 900/720/485 MHz while the GPU is powered
    (>=55 % / >=25 % / else) and falls back to 230 MHz only after ~3 s of power=0
    (the flag also blinks 0 between frames during a scroll, so a single 0 must not drop).
    Note: `/proc/mali/utilization` is frozen when the GPU is powered off (stale value),
    so idle detection must use the power flag, not the percentage.
- **Filesystem problem found while deploying (unresolved, needs a reboot)**:
  `/system` (mmcblk0p29, 2.5 GB ext4) went read-only-ish at ~21:43: `EXT4-fs error
  htree_dirblock_to_tree inode #90123 block 380744: bad entry in directory`, then
  `__ext4_new_inode: doubly allocated inode`, `ext4_mb_generate_buddy: block bitmap and
  bg descriptor inconsistent (group 18/19)`, and the MMC layer logs `CMD<13> resp<0x04000d00>
  write protection violation` / `mmc: send stop command because WP`. `df` shows / 100 %
  used (5.1 MB free, was 253 MB) while `du -x` sums to 1.55 GB; `e2fsck -n` says
  `not clean with errors`, 622822/655360 blocks used, free-inode counts off. eMMC health
  is fine (PRE_EOL_INFO=1 normal, life-time est A/B=1). Because / is unwritable,
  `/system/vendor/bin/m3x_gpufreq.sh` + `/system/vendor/etc/init/init.m3xgpufreq.rc`
  could NOT be installed (only a 0-byte rc placeholder exists) and
  `device/meizu/m3x/rootdir/{etc,Android.mk,device.mk}` registration is local only.
  After the user reboots (fsck / journal replay may repair it) reinstall those two
  files to /system and verify `getprop init.svc.m3xgpufreq` = running.
  (Deleting /system/recovery-from-boot.p did not free space.)
- **Do the GPU/drivers need an upgrade?** No: kernel is MT6757 BSP 3.18.31 with Mali
  kbase built in and the Android-6-era libGLES_mali.so blobs are already patched
  (NULL-guard trampoline, md5 36cde4c40285cdda2d0094785ecb2744) and working; HWC
  composer@2.1 and allocator@2.0 services are up. There is no Android-10 MTK BSP/DDK to
  upgrade to. What was missing was only GPU DVFS (GED), replaced by m3x_gpufreq.sh.
  The real deficits were CPU hotplug (1 core) and the log-spinner, not GPU driver.

## Post-reboot findings (2026-12-30 22:38, user rebooted)

The device came back up with `/system` mounted **ro** and the ext4 superblock at
`Last write time: Mon Dec 28 10:23:51 2026`, i.e. the whole `/system` tree is back to
the 12-28 morning state. Everything written to /system after 12-28 10:23 is gone:

- `/system/vendor/lib64/egl/libGLES_mali.so` md5 `5305dacdb9f531bd4e9d96d93d2cea54`
  (not the patched `36cde...`) — LocalSend/Flutter NULL-guard gone.
- `/system/lib/hw/audio.primary.mt6757.so` 1368796 B (`5513...`), no `.orig`,
  no `/system/etc/audio_device.xml`, `libtfa9911_interface.so` 11360 B (old build).
- `/system/bin/m3x_wifi_fix.sh`, `/system/etc/init/m3x_wifi_fix.rc`,
  `/system/etc/m3x_wifictl.dex`, `/system/etc/init/m3x_loop.rc` all missing →
  WiFi back to `ASSOCIATING`, wlan0 NO-CARRIER.
- VoLTE files back to 12-27 builds: `libvoltecompat32.so` md5 `4ecd8e02...` (not v31),
  `volte_imcb` md5 `b1e69705...` (not p11).
- `init.m3xperf.rc` / `m3x_perf_fix.sh` / `init.m3xgpufreq.rc` / `m3x_gpufreq.sh`
  (pushed at 21:59/22:40) gone from disk too.

**Cause found — eMMC rejects writes to the system partition (p29) with WP_VIOLATION:**
- `dmesg`: `msdc0 XXX CMD<13> resp<0x04000d00>, write protection violation` /
  `mmc: send stop command because WP` — starting at boot 0.69 s (right after
  `EXT4-fs (mmcblk0p29): mounted filesystem without journal` /
  `M3XWRAP16: mount_p29_rc=0 errno=28`), 67+ lines per boot, and `dd` of 4 KB to
  /system bumps the counter by 9.
- `/proc/mounts` shows `/dev/mmcblk0p29 … ext4 (ro,...)`; `mount -o rw,remount /` says
  OK but the writes only land in page cache: `tune2fs -l` last-write-time stays
  Dec 28 10:23:51, and they vanish on the next boot.
- ext4 features now: …(no has_journal, mounted without journal); state not clean.
  EXT_CSD: USER_WP=0x10 (US_PERM_WP_DIS), BOOT_WP=0x81, BOOT_WP_STATUS=1
  (boot1 power-on WP), CSD TMP/PERM_WRITE_PROTECT=0, ERASE_GROUP_DEF=0, WP_GRP_SIZE=16,
  WP_GRP_ENABLE=1 → selective write-protect groups in the user area.
  eMMC health OK (PRE_EOL 1, life 1 %). `force_ro`=0, so it is card-reported WP, not kernel.
- JESD84: power-on write protection is cleared by power removal / hardware reset, not by
  a soft reboot. Next attempt: full power-off/on (断电重启). After that redeploy
  from /data/local/tmp backups + repo (wifi fix, audio adapters, mali patch, VoLTE 12-29,
  perf/gpu).

**What was redone online in this boot (page-cache only, lost on next reboot until WP cleared):**
- `mount -o rw,remount /` + pushed the 4 perf/gpu files back to /system (works now).
- **HPS was downscaling cores in this boot** (post-reboot idle): online was 4-7 → 0-2
  → 0-1 and manual `echo 1 > online` got reverted within 5 s. Cause: HPS
  `down_threshold=85, down_times=1` and the system was idle after boot (last session it
  stayed 8-core only because load was high). Fix: `echo 100000 > /proc/hps/down_times`
  (keep down_threshold 85) → 8 cores stay online (0-7 stable >20 s); verified.
  `m3x_perf_fix.sh` updated to do this every boot.
- Ran `m3x_perf_fix.sh` manually (online=0-7, kept child 226 ticks 27, killed spinner
  227 ticks 3009) and started `m3x_gpufreq.sh` (pid 4272, log util=93 p=0 → 230 idle).
- `adb shell` came back as uid 2000 after reboot → `adb root` restores uid 0.

## GPU DVFS v5 upgrade (2026-12-31 00:20)

Re-checked the "GPU pinned at 230 MHz" story on the live device after a fresh boot:

- With `gpufreq_opp_freq` unlocked (boot default: `gpufreq keep opp frequency
  disabled`) the MTK gpufreq loop DOES scale on swipe: g_cur_gpu_freq goes
  230 -> 390 -> 485 -> 600 -> 720 -> 900 and back to 230 when idle. But it is
  slow and flaky: samples show util 90 %+ while freq is still 230 for seconds,
  and it drops back to 230 in the middle of a gesture. That is what looked
  like "pinned".
- `/sys/module/ged/parameters/*` exist (gpu_dvfs_enable=1, gpu_bottom_freq=
  230000, gpu_cust_boost_freq=230000, gpu_cust_upbound_freq=900000): the GED
  kernel side is alive, only the userspace `ged_srv` is dead. Touch boost
  (`gpufreq_ib` input handler) does not raise the freq (`input tap` leaves it
  at 230, power flag just toggles). `mtk-tpd` line in /proc/interrupts always
  reads 0, so it is useless as a touch signal.
- gfxinfo comparison, same boot, settings 6 swipes:
  | state | frames | janky | 90 % | 99 % |
  |---|---|---|---|---|
  | native DVFS (unlocked) | 313 | 17 (5.4 %) | 11 ms | 27 ms |
  | v4 proportional + touch floor | 319 | 13 (4.1 %) | 12 ms | 28 ms |
  | GPU locked 900 | 306 / 310 | 42 / 27 (13.7 / 8.7 %) | 18 / 12 ms | 24 / 30 ms |
  | v5 + 8 cores | 323 / 320 | 0 / 0 (0 %) | 8 / 7 ms | 10 / 10 ms |
- v5 (`device/meizu/m3x/rootdir/etc/m3x_gpufreq.sh`, 100 ms tick, util only):
  util >= 90 -> 900 directly; else target = cur*util/65 rounded up to the next
  OPP in 230/310/390/485/600/720/785/900; up immediately, down only after 3
  low samples; power flag 0 for 15 ticks (1.5 s) -> 230. CPU cost ~1.7 % of
  one core (v4 polled /proc/interrupts line-by-line: 7.6 %).
- Deployed to /data/local/tmp/m3x_gpufreq.sh (running, pid 11117) and
  /system/vendor/bin/m3x_gpufreq.sh in the same boot (page cache only until the
  p29 write-protect issue handled by the other session is solved).
- Note: the device rebooted again at 00:15/16 -> re-ran m3x_perf_fix.sh
  (online 0-7, down_times=100000) before the v5 benchmarks.

## 2026-12-31 01:00–01:35 充电排查：bq25890 I2C 读写全 0，芯片按默认 4.208 V 截止 → 卡 89%

- 现象：23:55 插 USB（Mac，Standard USB Host，500 mA 档）到 00:57 一直 89%
  （`dumpsys batterystats --history` 全是 `089 status=charging plug=usb`）；`batt_vol` 到 4.205–4.209 V 就回落。
- 证据 1：sysfs 寄存器口 `/sys/devices/platform/bq25890-user/bq25890_access` 读 0x00/0x03/0x04/0x06/0x0b/0x0c/0x0d 全是 0
  （充电中 CONB 的 PG_STAT 正常应为 1）：`reg 00 = 0 ... reg 0b = 0 ...`。
- 证据 2：dmesg 每 20 s 的 bq25890 dump 永远是
  `[PE+]Ibat=0, Ilim=100, Vbus=2600, err=0, Ichg=0, Vbat=2304, ChrStat=0, CHGEN=0, VDPM=0`
  （Ilim=100 是 iinlim=0 的换算值；CHGEN=0 却同时在充电）。
- 证据 3：驱动日志说 CV 设的是 4.35 V（`charging_set_cv_voltage register_value=0x1f 4350000 4336000`），
  但电池充到 4.209 V 就停（= bq25890 上电默认 VREG 4.208 V）；充电电流 ~460 mA（= 默认 IINLIM 500 mA）。
- 证据 4：从 sysfs 直接写寄存器也没效果（写 `00 80` EN_HIZ=1、`00 08` IINLIM=500mA、`04 08` ICHG=512mA、
  `03 10` CHG_CONFIG=1，连写 45 s，AvgI 仍从 -386 掉到 -605，电压 4185→4180）。
- 对比：同一 i2c-1 上的 FAN53526 读寄存器正常（boot `[0x0]=0xd4 [0x1]=0xd4 ...`）→ 总线没坏；
  DTB 里 `swithing_charger@6b` 在 `i2c@11014000`（id=1）与 stock 一致，driver 也 bound（`/sys/bus/i2c/devices/1-006b -> bq25890`）。
- 结论：内核驱动实际没在控制 bq25890（读写都静默返回 0）；芯片按 POR 默认自主充电：IINLIM 500 mA、VREG 4.208 V
  → 到 ~89% 就终止。要充满到 100%（4.33 V/4.31 V）得修内核对该芯片的 I2C
  （早期 README 记过 `batt_vol=4310, level=100, status=FULL`，老内核是通得到的）。
- 副作用（已处理）：00:59 `cat /proc/mtk_battery_cmd/current_cmd` 触发内核 open→`cmd_discharging=1` 关充电；
  `echo "0 0" > current_cmd` 只把状态改回 Charging，AvgI 仍 -690…-770 没恢复；01:16 设备重启后 `cmd_discharging=-1`
  才恢复（重启后 AvgI +460 起，电压到 4.209 V 又归零）。中途开过 usb_unlimited（`1 0` → `Default CC mode charging : 205000, input current = 320000`）
  无效，已写回 `0 0`。设备上留了 `mknod /dev/i2c-1 c 89 1`（i2c-dev 未编入，无效，无害）。
- 01:35 设备状态：capacity 89、percentage_fg 86、batt_vol ≈4178 mV 缓降、status Charging、FG 电流 ≈ 0；load average 10+（其它会话视频压测在跑）。
- 多会话协作约定见 `COORDINATION.md`。

## 2026-12-31 01:00–01:50 视频硬解打通：OMX.MTK.VIDEO.DECODER AVC/HEVC（静音实测 92 / 77 fps）+ 开机持久化

### 结果

| 解码路径（1920x1080，m3x_vidbench → MediaCodec 解码到 ByteBuffer，无音频输出） | 帧数 | 用时 | fps | cpu_frac |
|---|---|---|---|---|
| `auto` / OMX.MTK.VIDEO.DECODER.AVC（硬解，最终状态） | 600 | 6.535 s | **91.8** | 1.11 |
| `auto` / OMX.MTK.VIDEO.DECODER.HEVC（硬解，最终状态） | 300 | 3.895 s | **77.0** | 1.11 |
| 硬解首次打通（重启前） | 600 / 300 | 6.495 / 4.207 s | 92.4 / 71.3 | 1.03 / 0.91 |
| 基线：软解 google h264 / hevc | 600 / 301 | — | 27.1 / 31.6 | 1.07 |

- MediaCodecList 探针（`CLASSPATH=/data/local/tmp/codecprobe.dex app_process /system/bin CodecProbe`）：
  total=31，其中 8 个 `OMX.MTK.VIDEO.DECODER.*`（AVC/AVC.secure/H263/HEVC/HEVC.secure/MPEG2/MPEG4/VPX，hw=true）。
- `m3x_vidbench auto …` 走 `AMediaCodec_createDecoderByType`，logcat 里出 `MtkOmxVdecEx` → 应用默认（auto）即选到硬解。
- PiliPlus（com.example.piliplus 2.2.2-531510cc8，arm64，Flutter + media_kit/libmpv）：
  默认 `enableHA=true`、`hardwareDecoding` 缺省 = `HwDecType.kHwdec` = `mediacodec,auto-safe`
  （源码 lib/plugin/pl_player/models/hwdec_type.dart、lib/utils/storage_pref.dart:786/262）；
  setting.hive 里没有这两个 key（只有 preferCodecs=HEVC,DVH1 等）→ 即默认走 mpv `--hwdec=mediacodec`，
  以前 MediaCodecList 只有 OMX.google.*，现在会拿到 OMX.MTK.VIDEO.DECODER.*。

### 生效需要的 5 个 bind（真实文件在 /data/m3xv，重启后由脚本重挂）

| /data/m3xv 文件 | 覆盖目标 | md5 |
|---|---|---|
| core.so | /system/lib/libMtkOmxCore.so | 1a9855a8ab24a7253acfa404bc4fd0aa |
| vdec.so | /system/lib/libMtkOmxVdecEx.so | 8f4e675607f4bd8c349512bb007e5884 |
| media_codecs_mediatek_video.xml | /system/vendor/etc/media_codecs_mediatek_video.xml | c353d49683684f0d82368f52b215b6fb |
| mediacodec.policy | /system/etc/seccomp_policy/mediacodec.policy | 4b50600d69ed7af75a61de5d6583dc27 |
| perfstub.so | /system/lib/libperfservicenative.so | 955ea47031426696af04283cb5e3a35f |

- **perfstub.so**：空壳 `libperfservicenative.so`（`/tmp/m3x-video/deploy/empty.c`，
  NDK armv7a-linux-androideabi21-clang -shared -Wl,-soname,libperfservicenative.so）。原 stock 库
  PerfServiceNative_userRegScn 返回 -1 后在 DrvEnablePerfService 里 SIGSEGV（tombstone_15）；换空壳后
  dlopen 成功、dlsym 失败 → vdec 走正常 error 路径跳过 perf 服务（机理未查清，bypass 有效）。
- **/dev/Vcodec** 开机是 0660 media:system，mediacodec（uid 1046）打不开 → 必须 chmod 666（每次开机重置）。
- **关键坑：mediaserver 缓存 codec 列表。** 改 XML/库后只重启 omx 不够：
  AOSP Q `MediaCodecList::getInstance()` 先拿 `media.player`（mediaserver）的 `getCodecList()`。
  必须 `setprop ctl.restart vendor.media.omx; sleep 4; setprop ctl.restart media`
  （服务名是 `media`，不是 mediaserver；重启后 probe 立刻 total=31 + 8 个 MTK）。
  中间做过 gvid.xml 改名实验（把 google h264 改名 decodX → umount 恢复），
  忘重启 omx 时 role 列表残留 decodX → 同样顺序重启两个服务后恢复。
- 部署时踩过：01:17:29 USB `hardware connection lost` 后设备自行重启（非我们操作），本轮所有 bind 丢失；
  重做后才有上面的持久化脚本。

### 开机持久化（已在两次真实重启上验证）

- `/data/local/tmp/m3x_vdec_boot.sh`（root 755）：
  1) bind 上表 5 个文件；2) 等 /dev/Vcodec ≤120 s 后 chmod 666；3) 若 `m3x_gpufreq.sh` 没在跑则 setsid 启动
  （GPU DVFS v5，见上节）；4) `setprop ctl.restart vendor.media.omx; sleep 5; setprop ctl.restart media`
  （boot_fix 的 hook 在 sys.boot_completed 之后才跑，此时 media 服务已解析过 stock XML，必须重启）；
  5) `sync`。日志 → /data/local/tmp/m3x_vdec_boot.log。
- 挂载点：`/data/local/tmp/m3x_boot_fix.sh` 末尾（由 on-disk `/system/vendor/etc/init/init.m3xrild.rc`
  的 `on post-fs-data → start m3x_boot_fix` 触发）。
- 验证：01:38:26 与 01:41:11 两次开机后，boot_fix 尾部（boot 后约 40–50 s）自动跑：
  `bind … ok ×5 / chmod Vcodec ok after 0s / started m3x_gpufreq v5 pid=… / media restart done omx=…`，
  随后 CodecProbe total=31 + 8 个 MTK，`m3x_vidbench auto` 91.8 / 77.0 fps。
- **/data 是 ext4 `noauto_da_alloc`（delayed alloc）**：push 脚本后若 1 分钟内设备重启，文件会变 0 字节
  （m3x_vdec_boot.sh / m3x_gpufreq.sh 各踩一次）。**push 完必须 `sync`。**

### 回退掉的「强制 8 核」实验（重要）

- 重启后 `online` 只有 0-1（HPS）。曾照上一节做法 `echo 100000 > /proc/hps/down_times` + 把 cpu2-7 `online=1`，
  并把该段写进 boot hook → 01:32:13、~01:37:40、01:38:26、01:41:11、01:42:53 设备**每 0.5–4 分钟自行重启 5 次**
  （每次 boot hook 重设 8 核后几十秒~几分钟内就重启，时间上强相关）。
- 01:44:28 处置：`echo 1 > /proc/hps/down_times`（恢复默认），从 m3x_vdec_boot.sh 删掉强制 8 核段
  （只保留 gpufreq v5 启动）→ 此后稳定（01:47:06 up=254 s，online 仍 0-7：load 高时 HPS 自己会拉起全部核）。
- 结论：**不要再设 down_times=100000 / 强制 echo online**。硬解本身只占 ~1 核（cpu_frac≈1.1），不需要 8 核。
- 重启原因未查（任务约束禁止看门狗/内核崩溃类内容）；只记录现象与相关性。
- 未杀的 M3XWRAP init 子进程（226/227）按约束保持不动。

### 现场文件

- 设备：/data/m3xv/{core.so,vdec.so,media_codecs_mediatek_video.xml,mediacodec.policy,perfstub.so}（持久）；
  /data/local/tmp/{m3x_vdec_boot.sh,m3x_vdec_boot.log,m3x_gpufreq.sh,m3x_gpufreq.log,m3x_boot_fix.sh,
  codecprobe.dex,m3x_vidbench,bbb_1080_h264_10s_10MB.mp4,bbb_1080_h265_10s_10MB.mp4}。
- 本地：/tmp/m3x-video/{deploy/,jprobe/,m3x_vdec_boot.sh,m3x_vidbench.c,thrmon.sh,pili/}。

## k350/k351：GPU DVFS governor 移入内核 + HPS 关核/越界写修复（2026-12-31 03:10）

- 根因：GPU 卡顿来自 ged_srv 崩溃后没人跑 GED DVFS；CPU 侧为 HPS 默认 `down_times=1`（单个 40 ms 采样低于 85% 就关核），
  且旧接口 `echo 100000 > /proc/hps/down_times` 无范围校验，直接越界写约 400 KB 内存
  （`hps_ctxt_reset_stas_nolock()` 里 `down_loads_history[down_times-1]=0`），疑与 01:32–01:42 连续自发重启相关。
- 内核补丁：`kernel/patches/m3x-perf-kernel.patch`（commit `7179918` → `58c4065`）：
  1) `mt_gpufreq.c` 新增 kthread `mt_gpufreq_gov`：100 ms tick，调 `ged_dvfs_cal_gpu_utilization_fp` 采样；
     取最近 4 个 GPU-active 样本峰值（400 ms，避免 100 ms 窗口被帧间空隙稀释）；峰值 >=90 → 900 MHz，
     否则按 `cur * util / 65` 向上取 OPP；升频立即、降频连续 3 tick；VGPU 断电 15 tick（1.5 s）回 230 MHz 并清历史。
     `/proc/gpufreq/gpufreq_gov` 可看状态/参数（ticks/changes/last_util/last_peak/cur_idx），`echo 0|1` 开关；
     用户态经 `/proc/gpufreq/gpufreq_opp_freq` 锁频（keep opp）时 governor 自动让位。
  2) hps v2：`DEF_CPU_DOWN_TIMES` 由 1 改为 `MAX_CPU_DOWN_TIMES`=100（连续 4 s 低载才关核，空闲仍逐核 offline 省电）；
     `up_times`/`down_times` 写入加 clamp(1..MAX)，修复越界写。
- 构建：GitHub Actions 队列拥堵（Run 49–53 长时间 queued），本轮改云主机本地编译（同 workflow：Ubuntu 22.04 +
  GCC 4.9 aarch64 预编译工具链 + `mz6757_66_92_m_defconfig` + HOSTCFLAGS），源树 `7179918`（k349 ambient + perf patch）。
- 产物：
  - k350（中间版）：Image.gz-dtb 7613426 B md5 `9d3a788b…`，boot-k350.img md5 `0b3c2db0…`；
    滑动 jank 6.7%（100 ms 瞬时值被帧间空隙稀释，取值偏低），已由 k351 取代。
  - k351（最终版）：Image.gz-dtb 7610327 B md5 `69ecb3d6536de186138ce658086c2368`；
    `pack_boot.py` 以 boot-k349.img 为底重打包 `boot-k351.img` 8046080 B md5 `e24f72cbcb9ab1456186708932e99640`；
    recovery `dd` p25，回读前缀/尾部 md5 与镜像逐字节一致。
- 设备验证（k351 两次重启后均自动生效、不依赖任何用户态脚本）：
  - `uname` → `3.18.31 #2 SMP PREEMPT Thu Dec 31 03:06:30`；dmesg 0.28 s 出现 `kernel GPU DVFS governor started`；
    `/proc/gpufreq/gpufreq_gov`: enabled, ticks 持续增长；`/proc/hps/down_times` 默认 100（up_times 3、阈值 85/95 不变）；
    `gpufreq_opp_freq` 默认 disabled。
  - v5 用户态脚本保留于 `/data/local/tmp/m3x_gpufreq.sh`（2546 B md5 `fe972d81…`），开头加守卫
    `[ -e /proc/gpufreq/gpufreq_gov ] && exit 0`：开机 hook 拉起后立即退出，不再写 opp_freq 抢锁；
    旧版备份 `/data/local/tmp/m3x_gpufreq.sh.v5bak`；仓库 rootdir 的 m3x_gpufreq.sh 同步加守卫。
  - 连续滑动（Settings，2×2.5 s `input swipe`）gfxinfo 稳态：312–318 帧、jank 1 帧（0.31%）、p90 9–10 ms、p99 13–14 ms；
    同条件固定 900 MHz 0.00–0.65%、固定 230 MHz 26.6%（p50 12 ms）。设备存在早于本轮改动的背景负载
    （loadavg≈11 在 02:00 前已存在；03:09 观测 teei_daemon 占满 1 核），会把所有组（含固定 900 MHz）jank 周期性抬到 10%+，
    A/B 交替时 governor 与固定 900 MHz 持平。
  - 空闲 1.5 s 后 cur_idx=7（230 MHz）；向 CPU 施压 6 个自旋循环，0.5–1 s 内 online 从 4-6/4-7 拉到 0-7。
  - 内核细节：mali 平台 `_mtk_pm_callback_power_off()` 每次 VGPU 断电会直接 `mt_gpufreq_target(7)`（230 MHz），
    power_on 时恢复 g_curFreqID，因此采样会看到 cur_idx 在 0/7 之间跳、changes 会重复计数——这是 mali 自有门控，与 governor 共存无碍。
- 另：本地云主机编译含指纹提交 `c94622c/a96384f` 的树时，`drivers/input/fingerprint/goodix/gf_spi_tee.c:695`
  报 `-Werror=unused-variable`（`key_event`），会让含该提交的 CI 构建失败（属另一对话，未改）；k351 基于 `7179918`，不含指纹补丁。

## mBack 物理按键修复：Microtrust TEEI + Goodix GF318M（2026-12-31 09:50，待重启验证）

- 目标：恢复 M3X 物理 mBack（轻触 Back、长按 Home），不能回退 k351 性能修复以及既有 WiFi/音频/LocalSD/VoLTE 修复。
- 内核：在云主机（`/home/user/build/ks/ALPS-MP-M1.MP3-V1.12_MZ6757_66_92_M_KERNEL-master`）用 GCC 4.9 工具链从
  k351 源码（含 `kernel/patches/m3x-perf-kernel.patch` 与 mBack/ambient 补丁）编译，`make -j2 Image.gz-dtb` 于
  04:20 完成（`build2.log` 4604 行，`EXIT=0`，0 error）。
  - 修复 `drivers/mmc/host/mediatek/rpmb/drrpmb/public/drrpmb_Api.h` 的 `MAX_RPMB_TRANSFER_BLK` 重定义
    （加 `#ifndef` 保护，解决 `CONFIG_MICROTRUST_TEE_SUPPORT` 与 `CONFIG_TRUSTONIC_TEE_SUPPORT` 同开编译失败）。
  - `gf_spi_tee.c` 的 `GF_IOC_INPUT_KEY_EVENT` 改为 BACK/HOME 的 value=1/0 down/up 均用
    `input_report_key + input_sync` 转发（与 Flyme libgf_hal 发送的键值 ABI 一致）。
  - 验证产物：`Image.gz-dtb` 7649092 B md5 `ae5a076353c7e8010b4747c9a2deacfa`；尾部 DTB 与
    `mz6757_66_92_m.dtb` 一致（97009 B md5 `a2276485189281c609a374e2f7e0d143`），含 `spi0_pins_default`
    （GPIO95/96/97/98 func1）、`fingerprint@` interrupts=<5 1>、debounce=<5 0>、pinctrl 0..7 与 `pins_ldo_en`。
    `strings Image` 可见 `last_util=%u last_peak=%u`（k351 governor）。
- 打包与刷入：`boot-mback.img` 8084992 B md5 `8b326f448c8df813cb28cf0750b1c374`（base boot-k349、保留 k349 ramdisk），
  16MB 补齐镜像 md5 `c6a6b720d5b8ebda6808b300ecc11181`。当前设备 p25 刷前备份为
  `/private/tmp/m3x-kwork/p25-before-mback.img`（前缀与 boot-k351.img 逐字节一致）；清除 eMMC 写保护
  （`echo "b 1 0 a 0" > /proc/msdc_debug`）后 `cat boot-mback-16M.img > /dev/block/mmcblk0p25; sync;
  echo 3 > /proc/sys/vm/drop_caches`，设备内 `md5sum p25` 与 Mac `adb exec-out cat p25` 回读均 =
  `c6a6b720d5b8ebda6808b300ecc11181`，与镜像逐字节一致（`cmp` 通过）。
- 用户态：重启会重置 eMMC WP，所以部署到 /system 的新 `m3x_mbackd`（增加可选 `gf_hal_screen_on` 调用，md5
  `e7e6bdcfa48f096e9f9d55154cdf3f3c`，8304 B）在清 WP 后重新落盘；`drop_caches` 后校验 md5 一致。旧部署组件
  `teei_daemon 938970e0…`、`m3x_mback.sh d1bff043…`、`m3x_mback.rc 80bf6ce4…`、`libgf_hal.so d035dea2…` 均仍在。
- 补丁仓库：`ktree2` kernel-318 已推送提交 `a1ad436`（在 `58c4065` k351 之上）并更新
  `kernel/patches/kernel-3.18-treble-ambient.patch`（含上述 5 文件），`/private/tmp/m3x-kwork/m3x-mback.patch` 同步；
  `patchgen` 的 `gf_spi_tee.c` 已同步。
- 状态（09:50）：设备仍运行旧 k351（`3.18.31 #2 ... 03:06:30`，无 `/dev/teei_*`、`/dev/goodix_fp`，
  `soter.teei.init=INIT_START`），新内核需重启生效（硬约束禁止脚本自行 reboot）。重启后验证：
  `/dev/teei_config,/dev/teei_fp,/dev/tz_vfs,/dev/ut_keymaster,/dev/goodix_fp`、dmesg TEEI/goodix、
  `logcat -s M3XMBACK`、`getevent -l` 中 `gf-keys` 与轻触/长按事件；若 HAL navigate 模式 1 不触发再试 `--mode 0..7`。

### 12-31 10:20 轮：k352 触控恢复（k351 内核 + 恢复触控 DTB 后处理）
- 现象：刷 k351 后触摸屏失效，`/proc/bus/input/devices` 无 `mtk-tpd`（仅 ACCDET/mtk-kpd/hwmdata/m_acc_input/m_gyro_input）。
- 根因：本地重编的 `Image.gz-dtb` 尾部 DTB 是上游原版（`cap_touch@5d`，无 FT8716 0x38 / GPIO56 RST 补丁），
  与 k349 DTB 仅差 6 字节，导致 mtk-tpd 不 probe。后续每次替换内核都必须重做 DTB 后处理。
- 修复：`k352-Image.gz-dtb = k351[:-95213] + k349 DTB(95213B)`（md5 `279573e5188040585a6999f11bc4d95e`），
  `boot-k352.img` 8,046,080B md5 `505fa559540580237568f79c6b47417f`（归档 `dist/boot-k352.img`），
  recovery dd p25 并回读前缀/尾部 md5 一致后重启。
- 验证：`mtk-tpd` 注册为 `/dev/input/event5`（ABS_MT_POSITION_X/Y 0..1080/0..1920，INPUT_PROP_DIRECT），
  dmesg `Touch Panel Device Probe PASS` / `FT5x0x: using pinctrl touch GPIO states` / fw version 48；
  `gpufreq kernel governor enabled (ticks=375 changes=7)`、`/proc/hps/down_times=100` 保持。
- 注意：k352 不含另一会话 `a1ad436`（TEEI/指纹内核改动）；若刷该内核，DTB 必须保留 `cap_touch@38` 修正。

### 12-31 10:35 轮：充电彻底修复（bq2589x 实际在 i2c-3）并与触控/mback 合并成统一 boot（k353-merged，待自然重启生效）

- 根因（对照 stock DTB 与实测）：
  - `/private/tmp/stock.dtb` 里是 `/i2c@1100f000{reg=0x11011000, id=3}/bq2589x_main@6b` + tfa98xx@34；MTK dts 节点名与 reg 错位，
    Linux 适配器号 = DT `id` → 该控制器是 **i2c-3**（11011000.i2c）。我们树 `cust.dtsi` 把 `swithing_charger@6b` 写在 `&i2c1`
    （0x11014000）→ i2c-1 @0x6b NACK（同总线 0x60 fan53526 正常），bq25890 绑到空设备读全 0 → 只能按 POR 默认 4.208 V 截止。
  - i2c-3 @0x6b 用 mt-iicd.0 的 `ut` 调试口读回真芯片寄存器（POR：ICHG 2048mA / VREG 4.208V / IINLIM 500mA）：
    `00=48 01=06 02=1D 03=1A 04=20 05=13 06=5E 07=9D 08=03 09=44 10=3E 11=97 13=48 14=05`（0x0A–0x0F 恒 FF 不可信）。
- 10:17 之后被 k352 覆盖 → 10:23 运行时救回：
  - 10:17 刷的 boot-charge（md5 90068d0b…）随即被触控会话 k352 覆盖；10:18 重启后 p25=`39b9e83626adece34ea671961cc0e5cb`（k352 = k351 Image.gz + k349 DTB），
    内核 03:06:30，DTB 无充电节点 → `1-006b swithing_charger` 又绑空设备，充电回到坏状态。
  - 10:23 `echo "bq25890 0x6b" > /sys/bus/i2c/devices/i2c-3/new_device` → `3-006b/driver -> ../../../../bus/i2c/drivers/bq25890`：
    ```
    [  360.360677] (5)[12629:sh][bq25890_driver_probe]
    [  360.362507] (5)[12629:sh]i2c i2c-3: new_device: Instantiated device bq25890 at 0x6b
    [  360.362463] (5)[12629:sh][PE+]Ibat=2048, Ilim=500, Vbus=4800, err=0, Ichg=100, Vbat=4124, ChrStat=2, CHGEN=1, VDPM=0
    [  474.850588] (4)[201:bat_routine_thr][PE+]Ibat=448, Ilim=500, Vbus=4800, err=0, Ichg=0, Vbat=4124, ChrStat=2, CHGEN=1, VDPM=0
    ```
    （ICHG 被算法改成 448 mA、VREG 4336 mV；`Charging 83% 4094–4095 mV`；BatteryAverageCurrent 22–25 mA——当前插电脑 USB 口 IINLIM=500 mA，
    系统负载占大头，净充很小；接墙充会大。）
- 永久修复（写进 DTS 源码，不再靠二进制后处理）：
  - 触控（把 k349 的 6 字节 DTB 差异落回源码）：`cust.dtsi` `cap_touch@5d→cap_touch@38`、`reg 0x5d→0x38`、`MD1_SIM1_HOT_PLUG_EINT@0 interrupts <0 4>→<0 8>`；
    `mz6757_66_92_m.dts` `ctp_pins_rst_output0/1` 的 `PINMUX_GPIO10__FUNC_GPIO10→PINMUX_GPIO56__FUNC_GPIO56`。
  - 充电：`cust.dtsi` `&i2c3` 内 `swithing_charger@6b { compatible="mediatek,swithing_charger"; reg=<0x6b>; status="okay"; }`（`&i2c1` 里那份已删）。
  - 重编：`make -j2 HOSTCFLAGS="… -fcommon" dtbs`（宿主 gcc 需要 -fcommon；直接给 `arch/arm64/boot/dts/xxx.dtb` 目标会报 No rule）→
    `mz6757_66_92_m.dtb` 97009B `e48c67fe95d74079e04b8f3661b55e93`；解析核对：`/i2c@1100f000/swithing_charger@6b`（reg 0x11011000）、
    `/i2c@11007000/cap_touch@38`、rstoutput0/1 pins=0x38、`/spi@1100a000/fingerprint@0` 都在。
  - 拼装：mback `Image.gz` 7552083B `af5e673444f1975e10841112ea7d8d0c` + 新 dtb → `Image.gz-dtb` 7649092B `81f055b156d17ecc271320e9d8f18e97`
    → `pack_boot.py boot-mback.img …` → `boot-merged.img` 8084992B `5b0bbec1cee688275e0b555f058d6f64` → 16M `boot-merged-16M.img`
    `824a8e0c5f79e97745fd2f7edfaa059e`（与 boot-mback 只差尾部 DTB，内核/ramdisk 逐字节相同）。
  - 10:29 写 p25：备份旧 p25 到 `/data/local/tmp/p25-backup-before-merged.img`（39b9e836…）→ `echo "b 1 0 a 0" > /proc/msdc_debug`
    （触发 `mmc0: tried to reset card`，第一次 cat 写没生效）→ `dd if=… of=/dev/block/mmcblk0p25 bs=1M conv=fsync`：
    `16+0 records in / 16+0 records out / 16777216 bytes (16 M) copied, 0.479312 s, 33 M/s / RC=0`；
    回读 `824a8e0c5f79e97745fd2f7edfaa059e  /dev/block/mmcblk0p25` ✓（drop_caches 后再读同值）。
- 状态：**p25 = 统一镜像 k353-merged（k351 性能内核 + mback TEEI/goodix + 触控 + 充电 DTB），设备未重启（按约定不 reboot）**；
  运行中仍 k352，充电靠 10:23 的 3-006b 运行时绑定。下次自然重启后自动生效，验证：`3-006b` 自动出现、`bq25890_driver_probe`、
  `Charging` 直到 100%；`/dev/teei_*`、`/dev/goodix_fp`；`mtk-tpd`。归档 `dist/boot-k353-merged.img`。
  「每次替换内核都必须重做 DTB 后处理」那条作废：DTS 源码已含触控修复。

### 12-31 10:45 轮：mBack 会话合并触控/充电内核源码（DWS 源修复），统一镜像待重启验证
- 发现并修复源码合并缺口：`arch/arm64/boot/dts/cust.dtsi` 是 `scripts/drvgen/drvgen.mk` 调用 `tools/dct/DrvGen`
  从 `drivers/misc/mediatek/dws/mt6757/mz6757_66_92_m.dws`（XML）生成的文件（文件头 `Do Not Modify`）；直接手改
  `cust.dtsi` 在干净 clone/CI 重编时会被重新生成覆盖，触控/充电修复会丢。
- 已改 DWS 源并重新生成校验（云主机共享树）：
  - `CAP_TOUCH` address `0x5D→0x38`；
  - `SWITHING_CHARGER` channel `I2C_CHANNEL_1→I2C_CHANNEL_3`（生成到 `&i2c3`）；
  - `MD1_SIM1_HOT_PLUG_EINT` polarity `High→Low`（生成 `interrupts = <0 8>`）。
  - `DrvGen ... cust_dtsi` 重新生成 `cust.dtsi`（无手写注释，节点顺序为 DWS device 顺序），`make -j2 ... dtbs`
    得 `mz6757_66_92_m.dtb` 97009B md5 `6fb04a381a5fc36e2adef2c3d32777ea`（与 p25 已刷 `e48c67fe…` 仅节点/注释顺序差异，
    语义核对：`/i2c@11007000/cap_touch@38`、`/i2c@1100f000/swithing_charger@6b`、`/spi@1100a000/fingerprint@0`、
    `fingerprint@` pinctrl/interrupts、eintc `<0 8>` 均齐全）。**未重刷 p25**（p25 仍是 `824a8e0c…` 统一镜像）。
- 补丁仓库 `ktree2` kernel-318 已提交并推送 `6628c24`：`kernel/patches/kernel-3.18-treble-ambient.patch` 末尾追加
  DWS XML 三项修改 + `mz6757_66_92_m.dts` 的 `ctp_pins_rst_output0/1` `PINMUX_GPIO10→GPIO56`；已在干净上游基线
  sparse clone 上 `git apply --check`/实际 apply 验证通过。`/private/tmp/m3x-kwork/m3x-mback.patch` 同步追加。
- 设备侧 10:44 原始状态：运行内核仍 `3.18.31 #2 SMP PREEMPT Thu Dec 31 03:06:30 +08 2026`（k352），
  `uart=1578s`，p25 md5 `824a8e0c5f79e97745fd2f7edfaa059e` 未被后续会话改动；`/dev/teei_*`、`/dev/goodix_fp` 均不存在，
  `soter.teei.init=INIT_START`，`m3x_teei_daemon/m3x_mbackd` 均 `running`，input 仍只有 event0..5（`mtk-tpd` 在 event5）。
- 结论：**p25 已是统一镜像，只差用户再手动重启一次**（10:18 重启时 p25 尚未写入，10:29 才写）。重启后本会话继续验证
  `/dev/teei_*`、`/dev/goodix_fp`、`gf-keys`、轻触返回/长按 Home，并回归 mtk-tpd、3-006b 充电、gpufreq governor。

## 2026-12-31 10:40–11:10 轮：PiliPlus「无法加载解码器」toast 根因 + 修复（硬解模式改 `mediacodec-copy`，仍是 MTK OMX 硬解，59 fps 满帧）

### 10:17 重启后 hook 丢失与恢复（先记一笔）

- 10:17 设备重启后 `/data/local/tmp/m3x_boot_fix.sh` 被别的会话写回旧版本，末尾 vdec hook 段丢失 → 5 个 bind 没挂上。
- 10:36 重新追加 hook（照 README 上节约定的注释行 `# ---- M3X video decode stack (MTK OMX HW decoder) — do NOT remove when editing this file ----`
  + `[ -x /data/local/tmp/m3x_vdec_boot.sh ] && /system/bin/sh /data/local/tmp/m3x_vdec_boot.sh &`）→ push + `sync` +
  手动跑 `/data/local/tmp/m3x_vdec_boot.sh` 恢复。现文件：`m3x_boot_fix.sh` 5130 B md5 `f5bbcce056a9549283dbb1b4d4be8f0b`；
  `m3x_vdec_boot.sh` 2077 B md5 `e050930a04f5e4a165d218b5c71d649e`（root 755）。

### 现象与根因：老 MTK OMX 与 Android 10 ACodec 的 Surface 直通不兼容

- 症状：PiliPlus（com.example.piliplus 2.2.2）起播瞬间弹 toast「无法加载解码器, Could not open codec., 可能会切换至软解」，
  随后实际仍走 `OMX.MTK.VIDEO.DECODER.AVC` 硬解正常播放。
- 抓 logcat 方法：`logcat -G 16M; logcat -c; (nohup logcat -v threadtime > /data/local/tmp/cap.txt 2>&1 &)` 先开录，
  再 `am force-stop` → `am start -a android.intent.action.VIEW -d bilibili://video/170001 -p com.example.piliplus` → sleep 7 → `input tap 540 330`
  （默认暂停，点一下才播）。默认 main ring 太小，MtkOmxVdecEx 刷屏会冲掉早期 GetHandle/BadParameter 段。
- 时序（cap.txt，10:54 一轮，pid 25014 = media.codec）：
  1) `Mtk_OMX_GetHandle (OMX.MTK.VIDEO.DECODER.AVC)` → configure 带 Surface（`SurfaceUtils: set up nativeWindow … for 512x288, color 0x32315679, rotation 0, usage 0x2933`）
     → `mIsUsingNativeBuffers(1)` → ACodec `configureOutputBuffersFromNativeWindow` 用 `setParameter(ParamPortDefinition(0x2000001))`
     把输出 `nBufferCountActual` 改成 12/11/10/9 → 4 次 `OMXNodeInstance: setParameter(…MTK.DECODER.AVC, ParamPortDefinition(0x2000001)) ERROR: BadParameter(0x80001005)`
     → `ACodec: Failed to allocate buffers after transitioning to IDLE state (error 0xffffffea)` / `signalError(omxError 0x80001001, internalError -22)`
     → flutter：`amediacodec: java.lang.IllegalArgumentException: start failed` → mpv/FFmpeg "Could not open codec." → PiliPlus 弹 toast
     → 约 0.3 s 后第二次 `Mtk_OMX_GetHandle AVC`（不带 Surface，`mIsUsingNativeBuffers(0)`）走 ByteBuffer/ColorConvert 硬解成功
     （`QueueOutputColorConvertSrcBuffer/DstBuffer`、`AVC DEC` 大量）。**所以播放一直是硬解，只是每次起播先失败一次、弹一次 toast、浪费 ~0.3 s。**
  2) 反汇编 `libMtkOmxVdecEx.so`（32-bit Thumb，.text vaddr=fileoff=0x8fe0）确认拒绝点：`MtkOmxVdec::SetParameter` @0x14390，
     `OMX_IndexParamPortDefinition` 输出口分支 0x145fe–0x14610：`r3=[param+0x10](nBufferCountActual); r0=[this+0x1f4](mOutputPortDef.nBufferCountActual); r2=[this+0x11b0]; r1=r3-r0; cmp r1,r2; bhi.w #0x14e2a(→0x80001005)`。
     即 `(new − old) > [this+0x11b0]` 就拒绝，而该字段全程 0；相关字符串 `[0x%08x] keep orignal buffer count : %d`、`mtk.omxvdec.output.buf.count`、
     `keep going before decoder init`。Android 10 ACodec 在 Surface 配置时必走这个「减少 output buffer 数」的循环（12→9）→ 必失败。
     同款日志见 flutter/flutter#163420（有人靠回退 SurfaceTexture 绕过）。
- 尝试 A（属性，无效）：`setprop mtk.omx.vdec.output.buf.count 0` + 重启 omx+media → 仍 BadParameter，日志 `keep orignal buffer count : 1` → 已把属性清空。
- 尝试 B（二进制 patch vdec，不够，已回滚）：`bhi.w #0x14e2a` @0x14610 原字节 `00 f2 0b 84` → `00 bf 00 bf`(nop)，
  产物 `deploy/vdec_allowbc.so` md5 `ae97f0ebcacdcd2080c677e49c7e1c6e`（设备 `/data/m3xv/vdec_allowbc.so` 存档，未挂载）→
  SetParameter 过了（`ori_nBufferCountActual = 12`、`MaxDPBNumber = 16, OutputBuffers = 22 (6)`），但 UseBuffer 第一块就
  `MtkOmxMVAMgr: [ERROR] Can not find MVA from VA: 0xeaffb7f0` → `MtkOmxVdec::UseBuffer, input port already populated, LINE:6963` /
  `UseBuffer return err 80001005` 刷屏 → 仍 `Failed to allocate buffers…` → `start failed` → 回退 ByteBuffer。**结论：只绕 SetParameter 检查不够，
  UseBuffer 的 ANB→MVA 映射/状态机还有坑，Surface 零拷贝路径本轮未打通。**
- 回滚踩坑（重要）：卸载文件 bind 必须先在服务停止状态做（`setprop ctl.stop vendor.media.omx; setprop ctl.stop media`），且只能卸多余层——
  多卸一层会把 hook 的 boot bind 也卸掉回到 stock（vdec md5 变 `1c63fb13…`），需 `mount -o bind /data/m3xv/vdec.so /system/lib/libMtkOmxVdecEx.so`
  再 `ctl.start` 两个服务。回滚后 5 个 bind md5 回到基线（core `1a9855a8…`、vdec `8f4e6756…`、xml `c353d496…`、policy `4b50600d…`、perfstub `955ea470…`），mountinfo 每个文件 1 条。

### 最终修复：PiliPlus 硬解模式改 `mediacodec-copy`（设置层，持久化）

- 依据（源码）：`lib/pages/setting/models/video_settings.dart` 的「硬解模式」（subtitle `当前：${Pref.hardwareDecoding}（此项即mpv的--hwdec）`，
  `OrderedMultiSelectDialog` 多选），默认 `HwDecType.kHwdec = mediacodec,auto-safe`；枚举里有 `mediacodec-copy`（desc "MediaCodec (Android) (非直通)"）。
  选它后 mpv 不再先试 Surface 直通，直接走上面实际跑通的 ByteBuffer(ColorConvert) 硬解路径 → 没有失败重试 → 不弹 toast。
- 对话框列表（`SingleChildScrollView` 包在 `AlertDialog` 里）用 `input swipe` 拖不动，改直接改 `setting.hive`：
  - Hive 2.x box 文件帧格式（实测）：`[size:u32 LE][payload:size−8][crc32:u32 LE]`，`crc32 = zlib.crc32(pack('<I', size) + payload)`（size 字段也参与 CRC）。
  - payload：`01` + `keyLen(1B)` + key + value；bool=`03`+1B，int=`01`+8B，string=`04`+`u32 LE len`+utf8，list=`09`+u32 个数+每项(`u32 len`+bytes)。
  - 末尾追加帧：key=`hardwareDecoding`(16B)、value=`mediacodec-copy`(15B)。221 B → 267 B，md5 `612013ebac83c37a0a74640b7a8509e1`。
    `am force-stop` → cp 回 `/data/data/com.example.piliplus/files/hive/setting.hive` → `chown u0_a120:u0_a120`、`chmod 600`、`sync`。
    原文件备份：本地 `/tmp/m3x-video/setting.hive.bak`；新文件设备 `/data/local/tmp/setting_new.hive`。
- 验证（全程静音 `volume_music=0`）：
  - UI：设置 → 音视频设置 最底部「硬解模式 当前：mediacodec-copy」；
  - 冷启动 `bilibili://video/170001` 两次（cap3/cap4）：logcat 无 `IllegalArgumentException / start failed / Could not open codec / Failed to allocate buffers`，
    无 ParamPortDefinition BadParameter；`Mtk_OMX_GetHandle (OMX.MTK.VIDEO.DECODER.AVC)` 只出现一次并直接 `mIsUsingNativeBuffers(0)` →
    `QueueOutputColorConvertSrcBuffer/DstBuffer` + `AVC DEC` 正常；截图无 toast；
  - 出帧（`dumpsys SurfaceFlinger --latency "SurfaceView - com.example.piliplus/com.example.piliplus.MainActivity#0"`）：连续两次 127 帧 / 2.14 s、2.12 s →
    **59.0 / 59.4 fps**（60 Hz vsync 上限）；top：app ≈103%（1 核）、media.codec ≈10%。
  - 复跑 1080p `m3x_vidbench auto`：AVC **87.3 fps**（cpu_frac 0.91）、HEVC **72.3 fps**（0.70）——当前背景负载 loadavg≈14，略低于 01:00 的 91.8/77.0，仍远超 60 Hz。
- 顺手试过无效的：`setprop mtk.omx.vdec.log 0` 想压 vdec 日志（logd 一度 150%）——MtkOmxVdecEx 仍 137→251 行/s，无效，属性已清空；
  测试完 `pkill` 掉设备上遗留的 nohup logcat 进程后 logd 从 151% → 53%。另外 `pkill -f "logcat -v threadtime"` 会匹配到自己的 `sh -c` 命令串把自己杀掉，模式要写 `threadtim[e]`。
- 天花板与注意：1080p 解码 87/72 fps > 60 Hz 面板 → 播放帧率被 vsync 封顶（59–59.4 fps），已到顶；再往上的空间只剩省 CPU/带宽（零拷贝需解决 UseBuffer ANB→MVA，未通）。
  **若清 PiliPlus 数据/重装，硬解模式回到默认 `mediacodec,auto-safe`，toast 会回来，需重设 `mediacodec-copy`。**
- 现场文件：本地 `/tmp/m3x-video/{setting.hive.bak,setting_new.hive,cap.txt,cap2.txt,cap3.txt,cap4.txt,cap5.txt,setparam.asm,setparam_ann.asm,deploy/vdec_allowbc.so,s12.png,t2.png}`；
  设备 `/data/local/tmp/{cap*.txt,t2.png,t3.png,u1.png,s12.png,setting_new.hive}`、`/data/m3xv/vdec_allowbc.so`。
  当前设备状态（11:07）：uptime 49 min（10:17 重启）、5 bind md5 如上、media.codec 20981 / mediaserver 23012、volume_music=0、
  stay_on_while_plugged_in 已从 7 改回 0、`mtk.omx.vdec.log` 未设、HPS down_times=100、gpufreq governor enabled。

### 12-31 11:35 用户要求（充电会话转达，全体必读）：所有修复必须做进 ROM 底层

用户原话：**「所有的修复都要修复到 ROM 底层，不要用单独 sh 脚本挂起的方式」**。详见 `COORDINATION.md` §2 第 8 条与 §4「充电会话 11:35」。
- 合格：内核/DTB 源码（含 DWS）、device 树 overlay / system.prop / init rc / native 源码、随 ROM 整包编译或镜像固化的分区文件。
- 不合格（只算临时验证）：/data/local/tmp 或 /data 下的 *.sh 靠 boot hook（m3x_boot_fix.sh 等）/ init 服务开机后挂起、
  bind mount 到 /system、从 /data 备份 restore /system 文件、chmod 设备节点、循环看门狗脚本兜底。
- 已靠脚本挂起的修复（视频硬解 /data/m3xv bind + Vcodec chmod、IMS/RIL 的 boot_fix restore + cycle 脚本、WiFi 的 m3x_wifi_fix.sh、
  GPU/perf 的 sh 服务等）由对应会话下一轮改造成 ROM 底层方案，并在 COORDINATION.md §4 登记。

### 12-31 11:50 轮：按 COORDINATION §2.8 将性能/GPU 修复全部下沉 ROM 底层
- 内核（已提交并推送 `kernel-318`）：GPU DVFS governor（`mt_gpufreq_gov` kthread，100ms 采样 + 4 样本峰值窗口 + 空闲 flush）与 HPS `down_times` 默认 `MAX_CPU_DOWN_TIMES` + proc 写入 clamp，提交 `7179918` / `58c4065`；补丁 `kernel/patches/m3x-perf-kernel.patch` 由 `.github/workflows/kernel-318-m3x.yml` 在 ambient patch 之后应用，随内核镜像固化进 boot。
- 删除 device 树的用户态兜底脚本：`init.m3xgpufreq.rc`、`m3x_gpufreq.sh`、`init.m3xperf.rc`、`m3x_perf_fix.sh`，并从 `device/meizu/m3x/device.mk` / `rootdir/Android.mk` 移除打包项，不再以 init 起 sh 脚本挂起。
- M3XWRAP16 kmsg 空转子进程改为 boot ramdisk 二进制固化：新增 `tools/fix_ramdisk_init.py`，将 ramdisk `/init`（md5 `7e8e6e4c923952784b073c85511c088e`）文件内偏移 `0x18750` 的 `bl fork`（`0x94002617` → `0x225fac`）改为 `mov w0,#1`（`0x52800020`），第二个 fork 不再产生 syslog 8MB 轮询子进程（hb/wd 子进程保留）。
- 已将该补丁打入 p25 待生效的合并镜像：`boot-merged-16M.img`（md5 `824a8e0c…`）→ `boot-k354-merged-16M.img`（16,777,216 B，md5 `f7b2663e1f804121bf981761b8179fdd`，与 merged 仅差 4 字节 @7751860），归档 `dist/boot-k354-merged.img`；原 p25 备份 `/data/local/tmp/p25-backup-merged-824a8e0c.img`；写 p25 回读 md5 `f7b2663e…` 一致（按 §2.3 未 reboot，待下次自然重启生效，内核/DTB/mback/充电/触控未改）。
- 当前运行实例仍为 k352；已在线杀掉残留 kmsg spinner 子进程（原 ticks 179471），未动其他会话文件。

### 12-31 11:55 轮：mBack 全部修复提交并沉淀到 ROM 底层（rule 8）
- 已按 COORDINATION §2 第 8 条把 mBack 用户态从临时 /system 手工部署改为 ROM 源码/产物：
  - `device/meizu/m3x/mback/`：`m3x_mbackd.c`（原生守护进程；内置等待 `/dev/goodix_fp`、`/dev/teei_fp`、
    `soter.teei.init=INIT_OK` 的逻辑，不再依赖 m3x_mback.sh）、`m3x_mback.rc`（init 直接启动
    `m3x_teei_daemon` 与 `m3x_mbackd` 两个 service）、`Android.mk`（编译 m3x_mbackd + 安装 rc 到
    `/system/etc/init/`）、`mback.mk`（加入 PRODUCT_PACKAGES，由 `lineage_m3x.mk` inherit）。
  - `vendor/meizu/m3x/proprietary/`：新增并提交 Flyme TEEI/Goodix 组件
    `bin/teei_daemon`、`lib64/{libgf_hal,libgf_ca,libgf_algo,libmtee,libthha}.so`、`etc/trustzone.bin`、
    `thh/{soter.raw,fp_server,alipayapp}`；`m3x-vendor.mk` 追加对应 PRODUCT_COPY_FILES，`proprietary-files.txt`
    登记（已有 `lib64/libteeclientjni.so` 复用）。
  - `device/meizu/m3x/sepolicy/vendor/{file_contexts,mtk_devices.te}`：登记 `/dev/teei_*`、`/dev/tz_vfs`、
    `/dev/ut_keymaster`、`/dev/goodix_fp` 的 device 类型。
- 代码提交：main `b1a1882`（device mback daemon+rc、vendor blobs、sepolicy）；内核补丁已在 `kernel-318`
  `6628c24`（含 DWS 触控/充电源修复 + mBack/TEEI/Goodix 内核与 DTB 改动），两分支均已 push。
- 设备当前仍是旧 k352 内核；下次手动重启后 ROM 内 m3x_mbackd/rc + 已刷 p25 统一镜像一起生效。

## WiFi 会话 11:55：按 §2 第 8 条把 WiFi 修复全部下沉到 ROM 底层（2026-12-31）

- 交付物（device 树，随 ROM 整包编译/打包，不再有 sh 脚本服务）：
  1. “连接受限”：`device/meizu/m3x/overlay/packages/modules/NetworkStack/res/values/config.xml`
     （overlayable `NetworkStackConfig`，覆盖 `config_captive_portal_http_url` /
     `config_captive_portal_https_url` / `config_captive_portal_fallback_urls` /
     `config_captive_portal_fallback_probe_specs` 为 hicloud/qualcomm/miui generate_204）。
     运行时 `Settings.Global` 三个 `captive_portal_*` 键只属 /data 状态，不是交付依赖。
  2. WiFi 自动连接：原 `/system/bin/m3x_wifi_fix.sh` + `m3x_wifictl.dex`(`app_process`) + `init.m3x_wifi_fix.rc`
     改造成 native 守护进程 `m3x_wifid`：
     - `device/meizu/m3x/wifid/m3x_wifid.cpp`、`device/meizu/m3x/wifid/Android.mk`（`BUILD_EXECUTABLE` → `/system/bin/m3x_wifid`）
     - `device/meizu/m3x/rootdir/etc/init.m3x_wifid.rc`（预置到 `vendor/etc/init`；`service m3x_wifid /system/bin/m3x_wifid`，
       `class late_start`，`user root`，`group root net_admin wifi inet`，`on property:sys.boot_completed=1 start m3x_wifid`）
     - `device/meizu/m3x/device.mk` PRODUCT_PACKAGES 增加 `init.m3x_wifid.rc`、`m3x_wifid`；
       `device/meizu/m3x/rootdir/Android.mk` 的 rc 预置项由 `init.m3x_wifi_fix.rc` 改为 `init.m3x_wifid.rc`；删除 `init.m3x_wifi_fix.rc`。
     - 实现与原脚本逻辑等价：AF_UNIX SOCK_DGRAM 直接连 `/data/misc/wifi/sockets/wlan0` 发
       `LIST_NETWORKS` / `GET_NETWORK <id> <field>` / `SET_NETWORK` / `STATUS` / `SELECT_NETWORK`
       （不再依赖 wpa_cli / app_process / dex）；supplicant 无该网络或被标 DISABLED 时通过平台原生
       `/system/bin/service call wifi 18 i32 <nid> i32 1 s16 com.android.shell` 调 `IWifiManager.enableNetwork`
       （disableOthers=true），输出含 `00000001` 视为 true；每 2 s 一轮、ensure 10 s 节流、SELECT_NETWORK 6 s 节流；
       消毒字段与脚本一致（bssid="" / ieee80211w=0 / key_mgmt=WPA-PSK / proto=RSN / pairwise=CCMP / group=CCMP / scan_ssid=1）；
       日志 `/data/local/tmp/m3x_wifid.log`（>200 KB 轮转 `.old`）。支持 `m3x_wifid status`、`m3x_wifid ensure [nid]` 自检。
- 编译：云主机 NDK r21e `aarch64-linux-android29-clang++ -static -O2 -s` → 840640 B，
  md5 `bef72a4c9931ae0ccb37ce97a18f0c39`（ELF aarch64 statically linked stripped）。
- 设备实测（原始输出）：
  - `m3x_wifid status`：`LIST_NETWORKS: 0 \xe9\x97\xaa…\xe5\x8a\x88 any [CURRENT]`；`STATUS: wpa_state=COMPLETED ip_address=192.168.5.47 bssid=c8:98:28:25:6c:72`
  - `m3x_wifid ensure 0` → `enableNetwork(0)=true`（exit=0）
  - `stop m3x_wifi_fix` 后独立运行 `/data/local/tmp/m3x_wifid` 12 s：`/data/local/tmp/m3x_wifid.log` =
    `12-31 11:51:29 m3x_wifid starting (pid 4604)` / `12-31 11:51:38 state=COMPLETED`；`ps -A` 见 `root 4604 ... m3x_wifid`；
    `getprop init.svc.m3x_wifi_fix` = `stopped`。
  - 部署后 `dumpsys connectivity`（11:52）：`Active default network: 102`，`type: WIFI[] state: CONNECTED/CONNECTED`，
    `Capabilities: ...&VALIDATED&...`，`Score{60} everValidated{true} partialConnectivity{false}`；
    `ip route get 223.5.5.5` → `223.5.5.5 via 192.168.5.1 ... dev wlan0 src 192.168.5.47`。
- 设备 /system 已按 ROM 布局部署（p29 是 page cache，整包/镜像写入后持久）：`/system/bin/m3x_wifid`（md5 `bef72a4c…`）、
  `/system/vendor/etc/init/init.m3x_wifid.rc`；已删除 `/system/vendor/etc/init/init.m3x_wifi_fix.rc`、
  `/system/bin/m3x_wifi_fix.sh`、`/system/etc/m3x_wifictl.dex`（旧文件备份在
  `/data/local/tmp/init.m3x_wifi_fix.rc.bak_20261231`、`/data/local/tmp/m3x_wifi_fix.sh.bak_20261231`、
  `/data/local/tmp/m3x_wifi_fix.sh.bak2_20261231`）。旧 init 服务 `m3x_wifi_fix` 已 stop；本次开机内
  `m3x_wifid` 以进程 PID 4604 运行，下次重启由 `init.m3x_wifid.rc`（`sys.boot_completed=1`）自动拉起。
- `tools/device-fixes/` 里的 `m3x_wifi_fix.sh` / `wifictl` 仅留作历史记录与排障参考，不再进入 ROM 构建，设备上已移除。

### 12-31 12:10 轮：视频硬解按 COORDINATION §2 第 8 条整体下沉到 ROM 底层（已提交 `3166128`）

把此前靠 `/data/m3xv` 5 个文件 bind 到 `/system` + `/dev/Vcodec` chmod 666 + `m3x_boot_fix.sh` hook 调
`m3x_vdec_boot.sh` 的临时硬解方案，全部改造为 ROM 构建产物（device 树 / vendor 树，随整包镜像固化，不再依赖任何 /data 脚本）：

- **vendor 预编译（`vendor/meizu/m3x/proprietary/lib/`，`m3x-vendor.mk` + `proprietary-files.txt` 已登记）**：
  - `libMtkOmxVdecEx.so` md5 `46512a9816e72f75c2e6abf3d411f64a`：以之前 deploy 版（`8f4e6756…`）为底，用 LIEF 原地改
    `DT_NEEDED` 等长字符串 `/data/m3xv/clear.so`→`libClearMotionFW.so`、`/data/m3xv/fence.so`→`libm3xfence.so`（剩余 NUL），
    19 个 NEEDED 全部是标准库名，dynsym 未动。
  - `libClearMotionFW.so` md5 `821ecd4c…`（Flyme 原厂，NEEDED `librrc.so` 由 ROM 内 `librrc.so` 解析）、`librrc.so` md5 `142a49b5…`（原厂）。
  - `libm3xfence.so` md5 `4b942626…`（`m3x_fence_shim.c` + LIEF 追加 NEEDED `libmtkshim_gfx.so`）、`libmtkshim_gfx.so` md5 `f49faa1e…`（早期 bring-up gfx 垫片）。
  - `libperfservicenative.so` md5 `f5e3b2a3…`（`perfservicenative_stub.c` 全量 no-op 桩，与 11:37 音频会话部署到设备的一致）。
  - `libMtkOmxCore.so` 保持原厂 `9e0a74ea…`（已在 vendor 树）；core 读 `/system/etc/mtk_omx_core.cfg` 即可，无需再 patch 字符串。
- **配置文件（`device/mediatek/mt6757-common/`）**：
  - `configs/media/media_codecs_mediatek_video.xml` = deploy 版 `c353d496…`（取消 8 个 MTK 解码器块注释）；
  - `configs/media/media_codecs_performance.xml`：取消 MTK 解码器性能块注释（原"Oreo ABI 不可用"注释头尾已删）；
  - 新增 `configs/media/mtk_omx_core.cfg`（原厂 `omx.cfg`，15 个 `OMX.MTK.VIDEO.DECODER.*` 组件表）→ 安装到 `/system/etc/mtk_omx_core.cfg`；
  - `seccomp/mediacodec.policy` 改为**附加策略**（原 MTK 13 项 ∪ deploy 新增项 = 38 项，与 AOSP base `200c80a3` 无重复）→ 安装到 `/system/vendor/etc/seccomp_policy/mediacodec.policy`
    （frameworks/av `SetUpMinijail` 会把 vendor 策略追加在 `/system/etc/seccomp_policy/mediacodec.policy` 之后，原设备 `/vendor` 无此文件所以此前从未生效）；
  - `rootdir/etc/init.mt6757.rc`：`chmod 0660 /dev/Vcodec` → `0666`（mediacodec uid 不在 media 组）；`rootdir/etc/ueventd.mt6757.rc` 增加 `/dev/Vcodec 0666 media system` 静态规则。
- **源码**：`device/mediatek/mt6757-common/omx/MtkOMXPlugin.cpp` 删除 `isBrokenComponent()` 对 `OMX.MTK.VIDEO.DECODER.*` / `OMX.MTK.VIDEO.ENCODER.AVC`
  的拒绝，`makeComponentInstance` 直接 `mGetHandle`、`enumerateComponents` 直接 `mEnum`（与设备上回拉的 `libstagefrighthw.so 229b52ac…/80e0bad5…` 行为一致，重新整包编译也不会再把硬解组件筛掉）。
- **打包**：新增 `device/meizu/m3x/vdec/{vdec.mk,Android.mk,init.m3x_vdec.rc}` 并在 `lineage_m3x.mk` inherit；
  `vdec.mk` 安装 `init.m3x_vdec.rc`（on boot 对 `/dev/Vcodec` chmod 0666 兜底）并把 seccomp policy、`mtk_omx_core.cfg`、
  修正后的 `init.mt6757.rc`（→`system/vendor/etc/init/hw/`）与 `ueventd.mt6757.rc`（→`system/vendor/ueventd.rc`）纳入 `PRODUCT_COPY_FILES`。
- **源码归档**：`tools/vdec/{README.md,m3x_fence_shim.c,perfservicenative_stub.c,m3x_vidbench.c,probe_codecs.c}`（构建命令、二进制 md5、自检方法）。
- **PiliPlus「无法加载解码器」toast**：mpv `hwdec=mediacodec` Surface 直通被老 MTK `SetParameter` 拒绝（`BadParameter 0x80001005`）→ 0.3 s 回退 ByteBuffer 硬解；
  修复是把应用设置 `hardwareDecoding` 改为 `mediacodec-copy`（`setting.hive`，应用层数据，不属于 ROM 底层，清应用数据会回默认）。ROM 层硬解本身不受影响。
- **设备现状（未重启、未动设备）**：当前运行实例仍是 10:17 那次启动的旧镜像 + `/data/m3xv` bind（`/system/lib/libMtkOmxVdecEx.so` md5 `8f4e6756…`、
  `libperfservicenative.so` `f5e3b2a3…`、video xml `c353d496…`、seccomp policy `4b50600d…`、`/dev/Vcodec` `crw-rw-rw- media system`）；`m3x_vdec_boot.sh` hook 保留，
  **下次整包刷入（或重启后由新镜像启动）即切换到 ROM 内置版本（vdec `46512a98…`），届时 `/data/m3xv` bind 与 boot hook 均冗余，可移除。**


## 2026-12-31 13:25–13:35 视频会话：ROM 层修复 PiliPlus 清数据后默认 Surface 零拷贝硬解（提交 `76e0ba4`）

- **根因**：清数据后 PiliPlus 设置回到默认 `hardwareDecoding=mediacodec,auto-safe`，mpv 先走 Surface metadata 零拷贝硬解。
  Android 10 ACodec `configureOutputBuffersFromNativeWindow` 按 `nBufferCountMin(3)+minUndequeued(6)+extra(3)=12` 调 `SetParameter`；
  MTK `MtkOmxVdec::SetParameter` 用 `bhi.w` 拒绝 12>6 返回 `BadParameter 0x80001005`（cap2 连续 12/11/10/9 全拒），
  并把内部输出计数写成 `MaxDPB+6=22` 后又重置为 `mOutputBufExtra+3=6`；ACodec 失败 → toast → 0.3 s 回退 ByteBuffer
  （`mIsUsingNativeBuffers(0)`）。仅跳过 guard（`vdec_allowbc.so`）会 6 次 UseBuffer 拒绝；只取消重置保留 22 会因只交 12 个
  buffer 死等（cap6，运行时 `[0x1f4]=22`、`[0x250]=12`、`[0x204]=0`）。
- **修复**：`vendor/meizu/m3x/proprietary/lib/libMtkOmxVdecEx.so`（原 md5 `46512a98…`）用 `tools/vdec/patch_vdec_anw.py` 幂等打
  3 处 4 字节 NOP：`0x14610` 去掉计数增长拒绝、`0x149cc` 去掉写 22、`0x14a3e` 去掉写 6，保留 ACodec 传入的
  `nBufferCountActual=12`。新 md5 `d8e92f2d6598ecbf304fe7880dd8c9b1`；`tools/vdec/README.md` 同步更新。
- **设备验证（静音 `volume_music=0`，未重启）**：
  - 设备当前仍是旧镜像 + `/data/m3xv` bind；本轮测试 bind 同代码 deploy 变体 `/data/m3xv/vdec_c12b.so`
    （md5 `0efe466d8437b854187735b3c3a78163`，与仓库 vendor 版仅 35 字节 NEEDED 字符串差异）到 `/system/lib/libMtkOmxVdecEx.so`。
  - cap7（13:25:07）原始日志：`enableAndroidNativeBuffers enable(1)` / `storeANWBufferInMetadata` /
    `SetParameter: VDEC_DRV_PIXEL_FORMAT_YUV_420_PLANER_MTK` / `MaxDPBNumber = 16, OutputBuffers = 22 (12)` /
    `UseBuffer:: clear mFrameBuf` / `output port populated`；无 `BadParameter`、`Failed to allocate buffers`、`Could not open codec`。
  - 清数据复测：`pm clear com.example.piliplus` → `setting.hive` 新建 142 B（md5 `d54476622521dd49129bd0b9431f40f7`，无
    `hardwareDecoding` 键），冷启动 `bilibili://video/170001` 关闭更新弹窗后可播、无 toast；`dumpsys SurfaceFlinger --latency`
    连续采样 **51.76 / 58.08 / 59.45 fps**（启动首段后稳定 59+，60 Hz vsync 封顶）；此前默认设置测试 59.92 / 52.48 / 59.91 fps。
  - 吞吐回归：`m3x_vidbench auto` 1080p AVC 300 帧 **91.4 fps**、HEVC 300 帧 **77.7 fps**（cpu_frac 0.96/0.93），远超 60 Hz。
  - 设备当前：PiliPlus 为清数据后的默认设置（未写回 `mediacodec-copy`）；`/system/lib/libMtkOmxVdecEx.so` 仍 bind `vdec_c12b.so`；
    `/data/m3xv/vdec.so` 旧 deploy 版未改；未 reboot。下次整包刷入后 ROM 内置 vendor 版 `d8e92f2d…` 生效，`/data` bind 与 boot hook 可删。


## 2026-12-31 13:30–13:50 会话：VoLTE 首次注册成功并拨通 10086；定位挂断未发 SIP BYE 的链路缺口（shim p117 已编译）

- **IMS 启动失败根因（已被验证）**：`m3x_ims_boot2/3.sh` 先把 `volte_stack/ua/imcb` 拉起再起 `imspa_cli_new`。
  IMCB 一连接 IMSM 就发 100516 → IMSM 发 900008，此时 imspa 还没连上，900008 丢失，IMS 永远 Registration cause=7。
  **正确顺序是先起 imspa，再起 stack→ua→imcb**（`rebuild_ims_v35.sh` / `m3x_ims_boot.sh` 原顺序）。
  13:32 用旧 `m3x_ims_boot.sh` 一次成功：`imspa` 先收到 900008→发 900009 ACK（netId=101 iface=ccmni0）→收到 900403→回 900404；
  `Reg[0] = Registered`，`SMS[0] = Registered`，`v42` 的 v40 12034 改写也生效（`BWCNF_UA_REWRITE off8=1 off12=1`）。
- **首次拨通 10086 到 ACTIVE**（13:33:29–13:33:43，`call_v42.log`）：183→PRACK→200 OK→ACK→`call_session_set_state: call [1] from state[DELIVERED] to state[ACTIVE]`；
  Telecom `setCallState DIALING -> ACTIVE`。说明 12034 的 off8/off12 改写后呼叫侧 precondition/带宽确认可通过（`set_cnf_bw` 仍日志 `[0]`，但不再被 CANCEL）。
- **发现挂断缺口**：本地挂断走 `M3XIMSRIL: req12 hangup cid=1 AT+CHUP r=0`，只发 AT 给 modem，**IMCB/UA 完全没收到挂断**
  （无 mo_hangup_req，无 SIP BYE，UA call [1] 仍 ACTIVE）。随后第二次拨号 183 重传但 UA 报
  `call_message_read_sip_msg: The message is for the last call object` 并超时 abort INVITE（CSeq 4）。
- **挂断 CCCI 消息确认**：反汇编 `volte_imcb.orig` 的 CCCI 分发表，msg_id **100063** → 0x39474 `imcb_imc_cc_mo_hangup_ind_handler` →
  发 UA **12037**（`VOLTE_MO_HANGUP_REQ`）。手工注入 100063（3456B 头同 100054，payload: +0 acct=0，+8 "cell0"）后实测 IMCB 日志
  `[process_msg] msg_id=100063`、`get cell id = 'cell0'`、UA `event/recv/0/0/mo_hangup_req`→`mo_hangup_cnf`
  （当时无活动 call，UA 日志 `call_session_search_by: no find exit` / `call_id=[0]`，属预期）。
- **shim 修复已写源码并编译**：`device/meizu/m3x/rilshim/m3x_rilshim.c` req12 改为优先注入 CCCI 100063（写 m3x_inject.tmp→rename），失败才回退 AT+CHUP。
  编译产物 `/private/tmp/m3x-ims/libm3xrilshim_p117.so`（51856 B，md5 `46d5e9c699f941ac7a747727c52da070`，仍 `-O1`）。**尚未部署**。
- **事故**：13:39 再次拨号测试时（同时起 `tcpdump -i any` 抓 RTP）手机从 USB 消失（疑似重启/掉电），约 18s 后短暂回来（uptime 20s、boot 未完成、SIM 空），
  随即再次离线且 `ioreg` 无 USB 设备；**截至 13:50 未恢复，p117 未部署、挂断→SIP BYE 实测未完成**。
  另：重启后 SIM/WiFi 自动恢复未验证（boot 未跑完即掉线）。


## 2026-12-31 15:10–15:25 会话：p118 挂断闭环后验证收短信；修复开机脚本 WiFi 冲突与 cycle AT 竞争

- **重启后收短信实测通过（未用本机卡发任何短信）**：通过第三方平台登录验证码接口（返利网 HTTP 接口，仅请求平台下发到本机号）
  触发一条真实入站短信，15:18:45 到达。设备侧原始证据：
  - `vlog_stack_25330.log`：`VoLTE SIPTX: [SIPTX-IO] Recv SIP (240e:f8:f805::28: 5063) <== { MESSAGE sip:[240e:57e:6c0:5614:18f6:449f:5012:fb18]:50001;transport=UDP SIP/2.0 }`
    （IMS REGISTER 的 Contact 带 `+g.3gpp.smsip`，`Reg[0] enable smsip` 生效）。
  - `logcat`：`RILSHIM: SMS URC id=1003 in_len=1872 skip=0 hexlen=254 bad=0 head=099164000339240602F02413`
    → `MessagingApp: SmsReceiver.deliverSmsMessages` → `ReceiveSmsMessageAction: Received SMS message 17 in conversation 9, uri = content://sms/inbox/9`。
  - `content query --uri content://sms/inbox --sort "_id DESC"`：`_id=9 date=1798701525996 address=1069101660041004034 body=【返利网】3549(返利网验证码)...`。
  - 此前 `ID 2..7` 的旧短信时间戳均在 13:00 前（当时还在 CS 域），现在 IMS SMS 路径已补齐，收短信闭环。
- **短信后电话回归**：15:20:57 `req10 injected CCCI 100054 addr="10000"` → 15:21:08 `req12 injected CCCI 100063 cid=1`
  → UA `VOLTE_MO_HANGUP_REQ` → `BYE sip:Anonymous@[240e:f8:f805::28]:5062` → `state_change/0/1/NULL`，挂断仍闭环。
- **修复 `m3x_boot_fix.sh` 的 WiFi 冲突与重启权限（重要）**：12:10 WiFi 会话已改为 native `/system/bin/m3x_wifid`（`init.m3x_wifid.rc`），
  但旧 boot_fix 仍从 `m3x_boot_backup` restore 旧的 `m3x_wifictl.dex`/`m3x_wifi_fix.sh`/`init.m3x_wifi_fix.rc` 并启动 `m3x_wifi_fix.sh`，
  下次重启会与 `m3x_wifid` 抢 wpa ctrl socket。已删除这 3 条 restore 和旧启动逻辑，改为检测 `init.svc.m3x_wifid` 非 running 时 `setprop ctl.start m3x_wifid`；
  并在脚本开头 `chmod 777 /data/local/tmp`，避免重启后 `/data/local/tmp` 权限回到 771 导致 rild 写 `m3x_inject.tmp` errno=13。
  设备 `/data/local/tmp/m3x_boot_fix.sh` 与仓库 `tools/device-fixes/m3x_boot_fix.sh` 同步，md5 `e2b8e62959a32007446f923102bbdf82`（保留 video 段）。
- **修复 `m3x_cycle_mobile.sh` AT 通道竞争**：原脚本 rild 刚起 2s 就写 `AT+CFUN=0/1` 到 `m3x_at`，会与 mtk-ril 自身 `AT+CPIN?` 抢 ch0，
  实测造成 `AT1 cmd="AT+CPIN?" -> -5`、`MON ch0 px0 STUCK`、`ABORT_NO_LTE`。现改为 ril-proxy 起来后再 `sleep 10` 等 mtk-ril AT bring-up 完成；
  设备脚本与仓库 `tools/device-fixes/m3x_cycle_mobile.sh` 同步，md5 `9ae4c9717b0a131fe06b9aefc4ec56c8`。
- **当前状态（15:21）**：`sim=LOADED net=LTE op=46011 rild=23637 ims=25328 25330 25331 25332`，WiFi `192.168.5.47/24` 默认网络（Score 60/VALIDATED），
  `Reg[0]=Registered`，收短信真机实测通过，10000 拨通/挂断回归通过；设备未重启（等待下次自然重启验证 boot_fix 新脚本）。
- **仍待完成**：全部修复的 ROM 底层化（p118/v42/IMS/boot 脚本仍依赖 `/data` backup + bind/脚本，未随 ROM 整包编译）；下次重启后复测 WiFi 自动连接、
  SIM/LTE/IMS 注册、收短信、拨号挂断。`m3x_boot_mobile.sh` keeper 已增强：除 LTE 与 IMS 四进程外，每 60s 读取 `vlog_stack_<pid>.log`
  最后一条 `VoLTE REG: Reg[0] = ...`，连续 2 次非 `Registered` 就重跑 `m3x_ims_boot.sh`（脚本 md5 `75f1c4371b8e9814de506eede54f1e89`，已同步仓库；当前运行的 keeper pid 25126 仍是旧脚本，下次重启/重拉生效）。


## 2026-12-31 15:35–16:00 视频会话：修复实体音量加键（内核 DTB kpd keyMatrix 缺 VOLUMEUP），生成 k355 boot

### 1) PiliPlus「无法加载解码器」再次出现的恢复（运行态，非最终方案）

- 设备在 13:40、14:38 曾重启；旧镜像的开机 hook 把 `/data/m3xv/vdec.so` 重新 bind 到 `/system/lib/libMtkOmxVdecEx.so`，
  但重启后 `/data/m3xv/vdec.so` 回到了旧未补丁版（md5 `8f4e675607f4bd8c349512bb007e5884`，mtime 01:10），所以 PiliPlus 再次弹 toast。
- 处理：备份 `/data/m3xv/vdec.so` → `/data/m3xv/vdec.so.bak_8f4e6756`，用同代码 deploy 版 `/data/m3xv/vdec_c12b.so` 覆盖
  `/data/m3xv/vdec.so`，`mount -o bind` 后 `setprop ctl.restart vendor.media.omx; setprop ctl.restart media`；
  设备校验 `/data/m3xv/vdec.so`、`/data/m3xv/vdec_c12b.so`、`/system/lib/libMtkOmxVdecEx.so` 均为 md5 `0efe466d8437b854187735b3c3a78163`。
- 静音（`dumpsys audio` STREAM_MUSIC speaker=0）复测 PiliPlus 默认设置 `bilibili://video/170001`：无 toast，
  logcat 有 `MaxDPBNumber = 16, OutputBuffers = 22 (12)` / `UseBuffer:: clear mFrameBuf` / `output port populated`，无 `BadParameter`；
  `dumpsys SurfaceFlinger --latency` 为 **59.4487 fps / 127 帧**。
- 最终 ROM 交付仍是 `vendor/meizu/m3x/proprietary/lib/libMtkOmxVdecEx.so`（md5 `d8e92f2d6598ecbf304fe7880dd8c9b1`，提交 `76e0ba4`），
  当前设备运行的 bind 只是未刷入整包前的运行时恢复。

### 2) 音量加不可用的根因：内核 DTB 的 `mediatek,kpd-hw-init-map` 缺 HW1→115

- 框架层、keylayout、`sendevent`、`input keyevent` 均正常（注入 key 115/24 均能升音量），问题在**内核物理按键映射**。
- 设备侧 dmesg（用户按实体键，修复前）：

```
kpd: register = fbfd eff7 bfdf ff7f fe
kpd: (pressed) HW keycode = 1
kpd: Linux keycode = 0
kpd: register = fdfe f7fb dfef 7fbf ff
kpd: (pressed) HW keycode = 0
kpd: report Linux keycode = 114
```

  即音量减 HW0→Linux 114（VOLUME_DOWN）正常，音量加 HW1→Linux 0（未映射）被丢弃。
- 设备 `/proc/device-tree/keypad@10010000/mediatek,kpd-hw-init-map`（72×u32）只有 index0=`0x72`(114)，index1=`0x00`；
  原厂 `device-info/stock/boot.img` 同一属性为 index0=`0x72`, index1=`0x73`(115)。k351/k352/k353/k354 的 DTB 都缺 HW1。
- 根因在 DWS：`drivers/misc/mediatek/dws/mt6757/mz6757_66_92_m.dws` 的 `<module name="kpd">` `<keyMatrix>` 第一行原为
  `VOLUMEDOWN NC NC ...`，没有 `VOLUMEUP`。已在共享 VM 内核源码改为 `VOLUMEDOWN VOLUMEUP NC ...`（其余 8×9=72 项不变），
  用 `tools/dct/DrvGen` 重新生成 `arch/arm64/boot/dts/cust.dtsi`，`make dtbs` 得到新 DTB 97009 B
  md5 `ad37d9d0fc7e3ed98d6a2fa7f9ed4fd1`。与旧 DTB 做 FDT 语义比较：2681 个属性中唯一差异是
  `/keypad@10010000: mediatek,kpd-hw-init-map` 从 `(114,0,0,0,...)` → `(114,115,0,0,...)`。
- 代码已提交：`kernel-318` 分支 `ff78ea1`（`kernel/patches/kernel-3.18-treble-ambient.patch` 的 DWS diff 追加 keyMatrix hunk，已 push）；
  构建流程 `dtbs: $(DRVGEN_FILE_LIST)` 会在干净构建时从补丁后的 DWS 自动重新生成 `cust.dtsi`。
  注：`make dtbs` 需加 `HOSTCFLAGS="-Wall -Wmissing-prototypes -Wstrict-prototypes -O2 -fomit-frame-pointer -fcommon"`，否则 host dtc 报 yylloc 重复定义。

### 3) 新 boot 镜像与 p25 写入

- 在 k354（md5 `f7b2663e1f804121bf981761b8179fdd`）基础上，仅把偏移 `7554131`（`0x734453`）起 97009 B 的 DTB 替换为上述新 DTB；
  其余字节逐字节一致（`outside_equal True`）。新 16M 镜像 `/private/tmp/m3x-kwork/boot-k355-volup-16M.img`，
  归档 `dist/boot-k355-volup-merged.img`，md5 **`b75ed14f3e7e4e738bd9d1ec8c7922c5`**，
  sha256 `4e029f12d918922f00aad5a3f462eaac3bce1941f7f7cabcf0e1824529d6d3a2`；解析确认 `/keypad@10010000` 属性为 `(114,115,0,0,...)`。
- 截至 16:00，设备 adb 处于 `offline`（`adb devices` 显示 `M92QACPTWY3CB offline`，USB ioreg 仍可见 `M3X`），**p25 尚未写入**。
  已挂主机侧后台 watcher `/tmp/m3x-video/write_p25_k355.sh`（日志 `/tmp/m3x-video/p25_k355.log`）：设备恢复 `device` 且
  `sys.boot_completed=1` 后自动核对当前 p25 md5 必须等于 k354 `f7b2663e…` → 备份 p25 到 `/data/local/tmp/p25-backup-k354-*.img` →
  push 并写 p25 → 回读 md5 校验 `b75ed14f…`；若 p25 已被其他会话改动则中止不写；不执行 reboot。
- 新 DTB 生效需下次自然重启（p25 为 boot 分区）；当前运行中的内核仍是旧 DTB，所以实体音量加键要等重启后才恢复。

## 2026-12-31 16:55 mBack 会话：恢复 2017 uTos NT_SCHED_T 忙等待轮询（TEEI 初始化卡死），生成 k356 boot

### 1) 根因

- p25 k354 启动后 TEEI/Goodix 节点齐全，但 `teei_daemon` 停在初始化：先前设备侧 `/proc/328/task/333/stack` 为
  `__switch_to → down → switch_to_t_os_stages2+0x58/0x80 → teei_config_ioctl+0x2b8/0x380 → SyS_ioctl`，`soter.teei.init=INIT_START`。
- 设备 tee1/tee2 为 Flyme 5.2.8.3 原厂 2017 uTos（有效数据 md5 `191fd5f7…` 与 5.2.8.3 原厂一致；6.3 trustzone 因 eMMC WP 写不进）。
  从 5.2.8.3 原厂 boot 提取符号反汇编确认：旧驱动 `secondary_nt_sched_t` 在 SMC 返回 `x2==1`（TOS 忙）时，
  先 `__const_udelay(0x418958)` 再发 `NT_SCHED_T` 循环，直到 `x2!=1`；当前 3.18 内核 `nt_smc_call.h` 删掉了这个重试循环。
- 已在 VM 内核源码 `drivers/misc/mediatek/teei/V1.0/tz_driver/include/nt_smc_call.h` 恢复：新增 `nt_sched_t_once()`、
  `nt_sched_t_wait_busy()`（`do { udelay(1000); ret=nt_sched_t_once(); } while (ret==1);`），并在
  `n_init_t_boot_stage1`、`n_switch_to_t_os_stage2`、`n_init_t_fc_buf`、`n_invoke_t_fast_call`、`n_invoke_t_sys_ctl`、
  `n_invoke_t_nq`、`n_invoke_t_load_tee` 捕获 SMC 返回 `x2`，为 1 时走忙等待轮询；`nt_sched_t()` 同样循环至非忙。

### 2) 编译产物与提交

- VM 重编 `Image.gz`：7552106 B，md5 `4687ac6f4ed5d2941a959b1085b08971`；反汇编确认
  `secondary_boot_stage2` 与 `secondary_load_tee` 均包含 `smc #0` → `cmp x4,#1` → `mov w19,#0x75000000`（NT_SCHED_T）→
  `__const_udelay(0x418958)` → 重发 SMC 的忙等待循环，与旧驱动语义一致。
- 补丁已合入 `kernel-318` 的 `kernel/patches/kernel-3.18-treble-ambient.patch`（追加 `nt_smc_call.h` 文件 diff，
  并在上游原文件上 `patch --dry-run` 验证通过），提交 **`06fa1a3`**（`tee: restore 2017 uTos NT_SCHED_T busy-poll loop in
  nt_smc_call.h (fix TEEI init hang)`），已 push 到 `origin/kernel-318`。
- 新 16M boot 镜像 `dist/boot-k356-tee-merged.img`（同 `/private/tmp/m3x-kwork/boot-k356-tee-16M.img`）：
  以 k355（含触控/充电/mBack DTS 与 VOLUMEUP keyMatrix DTB）为基底，kernel payload 替换为
  `新 Image.gz（7552106B）+ k355 DTB（97009B md5 ad37d9d0fc7e3ed98d6a2fa7f9ed4fd1）`，
  boot header `kernel_size=7649115`，ramdisk 及之后与 k355 逐字节一致（`rest_equal True`）；
  16M 镜像 md5 **`78eb79d0131459013063b712c369b01c`**。

### 3) 设备状态与自动写入

- 截至 16:56 设备仍 `M92QACPTWY3CB offline`（15:50 起，USB ioreg 仍可见 M3X；`adb reconnect offline` 未恢复），
  **无法执行设备侧校验或写 p25，也未 reboot**。
- 已挂主机侧重试线程 `/tmp/m3x-mback/write_p25_k356.sh`（日志 `/tmp/m3x-mback/p25_k356.log`）：
  设备恢复 `device` 且 `sys.boot_completed=1` 后，若 p25 仍为 k354 则先等视频会话 watcher 写 k355（最多 120s）避免并发写 p25；
  随后核对 p25 为 k354/k355，备份到 `/data/local/tmp/p25-backup-<时间戳>.img`，push 并写 p25，回读校验 k356；
  若首次失败则执行 `/proc/msdc_debug` eMMC 复位重试一次；不执行 reboot。视频会话原 k355 watcher 保持不变，
  若其先写出 k355，本线程会在确认 k355 后写入 k356。
- 待用户下次自然重启后验证：内核启动日志 TEEI 不再卡 `switch_to_t_os_stages2`、`soter.teei.init=INIT_OK`、
  `teei_daemon`/`m3x_mbackd` 运行、轻触 BACK / 长按 HOME 按键事件，并回归触控、充电、音量加、WiFi、音频等既有修复。


## 2026-12-31 18:06 视频会话：设备重启后成功写入 p25 = k355（回读 b75ed14f…），待下次自然重启验证音量加

- 用户 17:55 重启后设备上线（`M92QACPTWY3CB device`，uptime 499 s）。此时 `adb shell` uid=2000 且 `/system/bin/su` 不存在，
  两个 watcher 读 p25 md5 得到空串而 ABORT；执行 `adb root`（userdebug `ro.build.type=userdebug`）后 uid=0，设备侧命令恢复正常。
- 重启后现状：p25 仍是 k354 `f7b2663e1f804121bf981761b8179fdd`；运行中 DT
  `/proc/device-tree/keypad@10010000/mediatek,kpd-hw-init-map` 仍为 `72000000 00000000 00000000 ...`（只有 HW0→114，HW1 缺失）；
  `/system/lib/libMtkOmxVdecEx.so` 与 `/data/m3xv/vdec.so` 均 md5 `0efe466d8437b854187735b3c3a78163`（PiliPlus 解码器修复保持）；
  STREAM_MUSIC 当前为 2（本轮未做有声播放）。
- 直接 `dd` 写 p25 时 dmesg 出现 `msdc0 XXX CMD<13> resp<0x04000d00>, write protection violation`，dd 虽回 `DD_RC=0` 但回读仍是 k354。
  按既有流程执行 `echo "b 1 0 a 0" > /proc/msdc_debug` 后**必须再 `cat /proc/msdc_debug >/dev/null`** 才会真正解析执行复位：
  内核 `msdc_debug_proc_write` 只缓存命令，`msdc_debug_proc_show` 读时才解析；设备 dmesg 此时出现
  `msdc0 -> do disable Cache ...`、`msdc0 reset card`、`mmc0: tried to reset card`。
- 复位后重新写入成功（原始输出）：

```text
BEFORE=f7b2663e1f804121bf981761b8179fdd
4096+0 records in
4096+0 records out
16777216 bytes (16 M) copied, 0.324844 s, 49 M/s
DD_RC=0
AFTER=b75ed14f3e7e4e738bd9d1ec8c7922c5
```

  写前备份 p25 到 `/data/local/tmp/p25-backup-k354-20261231.img`（md5 `f7b2663e…`）；写入镜像
  `/data/local/tmp/boot-k355-volup-16M.img`（md5 `b75ed14f…`）；drop_caches 后回读 p25 md5 `b75ed14f…`，无新增 WP 错误。
- **未 reboot（按约定）**：当前运行内核仍加载旧 k354 DTB，实体音量加键要等**下一次自然重启**后才生效；p25 已是 k355。
- mBack 会话的 k356 未写入（其 watcher 同样因重启后 `su` 缺失读到空 md5 而中止），p25 现为 k355，可由 mback 会话在 k355 基础上继续升级 k356。

## 2026-12-31 18:13 mBack 会话：原厂 DTB 对比定位 Home 键被映射成音量加（sw-rstkey=102），生成并写入 k357

### 1) 根因

- 对比原厂 `device-info/stock/boot.img`（偏移 `0x74d36b`，97580 B，md5 `cd137645519ee74e2ac400bc0250c454`）的 DTB：
  `/keypad@10010000` 中 `mediatek,kpd-sw-rstkey = <102>`（KEY_HOME），`hw-dl-key0 = <17>`、`hw-recovery-key = <17>`、
  `hw-init-map = <114 115 0 ...>`。我们 k354/k355 的 DTB 中 `sw-rstkey = <115>`（KEY_VOLUMEUP）。
- 来源是 DWS `mz6757_66_92_m.dws` 的 `<home_key>VOLUMEUP</home_key>`（同模块 `<downloadKey>`/`<modeKey>` 也引用了 VOLUMEUP），
  DrvGen 因此把 PMIC reset key 映射成 KEY_VOLUMEUP。物理 mBack 键按压走 PMIC reset key 路径，按下时内核日志
  `kpd: PMIC reset Key generate` / `HW keycode =115 using PMIC`，AudioService 随 `ADJUST_RAISE` 呼出音量调节，
  正是用户反馈“按下去触发呼出音量调节”的原因。轻触返回依赖 Goodix/TEEI，之前运行中的仍是未含 TEEI 忙等待修复的 k354 内核，
  所以轻触无响应；k356 尚未写入。

### 2) 修改与编译

- VM 修改 DWS kpd 模块：`<home_key>VOLUMEUP</home_key>` → `HOME`，`<downloadKey>VOLUMEUP VOLUMEDOWN POWER` →
  `HOME VOLUMEDOWN POWER`，`<modeKey>NC VOLUMEUP VOLUMEDOWN` → `NC HOME VOLUMEDOWN`；重新运行 DrvGen 生成 `cust.dtsi`。
  与原 k355 DTB 相比仅 `mediatek,kpd-sw-rstkey` 由 115 变为 102；`hw-dl-key0=17`、`hw-recovery-key=17`、`hw-init-map=(114,115,...)`
  均与原厂一致，触控/充电/音量加 DWS 修改保留。
- 新 DTB `/home/user/build/m3x-home-dtb.bin`（97009 B，md5 **`b57b8a55609d52756dbbb069b0403f4d`**），
  已验证 `/keypad@10010000` 属性：sw-rstkey=102、hw-rstkey=17、sw-pwrkey=116、hw-pwrkey=8、init-map=(114,115,0...)、dl-key0=17、recovery-key=17。
- 已将 DWS hunk 追加进 `kernel-318` 的 `kernel/patches/kernel-3.18-treble-ambient.patch`（基于 `06fa1a3`，即含 TEEI
  NT_SCHED_T 忙等待修复），patch dry-run/实打通过；提交 **`e12535b`**（`kernel: restore Meizu mBack HW reset key mapping to
  KEY_HOME in DWS`），已 push 到 `origin/kernel-318`。
- 新 16M boot 镜像 `dist/boot-k357-home-16M.img`（同 `/private/tmp/m3x-kwork/boot-k357-home-16M.img`）：
  在 k356 基础上替换 DTB 偏移 `0x73446a` 起 97009 B 为新 DTB；kernel payload = `Image.gz`（7552106 B，md5
  `4687ac6f4ed5d2941a959b1085b08971`，含 TEEI 忙等待修复）+ 新 DTB（97009 B），boot header `kernel_size=7649115`，
  ramdisk 及之后与 k356 逐字节一致。16M 镜像 md5 **`9a468f52ec09ede3dd6fa44818cea7f7`**。

### 3) 设备写入与当前状态

- 18:13 设备 adb online 且 adb shell 直接 root（uid=0，无 `su`）。写前 p25 已是视频会话 18:06 写入的 k355
  `b75ed14f3e7e4e738bd9d1ec8c7922c5`；已备份到 `/data/local/tmp/p25-backup-k355-20261231-1813.img`（md5 校验一致）。
- push `/data/local/tmp/boot-k357-home-16M.img`（md5 校验 `9a468f52…`）后直接 dd 写入 p25（本次无 WP 错误，4096 blocks 写满 16 M），
  sync 后回读 p25 md5 **`9a468f52ec09ede3dd6fa44818cea7f7`**，写成功。
- **未 reboot**：当前 uptime 约 1094 s，运行中的 DT 仍是旧 `sw-rstkey=115`、`soter.teei.init=INIT_START`、`m3x_mbackd` 仍在重试。
  下次自然重启将加载 k357，同时生效 TEEI 忙等待轮询修复与 `sw-rstkey=102`（KEY_HOME），并保留触控/充电/音量加修复。
- 重启后请验证：`soter.teei.init=INIT_OK`、`m3x_mbackd` 存活、轻触 mBack 上报 KEY_BACK(158)、按压上报 KEY_HOME(102)
  且不再呼出音量面板；并回归触控、充电、音量加、WiFi、音频、LocalSend 等既有修复。其他会话请勿再覆盖 p25。

## 2026-12-31 19:05–19:42 会话：k357 卡开机 logo 恢复 p25=k354；重启后全链路回归通过

- **k357 卡开机 logo 与恢复**：19:0x 用户重启后卡在开机 logo、USB 完全掉线。进 Recovery 后挂载 `/dev/block/mmcblk0p31` 到 `/data`，
  确认 p25 是 mBack 会话写入的 k357（md5 `9a468f52ec09ede3dd6fa44818cea7f7`），`m3x_boot_fix.log` 无新记录。
  用 `/data/local/tmp/p25-backup-k354-20261231.img` dd 回 p25，回读 md5 `f7b2663e1f804121bf981761b8179fdd`；
  并将最新 `m3x_boot_fix.sh`（`b563cf907bd334646ae21a4d6956d04c`）、`m3x_ims_boot.sh`（`c7ccdb58b6a80e65ac8732e00ebf3c01`）同步到 `/data/local/tmp`。
  **注意：k357 未通过启动验证；p25 当前为 k354，mBack 会话若重做 k357 需先排查卡 logo 原因。**
- **重启后 boot_fix 新 bind_restore 生效（19:34 启动）**：`m3x_boot_fix.log` 19:34:47 `bind /system/vendor/lib64/libm3xrilshim.so ok`，
  随后 `volte_imcb`、`libvoltecompat32.so`、`libm3ximcbhook.so` 均 `bind ... ok`，59 秒完成 boot。
  挂载与 md5 校验：`/system/vendor/lib64/libm3xrilshim.so` = `e2706108eba476d3d53150e70a0bf728`（p118），4 个文件均在 `/proc/mounts` 中 bind。
- **WiFi 自动连接**：开机后自动连 `闪电旋风劈`（19:35:14 ASSOCIATING→19:35:35 ASSOCIATED），
  `Active default network: 100`，`WIFI CONNECTED VALIDATED`，`wlan0 192.168.5.47/24`，`m3x_wifid` running。
- **SIM/LTE/IMS 自动拉起**：boot_fix 启动 `m3x_boot_mobile.sh`；cycle 后 `sim=LOADED net=LTE op=46011`，
  `ims_boot rc=0`、`IMS_OK vpid=5511`、`Reg[0] = Registered`，`ims=5509 5511 5512 5513`；`ping 223.5.5.5` 32.8 ms。
- **真实入站短信**：19:39:15 返利网验证码入站，`RILSHIM: SMS URC id=1003 ...` → `ReceiveSmsMessageAction` →
  `content://sms/inbox/10`（`_id=10`，【返利网】1426…）；未用本机卡发短信。
- **拨号/挂断/二次呼叫闭环**：19:40:12 拨 10000（`am start -a android.intent.action.CALL -d tel:10000`）→ `TC@1 ACTIVE`（IMS）；
  19:41:01 `req12 injected CCCI 100063 cid=1` → UA `ACTIVE: send BYE` → `mCalls` 清空；
  19:41:26 二次拨 10000 → `state_change/0/1/ACTIVE` / `TC@2 SET_ACTIVE`；19:41:45 `BYE` → `SET_DISCONNECTED`、`mCallState=0`。
- 当前状态（19:42）：重启后 SIM/LTE/移动数据/WiFi 自动连接/IMS/SMS/通话闭环全部回归通过；p25=k354。
  仍待完成：将 `/data/local/tmp` 脚本+bind 方案固化进 ROM 镜像（当前重启依赖 boot_fix 的 bind_restore）；
  k357 mBack/TEEI 修复需重新处理后再测。

## 2026-12-31 20:28–20:45 会话：重启回归发现 IMS PDN 落 CID1 导致无 900008；p119 强制 IMS profileId=2

- 将 `m3x_boot_mobile.sh`（md5 `9bacd0cb1e5811484cca51ae54a1677c`，boot 后强制先 cycle）、
  `rebuild_ims_v35.sh`（md5 `a2fb4b102bb6bb187faeb4a488efaa43`，移除注入）和
  `imspa_cli_new`（md5 `d67aa2cb1f455fa6cc9bf9a37f775e29`，argv netid 覆盖修复）固化到 `/data/local/tmp`，repo 同步。
- 20:30 `adb reboot` 回归：20:30:42 boot_completed，WiFi 自动获取 `192.168.5.47/24`；
  20:32:27 `initial cycle rc=0 sim=LOADED net=LTE`。但随后 `m3x_ims_boot.sh` 4 次 attempt 全部
  `imsnet wait=1s netid=10x iface=ccmni1 cid=1`，`imspa_probe.out` 只收到 `900005`，**没有 `900008`**，
  每次 `IMSPA_NO_PDN_IND` → `IMS_BOOT_FAILED`；`boot_mobile` 20:34:27 触发失败的 clean cycle，
  20:35:45 cycle rc=0 后重试仍 `cid=1`、无 900008。证明**: 重启后仅靠强制 cycle 不能稳定拿到 CID2，
  必须保证 IMS PDN 使用 CID 2**（`m3x_ims_boot.sh` 依赖 shimlog 中的 `AT+CGDCONT=<cid>,"IPV4V6","ims"`）。
- 根因：AOSP Q 在 46011 上请求 IMS APN 时 `req27` 的 profileId 为 1（默认 ctlte profileId=0 占 CID0），
  mtk-ril 用 profileId 作为 `AT+CGDCONT=<cid>`；历史上成功时（18:03 `ccmni0 cid2`、20:17 `ccmni1 cid2`）
  均落在 CID2，而 shim 的 `AT+CGDATA=\"M-CCMNI\",2,2` FAKE OK 与 IMSM/IMCB 100022/100023 路径也仅对 CID2 生效。
- 修改 `device/meizu/m3x/rilshim/m3x_rilshim.c` req27：若 apn == "ims" 且 profileId != "2"，
  将 `grown27[1]` 置为 "2" 并打印 `req27 ims profileId %s -> 2`，同时日志增加 `pid=%s`；
  用 NDK28 编译出 `/private/tmp/m3x-ims/libm3xrilshim_p119.so`（52064 B，md5 `bffb93cc9e3178f4ba25acd109ef8648`），
  **尚未部署**（需替换 `/data/local/tmp/m3x_boot_backup/libm3xrilshim.so` 并 bind 到 `/system/vendor/lib64/libm3xrilshim.so`，再重启 rild）。
- 20:36–20:37 设备 adb 从 `device` 变为 `offline`（ioreg 仍见 M3X USB，ping 192.168.5.47 通，无 TCP 5555 端口），
  `adb reconnect offline` / 重启 adb server 无法恢复；已挂主机 watcher `/private/tmp/m3x-ims/deploy_p119_auto.sh`
  （日志 `/tmp/m3x_p119_host.log`）等设备 `device` 且 `boot_completed=1` 后自动 push p119、更新 backup、bind、停 boot_mobile、
  跑 cycle + ims_boot 并记录到 `/data/local/tmp/m3x_p119_apply.log`。当前需设备侧重启/重新插拔 USB 才能继续。

## 2027-01-01 14:00–14:30 会话：12-31 夜间「有画面极暗、亮度拉满无效、adb 无响应」根因调查

- 现象：12-31 21:40 开机后手机整夜亮屏运行；01-01 13:44 用户反馈「有画面但极暗、亮度开最高也看不见」；adb 自 21:46:45 起无响应（offline/hang）；14:01 用户长按电源重启后恢复正常。
- 结论：不是系统死机/内核崩溃；是「背光亮度停在极低档 + 亮度桥接 keepalive 已不再写亮度节点」。
  - 系统整夜存活：dropbox 的 `system_server_strictmode@*`（AMS procstats 周期写）`Uptime-Millis`
    10824047 / 32432369 / 43236466 / 55660735 分别对应 21:40 启动后的 00:40、06:40、09:40、12:40、13:07；
    无 tombstone/crash 新增（最新 tombstone_41 是 21:29 rilproxy SIGSEGV），pstore/last_kmsg 为空（无 panic）。
  - 亮度链路（12-21 构建 + k354 内核）：ROM 无 light HAL → framework 亮度写入被丢弃；唯一通路是 init 的
    `m3x_bl_keepalive.sh`（每秒 `dumpsys display` + `settings get system screen_brightness` → 写
    `/sys/class/leds/lcd-backlight/brightness`）→ leds.c `mt_mt65xx_led_set`（CONFIG_MTK_AAL_SUPPORT=y
    但设备无 AALService → 走 `!g_aal_is_init_regs_valid` 直通 `backlight_brightness_set`，10bit>>2）→
    `lm36272_set_brightness`。`screen_off_timeout=2147483647` 且插 USB → 整晚屏幕常亮（batterystats
    `Charge screen on time 20h50m`），整夜没有触发过 screen off/on 的 `lm36272_screen_on()` 恢复路径。
  - 「拉满无效」⇒ 当时 keepalive 已不再写节点（卡死/退出）。叠加多处「值没变就不写」缓存：leds.c
    `led_data->level` 早退、`lm36272_last_code==code` 早退、keepalive 仅 `cur!=v` 才写——一旦背光掉一次状态
    或停写一次，之后同值 255 永远不再下发，背光停在低档非零值（推断：level 1→code 8，约满量程 1903 的
    0.4%，故「有画面但极暗」），直到重启 probe 重新初始化（14:02 dmesg：probed → screen off keep level 255
    → screen on restore level 255 (code 1903)）。
  - 「adb 无响应」与死机无关：12-31 20:36 就出现过 adb offline（当时 WiFi ping 通）；01-01 14:0x 重启后
    ~20 分钟再次复现——`adb devices`=device 但 `adb shell`/`logcat` 全部挂死（当时 boot_mobile/cycle 风暴
    load average 13.3）；另外 21:44 watcher 遗留的 `timeout 8 adb` 僵死进程会把后续 adb 命令一起堵死。
    恢复需重插 USB 或重启设备。
  - 未证实：logd 不落盘，无法确定 keepalive 何时/为何停摆，也无法确证背光第一次掉档的触发源（硬件掉状态
    或曾写入低值）；以上为基于现有证据的推断。
- 建议修复（待用户确认后做）：① ROM 底层补 light HAL 或让 framework 直接写 sysfs，去掉 keepalive；
  ② keepalive 加固：每 10–30s 无条件重写亮度、PID 锁用 boot_id/cmdline 校验；
  ③ 内核 lm36272 去掉 `last_code` 早退、leds.c 去掉同值早退、`screen_on` 无条件重写 BL_EN。

## 2027-01-01 14:40 会话：按方案①去掉临时亮度桥，亮度改由 ROM 的 light@2.0 HAL 驱动

- 用户选择方案①：「ROM 里补 light HAL，把 keepalive 这个临时桥去掉」。
- 现状核对：`device/meizu/m3x/device.mk` 已含 `android.hardware.light@2.0-service`
  （AOSP `hardware/interfaces/light/2.0/default` 直通包装 `lights.mt6757.so`，17de41c）；
  VINTF manifest 已声明 `android.hardware.light@2.0::ILight/default`（`device/mediatek/mt6757-common/manifest.xml`）；
  `ro.hardware=mt6757` → 加载 `/system/lib64/hw/lights.mt6757.so`（blob 写入路径
  `/sys/class/leds/lcd-backlight/brightness`，strings 已核）；SELinux permissive（无额外策略需求）。
- 本次删除：`device/meizu/m3x/bld/`（m3x_bld.cpp / Android.mk）、`device/meizu/m3x/rootdir/etc/init.m3xbl.rc`，
  以及 `device.mk` 的 `init.m3xbl.rc` / `m3x_bld` 两行与 `rootdir/Android.mk` 的 prebuilt 块。
  之后框架 `LightsService → ILight::setLightState → lights.mt6757.so → sysfs → leds.c → lm36272`
  是唯一亮度通路（此前 `m3x_bl_keepalive.sh` / m3x_bld 停摆即导致 12-31 夜间「极暗」）。
- 待办：push 触发整包 CI（~4h），新整包刷机后验证：`getprop init.svc.light-hal-2-0`=running、
  `lshal | grep android.hardware.light` 有 default、拖亮度条 / 锁屏亮屏时
  `/sys/class/leds/lcd-backlight/brightness` 跟随变化、dmesg 无 `[LM36272] ... failed`。

## 2027-01-01 14:52–16:51：重启后 adb 仍 offline；整包补根部 /fstab.mt6757（`01bbe09`）

- 14:25 用户长按电源重启后 adb 仍 offline：USB 枚举正常（14:26:02 起稳定 `0fce/201c`，ioreg 尾部 `ff 42 01` = ADB 接口），
  `ADB_TRACE=usb,transport adb nodaemon server` 看到 server 打开 USB 发 `[CNXN]` 后 `UsbReadMessage` 永远等不到设备回包（adbd 不回话，设备侧问题）。
  规律：12-31 20:36、21:46（开机 6 分钟）、01-01 14:1x、14:25 反复出现，判断为 12-21 旧构建 + `/data` 脚本 cycle 风暴（每 ~3 分钟 kill phone/rild + bind 挂载）下的运行态问题；
  已挂 watcher `/tmp/m3x_adb_recover.py` 抓 adbd/init/usb/logcat/dmesg 并部署 `/data/local/tmp/adb_wd.sh` 每 5s 记录。
- 16:51 `01bbe09`：ci59 system image 缺根目录 `/fstab.mt6757`，`mount_all /fstab.mt6757` 失败；
  把 fstab 同时打进 system image 根目录（`device/meizu/m3x/rootdir/Android.mk` / `device.mk`）。

## 2027-01-01 17:31–18:10：ci59 首次刷机卡 logo → 第一批链接失败修复（`e875084`、`b9d88e9`、`416ecaa`）

ci59 刷入 p29（并手删 `init.m3xbl.rc`/`m3x_bld`、根补 `/fstab.mt6757`）+ 旧 16M `boot-k354-merged` 后卡开机 logo。
`/mnt/cache/hinoki-boot.log` 17:10 窗口显示干净整包构建与旧 12-21 运行态差异极大，图形/音频/网络/电话栈一整套 dlopen 链接失败：

- **`e875084`（17:31，push main，整包 run 53119691085）**：
  1) `BoardConfigCommon.mk` 的 `TARGET_LD_SHIM_LIBS` 追加 m3x 实际路径 6 条：
     `/system/vendor/lib{,64}/hw/gralloc.mt6757.so`、`/system/vendor/lib{,64}/hw/hwcomposer.mt6757.so`→`libutilscallstack.so`；
     `/system/lib{,64}/libaudioflinger.so`→`libshim_audio_accumulate.so`（原 `/vendor/...` 路径与 `/system/vendor/...` realpath 匹配不上）。
  2) `libgas.so` NEEDED `libfposervice.so` 缺失 → 从 stock 补 `lib(64)/libfposervice.so` 进 vendor/proprietary + proprietary-files.txt + m3x-vendor.mk。
  3) light@2.0 passthrough 缺 `android.hardware.light@2.0-impl.so` → `device.mk` PRODUCT_PACKAGES 补 `android.hardware.light@2.0-impl`。
  4) audioserver 缺 `accumulate_float`（libaudioflinger 引用、AOSP libaudioutils 也不导出）→ 新增 shim
     `device/mediatek/mt6757-common/libshims/audio_accumulate/audio_accumulate.cpp`（模块 `libshim_audio_accumulate`，装 `/system/lib(64)`）。
  5) 删除 vendor 专有 blob 对 `libaudioutils.so`、`libnetutils.so`（32/64）的覆盖，改回 AOSP 构建版
     （audioserver 需要 libaudioutils 的 `audio_utils_fifo_writer::write`，netd 需要 libnetutils 的 `ip_checksum_add/adjust`，blob 里都没有）。
  6) 再补 stock blob：`lib(64)/libratconfig.so`（RILD）、`lib(64)/libcam.hal3a.v3.lsctbl.so`（camera）、`lib(64)/libmdfx.so`（mtkmal）。
  另 dispatch 单模块 run 53119800410（libaudioutils libnetutils light@2.0-impl libshim_audio_accumulate）。
- **`b9d88e9`（17:36，push main，整包 run 53120229700）**：radio 栈 LD_PRELOAD 缺 `libvia_sockenv`(32)、`libradstub`(64)、`libril_sockenv`(64) 三个 stock 库，补齐进 vendor + BoardConfig。
- **`416ecaa`（19:23，push main，整包 run 53131549524；ci-modules run 53131557418 构建 libtinyalsa libion libshim_hwc_gfx）**：
  ci59 + 前两批补丁后 audioserver/APM 起来、zygote 起，但 system_server 崩溃循环 148 次：
  `UnsatisfiedLinkError: dlopen failed: cannot locate symbol "mixer_subscribe_events" referenced by "/system/lib64/libandroid_servers.so"` → FATAL EXCEPTION IN SYSTEM PROCESS（卡 logo 直接原因）。
  同窗口其余阻断：hwcomposer 缺 GraphicBuffer::lock/lockAsync、GraphicBufferMapper::lock(4 参)、Fence()/~Fence()、BufferQueue::createBufferQueue(3 参)；
  mediaserver 循环缺 `ion_is_legacy`（libcodec2_vndk.so）；audio.primary 缺 libtfa9911_interface；RILD 缺 libmal；camera 缺 libSonyIMX386PdafLibrary 等。
  1) 去掉 vendor blob 对 `libtinyalsa.so`、`libion.so`（32/64）的覆盖，改回 AOSP 版（有 mixer_subscribe_events/wait_event/consume_event、ion_is_legacy 等全套）。
  2) 新增 `device/mediatek/mt6757-common/libshims/hwc_gfx/`（模块 `libshim_hwc_gfx`，LOCAL_MULTILIB both，装 `/system/lib(64)`，无 PROPRIETARY_MODULE）：
     提供 Flyme A6 hwcomposer.mt6757.so 需要的 6 个旧 libui/libgui 符号（dlsym 转发到 A10 重载；Fence ctor 走 Fence(int)-1、dtor 复刻 close(fd)）；
     `TARGET_LD_SHIM_LIBS` 追加 `/system/lib{,64}/hw/hwcomposer.mt6757.so|libshim_hwc_gfx.so`；`device.mk` PRODUCT_PACKAGES 加包。
  3) 从 stock_system.img 恢复 74 个 ci59 缺失 stock 库（libSonyIMX386PdafLibrary、libtfa9911_interface、libmal、camera feature 系列、
     libimsma*/libvt*、ffmpeg、libskia/libLLVM/libOpenCLIcd、libaal/libsoftkeymaster/libgoodixfingerprintd_binder 等）进 vendor/proprietary + proprietary-files.txt + m3x-vendor.mk。
  **不要回退 `e875084`/`b9d88e9`/`416ecaa`，不要把 libaudioutils/libnetutils/libtinyalsa/libion 的 vendor blob 加回。**

## 2027-01-01 19:26–20:40：追加 shim 与 linker 补丁（`eefd59a`、`60de3ce`、`e7c92ba`、`4ffb7b1`、`5b6ba50`）

- **`eefd59a`（19:26）**：`libshim_hwc_gfx` 的 `LOCAL_SHARED_LIBRARIES` 加 `libutilscallstack`
  （hwcomposer 的 `CallStack::CallStack(char const*,int)` 也由该 shim 提供）；mods-11 核验 32/64 DT_NEEDED 含 libutilscallstack 且 8 个导出符号齐全。
- **`60de3ce`（19:28）**：新增 `libshims/audio_primary`（模块 `libshim_audio_primary`，32+64 stub）提供 `audio.primary.mt6757.so` 引用的
  8 个 A10 已删 AudioSystem voice-unlock 符号（start/stopVoiceUnlockDL、get/freeVoiceUnlockDLInstance、GetVoiceUnlockULTime/DLLatency、
  SetVoiceUnlockSRC、ReadRefFromRing）；`TARGET_LD_SHIM_LIBS` 加 `/system/lib{,64}/hw/audio.primary.mt6757.so|libshim_audio_primary.so`；device.mk 加包。
  ci-modules run 53132037947（libtinyalsa libion libshim_hwc_gfx libshim_audio_primary）。
- 设备侧手工部署 mods-11（eefd59a）产物到 p29：`/system/lib(64)/{libtinyalsa.so,libion.so,libshim_hwc_gfx.so}`，
  并把设备 linker/linker64 的 hwcomposer shim 条目等长替换为 libshim_hwc_gfx.so（保留 `/system` 路径 realpath 归一），
  新 linker md5 `aa7e11846e1d33039e6c3737187fcbe4`、linker64 `402c1cb785dfa656008eecb4536319e0`；p29 当时 = ci59 + 前轮手工补丁 + 74 stock 库 + 本轮 6 库 + 新 linker。
- **`e7c92ba`（20:26）**（20:06 启动日志 `/mnt/cache/hinoki-boot.log` 段 998234–1040412 只剩 4 类 cannot locate symbol，其余服务是被 hwcomposer onrestart 连带重启）：
  - ① `_ZN7android9CallStackC1Ev`（libcam_utils.so 32 位，216 次）；
  - ② `_ZN7android13GraphicBufferC1Ejjij`（libui_ext.so 64 位，71 次 → 每 ~5s 触发 hwcomposer onrestart → 杀 zygote/audioserver/SF）；
  - ③ `ifc_ccmni_md_cfg`（mtk-ril.so 64 位 69 次；mtk-rilmd2 同缺 ifc_set_txq_state / ifc_ipv6_trigger_rs）；
  - ④ `_ZN7android11AudioSystem24getVoiceUnlockDLInstanceEv`（audio.primary.mt6757.so 32 位 37 次，设备 linker 尚未有该 shim 条目）。
  改动：libshims/hwc_gfx 新增 `hwc_gfx_gb.cpp`（旧 GraphicBuffer 4 参/7 参 ctor 转发 A10 8 参 ctor，layerCount=1），
  `hwc_gfx.c` 追加 `IDumpTunnel::asInterface`(返回 0)、`SurfaceComposerClient::getBuiltInDisplay(int)`→getInternalDisplayToken、`GLConsumer::getCurrentBuffer()`；
  新增 `libshims/ril_netutils`（`libshim_ril_netutils` 32+64，按原厂 libnetutils.so 反汇编实现 `ifc_ccmni_md_cfg` ioctl 0x89f1、`ifc_set_txq_state` ioctl 0x89f0、
  `ifc_ipv6_trigger_rs` disable_ipv6 写 1→0 再写 ra_info_flag=1）；audio_primary.c 追加 7 个 ICU `_55` 符号转发到 libandroidicu 的 `_android` 版；
  `TARGET_LD_SHIM_LIBS` 追加 libcam_utils/libcam.common.meizu/libvfb_render/libmtk_mmutils→libshim_hwc_gfx，mtk-ril/mtk-rilmd2（32/64）→libshim_ril_netutils；device.mk 加 libshim_ril_netutils。
  闭包复核还发现 audio.primary 依赖 `libaudiocomponentengine.so` 需要 CallStack 4 个方法（libutilscallstack 均有）→ 后续 4ffb7b1 补依赖。
- **`4ffb7b1`（20:28）**：`libshim_audio_primary` 加 `LOCAL_SHARED_LIBRARIES += libutilscallstack`（CallStack C1Ev/D1Ev/update/toString），给 hwc_gfx 补 include 目录。
- **`5b6ba50`（20:38）**：`hwc_gfx_gb.cpp` 两个导出函数加 `__attribute__((visibility("default")))`（防 -fvisibility=hidden 隐藏）。
- 设备 linker 补丁（`/tmp/hwcshim2/linker{,64}`，待 mods-15）：现有 1098 字节 LD_SHIM_LIBS 块里核对出 9 条死条目
  （aalservice×2、libaal×2 缺 fake_log_print、vendor audio@2.1_vendor、audioflinger32、vendor/libnvram×2、ion_ulit×2）；
  设备手工补丁只删死条目腾空间（BoardConfigCommon 未删），保留 gralloc32/64→utilscallstack、audioflinger64→audio_accumulate、mali32/64→utilscallstack、hwcomposer32/64→hwc_gfx，
  新增 audio.primary32/64→libshim_audio_primary、libcam_utils32/64→libshim_hwc_gfx、mtk-ril32/64 与 mtk-rilmd2 32/64→libshim_ril_netutils，共 15 条 828B + 270 个 `:` 空段补足 1098B
  （A10 linker `parse_LD_SHIM_LIBS` 跳过非两段项）；新 linker md5 `3a69bcb85a5bdaf445e2695cd9f66a66`、linker64 `2f091d7049e6aa5e809d82346d1667cc`。
  文档提交 `3d807b0`、`c4130bc`。

## 2027-01-01 23:13–23:40：卡 Lineage 动画主因 = memtrack 缺失 Watchdog 杀 system_server + camera `__pthread_gettid`（`3b3b294`、mods-16）

22:50–23:08 新一轮启动日志（本地 `/tmp/boot_new.log`，227732 行）：前轮 4 类缺符号全部消失，SF/SystemServer/BootAnimation 都能起，
但 system_server 每 60s 被 Watchdog 杀一次（卡 Lineage 动画的直接原因），另 camera provider 每秒崩一次（803 次）。

- ① **Watchdog 根因**：ANR trace（设备 `/data/anr/anr_2027-01-01-23-08-57-663`，本地 `/tmp/anr_latest.txt`）system_server main 卡在
  `Debug.getMemoryInfo → android_os_Debug_getDirtyPagesPid → read_memtrack_memory → memtrack_proc_get → IMemtrack::getService`；
  `vendor.memtrack-hal-1-0` 每次启动 `hw_get_module memtrack failed: -2`（缺 memtrack.mt6757.so）后退出 status 1，HIDL getService 一直重试直到 Watchdog 60s 超时杀 system_server → zygote 重启循环。
  → 新增 `device/mediatek/mt6757-common/memtrack/{memtrack.c,Android.mk}` 模块 `memtrack.mt6757`（32+64，vendor hw 目录，`getMemory` 返回 0 records stub），
  `device/meizu/m3x/device.mk` PRODUCT_PACKAGES 加 `memtrack.mt6757`；common `Android.mk` 显式 include `memtrack/Android.mk`。
- ② **camera provider 每秒崩**：`dlopen failed: cannot locate symbol "__pthread_gettid" referenced by /system/lib/libvcodecdrv.so`；
  Flyme 32 位 `libvcodecdrv.so`/`libmtkjpeg.so` 引用 `__pthread_gettid@LIBC`，A10 32 位 libc 只导出 `@@LIBC_PRIVATE` 版本（版本不匹配）。
  → `libshims/hwc_gfx/hwc_gfx.c` 新增导出 `__pthread_gettid`（转发 `pthread_gettid_np`，unversioned export 可匹配 @LIBC 引用）；
  `BoardConfigCommon.mk` `TARGET_LD_SHIM_LIBS` 追加 `/system/lib/libvcodecdrv.so|libshim_hwc_gfx.so`、`/system/lib/libmtkjpeg.so|libshim_hwc_gfx.so`。
- 提交 **`3b3b294`**（push main，23:13）；ci-modules run **53157103146**（run_number **16**，main=3b3b294）成功 → release **mods-16**；解包 `/tmp/mods16`，
  校验 `libshim_hwc_gfx` 32/64 导出 `__pthread_gettid` + FenceC1，`memtrack.mt6757.so` 32/64 导出 `HMI`（HAL_MODULE_INFO_SYM）。
- 23:40 推入设备 p29 并核对 md5 全部一致：
  `/system/lib/libshim_hwc_gfx.so` `915699be6196ffe77840a2abeb6dd97c`、
  `/system/lib64/libshim_hwc_gfx.so` `51f3969019c1fde9e382d3c1f962a351`、
  `/system/vendor/lib/hw/memtrack.mt6757.so` `665bcb2dd356e43767574fc8498e5c72`、
  `/system/vendor/lib64/hw/memtrack.mt6757.so` `5299b14c83b608acd67ddcb3a5e24455`、
  `/system/apex/com.android.runtime.release/bin/linker` `0fdea0cbeff52018ec43a206600b2f65`、
  `linker64` `8e55b15f0e6b361ea9740b5bf2cf1b09`（新 linker 副本 `/tmp/hwcshim3/`，上一版 `/tmp/hwcshim2/`；1098B 块在 15 条基础上追加上述 2 条，用 920/1098 字节，仍以 `:` 补齐）。
- 文档提交 `844fc7f`（3b3b294 说明）、`6f4fdea`（mods-16 推设备记录），均已 push；`main` HEAD `6f4fdea`。
- 备注：rild 仍以 `RIL_Init not defined or exported in mtk-ril.so` 退出 status 1（非开机阻断，后续 radio 会话处理）。

## 2027-01-02 00:00 核查：设备在 recovery 等待手动重启

- 用户 01-01 23:09 进 recovery 后未再重启；`adb -s M92QACPTWY3CB get-state` = recovery，已运行约 51 分钟。
- `/mnt/cache/hinoki-boot.log` 仍 1,268,144 行、188,505,039 B、mtime 2027-01-01 15:09 UTC（23:09 CST），mods-16 还未被新启动消费；下一轮新日志从第 1268145 行起拉。
- p29 上 6 个 mods-16 文件 md5 全部仍在且一致；ADB reboot 受硬约束禁止，需用户手动重启验证。
- 01-02 文档整理时复查 `adb devices` 已无 M92QACPTWY3CB（设备已不在 adb 列表），无新增设备侧日志；待设备回连后继续验证。
- 同日本项目完成记忆与文档全面更新（`.workbuddy/memory/2026-12-24.md` … `2027-01-02.md` 补全；README/COORDINATION/tools 文档同步，文档提交不触发整包构建）。

## 2027-01-02 12:58：开机卡住自动进 recovery 后手（m3x_bootguard，ROM 底层）

- 背景：设备从 recovery 重启后卡启动、USB 掉线，用户按键进 fastboot；p29=ci59+mods-16，p25=k354。
- 新增 `device/meizu/m3x/bootguard/{m3x_bootguard.c,Android.mk}`（模块 `m3x_bootguard`，`device.mk` 的 PRODUCT_PACKAGES 已加）
  与 `device/meizu/m3x/rootdir/etc/init.m3x_bootguard.rc`（经 `rootdir/Android.mk` 装 `/system/vendor/etc/init/`；
  `on early-init` 启动，`oneshot`、root）。
- 逻辑：等 `sys.boot_completed=1`；超时（默认 240s，`persist.m3x.bootguard.timeout` clamp 45..1800；
  `persist.m3x.bootguard.disable=1` 关闭）→ 抓 `logcat/dmesg/getprop` 到 `/cache/m3x_bootguard/`
  （fallback `/data/misc/m3x_bootguard/`）→ `setprop sys.powerctl reboot,recovery`，5s 未生效再
  `reboot(LINUX_REBOOT_CMD_RESTART2, "recovery")`；开机成功写 `boot_ok.txt` 并清零 attempts。
- kernel-318 路径已核对：`machine_restart(cmd)` → `arch_reset`（`drivers/watchdog/mediatek/wdk/wd_api.c`，
  `.config`: `CONFIG_MTK_WATCHDOG=y`、`CONFIG_MTK_RTC=y`）→ `rtc_mark_recovery()` → LK 进 recovery（同 `adb reboot recovery`）。
- NDK r21e 静态编译产物 `dist/bootguard/m3x_bootguard`（aarch64 静态 ELF，606576B，md5
  `48773bd686ca52828ce8f84aa1a937a0`；`--selftest` 可打印属性读数）；部署脚本
  `tools/bootguard/deploy_recovery.sh` + `device_install.sh`（recovery 挂 p29 写 `/system/bin/m3x_bootguard` 与
  `/system/vendor/etc/init/init.m3x_bootguard.rc`，可选 `--boot-image` 备份并 dd p25 + 回读 md5 校验）。
- fastboot 实测（12:5x）：`partition-size:boot` = `1000000`；`fastboot flash boot dist/boot-ci59.img` →
  `Writing 'boot' FAILED (remote: 'Permission Denied!')`；`fastboot boot dist/recovery-ci59.img` 返回 `OKAY`，
  但 30s 后 `fastboot devices` 仍在、adb 无设备。未做多动作，设备停在 fastboot；p25 仍 k354，boot-ci59 与
  bootguard 尚未写入设备。
- 下一步：设备进 recovery 后执行 `tools/bootguard/deploy_recovery.sh --boot-image dist/boot-ci59.img`，再让用户手动重启；
  开机后验证 `dmesg | grep m3x_bootguard`、`getprop init.svc.m3x_bootguard`、`ls /cache/m3x_bootguard`，并从
  `/mnt/cache/hinoki-boot.log` 第 1268145 行起核对 mods-16 后是否过 system_server/Watchdog。
- 提交 `25f89a1` 已 push origin/main；已触发 ci-modules run `53251275723`（模块 `m3x_bootguard`、`init.m3x_bootguard.rc`）
  与整包 run `53251242428`（main=25f89a1），用于验证 AOSP 构建把 bootguard 打进 ROM。

## 2027-01-02 13:35：mods-17 编译成功；fastboot 结论修正

- ci-modules run `53251275723` 已 success，发布 release `mods-17`（`m3x-modules.tar.gz`）：内含 AOSP 编译的
  `out/systemfiles/bin/m3x_bootguard`（20,088B，aarch64 动态 ELF，md5 `9715e843bc14f453ace85b921778501b`）与
  `out/systemfiles/vendor/etc/init/init.m3x_bootguard.rc`（md5 `f31bf5f6128cd32236fb1d667816ca6a`），证明
  `device.mk` / `rootdir/Android.mk` 接线可被 AOSP 正常编入整包。整包 run `53251242428` 仍在 `Build lineage-17.1`（in_progress）。
- 修正 12:58 的 fastboot 结论：`fastboot boot` 返回的 `Booting OKAY` 不可靠（疑为此前 `getvar all | head` 提前退出遗留的
  USB 响应被下一个 fastboot 进程误读）。本轮用原始 `recovery-ci59.img`、`recovery-stockk-v2.img` 及去掉
  `skip_initramfs` 的复测镜像分别执行 `fastboot boot`，设备均返回 `Booting FAILED (remote: 'unknown command')`，
  说明该 LK 不支持 `boot` 命令；且 `recovery-ci59.img` 的 cmdline 带 `skip_initramfs root=/dev/mmcblk0p29`，即使
  `boot` 可用也会被内核 `do_skip_initramfs` 跳过 ramdisk 而进 p29 系统，不会进 recovery。
- `fastboot flash` 的 `Permission Denied!` 为 Meizu LK flash 安全校验拦截；`fastboot fetch`/`oem help`/`flashing` 均
  不支持。设备侧进入 recovery 只剩实体键途径（关机/重启后按音量上+电源；当前 fastboot 真机需用户按键）。
- 已启动 Mac 后台 watcher（`/private/tmp/m3x-bootguard/watch_and_deploy.sh` → `/private/tmp/m3x-bootguard/watch.log`）：
  每 3s 轮询 `adb get-state`，一旦为 `recovery` 自动执行
  `tools/bootguard/deploy_recovery.sh --boot-image dist/boot-ci59.img`，部署成功后继续等 `device` 状态抓取
  `sys.boot_completed`、`dmesg | grep m3x_bootguard`、`/cache/m3x_bootguard/boot_ok.txt` 与 `--selftest` 结果。
  设备进 recovery 后无需人工再敲部署命令。

