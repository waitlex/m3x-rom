# 没有 x86_64 Linux 主机时怎么编 LineageOS 17.1（m3x）

事实前提（2026-12-20 在本机 M4 Mac 实测）：macOS 27.2.1 / Apple M4 / 16 GB RAM / 10 核 / 根卷剩 52 GB；已装 UTM.app，未装 Docker/Colima/Lima，无外置盘，无 GitHub CLI。
AOSP 10 构建系统**只在 x86_64 Linux 主机上受支持**：macOS 主机支持在 Android 10 已被移除，Apple Silicon 更没戏；17.1 的 prebuilts（clang、go、soong、jdk、aapt2 等）也只有 `linux-x86_64` 版本，所以 ARM64 Linux 虚拟机同样编不了（不是慢，是缺主机工具链）。

## 方案对比

| 方案 | 成本 | 可行性 | 耗时 | 结论 |
|---|---|---|---|---|
| 本机 macOS arm64 原生编译 | 0 | ❌ 不支持 | — | 直接排除 |
| 本机 UTM 跑 ARM64 Linux 虚拟机（原生速度） | 0 | ❌ prebuilts 只有 x86_64 | — | 排除 |
| 本机 UTM 跑 x86_64 Linux（QEMU 软件模拟） | 0（要外置 ≥512 GB SSD） | ⚠️ 理论能开机 | 估 3–7 天 | 不推荐，仅最后手段 |
| **按小时计费 x86_64 云主机** | ¥10–30 / 台次 | ✅ 确定性最高 | 3–6 小时 | **首选** |
| GitHub Actions 免费 runner | 0 | ⚠️ 磁盘很紧（见下） | 3–6 小时 / 次 | 零成本先试 |
| 自备 Windows x86_64 PC + WSL2 | 0 | ✅ | 3–6 小时 | 有好机器就用 |
| 任意 x86_64 Linux 机器 / Ubuntu Live USB + 外置 SSD | 0 | ✅ | 3–6 小时 | 同上 |
| 免费云 ARM 实例（如 Oracle 4C24G 200 GB） | 0 | ❌ aarch64 主机 | — | 别浪费时间 |
| GitHub Codespaces 免费档（32 GB 盘） | 0 | ❌ 盘不够 | — | 排除 |

> 磁盘口径：LineageOS 17.1 shallow sync 后源码树约 35–50 GB，单机型 `out/` 约 60–100 GB，**建议 ≥150 GiB，硬地板 120 GiB**；RAM 16 GB 舒适，8 GB 靠 swap 能撑。

---

## 方案 A（首选）：按小时计费的 x86_64 云主机

任选一家，关键是 **x86_64 + Ubuntu 20.04/22.04 + 系统盘 ≥200 GB + 按量计费（用完即释）**：

- 国内：阿里云 ECS / 腾讯云 CVM，按量付费（或抢占式更便宜，但被回收就前功尽弃），8 vCPU / 16 GB / 200 GB ESSD。注意默认系统盘只有 40 GB，购买时把系统盘拉到 200 GB，或另挂一块 200 GB 数据盘并 `export LINEAGE_SRC=/data/lineage-17.1`。价格以官网为准，约 ¥1–3/小时。
- 海外：Vultr / DigitalOcean / Linode 的按小时计费实例，选 ≥160 GB SSD 档（如 8 GB RAM 档），约 $0.07–0.15/小时，选离你近的机房。

步骤（整套流程已写成脚本）：

```bash
# 1) 本机：把项目传上去（排除 build/ refs/ *.zip）
rsync -avz --exclude build --exclude refs --exclude '*.zip' \
  /Users/xing/WorkBuddy/2026-12-20-14-33-28/m3x-rom/ root@<IP>:/root/m3x-rom/
# 或者先在服务器上 git clone 你自己的仓库

# 2) 服务器上：装依赖 + repo + swap，并把 root 会话转成 builder 用户
ssh root@<IP> 'bash /root/m3x-rom/scripts/provision_ubuntu.sh'
# 脚本结尾会打印：
#   sudo -iu builder
#   cd /home/builder/m3x-rom && ./build.sh

# 3) 构建（sync ~40 GB 需 20–60 分钟，编译 2–5 小时，视 CPU 核数）
sudo -iu builder
cd /home/builder/m3x-rom && ./build.sh

# 4) 取回产物
scp builder@<IP>:/home/builder/m3x-rom/lineage-17.1-*-m3x.zip ./m3x-rom/

# 5) 关机 / 释放实例 + 云盘，别让按量计费跑着
```

