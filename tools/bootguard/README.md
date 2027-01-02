# m3x_bootguard: 开机卡住自动进 recovery 后手（ROM 底层）

## 机制

- 源码：`device/meizu/m3x/bootguard/m3x_bootguard.c` + `Android.mk`，模块名 `m3x_bootguard`（`PRODUCT_PACKAGES` 已加）。
- 服务：`device/meizu/m3x/rootdir/etc/init.m3x_bootguard.rc` 安装到 `/system/vendor/etc/init/`，`on early-init` 启动 `m3x_bootguard`（`oneshot`, root）。
- 逻辑：轮询 `sys.boot_completed`；超时仍不是 `1` 则
  1. 把 `last_timeout.txt`、`logcat.txt`、`dmesg.txt`、`props.txt` 写到 `/cache/m3x_bootguard/`（没有就 `/data/misc/m3x_bootguard/`），并把等待/触发过程写进 `/dev/kmsg`（前缀 `m3x_bootguard:`）和 `events.log`；
  2. `attempts` 计数 +1；
  3. 先 `setprop sys.powerctl reboot,recovery`，5 秒没重启再走原始 `reboot(LINUX_REBOOT_CMD_RESTART2, "recovery")`。
- 内核链路（kernel-318 已核对）：`arch/arm64/kernel/process.c machine_restart(cmd)` → `arch_reset(mode, "recovery")`（`drivers/watchdog/mediatek/wdk/wd_api.c`，`CONFIG_MTK_WATCHDOG=y` 非 `CONFIG_MEDIATEK_WATCHDOG` 分支）→ `rtc_mark_recovery()`（`CONFIG_MTK_RTC=y`）→ LK 下次启动进 recovery。与 `adb reboot recovery` 同一条路径。
- 开机成功（`sys.boot_completed=1`）时写 `boot_ok.txt`（含启动耗时）、把 `attempts` 归零并退出。

## 可调属性

| 属性 | 默认 | 说明 |
|---|---|---|
| `persist.m3x.bootguard.timeout` | `240` | 超时秒数，clamp 45..1800 |
| `persist.m3x.bootguard.disable` | 未设置 | 设为 `1` 关闭看门狗 |

`--selftest` 参数：打印 `release / boot_completed / boot_mode / timeout / disable` 并写 kmsg，用来在 recovery 或正常系统验证静态二进制的 system property 读取是否正常。

## 构建

- ROM 整包：`device.mk` 已加 `m3x_bootguard` 与 `init.m3x_bootguard.rc`，全量构建自动编入 `/system/bin/m3x_bootguard` 与 `/system/vendor/etc/init/init.m3x_bootguard.rc`。
- 手工静态二进制（本次用于立即部署，NDK r21e）：

```sh
CC=/home/user/ndk/android-ndk-r21e/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang
STRIP=/home/user/ndk/android-ndk-r21e/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip
$CC -O2 -static -Wall -Wextra -Werror -o m3x_bootguard device/meizu/m3x/bootguard/m3x_bootguard.c
$STRIP m3x_bootguard
```

产物：`dist/bootguard/m3x_bootguard`（aarch64 静态 ELF，md5 `48773bd686ca52828ce8f84aa1a937a0`，606576 B）。

## 部署（设备必须在 recovery，`adb get-state` = recovery）

```sh
cd /Users/xing/WorkBuddy/2026-12-20-14-33-28/m3x-rom
tools/bootguard/deploy_recovery.sh
# 需要同时把 boot 写回 p25（boot-ci59.img，16MB 分区内 7.65MB，skip_initramfs root=p29）：
tools/bootguard/deploy_recovery.sh --boot-image dist/boot-ci59.img
```

脚本做的是：push 到 `/tmp/bootguard` → 先跑 `m3x_bootguard --selftest` 确认静态二进制的属性读取正常（输出须含
`release=<数字>`，否则中止安装）→ 挂载 `/dev/block/mmcblk0p29` 到 `/tmp/p29` → 写
`/tmp/p29/system/bin/m3x_bootguard`（755）与 `/tmp/p29/system/vendor/etc/init/init.m3x_bootguard.rc`（644）→
host/device md5 对比 → `sync`/`umount`；给了 `--boot-image` 时再备份 p25 到 `/tmp/bootguard/p25-backup.img`，
`dd` 写 p25 并回读前 N 字节做 md5 校验，成功后把该备份 pull 到 `dist/bootguard/p25-backup-<时间戳>.img`。
设备侧脚本：`tools/bootguard/device_install.sh`。

## 部署后的判据

- recovery 内：`md5sum /tmp/p29/system/bin/m3x_bootguard` = `48773bd686ca52828ce8f84aa1a937a0`，rc 文件存在。
- 正常开机（adb）：
  - `adb shell /system/bin/m3x_bootguard --selftest` 输出 `boot_completed=1`；
  - `adb shell getprop init.svc.m3x_bootguard` 期望 `stopped`（oneshot，成功后退出）或启动早期曾为 `running`；
  - `adb shell ls -l /cache/m3x_bootguard` 有 `boot_ok.txt`、`events.log`，`attempts` 为 `0`；
  - `adb shell dmesg | grep m3x_bootguard` 有 `started: timeout=240s` 与 `boot_completed=1 after ...s, exiting`。
- 卡住验证（可选）：`adb shell setprop persist.m3x.bootguard.timeout 60` 后制造不开机状态，60+ 秒后应看到
  `/cache/m3x_bootguard/last_timeout.txt` 且设备自动进 recovery（recovery 内 `adb devices` 可见）。
- 回退：`setprop persist.m3x.bootguard.disable 1` 立即关闭后续触发；删除 p29 上两个文件即完全移除。

## 2027-01-02 状态

- 代码已进 device 树；ci-modules `53251275723` success，release `mods-17` 已产出 AOSP 编译的 `m3x_bootguard`
  （20,088B，md5 `9715e843bc14f453ace85b921778501b`）与 `init.m3x_bootguard.rc`（md5 `f31bf5f6128cd32236fb1d667816ca6a`）。
- 设备在 fastboot 时 `fastboot flash boot dist/boot-ci59.img` 被 LK 拒绝（`FAILED (remote: 'Permission Denied!')`）；
  `fastboot boot` 经三镜像复测均 `FAILED (remote: 'unknown command')`（LK 不支持 boot；此前 `Booting OKAY`
  疑为此前 `getvar all | head` 遗留响应误读），`recovery-ci59.img` 自身 cmdline 还带 `skip_initramfs root=/dev/mmcblk0p29`。
  p25 仍是旧 k354，boot-ci59 与 bootguard 尚未落到设备；设备进 recovery 后跑上面的部署脚本（Mac 后台 watcher 已挂，
  检测到 recovery 自动部署）。
- `a4a82db` 补 power HAL 打包：`device.mk` 新增 `android.hardware.power@1.0-service` 与
  `android.hardware.power.stats@1.0-service.mock`。依据：boot_new.log 中 `IPower/default` 等 805 次、
  `IPowerStats/default` 等 13 次，manifest 声明了 power 1.0 但此前只打接口库，`vendor.power-hal-1-0` 从未启动。
  同一日志确认 system_server 每 71s 被 Watchdog 杀的卡点是 `Debug.getMemoryInfo → libmemtrack → IMemtrack/default`
  服务缺失（804 次），mods-16 的 `memtrack.mt6757.so` 即修复该点；新整包 run `53255361503` 同时包含 bootguard 与 power 修复。
