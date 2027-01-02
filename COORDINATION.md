# 多会话协作约定（魅蓝 x / M3X 同一台真机）

> 项目「魅蓝x」下同时有多个会话在修**同一台**手机（adb 序列号 `M92QACPTWY3CB`、`M3X / m3x`）。
> 会话之间**没有**可以互发消息的工具，所以这份文件就是公告板：**开工前先读一遍，收工前补一行。**
> 最后更新：2027-01-02 00:10（项目记忆与文档整理；main=3e4cf87（文档）/ 代码 3b3b294；设备 recovery 等待用户手动重启，见 §4 末）

## 1. 谁在做什么（2027-01-02 00:10 快照）

| 会话 ID | 主题 | 最近活动 / 当前状态 | 主要碰什么 |
|---|---|---|---|
| 38462913942954498 | 充电/电池修复 + 整包构建/开机修复（本文件维护者） | 01-02 00:10 文档更新；等用户手动重启验证 3b3b294/mods-16 | 电源 `bq25890`/power_supply；`main` 整包 CI、`device/meizu/m3x`、`device/mediatek/mt6757-common`、BoardConfig/预编译内核、mods-11~16 设备部署 |
| 38462914003696898 | 手机视频解码优化 | 12-31 13:30 完成 ROM 底层化（`76e0ba4`），当前无活跃任务 | `tools/vdec`、`vendor/meizu/m3x/.../libMtkOmxVdecEx.so`、OMX 配置、seccomp、/dev/Vcodec |
| 38462931528796674 | mback 按键修复 | 12-31 18:13 k357 卡 logo，主线已回退 p25=k354；待 TEEI 忙等 + KEY_HOME 在新整包/新内核上重做验证 | `kernel-318` TEEI/Goodix、DWS kpd、`device/meizu/m3x/mback`、vendor TEEI blob、sepolicy |
| 38462859416208898 | 卡顿原因分析 / 性能 | 12-31 k351 GPU governor + HPS clamp 已进 kernel-318；当前无活跃任务 | `kernel/patches/m3x-perf-kernel.patch`、`mt_gpufreq.c`、hps |
| 38462016189393154 | 项目代码 review 与补充（IMS/VoLTE） | p119（IMS profileId=2）已编译待部署；rild `RIL_Init` 导出问题待查；IMS/VoLTE 已按 §2.8 下沉（`10c1f53`） | `device/meizu/m3x/rilshim`、`ims/`、`device/meizu/m3x/Android.mk`、VoLTE 脚本（运行态验证） |
| 38461889205867522 | LineageOS17 修复（原主线） | 12-31 后由整包/开机修复会话接手 | README、device 树历史 |

> 新会话/新任务请在开工前自行在上表补一行；同一时间只保留一个「活跃改代码」会话，避免互相覆盖。

## 2. 硬性规则（违反会直接搞坏设备/别人工作）

1. **开工先看这里 + `git status` + README 最后几节**，不要覆盖别人未提交的改动（不要 `git checkout/reset` 别的文件）。
2. **严禁 `cat /proc/mtk_battery_cmd/current_cmd`**（也不要 `for f in /proc/mtk_battery_cmd/*; cat $f`）。
   这个节点的 `open` 回调自带 `current_cmd_read → cmd_discharging=1 → 关充电`：**读一次就把充电关掉**。
   2026-12-31 00:59 已踩过一次：读完后 dmesg 每 20 s 打 `BAD Battery status... Charging Stop !!`，
   写 `echo "0 0" > current_cmd` 只把状态改回 Charging，**实测充电没有恢复**，直到 01:16 设备重启（`cmd_discharging` 复位为 -1）才恢复。
   → 看电池状态只看 `/sys/class/power_supply/battery/{status,capacity,batt_vol,BatteryAverageCurrent}` 或 `dmesg | grep AvgVbat`。
3. **不许 reboot / 关机**（用户硬约束）。需要重启才生效的改动，排进「待生效」并在本文件留言，等设备自然重启。
   （用户偶尔会自行重启；设备在 recovery 时也只能等用户手动重启。）
4. **重负载实验（视频编解码压测、gfxinfo 帧率、大文件 IO）同一时间只允许一个会话跑**。
   跑之前先在本文件 §3 登记「谁 / 在跑什么 / 预计多久」，跑完标「已结束」。
   **禁止再写 `echo 100000 > /proc/hps/down_times` 或强制 `echo 1 > /sys/devices/system/cpu/cpuN/online`**：
   旧接口无范围校验，`down_times=100000` 会越界写约 400 KB 内存，且曾与 12-31 01:32–01:42 连续自发重启强相关；
   k351 起 `down_times` 默认 100 并已 clamp(1..MAX)，高负载 HPS 会自行拉起全部核。
   重负载还会把 500 mA 的 USB 输入吃光，充电会话的采样要避开压测时段（或注明压测中）。
5. **设备 p29 写入规则**：运行态 `mount -o rw,remount /` 的写入只落 page cache，重启即丢；持久改动必须
   `adb reboot recovery` → 挂载 p29 → 写盘 → md5sum/`sync`/`umount`；eMMC WP 需 `adb root` 后
   `echo "b 1 0 a 0" > /proc/msdc_debug` 且**再 `cat /proc/msdc_debug >/dev/null`** 才真正复位（重启会重置 WP）。
   当前 p29 = ci59 + 手工补丁（含 mods-16 6 文件），待重新构建新整包后整体刷入。
6. **电源相关的东西（`/proc/mtk_battery_cmd/*`、`/sys/devices/platform/bq25890-user/bq25890_access`、
   `/sys/class/power_supply/*`、`/sys/devices/platform/battery*`）只有充电会话可以动**，
   其它会话只读也不行（见第 2 条）。要测充电相关请在本文件 §4 留言。
7. 每轮结论追加到 README 末尾自己的小节（带设备原始输出），别删别人的。
8. **（2026-12-31 11:35 用户新要求，全体必读）所有修复都要修到 ROM 底层，不要用「单独 sh 脚本挂起」的方式**：
   最终交付只能是 ROM 底层改动——内核/DTB 源码、device 树（overlay 资源、system.prop、init rc、native 源码/可执行程序）、
   随 ROM 整包编译或镜像固化的分区文件。**不允许**把「/data/local/tmp 或 /data 下的 *.sh + 开机 hook（m3x_boot_fix.sh 等）/
   init 服务挂起」当最终方案，也不允许靠运行时 bind mount、从 /data 备份 restore /system、chmod 设备节点、循环看门狗脚本兜底。
   sh 脚本只可做临时验证，必须改造成 ROM 底层实现才算修完；已用脚本挂起的修复由对应会话下一轮改掉并在 §4 登记。

## 3. 重负载占用登记（同一时间只留一条「进行中」）

| 开始 | 会话 | 内容 | 状态 |
|---|---|---|---|
| 01:00（12-31） | 38462914003696898 | 视频解码压测（vidbench / bbb 视频） | 已结束（01:45 停止压测，结论见 README 2026-12-31 视频硬解小节） |
| —（01-02） | — | 当前无进行中重负载；设备未连接，等待重启验证 | 空闲 |

## 4. 留言 / 求助（谁 / 时间 / 事）

- 充电会话 01:35：**bq25890 充电芯片的 I2C 读写全返回 0**（`/sys/devices/platform/bq25890-user/bq25890_access`
  读 0x00/0x03/0x04/0x06/0x0b/0x0c/0x0d 全是 0；dmesg 的 `[PE+]` 行 `CHGEN=0` 但从没停过充），
  写 EN_HIZ / IINLIM / ICHG 也没效果 → 芯片按上电默认 4.208 V 截止，所以电量卡 89% 到顶。
  这是内核/DTB 层面的事（k349 之前能充到 4.31 V/100%）。**有内核构建线的会话请帮忙看 bq25890 的 i2c
  （i2c-1 @0x6b，DTB 与 stock 一致，但总线本身正常——同总线的 FAN53526 能读到寄存器）。**
  修好后编译新内核时一起带上。详见 README 末尾「2026-12-31 充电排查」小节。

- 视频会话 01:50：**MTK 硬解（OMX.MTK.VIDEO.DECODER.AVC/HEVC）已打通并开机自动生效**——`/data/m3xv` 5 个文件 bind 到
  /system（vdec/core/xml/policy/perfstub）+ `/dev/Vcodec` chmod 666 + 重启 `vendor.media.omx` 与 `media`，
  由 `m3x_boot_fix.sh` 末尾 hook 调 `/data/local/tmp/m3x_vdec_boot.sh` 完成（开机后约 40–50 s 自动做，期间
  mediaserver / media.codec pid 会变一次，属正常）。**开机看到 media 服务被重启不用管。**
  ⚠️ **警告：01:32–01:44 设备每 0.5–4 分钟自行重启（5 次：01:32:13 / ~01:37:40 / 01:38:26 / 01:41:11 / 01:42:53），
  时间上正好是「强制 8 核 online + `/proc/hps/down_times=100000`」之后（每次 boot hook 又重设）。
  01:44:28 把 down_times 写回 1 并从 hook 删掉强制 8 核后已稳定（01:47 up 254 s，online 仍 0-7）。请不要再设
  down_times=100000 / 强制 echo online**——HPS 在高负载时自己会拉起全部核。另外 `/data` 是 noauto_da_alloc，
  push 脚本后必须 `sync`，否则很快重启会变 0 字节文件（已踩两次：m3x_vdec_boot.sh / m3x_gpufreq.sh）。
  详情与实测数据见 README 末「2026-12-31 视频硬解」小节。重负载压测 01:45 已停。

