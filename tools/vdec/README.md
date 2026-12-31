# 魅蓝 M3X（m3x）MTK OMX 硬件视频解码 —— 源码与构建说明

本目录归档把 Flyme Android 6 的 MTK OMX 视频解码栈跑在 LineageOS 17.1 (Android 10)
上所需的**非二进制源码**与复现说明。所有产物已随 ROM 打包，不依赖 `/data` 脚本、
bind mount 或开机 hook（COORDINATION.md §2 第 8 条）。

## ROM 构建侧（已提交）

| ROM 文件 | 来源 |
|---|---|
| `/system/lib/libMtkOmxVdecEx.so` | `vendor/meizu/m3x/proprietary/lib/libMtkOmxVdecEx.so`，md5 `d8e92f2d6598ecbf304fe7880dd8c9b1`（`46512a98…` + Surface/ANW 输出计数补丁 `76e0ba4`） |
| `/system/lib/libClearMotionFW.so` | `vendor/meizu/m3x/proprietary/lib/libClearMotionFW.so`，md5 `821ecd4ce28f215572ba6652884b4179`（Flyme 原厂） |
| `/system/lib/librrc.so` | `vendor/meizu/m3x/proprietary/lib/librrc.so`，md5 `142a49b511a49a10d1d95cb4544fea69`（Flyme 原厂） |
| `/system/lib/libm3xfence.so` | `vendor/meizu/m3x/proprietary/lib/libm3xfence.so`，md5 `4b942626339506feaee24d2360e2e6ab`（本目录 `m3x_fence_shim.c`） |
| `/system/lib/libmtkshim_gfx.so` | `vendor/meizu/m3x/proprietary/lib/libmtkshim_gfx.so`，md5 `f49faa1e26bf1fd285999144f509060a`（早期 bring-up 预编译，导出 `GraphicBuffer`/`GLConsumer` 等 A6→A10 兼容符号） |
| `/system/lib/libperfservicenative.so` | `vendor/meizu/m3x/proprietary/lib/libperfservicenative.so`，md5 `f5e3b2a3ee74a95ccf4fb820b202d20c`（本目录 `perfservicenative_stub.c`） |
| `/system/lib/libMtkOmxCore.so` | 原厂 Flyme `libMtkOmxCore.so`，md5 `9e0a74ea87d769481af0ce09f6d70f82`（已在 vendor 树，无需改） |
| `/system/lib/libstagefrighthw.so` | 预编译 `vendor/meizu/m3x/proprietary/lib/libstagefrighthw.so`（md5 `229b52ac…`）；同时 `device/mediatek/mt6757-common/omx/MtkOMXPlugin.cpp` 已删除 `isBrokenComponent()` 对 `OMX.MTK.VIDEO.DECODER.*` 的拒绝（编译产物安装到 `/system/vendor/lib/libstagefrighthw.so`） |
| `/system/vendor/etc/media_codecs_mediatek_video.xml` | `device/mediatek/mt6757-common/configs/media/media_codecs_mediatek_video.xml`（取消 MPEG4/H263/AVC/HEVC/VP8/VP9/HEVC10 解码器块注释，md5 `c353d496…`） |
| `/system/vendor/etc/media_codecs_performance.xml` | 同目录（取消 MTK 解码器性能块注释，使 CodecList 按实测 fps 选 OMX 硬件解码器） |
| `/system/vendor/etc/seccomp_policy/mediacodec.policy` | `device/mediatek/mt6757-common/seccomp/mediacodec.policy`（38 条附加 syscall；frameworks/av minijail 会把它追加在 `/system/etc/seccomp_policy/mediacodec.policy` 之后） |
| `/system/etc/mtk_omx_core.cfg` | `device/mediatek/mt6757-common/configs/media/mtk_omx_core.cfg`（15 个 `OMX.MTK.VIDEO.*` 组件表，原厂 `omx.cfg`） |
| `/dev/Vcodec` 权限 0666 | `device/mediatek/mt6757-common/rootdir/etc/init.mt6757.rc`（mknod + chmod 0666）与 `ueventd.mt6757.rc`（静态 ueventd 规则）；另见 `device/meizu/m3x/vdec/init.m3x_vdec.rc` 作为 on-boot 兜底 |
| 打包入口 | `device/meizu/m3x/vdec/vdec.mk`（`lineage_m3x.mk` inherit），vendor 文件由 `vendor/meizu/m3x/m3x-vendor.mk` + `proprietary-files.txt` 管理 |

## 二进制相对原厂做了什么

