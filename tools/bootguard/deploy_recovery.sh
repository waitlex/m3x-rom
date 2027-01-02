#!/bin/bash
# Deploy m3x_bootguard into p29 (system) from the device's recovery, and
# optionally write a boot image into p25 (boot). Run on the Mac while
# `adb devices` shows M92QACPTWY3CB in recovery.
#
# Usage:
#   tools/bootguard/deploy_recovery.sh [--boot-image dist/boot-ci59.img]
#                                      [--binary PATH] [--serial SERIAL]
#
# Artifacts:
#   dist/bootguard/m3x_bootguard        static aarch64 build (NDK r21e)
#   device/meizu/m3x/rootdir/etc/init.m3x_bootguard.rc
#   tools/bootguard/device_install.sh   runs on device (recovery shell)
set -u
set -o pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SERIAL="${SERIAL:-M92QACPTWY3CB}"
if [ -x /opt/homebrew/bin/adb ]; then ADB="${ADB:-/opt/homebrew/bin/adb}"; else ADB="${ADB:-adb}"; fi
BIN="$ROOT/dist/bootguard/m3x_bootguard"
RC="$ROOT/device/meizu/m3x/rootdir/etc/init.m3x_bootguard.rc"
DEVSH="$ROOT/tools/bootguard/device_install.sh"
BOOT_IMG=""

while [ $# -gt 0 ]; do
    case "$1" in
        --serial) SERIAL="$2"; shift 2 ;;
        --binary) BIN="$2"; shift 2 ;;
        --boot-image) BOOT_IMG="$2"; shift 2 ;;
        -h|--help) sed -n '2,16p' "$0"; exit 0 ;;
        *) echo "unknown argument: $1"; exit 2 ;;
    esac
done

LOG="$ROOT/tools/bootguard/deploy_$(date +%Y%m%d-%H%M%S).log"
log() { echo "$*" | tee -a "$LOG"; }
fail() { log "ERROR: $*"; exit 1; }

for f in "$BIN" "$RC" "$DEVSH"; do
    [ -f "$f" ] || fail "missing $f"
done
if [ -n "$BOOT_IMG" ]; then
    [ -f "$BOOT_IMG" ] || fail "missing boot image $BOOT_IMG"
fi

STATE=$("$ADB" -s "$SERIAL" get-state 2>/dev/null || true)
log "serial=$SERIAL adb_state=$STATE log=$LOG"
[ "$STATE" = "recovery" ] || fail "device state is '$STATE', recovery required"

log "host md5: $(md5 -q "$BIN" 2>/dev/null || md5sum "$BIN" | awk '{print $1}') $BIN"
[ -n "$BOOT_IMG" ] && log "host md5: $(md5 -q "$BOOT_IMG" 2>/dev/null || md5sum "$BOOT_IMG" | awk '{print $1}') $BOOT_IMG"

"$ADB" -s "$SERIAL" shell "mkdir -p /tmp/bootguard" || fail "mkdir /tmp/bootguard failed"
"$ADB" -s "$SERIAL" push "$BIN" /tmp/bootguard/m3x_bootguard || fail "push binary failed"
"$ADB" -s "$SERIAL" push "$RC" /tmp/bootguard/init.m3x_bootguard.rc || fail "push rc failed"
"$ADB" -s "$SERIAL" push "$DEVSH" /tmp/bootguard/device_install.sh || fail "push device script failed"
if [ -n "$BOOT_IMG" ]; then
    "$ADB" -s "$SERIAL" push "$BOOT_IMG" /tmp/bootguard/boot.img || fail "push boot image failed"
else
    "$ADB" -s "$SERIAL" shell "rm -f /tmp/bootguard/boot.img /tmp/bootguard/p25-backup.img" || true
fi

# Gate: verify the static binary can read system properties on this build.
# If it cannot see ro.build.version.release, the watchdog would never observe
# sys.boot_completed=1 and must not be installed.
ST=$("$ADB" -s "$SERIAL" shell "chmod 755 /tmp/bootguard/m3x_bootguard && /tmp/bootguard/m3x_bootguard --selftest" 2>&1)
log "selftest: $ST"
if ! echo "$ST" | grep -q "release=[0-9]"; then
    fail "property selftest failed (static __system_property_get returned no release); bootguard NOT installed"
fi

"$ADB" -s "$SERIAL" shell "sh /tmp/bootguard/device_install.sh" 2>&1 | tee -a "$LOG"
RC=${PIPESTATUS[0]}
[ "$RC" -eq 0 ] || fail "device_install.sh failed rc=$RC"

# Keep the p25 backup on the host (recovery /tmp is RAM and is lost after boot).
if [ -n "$BOOT_IMG" ]; then
    BK="$ROOT/dist/bootguard/p25-backup-$(date +%Y%m%d-%H%M%S).img"
    if "$ADB" -s "$SERIAL" pull /tmp/bootguard/p25-backup.img "$BK" >>"$LOG" 2>&1 && [ -s "$BK" ]; then
        log "host p25 backup: $BK md5=$(md5 -q "$BK" 2>/dev/null || md5sum "$BK" | awk '{print $1}')"
    else
        log "WARN: could not pull p25 backup from /tmp/bootguard/p25-backup.img"
    fi
fi

log "DEPLOY_OK"
log "Verify in recovery: /tmp/bootguard (script) - after boot: logcat -d | grep m3x_bootguard, ls /cache/m3x_bootguard, getprop persist.m3x.bootguard.timeout"