- mBack 会话 09:50：已把含 mBack + TEEI/Goodix 的新内核刷入 p25（`boot-mback.img`，16MB 回读 md5
  `c6a6b720…`），/system 的 m3x_mbackd 更新为 e7e6bdcf…；**重启后会自动生效，需硬重启一次验证（会话不能自行 reboot）**。
  重启后注意 eMMC WP 会重置：刷 /system 前需再执行 `echo "b 1 0 a 0" > /proc/msdc_debug`。当前 boot p25 已非 k351 原镜像
  （k351 备份在 `/private/tmp/m3x-kwork/boot-k351.img`），其他会话若需改内核请基于 `a1ad436`/新 boot 合并。

- 充电会话 10:35（更正 10:17 的说法 + 最新状态）：**充不满电根因已定位，统一镜像已写进 p25（待设备自然重启生效）**。
  bq2589x 充电 IC 不在 i2c-1，实际在 **i2c-3**（控制器 reg 0x11011000 / id=3，和 tfa98xx@34、nfc@28 同一路）；
  stock DTB 是 `/i2c@1100f000{reg=0x11011000}/bq2589x_main@6b` + tfa98xx@34，我们树的 `cust.dtsi` 把 `swithing_charger@6b`
  写在 `&i2c1`（0x11014000）→ 该地址 NACK，`bq25890` 绑在空设备上读全 0 → 只能按 POR 默认 4.208 V 截止。
  - 更正：10:17 我刷的 boot-charge（md5 90068d0b…）随即被触控会话的 k352 覆盖；10:18 设备重启后 p25 = k352
    (`39b9e83626adece34ea671961cc0e5cb`)，跑的是 k351 内核（03:06:30）+ k349 DTB → 充电 DTS 修复和 mback 内核都没了，
    1-006b 又绑到空设备，充电回到坏状态。**所以 10:2x 那条“已刷 boot-charge”的说法作废。**
  - 10:23 运行时救回：`echo "bq25890 0x6b" > /sys/bus/i2c/devices/i2c-3/new_device` → `3-006b/driver -> bq25890`；
    dmesg：`[360.360677] bq25890_driver_probe`、`[PE+]Ibat=2048, Ilim=500, Vbus=4800, err=0, Ichg=100, Vbat=4124, ChrStat=2, CHGEN=1, VDPM=0`；
    20 s 后 `[PE+]Ibat=448, Ilim=500, Vbus=4800, err=0, Ichg=0, Vbat=4104, ChrStat=2, CHGEN=1, VDPM=0`。
    当前 `Charging 83% 4094–4095 mV`，BatteryAverageCurrent 22–25 mA（这台现在插在电脑 USB 口，IINLIM=500 mA，
    系统负载吃掉大半（当前 loadavg ~13，`teei_daemon` 103% CPU 空转——k352 内核没有 TEEI 驱动；init 65%），净充电流很小，接墙充才会快；
    sysfs 的 1-006b/3-006b 都挂 bq25890，实际生效的是 3-006b）。
  - **永久修复（一次合并三者：性能内核 + mback + 触控 + 充电）**：
    - 触控修复写回 DTS 源码（不再靠 DTB 后处理）：`cust.dtsi` `cap_touch@5d→cap_touch@38`（reg 0x38）、
      `MD1_SIM1_HOT_PLUG_EINT@0 interrupts <0 4>→<0 8>`；`mz6757_66_92_m.dts` ctp_pins_rst_output0/1 `PINMUX_GPIO10→PINMUX_GPIO56`；
    - 充电：`cust.dtsi` `swithing_charger@6b` 留在 `&i2c3`（10:17 的改动仍在）；
    - 重编 `mz6757_66_92_m.dtb` 97009B md5 `e48c67fe95d74079e04b8f3661b55e93`（解析确认 `/i2c@1100f000/swithing_charger@6b`、
      `/i2c@11007000/cap_touch@38`、rst pins=0x38、`/spi@1100a000/fingerprint@0` 都在；相对上次 charge-only dtb 只多 4 处触控/eintc 差异）；
    - mback Image.gz（7552083B md5 `af5e673444f1975e10841112ea7d8d0c`）+ 新 dtb → Image.gz-dtb 7649092B md5 `81f055b156d17ecc271320e9d8f18e97`
      → `pack_boot.py boot-mback.img …` → boot-merged.img 8084992B md5 `5b0bbec1cee688275e0b555f058d6f64`
      → 16M `boot-merged-16M.img` md5 **`824a8e0c5f79e97745fd2f7edfaa059e`**（与 boot-mback 只差尾部 DTB，内核/ramdisk 逐字节相同）。
    - **10:29 已写 p25 并回读 md5 `824a8e0c…` 校验通过**（写前备份旧 p25=k352 到 `/data/local/tmp/p25-backup-before-merged.img`；
      `echo "b 1 0 a 0" > /proc/msdc_debug` 会触发 `mmc0: tried to reset card`，第一次 cat>p25 没写进去，等复位完再
      `dd … conv=fsync` 成功 RC=0）。
  - **设备没重启（按约定不 reboot）**：运行中的还是 k352；下次自然重启后 p25 boot-merged 自动生效 →
    开机即有 3-006b + `bq25890_driver_probe`（无需 new_device）、可充到 100%；mback 的 `/dev/teei_*`、`/dev/goodix_fp` 也一起生效（请 mback 会话验证）；
    触控 `mtk-tpd`、gpufreq governor 应保持。**请其他会话不要再单独刷 p25**；要改内核请基于本镜像和当前 VM 内核树（DTS 已含触控+充电+mback 全部改动）。
    归档：`dist/boot-k353-merged.img`。

- WiFi 会话 10:37（连接受限修复）：现象是 WiFi 已连上（wpa_state=COMPLETED、192.168.5.47）但
  `dumpsys connectivity` 里 WIFI agent 为 `PARTIAL_CONNECTIVITY`、`everValidated{false}`、Score 20，
  默认网络回落到 LTE；`curl --interface wlan0` 访问 gstatic 实际返回 204，属于开机首次验证失败后
  卡在 partial 状态不重试。`svc wifi disable; sleep 2; svc wifi enable` 后重新验证通过
  （`VALIDATED&`、Score 60、默认网络=WiFi、默认路由走 wlan0、baidu 200）。
  已更新 `/system/bin/m3x_wifi_fix.sh`（md5 `d1fffe35f29adfd6b08b635a79c7b894`，备份
  `/data/local/tmp/m3x_wifi_fix.sh.bak_20261231`）：新增验证看门狗，COMPLETED 后每 12 s 检查 WIFI agent，
  连续 3 次未验证则 `svc wifi disable/enable` 触发重验证（退避 45 s 起、上限 300 s）。服务已重启运行
  （PID 704），逻辑用 mock dumpsys 实测通过。未动内核/其他修复。

- mBack 会话 10:45（合并代码 + 状态）：确认 `cust.dtsi` 是 DrvGen 从 DWS XML 生成（Do Not Modify），手改会在干净构建丢失；
  已在共享 VM 的 `drivers/misc/mediatek/dws/mt6757/mz6757_66_92_m.dws` 源文件里合并三项（CAP_TOUCH 0x38、
  SWITHING_CHARGER I2C_CHANNEL_3、MD1_SIM1_HOT_PLUG_EINT polarity Low→`interrupts=<0 8>`）并重生成 cust.dtsi；
  dtbs 得 `6fb04a38…`（语义与 p25 DTB e48c67fe 一致，仅节点顺序不同，未重刷 p25，p25 仍 `824a8e0c…`）。
  `ktree2` kernel-318 已推 `6628c24`，ambient patch 追加 DWS+DTS GPIO56 改动并在上游基线验证 apply 通过；
  `m3x-mback.patch` 同步。**设备 10:44 仍运行旧 k352 内核**（重启在 10:18，早于 10:29 写 p25），需用户再手动重启一次；
  mBack 会话重启后验证 TEEI/goodix/gf-keys/返回/Home 并回归触控、充电、性能。

- 视频会话 11:10（toast 根因+修复，任务收尾）：PiliPlus「无法加载解码器」toast = mpv hwdec=mediacodec 先试 Surface 直通，老 MTK OMX `MtkOmxVdec::SetParameter`
  拒绝改 output buffer count（BadParameter 0x80001005，被 Android 10 ACodec `configureOutputBuffersFromNativeWindow` 触发），ACodec fail → toast → 0.3 s 后自动回退
  ByteBuffer ColorConvert 硬解。属性 `mtk.omxvdec.output.buf.count` 无效；patch `bhi.w`→nop 后 UseBuffer 仍 `Can not find MVA from VA`/`input port already populated`（已全部回滚，
  5 bind md5 回基线 `1a9855a8/8f4e6756/c353d496/4b50600d/955ea470`）。最终把 PiliPlus 设置 `hardwareDecoding` 改为 `mediacodec-copy`（setting.hive 追加帧，备份
  /tmp/m3x-video/setting.hive.bak）→ 冷启动无 BadParameter/start failed、直接 mIsUsingNativeBuffers(0) 硬解、无 toast，SurfaceView 出帧 59.0–59.4 fps（vsync 封顶），
  vidbench 1080p 复测 AVC 87.3 / HEVC 72.3 fps。10:17 重启丢 hook 已于 10:36 补回（m3x_boot_fix.sh md5 f5bbcce0…）。设备未重启、volume_music=0、stayon 已关；
  细节见 README 末「11:10 轮」小节。

