#!/system/bin/sh
# M3X boot-time restore + service repair. Runs on post-fs-data from init.m3xrild.rc.
# Restores the known-good system files from the persistent /data backup so a
# reboot cannot silently revert WiFi/SIM/RIL/SMS/IMS fixes, then repairs the
# runtime services if init loaded stale rc definitions.
LOG=/data/local/tmp/m3x_boot_fix.log
log() { echo "$(date '+%m-%d %H:%M:%S') $*" >> "$LOG"; }

mount -o remount,rw / 2>/dev/null
chmod 777 /data/local/tmp 2>/dev/null
B=/data/local/tmp/m3x_boot_backup
[ -d "$B" ] || exit 0

hash() { md5sum "$1" 2>/dev/null | cut -d ' ' -f1; }
restore() {
    src="$1"; dst="$2"; mode="$3"
    [ -f "$src" ] || return 0
    s=$(hash "$src"); d=$(hash "$dst")
    if [ -n "$s" ] && [ "$s" != "$d" ]; then
        cp -f "$src" "$dst.tmp" && chown 0:0 "$dst.tmp" && chmod "$mode" "$dst.tmp" && mv -f "$dst.tmp" "$dst" && log "restored $dst" || log "restore FAILED $dst src=$s dst=$d"
    fi
}

restore "$B/libm3xrilshim.so" /system/vendor/lib64/libm3xrilshim.so 644
restore "$B/volte_imcb" /system/bin/volte_imcb 755
restore "$B/libvoltecompat32.so" /system/lib/libvoltecompat32.so 644
restore "$B/libm3ximcbhook.so" /system/lib/libm3ximcbhook.so 644
restore "$B/init.rilproxy-mal.rc" /system/vendor/etc/init/init.rilproxy-mal.rc 644
restore "$B/init.mal.rc" /system/vendor/etc/init/init.mal.rc 644
restore "$B/init.volte.rc" /system/vendor/etc/init/init.volte.rc 644
# Some /system writes are lost on reboot; bind-mount the persistent copies
# before rild/volte start so the exact tested binaries are always loaded.
chmod 644 "$B/libm3xrilshim.so" "$B/libvoltecompat32.so" "$B/libm3ximcbhook.so" 2>/dev/null
chmod 755 "$B/volte_imcb" 2>/dev/null
bind_restore() {
    src="$1"; dst="$2"
    [ -f "$src" ] && [ -e "$dst" ] || return 0
    if mount -o bind "$src" "$dst"; then log "bind $dst ok"; else log "bind $dst FAILED"; fi
}
bind_restore "$B/libm3xrilshim.so" /system/vendor/lib64/libm3xrilshim.so
bind_restore "$B/volte_imcb" /system/bin/volte_imcb
bind_restore "$B/libvoltecompat32.so" /system/lib/libvoltecompat32.so
bind_restore "$B/libm3ximcbhook.so" /system/lib/libm3ximcbhook.so
# Android 10 IMS framework bridge prerequisites. Normal boot has eMMC write
# protection on p29 (/system), so runtime rootfs writes disappear; expose the
# persistent /data copies via bind mounts before system_server starts.
if [ -f /data/local/tmp/m3x_permissions/android.hardware.telephony.ims.xml ]; then
    mount -o bind /data/local/tmp/m3x_permissions /system/etc/permissions && log "bind permissions ok" || log "bind permissions FAILED"
fi
if [ -f /data/local/tmp/m3x_product_overlay/M3xImsOverlay/M3xImsOverlay.apk ]; then
    mount -o bind /data/local/tmp/m3x_product_overlay /system/product/overlay && log "bind product overlay ok" || log "bind product overlay FAILED"
fi
log "ims feature file: $(ls /system/etc/permissions/android.hardware.telephony.ims.xml 2>&1) overlay apk: $(ls /system/product/overlay/M3xImsOverlay/M3xImsOverlay.apk 2>&1)"
log "ims service backup: $(ls -l /data/local/tmp/m3x_boot_backup/M3xImsService.apk 2>&1)"
sync
log "phase1 done"

i=0
while [ "$(getprop sys.boot_completed)" != "1" ] && [ "$i" -lt 180 ]; do
    sleep 1
    i=$((i + 1))
done
log "boot_completed wait=${i}s"
sleep 4

if [ "$(getprop init.svc.m3x_wifid)" != "running" ]; then
    setprop ctl.start m3x_wifid
    log "started m3x_wifid"
fi

sleep 3
# Keep init's ril-proxy service (user radio in init.rilproxy-mal.rc).  It owns
# the IOemHook/slot1 + vendor IRadio HIDL registrations phone needs; manually
# launching /data/local/tmp/rilproxy_launch instead loses those registrations
# and leaves com.android.phone blocked in getOemHookProxy() forever.
if [ "$(getprop init.svc.ril-proxy)" != "running" ]; then
    setprop ctl.start ril-proxy
    log "started init ril-proxy"
fi
sleep 1
pid=$(pidof rilproxy 2>/dev/null | awk '{print $1}')
if [ -n "$pid" ]; then
    uid=$(awk '/^Uid:/{print $2}' /proc/$pid/status 2>/dev/null)
    log "rilproxy pid=$pid uid=$uid"
    if [ "$uid" != "1001" ]; then
        setprop ctl.restart ril-proxy
        sleep 2
        log "restarted init ril-proxy pid=$(pidof rilproxy) uid=$(awk '/^Uid:/{print $2}' /proc/$(pidof rilproxy | awk '{print $1}')/status 2>/dev/null)"
    fi
else
    setprop ctl.start ril-proxy
    log "rilproxy missing, started init ril-proxy"
fi

old=$(getprop ril.mal.socket)
if [ "$old" != "m3x-mal" ]; then
    setprop ril.mal.socket m3x-mal
    setprop ctl.restart mal-daemon
    log "ril.mal.socket $old -> m3x-mal, restarted mal-daemon"
else
    log "ril.mal.socket ok=m3x-mal"
fi
if ! ps -A -o ARGS 2>/dev/null | grep -v grep | grep -q "m3x_boot_mobile.sh"; then
    if [ -x /data/local/tmp/m3x_boot_mobile.sh ]; then
        setsid /system/bin/sh /data/local/tmp/m3x_boot_mobile.sh >/dev/null 2>&1 </dev/null &
        log "started m3x_boot_mobile pid=$!"
    else
        log "m3x_boot_mobile.sh missing"
    fi
fi
sync
log "done sim=$(getprop gsm.sim.state) net=$(getprop gsm.network.type) mal=$(getprop ril.mal.socket)"
log "ims feature: $(pm list features 2>/dev/null | grep -E 'telephony\.ims' | tr '\n' ' ')"
log "ims cfg: $(cmd phone ims get-ims-service -d 2>&1 | tr '\n' ' ')"
sleep 5
log "ims proc: $(ps -A -o PID,NAME 2>/dev/null | grep m3x.imsservice | tr '\n' ' ')"
log "ims svc count: $(dumpsys activity services 2>/dev/null | grep -c m3x.imsservice)"

# ---- M3X video decode stack (MTK OMX HW decoder) — do NOT remove when editing this file ----
if [ -x /data/local/tmp/m3x_vdec_boot.sh ]; then
    /system/bin/sh /data/local/tmp/m3x_vdec_boot.sh &
fi
