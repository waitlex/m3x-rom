#!/bin/bash
#
# Build script for the Meizu M3X (m3x) LineageOS 17.1 image.
#
# Android 10 (LineageOS 17.1) only builds on x86_64 Linux. This Mac cannot
# compile it; see docs/BUILD-OPTIONS.md for every way to get a build host
# (hourly x86_64 cloud VM, GitHub Actions, WSL2, ...).
#
#   ./build.sh                 # full flow: init/sync, overlay local trees, build
#   ./build.sh --setup-deps    # install apt deps + repo (+ swap) on fresh Ubuntu
#   ./build.sh --sync-only     # only sync the LineageOS 17.1 tree
#   ./build.sh --no-sync       # reuse an existing tree and just rebuild
#   ./build.sh --allow-small-disk   # skip the 150 GiB free-disk gate
#
# Environment overrides:
#   LINEAGE_SRC   source tree path (default: $HOME/android/lineage-17.1)
#   JOBS          parallel jobs (default: nproc)
#   SYNC_JOBS     repo sync jobs (default: 8)
#
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LINEAGE_SRC="${LINEAGE_SRC:-$HOME/android/lineage-17.1}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"
SYNC_JOBS="${SYNC_JOBS:-8}"
BRANCH="lineage-17.1"
DEVICE="m3x"
SYNC_ONLY=0
NO_SYNC=0
SETUP_DEPS=0
ALLOW_SMALL_DISK=0

for arg in "$@"; do
    case "$arg" in
        --sync-only)        SYNC_ONLY=1 ;;
        --no-sync)          NO_SYNC=1 ;;
        --setup-deps)       SETUP_DEPS=1 ;;
        --allow-small-disk) ALLOW_SMALL_DISK=1 ;;
        -h|--help)          sed -n '2,19p' "$0"; exit 0 ;;
        *) echo "unknown argument: $arg" >&2; exit 2 ;;
    esac
done

die() { echo "error: $*" >&2; exit 1; }

# ---------------------------------------------------------------------------
# 0. Host sanity checks
# ---------------------------------------------------------------------------
[ "$(uname -s)" = "Linux" ] || die "Android 10 (LineageOS 17.1) only builds on x86_64 Linux; this is $(uname -s). See docs/BUILD-OPTIONS.md for cloud VM / GitHub Actions / WSL2 routes."
[ "$(uname -m)" = "x86_64" ] || die "AOSP 17.1 host prebuilts are x86_64 only; this host is $(uname -m). Use an x86_64 build host (docs/BUILD-OPTIONS.md)."

# repo refuses to run as root; provisioning turns a root VM into a builder user.
if [ "$(id -u)" -eq 0 ]; then
    if [ "$SETUP_DEPS" -eq 1 ]; then
        exec bash "$PROJECT_DIR/scripts/provision_ubuntu.sh"
    fi
    die "do not run as root (repo refuses root). On a root VM run: bash scripts/provision_ubuntu.sh  then follow its printed commands."
fi

if [ "$SETUP_DEPS" -eq 1 ]; then
    exec bash "$PROJECT_DIR/scripts/provision_ubuntu.sh"
fi

# repo lives in ~/bin after provisioning; make sure we can see it.
case ":$PATH:" in *":$HOME/bin:"*) ;; *) export PATH="$HOME/bin:$PATH" ;; esac
for tool in git repo python3; do
    command -v "$tool" >/dev/null || die "missing '$tool'. Run './build.sh --setup-deps' first (installs packages + repo)."
done

# Disk gate: source ~40 GiB + out ~60-100 GiB; below this the build dies late.
if [ "$ALLOW_SMALL_DISK" -eq 0 ]; then
    probe="$LINEAGE_SRC"
    while [ ! -d "$probe" ]; do probe="$(dirname "$probe")"; done
    avail_gb=$(( $(df -Pk "$probe" | awk 'NR==2{print $4}') / 1024 / 1024 ))
    if [ "$SYNC_ONLY" -eq 1 ]; then need_gb=60; else need_gb=150; fi
    if [ "$avail_gb" -lt "$need_gb" ]; then
        die "only ${avail_gb} GiB free on ${probe}, need >= ${need_gb} GiB. Enlarge the disk or set LINEAGE_SRC to a bigger volume (pass --allow-small-disk to override)."
    fi
fi