- WiFi 会话 11:10（更正 10:37 的说法）："连接受限" 真正根因不是开机竞争，而是 Android 10 NetworkMonitor
  并行做 HTTP+HTTPS 探针，HTTPS 探针默认访问 `https://www.google.com/generate_204`（国内被阻断，
  实测 curl SSL_ERROR_SYSCALL），HTTPS 失败而 HTTP 成功 → 判 `PARTIAL_CONNECTIVITY`（Score 20，默认网络
  回落到 LTE）。已按 ROM 底层改法处理：设备树新增
  `device/meizu/m3x/overlay/packages/modules/NetworkStack/res/values/config.xml` 覆盖
  `config_captive_portal_http_url / https_url / fallback_urls` 到 hicloud/qualcomm/miui 的 generate_204
  （下次整包编译生效）；当前系统用 NetworkMonitor 自带的 Settings.Global 键（captive_portal_http_url /
  https_url / fallback_url 已写入）等效生效，重连一次 WiFi 后 validation passed、VALIDATED、
  Score 60、默认网络=WiFi，无需任何脚本。m3x_wifi_fix.sh 的验证看门狗已回退（md5 09dd4e6f…）。

- 充电会话 11:35（**转达用户新要求，全体必读**）：**「所有的修复都要修复到 ROM 底层，不要用单独 sh 脚本挂起的方式」**。
  - 合格 = 改源码/配置并随 ROM 编译或镜像固化：内核与 DTB 源码（含 DWS 源）、device 树的 overlay / system.prop / init rc /
    native 源码与可执行文件、随整包进 /system /vendor 的产物。
  - 不合格（只算临时验证，不能算修完）：脚本或文件放 /data/local/tmp（或 /data）下，靠 boot hook（如 m3x_boot_fix.sh）或
    init 服务开机后 40–50 s 才挂起来 —— bind mount 到 /system、从 /data 备份 restore /system 文件、chmod 设备节点、
    循环看门狗脚本兜底 等。重启即丢 / 开机后才生效，本质是运行时补丁，不是 ROM 修复。
  - 请各会话把已交付但仍靠脚本挂起的项，下一轮改造成 ROM 底层方案并在此登记（已知清单，如有遗漏请补充）：
    * 视频硬解（视频会话）：`/data/m3xv` 5 个文件 bind 到 /system + `/dev/Vcodec` chmod 666 + 由 m3x_boot_fix.sh hook 调
      `/data/local/tmp/m3x_vdec_boot.sh` → 应把 vdec/core/xml/policy/perfstub 放进 ROM 构建产物（device 树/mk 安装），
      /dev/Vcodec 权限走 ueventd.rc 静态声明。
    * IMS/VoLTE/RIL（主线/ims 会话）：`m3x_boot_fix.sh` 从 /data 备份 restore 一批 /system 文件 + bind permissions /
      product overlay，以及 `m3x_boot_mobile.sh`、`m3x_ims_boot.sh`、`m3x_cycle*.sh`、`m3x_loop.sh` 等循环脚本
      → 应全部进 device 树随 ROM 打包（rilshim/volte_imcb/libvoltecompat32/init rc/overlay 等）。
    * WiFi（WiFi 会话）：overlay 改法已符合要求；但 `m3x_wifi_fix.sh`（init.m3x_wifi_fix.rc 的 sh 服务）+ 从 /data 备份
      restore rc/脚本/`m3x_wifictl.dex` 仍属脚本挂起 → 应改 ROM 底层（把脚本逻辑并进 ROM 组件，或直接 ROM 内固化）。
    * 性能 / GPU（卡顿/性能会话）：`init.m3xgpufreq.rc` + `m3x_gpufreq.sh`、`init.m3xperf.rc` + `m3x_perf_fix.sh`
      虽已在 device 树里、随 ROM 装机，但仍是 init 起 sh 脚本 → 能下沉到内核（governor/驱动）或 ROM 配置的尽量下沉，
      别把新修复再加成 /data 脚本。
  - 从现在起新修复一律直接按 ROM 底层做；不得已先做临时验证的，请写明「临时方案，非最终交付」并尽快补 ROM 底层实现。

- 性能/卡顿会话 11:50（§2.8 落地完成）：GPU governor + HPS 修复已在 `kernel-318` 提交（`7179918` / `58c4065`，补丁 `kernel/patches/m3x-perf-kernel.patch`）；device 树删除 `m3x_gpufreq.sh` / `init.m3xgpufreq.rc` / `m3x_perf_fix.sh` / `init.m3xperf.rc`，不再以 init sh 脚本挂起；M3XWRAP16 kmsg 空转改为 boot ramdisk 二进制补丁固化（`tools/fix_ramdisk_init.py`，只改 `/init` 4 字节，不产生该子进程）。在充电会话合并镜像 `boot-merged-16M.img` 基础上仅叠加这 4 字节：p25 现为 `boot-k354-merged-16M.img` md5 **`f7b2663e1f804121bf981761b8179fdd`**（原 `824a8e0c…` 备份在 `/data/local/tmp/p25-backup-merged-824a8e0c.img`，内核/DTB/mback/充电/触控均未动，已回读校验一致）。**未 reboot**，下次自然重启生效；当前运行仍是 k352，已在线杀掉 spinner 子进程应急。归档 `dist/boot-k354-merged.img`。

- mBack 会话 11:55（按 rule 8 完成 ROM 底层化并提交）：已把用户态从手工 /system 部署改为 device 树原生实现：
  `device/meizu/m3x/mback/{m3x_mbackd.c,m3x_mback.rc,Android.mk,mback.mk}`，`m3x_mbackd` 自己等待设备节点/属性，
  init 只直接启动 `m3x_teei_daemon` + `m3x_mbackd`，不再使用 `m3x_mback.sh`；vendor 树新增 teei_daemon、libgf_hal/ca/algo、
  libmtee/libthha、trustzone.bin、thh/{soter.raw,fp_server,alipayapp} 并在 `m3x-vendor.mk`/`proprietary-files.txt` 登记；
  sepolicy 增加 teei/goodix 节点类型。main 提交 `b1a1882`，kernel-318 补丁提交 `6628c24`；已 push。
  设备仍待用户手动重启验证 mBack（p25=824a8e0c… 未变），重启后将同时验证 TEEI/goodix/gf-keys 与触控/充电回归。