1. `libMtkOmxVdecEx.so`（原厂 md5 `1c63fb13…`）：用 LIEF 把 `DT_NEEDED` 中的
   `/data/m3xv/fence.so` → `libm3xfence.so`（剩余 NUL 填充）、
   `/data/m3xv/clear.so` → `libClearMotionFW.so`，其余 17 个 NEEDED 保持原厂标准名；
   dynsym 未变。随后用 `patch_vdec_anw.py` 幂等打 3 处 4 字节 NOP（ARM Thumb 指令，
   修复 Android 10 ACodec 默认 Surface/metadata 零拷贝硬解输出计数，提交 `76e0ba4`）：
   - `0x14610` `bhi.w 0x14e2a` → NOP：`SetParameter` 不再拒绝 `nBufferCountActual` 增大（原 `BadParameter 0x80001005` 来源）；
   - `0x149cc` `str.w r6,[r4,#0x1f4]` → NOP：不再用 `MaxDPB(16)+6=22` 覆盖调用方传入的输出缓冲计数；
   - `0x14a3e` `str.w r1,[r4,#0x1f4]` → NOP：不再把输出计数重置为 `mOutputBufExtra(3)+3=6`。
   产物 md5 `d8e92f2d6598ecbf304fe7880dd8c9b1`（与设备测试用 deploy 变体 `vdec_c12b.so 0efe466d…`
   代码偏移一致，仅 NEEDED 字符串因路径长度不同有 35 字节差异）。
2. `libClearMotionFW.so`：原厂文件未改（原厂 NEEDED 为 `librrc.so`，与 ROM 中 `librrc.so` 同名解析）。
3. `libm3xfence.so`：`m3x_fence_shim.c` 用 NDK（armv7a, API 23）编译：
   ```
   $CC -shared -fPIC -O2 -march=armv7-a -mthumb \
       -Wl,-soname,libm3xfence.so -Wl,-z,max-page-size=4096 \
       m3x_fence_shim.c -o libm3xfence.so -ldl
   ```
   并用 LIEF 追加 `DT_NEEDED libmtkshim_gfx.so`（给 A6 `libMtkOmxVdecEx.so`
   依赖的 `GraphicBuffer`/`GLConsumer` 兼容符号提供者）。导出符号：
   `Fence::~Fence()` D1/D2、`GraphicBufferMapper::lock(...,void**)`、
   `IDumpTunnel::asInterface`、`SurfaceComposerClient::getBuiltInDisplay(int)`、
   `BufferQueue::createBufferQueue(...,IGraphicBufferAlloc&)`。
4. `libperfservicenative.so`：`perfservicenative_stub.c` 编译（armv7a, `-O2`, `-shared`，
   `-Wl,-soname,libperfservicenative.so`）：全量 `PerfServiceNative_*` no-op 桩，
   避免原厂 perf service 在高通/本机缺失时 `userRegScn` 崩溃 OMX vdec。
   （md5 会随编译器版本略有差异，接口一致即可；当前 vendor 文件 `f5e3b2a3…`。）
5. `libmtkshim_gfx.so`：早期 bring-up 生成的 A6→A10 gfx 兼容垫片（源码未归档），
   导出 `GraphicBuffer::lock(uint32_t,void**)`、`GraphicBuffer` 两个 ctor、
   `GraphicBufferMapper::lock(...,4 args)`、`GLConsumer::getCurrentBuffer()` 两个重载、
   `__pthread_gettid`。保持原二进制，勿改。

## 测试工具（不随 ROM 打包）

- `m3x_vidbench.c`：NDK aarch64 编译的 MediaCodec 解码吞吐基准
  （`m3x_vidbench auto bbb_1080p_h264.mp4`）。实测 1080p AVC 87–91.8 fps、
  HEVC 72–77 fps（面板 60 Hz 已封顶）。
- `probe_codecs.c`：列出 `MediaCodecList` 中的 MTK 组件。

## 运行时自检（设备侧）

```
getprop ro.build.version.release            # 10
ls -l /dev/Vcodec                           # crw-rw-rw- media system 160,0
md5sum /system/lib/libMtkOmxVdecEx.so       # d8e92f2d6598ecbf304fe7880dd8c9b1
grep -c "OMX.MTK.VIDEO.DECODER" /system/etc/mtk_omx_core.cfg   # 15 行表
ls -l /system/vendor/etc/seccomp_policy/mediacodec.policy
# 播放时 logcat -b main -s MediaCodecList Mtk_OMX_GetHandle 应见 OMX.MTK.VIDEO.DECODER.AVC/HEVC
```

## PiliPlus 的「无法加载解码器」toast（已按 ROM 底层修复，提交 `76e0ba4`）

mpv 默认 `hwdec=mediacodec,auto-safe` 会先尝试 Surface metadata 零拷贝硬解。Android 10
ACodec 按 `nBufferCountMin(3) + minUndequeued(6) + extra(3) = 12` 配置输出缓冲；老 MTK
vdec 的 `SetParameter` 先用 `bhi.w` 拒绝 12 > 6（`BadParameter 0x80001005`），随后又把
内部计数写成 22 / 6，导致 ACodec 配缓冲失败 → toast → 0.3 s 后回退 ByteBuffer (`mediacodec-copy`)
硬解。本次 3 处 NOP 补丁让 vdec 保留调用方传入的 12，ACodec 的 12 个 metadata `UseBuffer`
全部注册、`output port populated`，直接进入 Surface 零拷贝渲染，清应用数据恢复默认设置
（`setting.hive` 142–164 B，无 `hardwareDecoding` 键）后冷启动也无 toast、无回退。
实测清数据后静音播放 PiliPlus 视频 170001：SurfaceFlinger latency 59.0–59.9 fps（60 Hz vsync
封顶）；1080p `m3x_vidbench auto`：AVC 91.4 fps / HEVC 77.7 fps。不再需要写 `mediacodec-copy`。