# Memory gate (RAM + swap): Soong/ninja linking OOMs on tiny hosts.
mem_kb=$(awk '/^MemTotal:/{print $2}' /proc/meminfo)
swap_kb=$(awk '/^SwapTotal:/{print $2}' /proc/meminfo)
total_gb=$(( (mem_kb + swap_kb) / 1024 / 1024 ))
if [ "$total_gb" -lt 6 ]; then
    die "only ${total_gb} GiB RAM+swap; run './build.sh --setup-deps' to add swap, or pick a bigger instance."
elif [ "$total_gb" -lt 12 ]; then
    echo "warning: ${total_gb} GiB RAM+swap is tight for Android 10 (16 GiB recommended); swap keeps it alive but expect slow linking." >&2
fi

# ---------------------------------------------------------------------------
# 1. repo init + sync
# ---------------------------------------------------------------------------
if [ "$NO_SYNC" -eq 0 ]; then
    mkdir -p "$LINEAGE_SRC"
    cd "$LINEAGE_SRC"
    if [ ! -d .repo ]; then
        repo init -u https://github.com/LineageOS/android.git -b "$BRANCH" --depth=1
    fi
    mkdir -p .repo/local_manifests
    cp -f "$PROJECT_DIR/local_manifests/m3x.xml" .repo/local_manifests/m3x.xml
    repo sync -c -j"$SYNC_JOBS" --force-sync --no-clone-bundle --no-tags
    # WebView prebuilt is Git LFS; repo does not smudge it.
    ( cd external/chromium-webview/prebuilt/arm64 && git lfs install --local && git lfs pull )
fi

[ "$SYNC_ONLY" -eq 1 ] && { echo "sync done: $LINEAGE_SRC"; exit 0; }

# ---------------------------------------------------------------------------
# 2. Overlay the local device / vendor trees from this project
# ---------------------------------------------------------------------------
cd "$LINEAGE_SRC"
mkdir -p device/mediatek device/meizu vendor/meizu
rm -rf device/mediatek/mt6757-common device/meizu/m3x vendor/meizu/m3x
cp -R "$PROJECT_DIR/device/mediatek/mt6757-common" device/mediatek/mt6757-common
cp -R "$PROJECT_DIR/device/meizu/m3x" device/meizu/m3x
cp -R "$PROJECT_DIR/vendor/meizu/m3x" vendor/meizu/m3x
# MTK kernel DrvGen.py is Python 2 only; use python2 for kernel tooling.
sed -i 's|\$(python) \$(DRVGEN_TOOL)|python2 $(DRVGEN_TOOL)|' kernel/mediatek/mt6757/scripts/drvgen/drvgen.mk
sed -i 's|^PYTHON[[:space:]]*=[[:space:]]*python$|PYTHON = python2|' kernel/mediatek/mt6757/Makefile
# Kernel 3.18 arm64 uapi sigcontext.h uses __uint128_t, undefined for 32-bit
# ARM clang; generated_kernel_headers is exported to arm modules too.
python3 - <<'PY'
p = "kernel/mediatek/mt6757/arch/arm64/include/uapi/asm/sigcontext.h"
s = open(p).read()
needle = "#include <linux/types.h>\n"
add = needle + """
#ifndef __aarch64__
typedef struct {
\t__u64 lo;
\t__u64 hi;
} __attribute__((aligned(16))) __uint128_t;
#endif
"""
if "typedef struct" not in s:
    assert needle in s
    open(p, "w").write(s.replace(needle, add, 1))
    print("patched sigcontext.h")
else:
    print("sigcontext.h already patched")
PY

# ---------------------------------------------------------------------------
# 3. Build
# ---------------------------------------------------------------------------
export LC_ALL=C
export USE_CCACHE=0
# hardware/ril defines libreference-ril even with BOARD_PROVIDES_LIBRIL=true;
# it is never packaged, so tolerate the dangling libril edge in the make graph.
export ALLOW_MISSING_DEPENDENCIES="${ALLOW_MISSING_DEPENDENCIES:-true}"
# shellcheck disable=SC1091
set +u
source build/envsetup.sh
lunch lineage_${DEVICE}-userdebug

mka bacon -j"$JOBS"

OUT_ZIP="$(find out/target/product/$DEVICE -maxdepth 1 -name "lineage-17.1-*-$DEVICE.zip" | head -1 || true)"
if [ -n "$OUT_ZIP" ]; then
    echo "ROM: $OUT_ZIP"
    cp -f "$OUT_ZIP" "$PROJECT_DIR/"
else
    echo "warning: build finished but no zip found under out/target/product/$DEVICE" >&2
    exit 1
fi