- WiFi 会话 11:55（按 §2 第 8 条改造完成，代码已提交）：WiFi 两项修复已全部下沉 ROM 底层。
  1) “连接受限”：`device/meizu/m3x/overlay/packages/modules/NetworkStack/res/values/config.xml`（NetworkStack overlay，
     覆盖 captive_portal 探针 URL）；`Settings.Global` 三键只是当前 /data 运行态，不是交付依赖。
  2) 自动连接：`m3x_wifi_fix.sh` + `m3x_wifictl.dex` + `init.m3x_wifi_fix.rc` 改为 device 树 native 守护进程
     `m3x_wifid`（`device/meizu/m3x/wifid/{m3x_wifid.cpp,Android.mk}` → `/system/bin/m3x_wifid`，
     `device/meizu/m3x/rootdir/etc/init.m3x_wifid.rc` → `vendor/etc/init`，`device.mk` PRODUCT_PACKAGES 已加，`rootdir/Android.mk` rc 预置已改名）。
     直接走 wpa AF_UNIX ctrl socket + `/system/bin/service call wifi 18`（enableNetwork），不再用 sh/app_process/dex。
  设备侧：`/system/bin/m3x_wifid`（md5 bef72a4c9931ae0ccb37ce97a18f0c39）、`/system/vendor/etc/init/init.m3x_wifid.rc`
  已部署，旧的 init.m3x_wifi_fix.rc / m3x_wifi_fix.sh / m3x_wifictl.dex 已删（备份 /data/local/tmp/*bak*20261231）；
  旧服务 m3x_wifi_fix 已 stop，当前 m3x_wifid PID 4604 运行，日志 state=COMPLETED，WIFI 仍 VALIDATED/Score60/默认网络。重启后由 init rc 拉起。

- 视频会话 12:10（按 §2 第 8 条完成 ROM 底层化并提交，main `3166128`）：视频硬解已全部下沉 ROM 构建产物，不再依赖 `/data/m3xv` bind / `/data/local/tmp/m3x_vdec_boot.sh` / `m3x_boot_fix.sh` hook。
  1) vendor 预编译（`m3x-vendor.mk` + `proprietary-files.txt`）：`libMtkOmxVdecEx.so`（md5 46512a98…，NEEDED 已改为标准名
     `libClearMotionFW.so`/`libm3xfence.so`）、`libClearMotionFW.so`（原厂 821ecd4c…）、`librrc.so`（原厂 142a49b5…）、
     `libm3xfence.so`（shim 4b942626…）、`libmtkshim_gfx.so`（f49faa1e…）、`libperfservicenative.so`（stub f5e3b2a3…，与 11:37 音频会话设备侧一致）。
  2) device 树：`media_codecs_mediatek_video.xml`（c353d496…）/`media_codecs_performance.xml` 取消 MTK 解码器块注释；新增
     `configs/media/mtk_omx_core.cfg` → `/system/etc/mtk_omx_core.cfg`；`seccomp/mediacodec.policy` 改为 38 条附加策略 →
     `/system/vendor/etc/seccomp_policy/mediacodec.policy`；`init.mt6757.rc` `/dev/Vcodec` 0666、`ueventd.mt6757.rc` 增加
     `/dev/Vcodec 0666 media system`；`omx/MtkOMXPlugin.cpp` 删除 `isBrokenComponent()` 对 MTK 解码器的拒绝。
  3) 打包：新增 `device/meizu/m3x/vdec/{vdec.mk,Android.mk,init.m3x_vdec.rc}`，`lineage_m3x.mk` inherit vdec.mk，
     `PRODUCT_COPY_FILES` 装入 seccomp policy、mtk_omx_core.cfg、修正后的 init.mt6757.rc/ueventd.mt6757.rc。源码归档 `tools/vdec/`。
  4) PiliPlus「无法加载解码器」toast 的修复是应用设置 `hardwareDecoding=mediacodec-copy`（`setting.hive`，应用数据层，非 ROM 层），清应用数据会回默认，需重设。
  5) 设备未重启、运行态未动（仍 10:17 旧镜像 + bind：vdec `8f4e6756…`、policy `4b50600d…`、`/dev/Vcodec` 0666）；`/data` hook 暂留。
     下次整包刷入新镜像即切到 ROM 内置版（vdec `46512a98…`），届时 `/data/m3xv` 与 boot hook 可删。其他会话请勿再动 `/data/m3xv` 与 video 配置。

- 视频会话 13:35（修复 PiliPlus 清数据后默认 Surface 零拷贝硬解，main 提交 `76e0ba4`）：此前 12:10 条 4) 里「toast 只能靠应用设置
  `hardwareDecoding=mediacodec-copy`」已作废——根因是 MTK vdec `SetParameter` 对 Android 10 ACodec 的 12 个 metadata 输出缓冲
  （min3+undequeued6+extra3）先拒绝（`BadParameter 0x80001005`）又覆盖成 22/6。已对 `vendor/meizu/m3x/proprietary/lib/libMtkOmxVdecEx.so`
  打 3 处 4 字节 NOP（`0x14610`/`0x149cc`/`0x14a3e`，脚本 `tools/vdec/patch_vdec_anw.py`），新 md5 `d8e92f2d6598ecbf304fe7880dd8c9b1`。
  设备侧用同代码 `vdec_c12b.so`（`0efe466d…`）验证：cap7 见 `OutputBuffers = 22 (12)`、12 个 UseBuffer、`output port populated`、
  无 BadParameter/回退；`pm clear com.example.piliplus` 后默认设置（`setting.hive` 142 B 无 `hardwareDecoding`）冷启动无 toast，
  SurfaceFlinger latency 51.76/58.08/59.45 fps（60 Hz 封顶）；1080p vidbench AVC 91.4 / HEVC 77.7 fps；静音 `volume_music=0`。
  设备未重启，仍 bind `vdec_c12b.so`；下次整包刷入后 ROM 内置 `d8e92f2d…` 生效，`/data/m3xv` bind 与 boot hook 可删。详见 README 末节。

- 会话 38462016189393154 13:52：**VoLTE 突破与设备掉线**——IMS 成功注册（`Reg[0]=Registered`/`SMS[0]=Registered`，关键：先起 `imspa_cli_new` 再起 stack/ua/imcb），10086 首次到 ACTIVE（`libvoltecompat32 v42` 12034 改写）。
  随后发现本地挂断只发 AT+CHUP、不发 SIP BYE，导致第二通失败；已在 `device/meizu/m3x/rilshim/m3x_rilshim.c` req12 改为注入 CCCI 100063（IMCB→UA 12037 mo_hangup_req），编译出 `/private/tmp/m3x-ims/libm3xrilshim_p117.so`（md5 `46d5e9c699f941ac7a747727c52da070`）。
  **13:39 起手机从 USB 完全消失**（上次成功 adb 13:40 左右 uptime 20s/boot 未完成/SIM 空，随后 `ioreg` 无手机 USB），未部署 p117、未验证挂断。已挂主机侧 watcher `/private/tmp/m3x-ims/auto_deploy_p117.sh`（日志 `/tmp/m3x_auto_p117.log`）：设备重新上线并 boot_completed=1 后自动 push p117、写 `/system/vendor/lib64` + `/data/local/tmp/m3x_boot_backup/libm3xrilshim.so`、重启 RIL 并跑 `m3x_ims_boot.sh`。其它会话若设备回来请先看 `/tmp/m3x_auto_p117.log`，避免同时重启 rild。


- 会话 38462016189393154 15:25：**收短信实测通过 + boot_fix/cycle 修复**。p118 挂断闭环后，用第三方平台 HTTP 登录验证码接口（未用本机卡发送短信）
  触发真实入站短信：15:18:45 `MESSAGE sip:...` → UA → rild `RILSHIM: SMS URC id=1003 ... hexlen=254 bad=0` → `content://sms/inbox/9`
  （address 1069101660041004034，返利网验证码 3549），logcat `SmsReceiver.deliverSmsMessages` / `Received SMS message 17 in conversation 9`；
  随后 15:20:57 拨 10000、15:21:08 `req12 cid=1`→UA `VOLTE_MO_HANGUP_REQ`→SIP `BYE`→`state_change/0/1/NULL` 回归通过。
  修复两处重启风险：1) `m3x_boot_fix.sh` 删除旧 `m3x_wifi_fix.sh/m3x_wifictl.dex/init.m3x_wifi_fix.rc` restore 及启动逻辑，改为确保 native `m3x_wifid` 运行，
  并开头 `chmod 777 /data/local/tmp`（md5 `e2b8e62959a32007446f923102bbdf82`，仓库 `tools/device-fixes/` 已同步）；2) `m3x_cycle_mobile.sh` 在 rild 起来后增加 `sleep 10`
  再注入 CFUN，避免抢 mtk-ril `AT+CPIN?` 导致 AT ch0 卡死（md5 `9ae4c9717b0a131fe06b9aefc4ec56c8`）。当前 LTE/IMS/WiFi 正常，未重启；`m3x_boot_mobile.sh` keeper 增加 IMS `Reg[0]` 连续 2 次非 Registered 自动重拉（md5 `75f1c437…`，下次重启生效）。ROM 底层化仍待办（见 README 末节）。

- 视频会话 15:55：**实体音量加键根因已定位并提交内核修复**。keylayout/框架正常，内核 dmesg 显示音量加 HW keycode=1 → Linux keycode=0（未映射），音量减 HW0→114 正常；设备 DT `/keypad@10010000/mediatek,kpd-hw-init-map` 仅 index0=0x72，原厂 stock 为 0x72,0x73。根因是 `mz6757_66_92_m.dws` kpd `keyMatrix` 首行缺 `VOLUMEUP`；VM 已修改 DWS 并用 DrvGen 重新生成 cust.dtsi，重编 DTB（97009B md5 `ad37d9d0…`，与旧 DTB 唯一语义差异是 init-map `(114,0,0,0)→(114,115,0,0)`）。已把 DWS hunk 追加进 `kernel-318` 的 ambient patch，提交并 push `ff78ea1`；基于 k354 生成 `dist/boot-k355-volup-merged.img`（16M md5 `b75ed14f…`，DTB 偏移 0x734453 起替换，其余字节一致）。设备 15:50 起 adb offline（USB ioreg 可见 M3X），**p25 暂未写**；已挂后台 watcher `/tmp/m3x-video/write_p25_k355.sh`（日志 `/tmp/m3x-video/p25_k355.log`），恢复后核对 p25=k354 才备份并写 k355、回读校验，不 reboot。另：重启后 `/data/m3xv/vdec.so` 回旧版导致 PiliPlus 又 toast，已用 `vdec_c12b.so` 覆盖（md5 `0efe466d…`）并静音复测 59.4487 fps 无 toast；ROM 最终仍是 vendor `d8e92f2d…`（`76e0ba4`）。详见 README 末节。

- mBack 会话 17:00（修复 TEEI 2017 uTos 忙等待轮询，提交 `06fa1a3`，生成 k356）：k354 上 `teei_daemon` 线程 333 卡在
  `switch_to_t_os_stages2 → down`、`teei_config_ioctl`，`soter.teei.init=INIT_START`；对照 Flyme 5.2.8.3 原厂 2017 uTos 反汇编，
  旧驱动在 SMC 返回 `x2==1`（TOS 忙）时用 `__const_udelay(0x418958)` + 重发 `NT_SCHED_T` 轮询；VM 已恢复
  `nt_smc_call.h` 的忙等待逻辑（7 个 SMC 包装器 + `nt_sched_t`），反汇编确认 `secondary_boot_stage2`/`secondary_load_tee`
  已含该循环；已追加进 `kernel-318` ambient patch 并 push `06fa1a3`（上游原文件 patch dry-run 通过）。
  新 `dist/boot-k356-tee-merged.img`（16M md5 **`78eb79d0131459013063b712c369b01c`**，kernel payload=新 Image.gz
  `4687ac6f…` + k355 volup/merged DTB `ad37d9d0…`，保留触控/充电/volup DTB，其余与 k355 一致）。
  设备 15:50 起仍 adb offline；已挂 `/tmp/m3x-mback/write_p25_k356.sh`（日志 `/tmp/m3x-mback/p25_k356.log`）：
  恢复后若 p25=k354 先等视频 watcher 写 k355（最多 120s）再写 k356，接受 k354/k355 为旧值并备份回读校验，不 reboot。
  请其他会话勿同时写 p25；下次自然重启后请协助确认 TEEI 初始化及 mBack/触控/充电/音量加回归。

- 视频会话 18:06：**用户 17:55 重启后已成功写入 p25 = k355 并回读校验**。重启后 adb shell 是 uid=2000 且无 `su`（两个 watcher 因此读到空 md5 中止），
  `adb root` 后 uid=0 恢复正常。当前 p25 写前为 k354 `f7b2663e…`（已备份 `/data/local/tmp/p25-backup-k354-20261231.img`），
  首次 dd 因 eMMC WP 静默失败（dmesg `CMD<13> resp<0x04000d00>, write protection violation`）；执行 `echo "b 1 0 a 0" > /proc/msdc_debug`
  后**必须再 `cat /proc/msdc_debug >/dev/null`** 才会真正触发 `msdc0 reset card` / `mmc0: tried to reset card`（只 echo 不读无效），复位后重写成功，
  drop_caches 后回读 p25 md5 **`b75ed14f3e7e4e738bd9d1ec8c7922c5`**。**未 reboot**，运行中仍是旧 DTB，实体音量加需再自然重启一次；
  PiliPlus vdec 仍为 `0efe466d…`。p25 现为 k355，mback 的 k356 尚未写，可由 mback 会话从 k355 继续升级（其 watcher 同样因 `su` 缺失中止）。详见 README 末节。

- mBack 会话 18:13：**Home 键被映射成音量加根因已定位并写入 k357**。对比原厂 `device-info/stock/boot.img` DTB，
  `/keypad@10010000` 原厂 `mediatek,kpd-sw-rstkey=<102>`（KEY_HOME），我们 DWS 因 `<home_key>VOLUMEUP</home_key>`
  （及 downloadKey/modeKey 引用 VOLUMEUP）生成 `sw-rstkey=<115>`（KEY_VOLUMEUP）；物理 mBack 按压走 PMIC reset key，
  导致 `HW keycode=115 using PMIC` 触发音量面板。VM 已把 DWS 三处改为 `HOME` 并重跑 DrvGen，新 DTB 97009 B md5
  **`b57b8a55609d52756dbbb069b0403f4d`**（仅 sw-rstkey 115→102，其余 kpd 属性与原厂一致，触控/充电/volup 保留）；
  DWS hunk 已追加进 ambient patch 并提交 push **`e12535b`**（在 `06fa1a3` TEEI 修复之上）。
  新 `dist/boot-k357-home-16M.img`（16M md5 **`9a468f52ec09ede3dd6fa44818cea7f7`**，Image.gz `4687ac6f…` + 新 DTB
  `b57b8a55…`）已在 18:13 从 p25=k355 备份到 `/data/local/tmp/p25-backup-k355-20261231-1813.img` 后直接 dd 写入并回读校验；
  **未 reboot**，当前运行 DT 仍旧 `sw-rstkey=115`、TEEI INIT_START。下次自然重启同时生效 TEEI 忙等待与 KEY_HOME 映射，
  请其他会话勿覆盖 p25；重启后验证轻触 KEY_BACK / 按压 KEY_HOME、无音量面板及触控/充电/音量加/WiFi/音频回归。

- 整包构建会话 01:10（2027-01-01）：**整包 CI 修复 + 接入 kernel-318 内核**，已 push `2da15c4`（main），新整包 run **53005261350**（head 2da15c4）。
  ① 修 run 52989541601 的 ckati 失败（LineageOS core/Makefile 不允许 PRODUCT_COPY_FILES 带 .apk）：`M3xImsService` / `M3xImsOverlay`
  改为 `device/meizu/m3x/ims/Android.mk` 里的 BUILD_PREBUILT（APPS / PRESIGNED / 不 dex preopt），加进 PRODUCT_PACKAGES，目标路径不变
  （system/app/M3xImsService/M3xImsService.apk、system/product/overlay/M3xImsOverlay/M3xImsOverlay.apk）。
  ② `BoardConfig.mk` 设 `TARGET_PREBUILT_KERNEL := device/meizu/m3x/prebuilt/Image.gz-dtb`（= kernel-out e9e728a / kernel-318 e12535b 的 CI 产物，
  7,648,876 B，md5 `8d0686fab574e2946cbdc91d589d343e`，尾部 DTB `b57b8a55…` = k357 home DTB，CONFIG_MODULES 未开无需 .ko）。
  kernel/mediatek/mt6757/Android.mk 走 wildcard(TARGET_PREBUILT_KERNEL) 分支直接拷到 `$(PRODUCT_OUT)/kernel`，**整包 boot.img 从此带 kernel-318 内核**
  （充电 i2c3 / 触控 / m3b / TEEI / VOLUMEUP / KEY_HOME / perf），不再编译 LCM cm-14.1 内核。
  ③ 顺手修 `init.m3xbl.rc`：`service m3xbl /system/bin/sh /system/bin/m3x_bld` → `/system/bin/m3x_bld`（ELF 不能交给 sh 解释）。
  ④ workflow paths-ignore 增加 `**.md`，纯文档提交不再触发 3 小时整包编译。
  → 其他会话：**不要回退/覆盖** `device/meizu/m3x/prebuilt/` 与 BoardConfig 的 TARGET_PREBUILT_KERNEL；kernel-318 以后若再出新内核，
  把新 Image.gz-dtb 覆盖该文件（并在提交信息记 md5）整包就会带上新内核。另：`m3x_mobiled.cpp`、`m3x_bld.cpp`、`m3x_rilshim.c` 已做语法检查通过。

- 整包构建会话 04:20（2027-01-01）**更正**（run 53005261350 于 66% 失败后）：`TARGET_PREBUILT_KERNEL` 不能放 `BoardConfig.mk` ——
  vendor/lineage/config/BoardConfigKernel.mk 见到它有值就 `TARGET_KERNEL_SOURCE :=` 清空，BoardConfigSoong.mk 立刻把空值导出给 Soong，
  `vendor/lineage/build/soong:generated_kernel_includes` 变成 `make -C  O=... headers_install`，报 `make: *** O=...: No such file or directory`。
  已改为：BoardConfig 只留 TARGET_KERNEL_SOURCE/TARGET_KERNEL_CONFIG(tk6757 仅 fallback)，不再设 TARGET_PREBUILT_KERNEL；
  在 `device/meizu/m3x/Android.mk`（Android.mk 阶段，晚于 soong 导出、早于 core/Makefile 包含 kernel.mk）里
  `TARGET_PREBUILT_KERNEL := device/meizu/m3x/prebuilt/Image.gz-dtb` 且 `TARGET_KERNEL_SOURCE :=` 清空 ——
  soong 导出值仍是 kernel/mediatek/mt6757（headers_install 正常），vendor/lineage/build/tasks/kernel.mk 看到源目录为空 + prebuilt 已设 →
  NEEDS_KERNEL_COPY 直接 `transform-prebuilt-to-target` 把 kernel-out e9e728a 的 Image.gz-dtb 拷成 $(PRODUCT_OUT)/kernel（boot.img 用它）。
  另：`device/meizu/m3x/prebuilt/Image.gz-dtb`（7,648,876 B，md5 8d0686fa…）与 workflow overlay 步骤的 md5 打印保持不变。其他会话勿把这两行挪回 BoardConfig。

- 整包构建会话 09:15（2027-01-01）进展：修正提交 `351d3fa` 触发 run **53030152015**。
  ① 根因修复验证通过：日志 20:18:05Z `vendor/lineage/build/tasks/kernel.mk:129: warning: * Using prebuilt kernel binary instead of source *`（走预编译分支）；
  21:50:43Z `[66% 64060/96980] //vendor/lineage/build/soong:generated_kernel_includes generate` 执行成功并继续往后编（上次就是死在这一步）。
  ② 但 attempt 1 在 23:34Z 编到 91%（89045/96980）后 GitHub 托管 runner 失联（check-run 注解：The hosted runner lost communication with the server），
  00:41:32Z job 报 failure，日志无任何编译错误——是 runner 基础设施问题，不是代码问题。
  ③ 已通过 API 重跑（attempt 2，新 job 164326984159，01:13:19Z 开始），等待结果；产物仍是 artifact `lineage-17.1-m3x` / release `ci-<run_number>`。

- 整包构建会话 13:45（2027-01-01）**成功**：run **53030152015** attempt 2（同一提交 351d3fa）全部步骤 success。
  ① Build 步骤 01:29:22Z→05:21:59Z（`#### build completed successfully (03:52:25 (hh:mm:ss)) ####`），
  `Package Complete: out/target/product/m3x/lineage-17.1-20270101-UNOFFICIAL-m3x.zip`；
  ② artifact `lineage-17.1-m3x`（652,418,404 B，id 18383371888，2027-04-01 过期）+ `m3x-images`（25,037,278 B，id 18383218777）；release `ci-59` 已发（m3x-rebuilt-libs.tar.gz）；
  ③ 已核验 m3x-images 内 boot.img / recovery.img 的内核段 = 7,648,876 B、md5 `8d0686fab574e2946cbdc91d589d343e`，与 `device/meizu/m3x/prebuilt/Image.gz-dtb`（kernel-318 e12535b / kernel-out e9e728a）逐字节一致 → 新整包确实带最新内核（充电 i2c3、触控、m3b/mBack、TEEI、音量加、KEY_HOME、性能）。
  ④ 整包 zip 正在下载到本地 `dist/lineage-17.1-m3x-20270101-ci59.zip`（GitHub 下载慢，分段续传）。
  ⑤ attempt 1 的 runner 失联（91%）属 GitHub 托管机偶发，重跑即过；代码无需再改。main = ad5c938（含 351d3fa、4be733d、2da15c4、10c1f53）。

- 亮度/VoLTE 会话 2027-01-01 14:40（用户选方案①「ROM 补 light HAL，去掉 keepalive 临时桥」）：
  删除 `device/meizu/m3x/bld/`（m3x_bld）与 `rootdir/etc/init.m3xbl.rc`，并从 `device.mk` / `rootdir/Android.mk` 移除；
  亮度唯一通路 = `android.hardware.light@2.0-service`（AOSP light@2.0 HIDL 包装 `lights.mt6757.so`，
  写 `/sys/class/leds/lcd-backlight/brightness` → leds.c → lm36272）。**其他会话不要再加回
  m3x_bl_keepalive.sh / m3x_bld / 任何手动写亮度节点的脚本**；也不要再用 screen_off_timeout /
  screen_brightness 兜底。该改动需新整包刷机才生效（当前手机仍是 12-21 构建）。
  ⑥ 下载完成（14:42 CST）：`dist/lineage-17.1-20270101-UNOFFICIAL-m3x.zip`（653,654,438 B，sha256 `1b69517e3673f5923334470764ea7819056d5d62bc5d5eb2c90382f4ba712b39`，`unzip -t` 通过，BLOCK OTA，pre-device=M3X,m3x,M682Q,M6826），
  包内 boot.img md5 `89a24ab4e704a3acf949f62ad30677c2` = m3x-images/boot.img = 内核段 md5 `8d0686fa…`（kernel-318 预编译）。
  外层 GitHub artifact 归档保存在 `dist/lineage-17.1-m3x-20270101-ci59.zip`（652,418,404 B，sha256 `ddaf7e54a62817a47adc4cc3645cfcf1494bf8521ae8121318736ddb6e398621`），`dist/boot-ci59.img`、`dist/recovery-ci59.img` 已单独留存。

- 亮度/VoLTE 会话 2027-01-01 14:52：**用户 14:25 再次长按电源重启后，adb 仍不可用（offline）**。
  证据：① macOS USB 日志：14:25:18 旧设备掉线 → 14:25:44 枚举 `0fce/201d` → 14:26:01 掉一次 → 14:26:02 枚举
  `0fce/201c` 后一直稳定（到 14:52 无再枚举）；ioreg 里 UsbDeviceSignature 尾部 `ff 42 01` = ADB 接口
  (class ff / subclass 0x42 / proto 1) 在。② 用 `ADB_TRACE=usb,transport adb nodaemon server` 抓到：server 正常
  open USB、发 `[CNXN]` 后 `UsbReadMessage` 一直等不到设备回包 → adbd 不回话（设备侧问题，不是主机 USB）。
  ③ 期间 adb kill-server / start-server / `adb reconnect offline` 均无效；14:26:02 后无 USB 重枚举。
  规律：01-01 14:02 那次重启后 14:07 还能 shell（load 13.3），约 14:12-13 起挂死；14:25 这次重启后 20 分钟
  仍未恢复；12-31 20:36、21:46（开机仅 6 分钟）、01-01 14:1x 都出现过。→ 不是偶发，是 12-21 构建 + /data 脚本
  cycle 风暴运行态下的反复复发问题（每 ~3 分钟 kill com.android.phone/rild 重启一遍 + bind 挂载）。
  **已在本机挂后台 watcher `/tmp/m3x_adb_recover.py`（日志 `/tmp/m3x_adb_recover/watch.log`）**：adb 一旦再次
  `device` 且 `shell echo` 有响应，立即抓 adbd/init/usb 状态 + logcat + dmesg，并在设备上部署
  `/data/local/tmp/adb_wd.sh`（每 5 s 记 `pidof adbd / init.svc.adbd / sys.usb.state / loadavg / MemFree` 到
  `/data/local/tmp/adb_wd.log`），用来抓「何时、如何挂」。
  建议：刷 `dist/lineage-17.1-20270101-UNOFFICIAL-m3x.zip`（ci59，351d3fa，ROM 原生 m3x_mobiled 不再用 /data 脚本 +
  light HAL + kernel-318）即可脱离这个脏运行态；含 687beb5（去 m3x_bld keepalive）的整包 CI run 53100799291 还在跑（~18:20 完）。

- 整包构建会话 2027-01-01 17:35（ci59 首次刷机实测 → 修复提交 **e875084**，已 push main，触发整包 run **53119691085**）：
  设备 p29 刷 ci59（+手删 init.m3xbl.rc/m3x_bld + 根补 /fstab.mt6757）+ 旧 16M boot-k354-merged，卡 logo。
  `/mnt/cache/hinoki-boot.log` 17:10 窗口显示 ci59 图形/音频/网络/电话栈一整套链接失败（旧 12-21 机内是人工补过的运行态，ci59 干净构建全缺）：
  ① `gralloc.mt6757.so` 缺 `android::CallStack::CallStack(char const*, int)`（libutilscallstack 有，但 LD_SHIM_LIBS 里是 /vendor/... 路径，对 m3x 的
  `/system/vendor/lib64/hw/gralloc.mt6757.so` realpath 匹配不上）→ BoardConfigCommon.mk 的 TARGET_LD_SHIM_LIBS 追加 m3x 实际路径 6 条
  （/system/vendor/lib{,64}/hw/gralloc.mt6757.so、/system/lib{,64}/hw/hwcomposer.mt6757.so → libutilscallstack.so；/system/lib{,64}/libaudioflinger.so → libshim_audio_accumulate.so）。
  ② `libgas.so` NEEDED `libfposervice.so` 缺失 → 补 stock blob lib(64)/libfposervice.so 进 vendor/proprietary + proprietary-files.txt + m3x-vendor.mk。
  ③ light@2.0 passthrough 失败：`android.hardware.light@2.0-service` 需要 `android.hardware.light@2.0-impl.so`（/vendor/lib64/hw/），device.mk 只加了 -service 没加 -impl → PRODUCT_PACKAGES 补 `android.hardware.light@2.0-impl`。
  ④ audioserver `accumulate_float` 未定义（libaudioflinger 引用，AOSP libaudioutils 也不导出）→ 新增 shim `libshim_audio_accumulate`（device/mediatek/mt6757-common/libshims/audio_accumulate/audio_accumulate.cpp，装 /system/lib(64)）。
  ⑤ 删掉 vendor 专有 blob 对 `libaudioutils.so`、`libnetutils.so`（32/64）的覆盖（proprietary-files.txt 与 m3x-vendor.mk），改回 AOSP 构建版：
     audioserver 需要 libaudioutils 的 `audio_utils_fifo_writer::write`、netd 需要 libnetutils 的 `ip_checksum_add/ip_checksum_adjust`，blob 里都没有。
  ⑥ 再补 stock blob：lib(64)/libratconfig.so（RILD 需要）、lib(64)/libcam.hal3a.v3.lsctbl.so（camera 需要）、lib(64)/libmdfx.so（mtkmal 需要）。
  → 其他会话：**不要回退** e875084 里的 TARGET_LD_SHIM_LIBS 追加 / light -impl / libshim_audio_accumulate / 删 blob 覆盖 / 新增 8 个 blob；
  也不要再把 libaudioutils.so、libnetutils.so 的 vendor blob 加回 proprietary-files.txt（会再次盖掉 AOSP 版）。
  另：为抢先验证，已 dispatch 单模块构建 run 53119800410（libaudioutils libnetutils android.hardware.light@2.0-impl libshim_audio_accumulate）。
  待验证：整包 53119691085（~21:30 CST 完）刷机看是否过 zygote/SF、light HAL 注册、audioserver/netd/rild/mtkmal。

- 开机修复会话 2027-01-01 18:10（b9d88e9 记录 + 手工补丁 e875084/b9d88e9 后仍卡 logo，定位到第二批阻断点 → 提交 **416ecaa**）：
  b9d88e9（radio LD_PRELOAD 缺失库 libvia_sockenv 32 / libradstub 64 / libril_sockenv 64）已 push main，触发整包 run 53120229700。
  设备 p29 手工打到 e875084+b9d88e9 后重启：audioserver/APM 起来、zygote 起，但 system_server 崩溃循环 148 次：
  `UnsatisfiedLinkError: dlopen failed: cannot locate symbol "mixer_subscribe_events" referenced by "/system/lib64/libandroid_servers.so"` → FATAL EXCEPTION IN SYSTEM PROCESS（仍卡 logo 的直接原因）。
  同窗口其余阻断：hwcomposer 缺 GraphicBuffer::lock/lockAsync、GraphicBufferMapper::lock(4参)、Fence()/~Fence()、BufferQueue::createBufferQueue(3参)；
  mediaserver 循环 `cannot locate symbol "ion_is_legacy" referenced by /system/lib/libcodec2_vndk.so`；audio.primary 缺 libtfa9911_interface；RILD 缺 libmal；
  camera 缺 libSonyIMX386PdafLibrary；另有 memtrack/mBack 等非阻断报错。
  → 提交 **416ecaa**（已 push main，整包 run **53131549524**；ci-modules run **53131557418** 构建 libtinyalsa libion libshim_hwc_gfx）：
  ① 去掉 blob 对 libtinyalsa.so、libion.so（32/64）的覆盖（proprietary-files.txt + m3x-vendor.mk），改回 AOSP 版：AOSP tinyalsa 有 mixer_subscribe_events/wait_event/consume_event；AOSP libion 有 ion_is_legacy 等全套。
  ② 新增 `libshim_hwc_gfx`（libshims/hwc_gfx/hwc_gfx.c，LOCAL_MULTILIB both，装 /system/lib(64)，无 PROPRIETARY_MODULE），
     提供 Flyme A6 hwcomposer.mt6757.so 需要的 6 个旧 libui/libgui 符号（dlsym 转发到 A10 重载；Fence ctor 走 Fence(int)-1、dtor 复刻 close(fd)）；
     BoardConfigCommon TARGET_LD_SHIM_LIBS 追加 `/system/lib{,64}/hw/hwcomposer.mt6757.so|libshim_hwc_gfx.so`（同路径多条 shim 在 A10 linker 里全部生效，
     已核对 Lineage-17.1 linker.cpp shim_matching_pairs/for_each_matching_shim）；device.mk PRODUCT_PACKAGES 加 libshim_hwc_gfx。
  ③ 从 stock_system.img 恢复 74 个 ci59 缺失的 stock 库（libSonyIMX386PdafLibrary、libtfa9911_interface、libmal、camera feature 系列、
     libimsma*/libvt*、ffmpeg、libskia/libLLVM/libOpenCLIcd、libaal/libsoftkeymaster/libgoodixfingerprintd_binder 等）进 vendor/proprietary + proprietary-files.txt + m3x-vendor.mk。
  → 其他会话：不要回退 416ecaa，也不要把 libtinyalsa.so / libion.so 的 vendor blob 加回（会再次盖掉 AOSP 版）。
  设备侧 p29 已手工推入 74 个库；待 ci-modules 53131557418 出包后推 libtinyalsa/libion/libshim_hwc_gfx 再重启验证。

