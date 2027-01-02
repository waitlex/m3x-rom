#!/system/bin/sh
# Runs on the device (recovery, root adbd). Installs m3x_bootguard into p29
# (system) and, when /tmp/bootguard/boot.img is present, writes it to p25
# (boot) with backup + readback md5 verification. Host captures stdout to a log.
set -u

SRC=/tmp/bootguard
MNT=/tmp/p29
BOOTDEV=/dev/block/mmcblk0p25

say() { echo "[$(date '+%m-%d %H:%M:%S' 2>/dev/null || echo now)] $*"; }
die() { say "ERROR: $*"; exit 1; }

# Best-effort eMMC write-protect reset used by earlier p29/p25 writes.
if [ -e /proc/msdc_debug ]; then
    echo "b 1 0 a 0" > /proc/msdc_debug 2>/dev/null || true
    cat /proc/msdc_debug >/dev/null 2>&1 || true
fi

MP=""
if mount 2>/dev/null | grep -q 'mmcblk0p29'; then
    MP=$(mount | awk '/mmcblk0p29/ {print $3; exit}')
fi
if [ -z "$MP" ]; then
    mkdir -p "$MNT" || die "mkdir $MNT failed"
    mount -t ext4 -o rw /dev/block/mmcblk0p29 "$MNT" || die "mount p29 failed"
    MP=$MNT
    MOUNTED_BY_US=1
else
    MOUNTED_BY_US=0
fi
say "p29 mounted at $MP"
[ -d "$MP/system/bin" ] || die "$MP/system/bin missing"
[ -d "$MP/system/vendor/etc/init" ] || die "$MP/system/vendor/etc/init missing"

cp "$SRC/m3x_bootguard" "$MP/system/bin/m3x_bootguard" || die "copy binary failed"
chmod 755 "$MP/system/bin/m3x_bootguard"
chown 0:0 "$MP/system/bin/m3x_bootguard" 2>/dev/null || true
cp "$SRC/init.m3x_bootguard.rc" "$MP/system/vendor/etc/init/init.m3x_bootguard.rc" || die "copy rc failed"
chmod 644 "$MP/system/vendor/etc/init/init.m3x_bootguard.rc"
chown 0:0 "$MP/system/vendor/etc/init/init.m3x_bootguard.rc" 2>/dev/null || true
sync

BMD5=$(md5sum "$SRC/m3x_bootguard" | awk '{print $1}')
DMD5=$(md5sum "$MP/system/bin/m3x_bootguard" | awk '{print $1}')
RMD5=$(md5sum "$SRC/init.m3x_bootguard.rc" | awk '{print $1}')
DRMD5=$(md5sum "$MP/system/vendor/etc/init/init.m3x_bootguard.rc" | awk '{print $1}')
say "binary md5 device=$DMD5 host=$BMD5"
say "rc     md5 device=$DRMD5 host=$RMD5"
[ "$BMD5" = "$DMD5" ] || die "binary md5 mismatch"
[ "$RMD5" = "$DRMD5" ] || die "rc md5 mismatch"

if [ "$MOUNTED_BY_US" = "1" ]; then
    umount "$MP" || die "umount $MP failed"
    say "p29 umounted"
fi

if [ -f "$SRC/boot.img" ]; then
    SIZE=$(stat -c %s "$SRC/boot.img" 2>/dev/null || wc -c < "$SRC/boot.img")
    BLOCKS=$(( (SIZE + 4095) / 4096 ))
    say "boot image size=$SIZE blocks=$BLOCKS"
    if [ ! -f "$SRC/p25-backup.img" ]; then
        dd if="$BOOTDEV" of="$SRC/p25-backup.img" bs=4096 2>/dev/null || die "p25 backup failed"
        say "p25 backup md5=$(md5sum "$SRC/p25-backup.img" | awk '{print $1}')"
    fi
    dd if="$SRC/boot.img" of="$BOOTDEV" bs=4096 conv=fsync 2>/dev/null || die "p25 write failed"
    sync
    echo 3 > /proc/sys/vm/drop_caches 2>/dev/null || true
    WANT=$(head -c $((BLOCKS * 4096)) "$SRC/boot.img" | md5sum | awk '{print $1}')
    GOT=$(dd if="$BOOTDEV" bs=4096 count=$BLOCKS 2>/dev/null | md5sum | awk '{print $1}')
    say "p25 readback md5 got=$GOT want=$WANT"
    [ "$WANT" = "$GOT" ] || die "p25 readback mismatch (eMMC WP? check dmesg)"
fi

say "INSTALL_OK"
exit 0
