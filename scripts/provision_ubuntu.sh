#!/usr/bin/env bash
#
# Provision an Ubuntu x86_64 host for the Meizu M3X LineageOS 17.1 build.
#
#   bash scripts/provision_ubuntu.sh
#
# - Safe to re-run (idempotent).
# - On a pure-root VM (many cloud images log in as root) it creates a normal
#   user `builder`, because `repo` refuses to run as root, and copies the
#   project into /home/builder/m3x-rom.
# - Installs the AOSP 10 packages (tolerating packages renamed between
#   20.04 and 22.04), installs `repo` into the build user's ~/bin, adds swap
#   when RAM is small, checks free disk and prints the exact next commands.
#
# Environment overrides:
#   BUILD_USER      normal user to run builds as (default: builder)
#   LINEAGE_SRC     where the source tree will live (default: $HOME/android/lineage-17.1)
#   MIN_DISK_GB     required free disk (default: 150)
#   SWAP_GB         swap file size to create when RAM < 12 GiB (default: 8 if RAM<8GiB else 4)
#
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_USER="${BUILD_USER:-builder}"
MIN_DISK_GB="${MIN_DISK_GB:-150}"
SWAP_GB="${SWAP_GB:-}"

log()  { printf '\033[1;32m[provision]\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m[provision]\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31m[provision]\033[0m %s\n' "$*" >&2; exit 1; }

# --- 0. sanity: Linux x86_64, Ubuntu approximation --------------------------
[ "$(uname -s)" = "Linux" ] || die "this script targets Linux (macOS cannot build Android 10; see docs/BUILD-OPTIONS.md)."
[ "$(uname -m)" = "x86_64" ] || die "AOSP 17.1 host prebuilts are x86_64 only; this host is $(uname -m)."
[ -r /etc/os-release ] || die "cannot read /etc/os-release"
# shellcheck disable=SC1091
. /etc/os-release
case "${ID:-}:${VERSION_ID:-}" in
  ubuntu:20.04|ubuntu:22.04) ;;
  ubuntu:24.04) warn "Ubuntu 24.04 is newer than LineageOS 17.1 targets; host tools may need patches." ;;
  ubuntu:*)     warn "Untested Ubuntu ${VERSION_ID}; continuing best-effort." ;;
  *)            die "only Ubuntu is handled by this script (found ${PRETTY_NAME:-unknown}); see docs/BUILD-OPTIONS.md for the manual package list." ;;
esac

# --- 1. root handling -------------------------------------------------------
# 1a. non-root caller: re-exec self with sudo (SUDO_USER is then set).
if [ "$(id -u)" -ne 0 ]; then
    command -v sudo >/dev/null 2>&1 || die "need root (or sudo) to install packages; re-run as root."
    log "re-executing with sudo ..."
    exec sudo -E BUILD_USER="$BUILD_USER" MIN_DISK_GB="$MIN_DISK_GB" LINEAGE_SRC="${LINEAGE_SRC:-}" SWAP_GB="$SWAP_GB" bash "$0" "$@"
fi