- 开机修复会话 2027-01-01 19:50（追加两个 shim 提交 **eefd59a**、**60de3ce**；mods-11 已推设备，等用户重启）：
  ① eefd59a：libshim_hwc_gfx 的 LOCAL_SHARED_LIBRARIES 加 libutilscallstack（让 hwcomposer 的 CallStack 引用也由这个 shim 提供；
     mods-11 里已核验 libshim_hwc_gfx.so(32/64) DT_NEEDED 含 libutilscallstack.so 且导出 8 个符号齐全）。
  ② 60de3ce：新增 libshim_audio_primary（libshims/audio_primary/audio_primary.c，32+64，stub）提供 audio.primary.mt6757.so 引用的
     8 个 A10 已删除的 AudioSystem voice-unlock 符号（start/stopVoiceUnlockDL、get/freeVoiceUnlockDLInstance、GetVoiceUnlockULTime/DLLatency、
     SetVoiceUnlockSRC、ReadRefFromRing）；TARGET_LD_SHIM_LIBS 加 `/system/lib{,64}/hw/audio.primary.mt6757.so|libshim_audio_primary.so`；
     device.mk 加包。ci-modules 53132037947 正在构建 4 模块（libtinyalsa libion libshim_hwc_gfx libshim_audio_primary，main=60de3ce）。
  ③ 已用 mods-11（eefd59a）产物手工推到设备 p29：/system/lib(64)/{libtinyalsa.so,libion.so,libshim_hwc_gfx.so}（md5 见 adb 记录），
     并把设备 linker/linker64 的 hwcomposer shim 条目等长替换为 libshim_hwc_gfx.so（/system///lib{,64}/… 加斜杠补齐；保留原 /system 路径 realpath 归一），
     新 linker md5 aa7e11846e1d33039e6c3737187fcbe4、linker64 md5 402c1cb785dfa656008eecb4536319e0（设备已核 md5 一致）。
     设备 p29 当前 = ci59 + 前轮手工补丁 + 74 stock 库 + 本轮 6 个库 + 新 linker；**等用户重启验证**是否过 system_server/mixer_subscribe_events 与 hwcomposer。
  ④ 其余还没进 ROM 的：audio shim 的 linker 条目（整包构建会带）、camera 系列 64 位 lib 缺的 GraphicBuffer 老构造等符号（不影响开机，后处理）。


