#!/usr/bin/env python3
"""Disable the M3XWRAP16 ramdisk kmsg log-spinner child in a p25 boot image.

Background
----------
The stock Meizu boot ramdisk contains a single static ARM64 `/init`
(M3XWRAP16, md5 7e8e6e4c923952784b073c85511c088e) that mounts the system
partition, switches root and, right before exec'ing the real init, forks
three helper children: hb, kmsg and wd.  The second child ("kmsg") loops
forever calling syslog(2, SYSLOG_ACTION_READ_ALL, 8 MB) and appending the
whole dmesg ring buffer to /cache/m3x-boot.log.  Reading the 8 MB buffer
takes ~114 ms per iteration, so the child burns 30-65 % of one CPU core for
the whole uptime (observed 35 h CPU time in 2.5 days) and drains battery.

This was previously worked around by m3x_perf_fix.sh killing the child on
boot.  Per COORDINATION.md rule 8 the fix belongs in the ROM image itself,
so this script patches the wrapper binary in the boot ramdisk:

  * file offset 0x18750 in `/init` (VMA 0x21c750, .text)
    original: 0x94002617  bl  0x225fac (fork)
    patched:  0x52800020  mov w0, #1

The second fork's `cbz w0, child_kmsg` branch at 0x21c754 is therefore
never taken and no kmsg child is created; the hb and wd children and the
rest of the wrapper are untouched.  The cpio archive stores the ELF
uncompressed (newc, no CRC), so the 4-byte change is applied in place.

Usage:
    python3 fix_ramdisk_init.py <in_boot.img> <out_boot.img>

Works on the 8 MB unpadded boot image or the 16 MB p25 image; all other
bytes (header, kernel, other ramdisk entries, padding) are preserved.
"""
import hashlib
import struct
import sys

PAGE_DEFAULT = 2048
INIT_OFF = 0x18750
BL_FORK = 0x94002617   # bl 0x225fac
MOV_W0_1 = 0x52800020  # mov w0, #1


def align(n, p):
    return (n + p - 1) // p * p


def find_init_data(ramdisk):
    """Return (archive_off, size) of the 'init' file inside a newc cpio."""
    off = 0
    while off + 110 <= len(ramdisk):
        hdr = ramdisk[off:off + 110]
        if hdr[:6] != b"070701":
            break
        filesize = int(hdr[54:62], 16)
        namesize = int(hdr[94:102], 16)
        name = ramdisk[off + 110:off + 110 + namesize - 1]
        data_off = align(off + 110 + namesize, 4)
        if name in (b"init", b"./init"):
            return data_off, filesize
        off = align(data_off + filesize, 4)
    raise SystemExit("no 'init' entry found in ramdisk cpio")


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, dst = sys.argv[1:3]
    data = bytearray(open(src, "rb").read())
    if data[:8] != b"ANDROID!":
        raise SystemExit("not an Android boot image (bad magic)")

    ksize = struct.unpack_from("<I", data, 8)[0]
    rsize = struct.unpack_from("<I", data, 16)[0]
    page = struct.unpack_from("<I", data, 36)[0]
    if page not in (2048, 4096):
        raise SystemExit("unexpected page size %d" % page)
    roff = page + align(ksize, page)
    ramdisk = bytes(data[roff:roff + rsize])
    init_off, init_size = find_init_data(ramdisk)
    abs_off = roff + init_off + INIT_OFF
    if init_size < INIT_OFF + 4:
        raise SystemExit("unexpected init size %d" % init_size)

    old = struct.unpack_from("<I", data, abs_off)[0]
    if old == MOV_W0_1:
        print("already patched (init@0x%x = 0x%08x)" % (INIT_OFF, old))
    elif old == BL_FORK:
        struct.pack_into("<I", data, abs_off, MOV_W0_1)
        print("patched init@0x%x: 0x%08x -> 0x%08x" % (INIT_OFF, old, MOV_W0_1))
    else:
        raise SystemExit("unexpected instruction at init+0x%x: 0x%08x" % (INIT_OFF, old))

    open(dst, "wb").write(data)
    print("wrote %s (%d bytes) md5 %s" % (dst, len(data), hashlib.md5(data).hexdigest()))


if __name__ == "__main__":
    main()