失败排查入口：`out/target/product/m3x/` 下的中间产物、`out/error.log`，以及终端最后 200 行。把第一次编译报错贴回来即可继续修树。

## 方案 B（零成本先试）：GitHub Actions 免费 runner

公开仓库的 `ubuntu-22.04` runner 是 4 vCPU / 16 GB / **14 GB SSD**（私有仓库 2 vCPU / 7 GB）。工作流 `.github/workflows/lineage-17.1-m3x.yml` 已经做了：

- 狠删预装 SDK（dotnet/Android SDK/ghc/CodeQL/swift/JVM/miniconda/docker 等），把根分区可用空间拉到约 55–65 GB；
- RAM < 8 GB 时自动建 6 GB swap；
- apt 依赖批量失败时逐个回退（Ubuntu 22.04 上部分包名与 20.04 不同）；
- 关闭 ccache、`sr=-j4` 控内存；
- 产物分两路：ROM zip + `boot.img/recovery.img/system.img`（bring-up 调试用）。

**诚实预期**：源码 sync 完大概只剩十几 GB，`mka bacon` 中途 `ENOSPC` 的概率很高。但它是免费的、零配置的，值得先跑一遍——失败日志里的 `df -h` 和最后一个编译目标能告诉我们还差多少空间、有没有更早的编译错误（编译错误和磁盘不足是两回事，早发现编译错误就赚了）。

操作步骤（本机项目已 `git init` 并提交好首个 commit）：

```bash
cd /Users/xing/WorkBuddy/2026-12-20-14-33-28/m3x-rom
# 先在 github.com 网页上建空仓库 <you>/m3x-rom（公开仓库才送 4 核 16 GB）
git remote add origin https://github.com/<you>/m3x-rom.git
git push -u origin main
# 打开 Actions → Build LineageOS 17.1 for Meizu M3X (m3x) → Run workflow
```

GitHub 单文件限制 100 MB：项目最大文件 `libGLES_mali.so` 22 MB，推送总量约 245 MB，不触发限制。`build/`（212 MB）、`refs/`（75 MB）已被 `.gitignore` 排除。

## 方案 C：自备 Windows x86_64 电脑 + WSL2

```powershell
wsl --install -d Ubuntu-22.04
# 重启进 Ubuntu 后：
sudo mkdir -p /mnt/d && sudo chown $USER /mnt/d   # 或直接用 WSL 自己的虚拟磁盘
```

项目**必须放在 WSL 的 ext4 文件系统里**（如 `~/m3x-rom`），不要放 `/mnt/c`（跨文件系统慢且权限乱），且虚拟磁盘所在 Windows 盘需 ≥200 GB 空闲。之后同样是 `bash scripts/provision_ubuntu.sh` → `./build.sh`。可选：在 `C:\Users\<you>\.wslconfig` 写 `[wsl2]\nmemory=12GB` 限制内存。

## 方案 D：其他 x86_64 Linux 机器 / U 盘启动

任何闲置 x86_64 台式机/笔记本，用 Ubuntu 22.04 U 盘启动（Try Ubuntu）后外接 SSD（≥200 GB），挂到 `/mnt/build`，`export LINEAGE_SRC=/mnt/build/lineage-17.1`，`git clone` 项目或从本机 rsync 过去，然后 `provision_ubuntu.sh` → `./build.sh`。

## 为什么本机 Mac 两条路都不通（实测依据）

1. **原生编译**：AOSP 官方文档只支持 Linux；macOS 支持终止于 Android 9，Android 10 源码树里的 host 工具与 prebuilts 没有 darwin 版本。
2. **UTM ARM64 Linux VM**：即便装了 ARM64 Ubuntu，17.1 的 `prebuilts/clang/host/linux-x86`、`prebuilts/go/linux-x86`、`prebuilts/jdk`、`prebuilts/build-tools/linux-x86` 全是 x86_64 可执行文件，需要整套自建交叉工具链（等于另一个研究项目）。
3. **UTM x86_64 Linux VM**：UTM 在 Apple Silicon 上只能 QEMU TCG 软件模拟 x86_64，经验上比原生慢 10–30 倍，3–6 小时的编译变成 3–7 天；而且本机根卷只剩 52 GB，需要先接一块 ≥512 GB 的外置 SSD 存 VM 磁盘；16 GB 统一内存最多分 8 GB 给 VM。三条叠加，不如花 ¥10–30 租 3 小时云主机。