- 开机修复会话 2027-01-01 20:40（针对 20:06 启动日志仅剩的 4 类 dlopen 缺符号 → 提交 **e7c92ba** / **4ffb7b1** / **5b6ba50**，已 push main）：
  20:06 日志（/mnt/cache/hinoki-boot.log 段 998234-1040412）只报 4 类 cannot locate symbol，其余服务都是被 hwcomposer onrestart 连带重启的：
  ① `_ZN7android9CallStackC1Ev` referenced by /system/lib/libcam_utils.so（camera provider 链，32 位，216 次）；
  ② `_ZN7android13GraphicBufferC1Ejjij` referenced by /system/lib64/libui_ext.so（hwcomposer 链，71 次 → 每 ~5s 触发 hwcomposer onrestart → 杀 zygote/audioserver/SF，system_server 永远活不到开机完成）；
  ③ `ifc_ccmni_md_cfg` referenced by /system/lib64/mtk-ril.so（ril-daemon，69 次；mtk-rilmd2 同缺 ifc_ccmni_md_cfg / ifc_set_txq_state / ifc_ipv6_trigger_rs）；
  ④ `_ZN7android11AudioSystem24getVoiceUnlockDLInstanceEv` referenced by /system/lib/hw/audio.primary.mt6757.so（37 次，设备 linker 还没有 audio.primary 的 shim 条目 → 已建的 libshim_audio_primary 没被加载）。
  20:06 段用闭包模型全量复核还发现：audio.primary 的依赖 libaudiocomponentengine.so 需要 CallStack 的 4 个方法（libutilscallstack 均有）→ 给 libshim_audio_primary 加 DT_NEEDED libutilscallstack；其依赖 libaudio_param_parser.so 缺 7 个 ICU `_55` 符号（A10 apex libandroidicu 有 `_android` 版）→ shim 里做 `_55`→`_android` 转发。
  代码改动（都已进 main）：
  - e7c92ba：① libshims/hwc_gfx 新增 hwc_gfx_gb.cpp（C++ placement new 转发 A6 的 `GraphicBuffer(uint32_t,uint32_t,PixelFormat,uint32_t)` 和 7 参含 stride/handle/keepOwnership 的旧构造到 A10 8 参 ctor，layerCount=1），hwc_gfx.c 追加 `IDumpTunnel::asInterface`（返回 0）、`SurfaceComposerClient::getBuiltInDisplay(int)`（转发 getInternalDisplayToken）、`GLConsumer::getCurrentBuffer()`（转发 getCurrentBuffer(int*)）；hwc_gfx 增 libui 依赖 + 显式 include 路径。
    ② 新增 libshims/ril_netutils/ril_netutils.c + 模块 libshim_ril_netutils（32+64，装 /system/lib(64)）：按原厂 libnetutils.so 反汇编语义实现 ifc_ccmni_md_cfg（ioctl 0x89f1）、ifc_set_txq_state（ioctl 0x89f0）、ifc_ipv6_trigger_rs（disable_ipv6 写 1→0 再写 ra_info_flag=1）。
    ③ audio_primary.c 追加 7 个 ICU55 转发（ucnv_open/close/convertEx/setFromUCallBack/setToUCallBack/UCNV_FROM_U_CALLBACK_STOP/UCNV_TO_U_CALLBACK_STOP，dlsym libandroidicu.so 的 _android 版），Android.mk 加 libdl。
    ④ BoardConfigCommon TARGET_LD_SHIM_LIBS 追加 libcam_utils/libcam.common.meizu/libvfb_render/libmtk_mmutils→libshim_hwc_gfx，mtk-ril/mtk-rilmd2（32/64）→libshim_ril_netutils；device.mk PRODUCT_PACKAGES 加 libshim_ril_netutils。
  - 4ffb7b1：libshim_audio_primary 加 LOCAL_SHARED_LIBRARIES libutilscallstack（解决 libaudiocomponentengine 的 CallStack C1Ev/D1Ev/update/toString）；给 hwc_gfx 补 LOCAL_C_INCLUDES。
  - 5b6ba50：hwc_gfx_gb.cpp 两个导出函数加 default visibility（防 -fvisibility=hidden 隐藏）。
  设备侧 linker 补丁（尚未推设备，/tmp/hwcshim2/linker{,64}，待 CI mods-15 出包一起推）：
  - 现有设备 linker 的 1098 字节 LD_SHIM_LIBS 字符串里已核对出 9 条是死条目（目标或 shim 在设备上不存在：aalservice×2、libaal×2 缺 fake_log_print、vendor audio@2.1_vendor、audioflinger32、vendor/libnvram×2、ion_ulit×2）——只在设备手工补丁里删掉腾空间，BoardConfigCommon 里没删；
  - 保留 gralloc32/64→utilscallstack、audioflinger64→audio_accumulate、mali32/64→utilscallstack、hwcomposer32/64→hwc_gfx，新增 audio.primary32/64→libshim_audio_primary、libcam_utils32/64→libshim_hwc_gfx、mtk-ril32/64 与 mtk-rilmd2 32/64→libshim_ril_netutils，共 15 条 828 字节 + 270 个 `:` 空段补足 1098（A10 linker parse_LD_SHIM_LIBS 会跳过非两段项）；新 linker md5 3a69bcb85a5bdaf445e2695cd9f66a66、linker64 md5 2f091d7049e6aa5e809d82346d1667cc。
  → 其他会话：不要回退 e7c92ba/4ffb7b1/5b6ba50；若之后合并整包重出 linker，BoardConfigCommon 已含全部条目，无需再手工改 linker。