# 1b. pure root session (cloud VM logged in as root): prepare a builder user,
#     re-run provisioning for that user, then hand over the project.
if [ -z "${SUDO_USER:-}" ] && [ "${PROVISION_CHILD:-0}" != "1" ]; then
    log "root session detected: repo refuses to run as root, preparing user '${BUILD_USER}'"
    if ! id "$BUILD_USER" >/dev/null 2>&1; then
        useradd -m -s /bin/bash "$BUILD_USER"
    fi
    echo "${BUILD_USER} ALL=(ALL) NOPASSWD:ALL" > "/etc/sudoers.d/90-${BUILD_USER}"
    chmod 0440 "/etc/sudoers.d/90-${BUILD_USER}"
    BUILDER_HOME="$(getent passwd "$BUILD_USER" | cut -d: -f6)"

    PROVISION_CHILD=1 SUDO_USER="$BUILD_USER" BUILD_USER="$BUILD_USER" \
        MIN_DISK_GB="$MIN_DISK_GB" LINEAGE_SRC="${LINEAGE_SRC:-}" SWAP_GB="$SWAP_GB" \
        bash "$0" "$@"

    case "$PROJECT_DIR" in
      "$BUILDER_HOME"/*) ;;
      *)
        dest="${BUILDER_HOME}/m3x-rom"
        if [ ! -f "$dest/build.sh" ]; then
            log "copying project to $dest (excluding build/, refs/, *.zip)"
            mkdir -p "$dest"
            tar -C "$PROJECT_DIR" --exclude=./build --exclude=./refs --exclude='*.zip' -cf - . | tar -C "$dest" -xf -
        fi
        chown -R "${BUILD_USER}:${BUILD_USER}" "$dest"
        PROJECT_DIR="$dest"
        ;;
    esac

    log "provision done."
    echo "Next:"
    echo "    sudo -iu ${BUILD_USER}"
    echo "    cd ${PROJECT_DIR} && ./build.sh"
    exit 0
fi

RUN_USER="${SUDO_USER:-$(id -un)}"
RUN_HOME="$(getent passwd "$RUN_USER" | cut -d: -f6)"
RUN_GROUP="$(id -gn "$RUN_USER")"

# --- 2. apt packages --------------------------------------------------------
export DEBIAN_FRONTEND=noninteractive
log "installing AOSP 10 build packages (apt) ..."
apt-get update -y -qq

CORE_PKGS=(
    bc bison build-essential ccache curl file flex g++-multilib gcc-multilib
    git git-lfs gnupg gperf imagemagick lib32z1-dev libelf-dev liblz4-tool
    libncurses5 libncurses5-dev libsdl1.2-dev libssl-dev libxml2 libxml2-utils
    lzop pngcrush python3 rsync schedtool squashfs-tools unzip wget xsltproc
    zip zlib1g-dev
)
# One batch first (fast); if any name is missing on this release, retry
# package-by-package so a single renamed package cannot abort the whole run.
if ! apt-get install -y -qq --no-install-recommends "${CORE_PKGS[@]}" >/dev/null 2>&1; then
    warn "bulk apt install failed (renamed package?); installing individually"
    for p in "${CORE_PKGS[@]}"; do
        apt-get install -y -qq --no-install-recommends "$p" >/dev/null 2>&1 || warn "unavailable, skipped: $p"
    done
fi
# Optional / renamed-between-releases packages, best effort.
for p in lib32ncurses5-dev lib32ncurses-dev lib32readline-dev libtinfo5 openjdk-8-jdk openjdk-11-jdk; do
    apt-get install -y -qq --no-install-recommends "$p" >/dev/null 2>&1 || true
done
apt-get clean
rm -rf /var/lib/apt/lists/*

# --- 3. repo tool into $RUN_HOME/bin ---------------------------------------
log "installing repo into ${RUN_HOME}/bin/repo"
install -d -m 0755 -o "$RUN_USER" -g "$RUN_GROUP" "${RUN_HOME}/bin"
if [ ! -s "${RUN_HOME}/bin/repo" ]; then
    tmp="$(mktemp /tmp/repo.XXXXXX)"
    got=0
    for url in \
        "https://storage.googleapis.com/git-repo-downloads/repo" \
        "https://mirrors.tuna.tsinghua.edu.cn/git/git-repo" \
        "https://raw.githubusercontent.com/GerritCodeReview/git-repo/stable/repo"
    do
        if curl -fsSL --retry 2 --connect-timeout 15 -o "$tmp" "$url" && [ -s "$tmp" ]; then
            got=1; log "repo fetched from $url"; break
        fi
        warn "repo download failed: $url"
    done
    [ "$got" -eq 1 ] || { rm -f "$tmp"; die "could not download repo from any mirror"; }
    install -m 0755 -o "$RUN_USER" -g "$RUN_GROUP" "$tmp" "${RUN_HOME}/bin/repo"
    rm -f "$tmp"
fi

# Make sure ~/bin is on PATH for login shells of RUN_USER.
PROFILE="${RUN_HOME}/.profile"
if [ -f "$PROFILE" ] && ! grep -q 'HOME/bin' "$PROFILE"; then
    printf '\n# added by m3x provision\ncase ":$PATH:" in *":$HOME/bin:"*) ;; *) export PATH="$HOME/bin:$PATH" ;; esac\n' >> "$PROFILE"
    chown "$RUN_USER:$RUN_GROUP" "$PROFILE"
fi

# --- 4. git identity --------------------------------------------------------
if ! runuser -u "$RUN_USER" -- git config --global user.name >/dev/null 2>&1; then
    runuser -u "$RUN_USER" -- git config --global user.name "m3x-build"
fi
if ! runuser -u "$RUN_USER" -- git config --global user.email >/dev/null 2>&1; then
    runuser -u "$RUN_USER" -- git config --global user.email "m3x-build@localhost"
fi

# --- 5. swap for low-RAM hosts ---------------------------------------------
MEM_KB="$(awk '/^MemTotal:/{print $2}' /proc/meminfo)"
SWAP_KB="$(awk '/^SwapTotal:/{print $2}' /proc/meminfo)"
if [ "$MEM_KB" -lt 12582912 ]; then
    if [ -z "$SWAP_GB" ]; then
        if [ "$MEM_KB" -lt 8388608 ]; then SWAP_GB=8; else SWAP_GB=4; fi
    fi
    if [ "$SWAP_KB" -lt $((SWAP_GB * 1024 * 1024)) ] && [ ! -f /swapfile ]; then
        log "RAM $((MEM_KB / 1024)) MiB / swap $((SWAP_KB / 1024)) MiB: creating ${SWAP_GB} GiB /swapfile"
        if ! fallocate -l "${SWAP_GB}G" /swapfile 2>/dev/null; then
            dd if=/dev/zero of=/swapfile bs=1M count=$((SWAP_GB * 1024)) status=none
        fi
        chmod 600 /swapfile
        mkswap /swapfile >/dev/null
        swapon /swapfile
        grep -q '^/swapfile ' /etc/fstab || echo '/swapfile none swap sw 0 0' >> /etc/fstab
    elif [ -f /swapfile ] && [ "$SWAP_KB" -lt $((SWAP_GB * 1024 * 1024)) ]; then
        swapon /swapfile 2>/dev/null || true
    fi
    sysctl -w vm.swappiness=10 >/dev/null 2>&1 || true
fi

# --- 6. resource report ------------------------------------------------------
TARGET_DIR="${LINEAGE_SRC:-$RUN_HOME/android/lineage-17.1}"
probe="$TARGET_DIR"
while [ ! -d "$probe" ]; do probe="$(dirname "$probe")"; done
AVAIL_GB=$(( $(df -Pk "$probe" | awk 'NR==2{print $4}') / 1024 / 1024 ))
TOTAL_MB=$(( ( $(awk '/^MemTotal:/{print $2}' /proc/meminfo) + $(awk '/^SwapTotal:/{print $2}' /proc/meminfo) ) / 1024 ))
log "host: $(nproc) CPU, ${TOTAL_MB} MiB RAM+swap, ${AVAIL_GB} GiB free on ${probe}"
if [ "$AVAIL_GB" -lt "$MIN_DISK_GB" ]; then
    warn "DISK TOO SMALL: ${AVAIL_GB} GiB free, need >= ${MIN_DISK_GB} GiB (source ~40 GiB + out ~60-100 GiB)."
    warn "Enlarge the disk / attach a bigger volume, then export LINEAGE_SRC=/mnt/bigdisk/lineage-17.1 and re-run."
fi
if [ "$TOTAL_MB" -lt 8192 ]; then
    warn "memory+swap ${TOTAL_MB} MiB is very low for Soong/ninja; expect OOM."
fi

# --- 7. next steps -----------------------------------------------------------
log "provision done."
if [ "$(id -un)" != "$RUN_USER" ]; then
    echo "Next:"
    echo "    sudo -iu ${RUN_USER}"
    echo "    cd ${PROJECT_DIR} && ./build.sh"
else
    echo "Next:"
    echo "    cd ${PROJECT_DIR} && ./build.sh"
fi
