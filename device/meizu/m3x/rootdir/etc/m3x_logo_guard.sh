#!/system/bin/sh
# m3x_logo_guard: ROM-level shell fallback watchdog for Meizu M3X (MT6757).
# Runs from init at early-init. If sys.boot_completed is still not 1 after
# base timeout + 60s, it snapshots logs and requests recovery through init.
# Disable with persist.m3x.bootguard.disable=1.
# Base timeout: persist.m3x.bootguard.timeout (default 240, clamp 45..1740).

TAG=m3x_logo_guard
LOGDIR=/cache/m3x_bootguard

say() {
    echo "$TAG: $*" > /dev/kmsg 2>/dev/null
    if [ -d "$LOGDIR" ]; then
        echo "$(date +%s) $*" >> "$LOGDIR/logo_guard.log" 2>/dev/null
    fi
}

if [ "$(getprop persist.m3x.bootguard.disable 2>/dev/null)" = "1" ]; then
    exit 0
fi

base=$(getprop persist.m3x.bootguard.timeout 2>/dev/null)
case "$base" in
    ''|*[!0-9]*) base=240 ;;
esac
[ "$base" -lt 45 ] && base=45
[ "$base" -gt 1740 ] && base=1740
timeout=$((base + 60))
[ "$timeout" -lt 105 ] && timeout=105
[ "$timeout" -gt 1800 ] && timeout=1800

if [ "$1" = "--selftest" ]; then
    echo "m3x_logo_guard selftest: boot_completed=$(getprop sys.boot_completed 2>/dev/null) disable=$(getprop persist.m3x.bootguard.disable 2>/dev/null) base_timeout=${base}s fallback_timeout=${timeout}s"
    exit 0
fi

now=$(cut -d. -f1 /proc/uptime 2>/dev/null)
case "$now" in
    ''|*[!0-9]*) now=0 ;;
esac
start=$now
last=-1

say "started: base_timeout=${base}s fallback_timeout=${timeout}s uptime_start=${start}s"

while :; do
    bc=$(getprop sys.boot_completed 2>/dev/null)
    now=$(cut -d. -f1 /proc/uptime 2>/dev/null)
    case "$now" in
        ''|*[!0-9]*) now=$start ;;
    esac
    elapsed=$((now - start))
    [ "$elapsed" -lt 0 ] && elapsed=0

    if [ "$bc" = "1" ]; then
        say "boot_completed=1 after ${elapsed}s, exiting"
        if mkdir -p "$LOGDIR" 2>/dev/null; then
            echo "time=$(date +%s) elapsed_s=${elapsed}" >> "$LOGDIR/boot_ok.txt" 2>/dev/null
        fi
        exit 0
    fi

    if [ "$elapsed" -ge "$timeout" ]; then
        break
    fi

    if [ "$last" -lt 0 ] || [ $((elapsed - last)) -ge 30 ]; then
        say "waiting for sys.boot_completed (${elapsed}s/${timeout}s)"
        last=$elapsed
    fi
    sleep 2
done

if ! mkdir -p "$LOGDIR" 2>/dev/null; then
    LOGDIR=/data/misc/m3x_bootguard
    mkdir -p "$LOGDIR" 2>/dev/null
fi

say "boot stall: sys.boot_completed not 1 after ${elapsed}s (timeout=${timeout}s); collecting logs"

if [ -d "$LOGDIR" ]; then
    echo "time=$(date +%s)" > "$LOGDIR/last_timeout.txt" 2>/dev/null
    echo "elapsed_s=${elapsed}" >> "$LOGDIR/last_timeout.txt" 2>/dev/null
    echo "timeout=${timeout}" >> "$LOGDIR/last_timeout.txt" 2>/dev/null
    logcat -d -b all -v threadtime > "$LOGDIR/logo_logcat.txt" 2>/dev/null &
    lpid=$!
    dmesg > "$LOGDIR/logo_dmesg.txt" 2>/dev/null &
    dpid=$!
    sleep 3
    kill "$lpid" "$dpid" 2>/dev/null
fi

say "requesting recovery entry via sys.powerctl"
setprop sys.powerctl "reboot,recovery" 2>/dev/null
sleep 5

say "powerctl did not take effect in 5s, trying /system/bin/reboot recovery"
/system/bin/reboot recovery 2>/dev/null
sleep 5

say "recovery entry command returned without reboot"
sync
exit 1