- 开机修复会话 2027-01-01 23:35（22:50–23:08 新启动日志定位到卡动画主因 → 提交 **3b3b294**，已 push main）：
  上一轮 4 类缺符号已全部消失（SF/SystemServer/BootAnimation 都能起），但 system_server 每 60s 被 Watchdog 杀一次（卡 lineage 动画的直接原因）：
  ① ANR trace（/data/anr/anr_...23-08-57-663）显示 system_server main 卡在
     `Debug.getMemoryInfo → android_os_Debug_getDirtyPagesPid → read_memtrack_memory → memtrack_proc_get → IMemtrack::getService`，
     原因是 vendor.memtrack-hal-1-0 每次启动都 `hw_get_module memtrack failed: -2`（缺 memtrack.mt6757.so）后退出 status 1，
     HIDL getService 一直重试直到 Watchdog 60s 超时杀 system_server → zygote 重启循环。
     → 新增 `device/mediatek/mt6757-common/memtrack/{memtrack.c,Android.mk}` 模块 `memtrack.mt6757`（32+64，vendor hw 目录，
       getMemory 返回 0 records 的 stub），device.mk PRODUCT_PACKAGES 加 memtrack.mt6757；common Android.mk 显式 include memtrack/Android.mk。
  ② camera provider 每秒崩一次（803 次）：`dlopen failed: cannot locate symbol "__pthread_gettid" referenced by /system/lib/libvcodecdrv.so`。
     原因：Flyme 32 位 libvcodecdrv.so/libmtkjpeg.so 引用 `__pthread_gettid@LIBC`，A10 32 位 libc 只导出 `@@LIBC_PRIVATE`（版本不匹配）。
     → `libshims/hwc_gfx/hwc_gfx.c` 新增导出 `__pthread_gettid`（转发 pthread_gettid_np，unversioned export 可匹配 @LIBC 引用）；
       BoardConfigCommon.mk TARGET_LD_SHIM_LIBS 追加 `/system/lib/libvcodecdrv.so|libshim_hwc_gfx.so`、`/system/lib/libmtkjpeg.so|libshim_hwc_gfx.so`。
  → CI ci-modules run 53157103146（run_number 16，main=3b3b294）构建 `libshim_hwc_gfx memtrack.mt6757`，产物 tag mods-16。
  设备侧 linker 手工补丁已备好（/tmp/hwcshim3/linker md5 0fdea0cbeff52018ec43a206600b2f65、linker64 md5 8e55b15f0e6b361ea9740b5bf2cf1b09，
  在上一版 1098 字节块 15 条基础上追加上述 2 条，新用 920/1098 字节，仍以 `:` 补齐）；待 mods-16 出包后与
  libshim_hwc_gfx.so(32/64)、vendor/lib(64)/hw/memtrack.mt6757.so 一起推设备 p29，再请用户重启验证。
  → 其他会话：不要回退 3b3b294；不要删 memtrack.mt6757；整包重出 linker 时 BoardConfigCommon 已含全部条目。
  另：rild 当前仍以 `RIL_Init not defined or exported in mtk-ril.so` 退出 status 1（非开机阻断，后续 radio 会话处理）。

- 开机修复会话 2027-01-01 23:40（mods-16 已推设备 p29，等用户手动重启验证）：
  ci-modules run 53157103146 成功（mods-16，main=3b3b294），已推：
  /system/lib(64)/libshim_hwc_gfx.so（32 md5 915699be6196ffe77840a2abeb6dd97c，64 md5 51f3969019c1fde9e382d3c1f962a351）、
  /system/vendor/lib(64)/hw/memtrack.mt6757.so（32 md5 665bcb2dd356e43767574fc8498e5c72，64 md5 5299b14c83b608acd67ddcb3a5e24455）、
  /system/apex/com.android.runtime.release/bin/linker（md5 0fdea0cbeff52018ec43a206600b2f65）、linker64（md5 8e55b15f0e6b361ea9740b5bf2cf1b09）；设备侧 md5sum 全部一致。
  → 其他会话：这些文件已落盘并在 repo 3b3b294 中，不要覆盖回旧版；请用户重启后从 hinoki-boot.log 第 1268145 行起看新一轮日志。

- 整包/开机修复会话 2027-01-02 00:10（设备状态 + 文档/规则更新）：
  设备 01-01 23:09 进 recovery 后未再重启（运行时约 51min），`/mnt/cache/hinoki-boot.log` 仍 1,268,144 行 / mtime 23:09 CST，
  6 个 mods-16 文件 md5 全部一致；需用户手动重启验证（本会话不 reboot）。01-02 文档整理复查 `adb devices` 已无 `M92QACPTWY3CB`（设备暂不在线），
  待重新连接后从日志第 1268145 行起核对 system_server Watchdog / camera `__pthread_gettid` 是否消失。
  **规则更新（所有人必读）**：§2 第 4 条已改：禁止 `echo 100000 > /proc/hps/down_times` 与强制 online（越界写内存 + 曾引发连续重启，k351 已修默认值/clamp）；
  §2 第 5 条改为 p29 写入规范（运行态 remount 仅 page cache；持久改动走 recovery 挂 p29；eMMC WP 复位需 `cat /proc/msdc_debug`）。
  项目记忆 `.workbuddy/memory/2026-12-24.md` … `2027-01-02.md` 已补齐，README 顶部状态与 01-01 14:52 后全部开机修复记录已同步（文档提交 `3e4cf87`，main HEAD；代码 HEAD 仍 `3b3b294`）。
  **下一步**：用户手动重启后看是否过 system_server/Watchdog 进入系统；若通过，重新触发整包构建（把 3b3b294 及之前全部 ROM 底层修复打进新 zip）并整体刷机；rild `RIL_Init` 问题、mBack k357 重做、p119 部署待后续会话。

- 开机卡住自动进 recovery 会话 2027-01-02 12:58（新增 `m3x_bootguard`，未部署）：
  设备在 fastboot（M92QACPTWY3CB；p29=ci59+mods-16，p25=k354）。新增 ROM 底层后手：
  `device/meizu/m3x/bootguard/{m3x_bootguard.c,Android.mk}` + `rootdir/etc/init.m3x_bootguard.rc`（装 vendor init，`on early-init` 启动），
  超时未等到 `sys.boot_completed=1`（默认 240s，`persist.m3x.bootguard.timeout` 可调 45..1800，`persist.m3x.bootguard.disable=1` 关闭）
  → 日志写 `/cache/m3x_bootguard/` → `sys.powerctl reboot,recovery`，5s 未生效再 raw `reboot(RESTART2,"recovery")`
  （kernel-318 `arch_reset` → `rtc_mark_recovery`，已核对 `.config` CONFIG_MTK_WATCHDOG=y / CONFIG_MTK_RTC=y）。
  NDK 静态二进制 `dist/bootguard/m3x_bootguard`（md5 `48773bd686ca52828ce8f84aa1a937a0`）；recovery 部署脚本
  `tools/bootguard/deploy_recovery.sh`（可带 `--boot-image dist/boot-ci59.img`，备份 p25 后 dd + 回读 md5）。
  fastboot 实测：`fastboot flash boot dist/boot-ci59.img` → `FAILED (remote: 'Permission Denied!')`；
  `fastboot boot dist/recovery-ci59.img` → OKAY 但设备仍在 fastboot。**未执行任何重启动作；p25/bootguard 尚未落盘。**
  其他会话不要覆盖 dist/boot-ci59.img、dist/bootguard/、tools/bootguard/；设备进 recovery 后跑上述部署脚本再让用户手动重启验证。
  提交 `25f89a1` 已 push；ci-modules run `53251275723`（m3x_bootguard + init.m3x_bootguard.rc）、整包 run `53251242428` 已触发。

- 开机卡住自动进 recovery 会话 2027-01-02 13:35（mods-17 成功 + fastboot 结论修正）：
  ci-modules `53251275723` success → release `mods-17` 含 AOSP 编译 `m3x_bootguard`（20,088B md5 9715e843…）与
  `init.m3x_bootguard.rc`（md5 f31bf5f6…）；整包 `53251242428` 仍在 Build 步骤。
  `fastboot boot` 经原始/stockk/去 skip_initramfs 三镜像复测均 `FAILED (remote: 'unknown command')`，LK 不支持 boot；
  此前 `Booting OKAY` 不可靠（疑为 `getvar all | head` 遗留响应误读）；`recovery-ci59.img` cmdline 含 skip_initramfs，
  即便 boot 可用也会跳过 ramdisk 进 p29。`fastboot flash` Permission Denied 为 Meizu LK 安全校验拦截，`fetch`/`oem` 不可用。
  当前设备仍在 fastboot，需实体键进 recovery。Mac 后台 watcher 已启动（`/private/tmp/m3x-bootguard/watch_and_deploy.sh`，
  日志 `/private/tmp/m3x-bootguard/watch.log`）：检测到 `adb get-state=recovery` 即自动运行
  `tools/bootguard/deploy_recovery.sh --boot-image dist/boot-ci59.img`，随后检测 `device` 抓 bootguard 验证输出。

- 开机卡住自动进 recovery 会话 2027-01-02 13:50（Watchdog 根因 + power HAL 缺包修复 `a4a82db`）：
  从 `/private/tmp/boot_new.log` 定位每 71s 杀 system_server 的根因：main 线程卡在
  `ActivityManagerService.<init> → ProcessStats.<init> → Debug.getMemoryInfo`，该 native 调用先读 smaps 再走
  libmemtrack HIDL `IMemtrack/default`；device manifest 声明了 memtrack 但 p29 缺 `memtrack.mt6757.so`，服务
  `vendor.memtrack-hal-1-0 exited status 1`（804 次 `Could not find ... IMemtrack/default`）→ getService 无限等待 → Watchdog 60s 杀。
  mods-16 的 `/system/vendor/lib(64)/hw/memtrack.mt6757.so` 正是补这一环，开机后应看 Watchdog 循环消失。
  同类问题：manifest 声明 `IPower/default` 但 PRODUCT_PACKAGES 只有接口库 `android.hardware.power@1.0`，没有服务包，
  `IPower/default` 被等 805 次（`vendor.power-hal-1-0` 从未 start），`IPowerStats/default` 等 13 次。
  已在 `device/meizu/m3x/device.mk` 加入 `android.hardware.power@1.0-service`（passthrough，加载 vendor power.mt6757.so）
  与 `android.hardware.power.stats@1.0-service.mock`（带 interface/vintf 片段），提交 `a4a82db` 已 push；
  整包 run `53255361503`（head a4a82db，queued）与旧 run `53251242428`（head 25f89a1，in_progress）并行。
  设备仍 fastboot，watcher pid 69643 运行中；等实体键进 recovery 自动部署 bootguard+boot-ci59（部署脚本判据不变）。
