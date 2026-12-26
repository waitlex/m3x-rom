#!/usr/bin/env python3
"""Neutralise the cross-DSO CFI slowpath in the built wpa_supplicant binary.

Why: on this MTK port the LineageOS 17.1 wpa_supplicant is built with CFI, and
the MTK driver command hook (mediatek_driver_cmd_nl80211.c, linked in from the
static lib_driver_cmd_mt66xx) has a different CFI type hash than the
wpa_driver_ops.driver_cmd slot.  The first HIDL call to getMacAddress() does
wpa_drv_driver_cmd(wpa_s, "MACADDR", buf, 4096) and the CFI check calls abort()
(SIGABRT in StaIface::getMacAddressInternal -> __cfi_slowpath).

Patching the 16-byte PLT stub of __cfi_slowpath in the executable to a single
`ret` turns every CFI slowpath call in that binary into a no-op, which is the
same behaviour as building without CFI.  All other bytes are untouched.

Usage: patch_wpa_cfi.py <wpa_supplicant> [<output>]
Requires llvm-objdump / llvm-readelf from the Android NDK on PATH (or in
$ANDROID_NDK/toolchains/llvm/prebuilt/*/bin).
"""
import os
import re
import shutil
import subprocess
import sys


def find_tool(name):
    ndk = os.environ.get("ANDROID_NDK") or os.environ.get("ANDROID_NDK_HOME")
    candidates = []
    if ndk:
        base = os.path.join(ndk, "toolchains", "llvm", "prebuilt")
        if os.path.isdir(base):
            for d in os.listdir(base):
                candidates.append(os.path.join(base, d, "bin", name))
    candidates.append(shutil.which(name))
    for c in candidates:
        if c and os.path.exists(c):
            return c
    sys.exit("cannot find %s (set ANDROID_NDK or PATH)" % name)


def vaddr_to_offset(readelf, path, vaddr):
    out = subprocess.check_output([readelf, "-lW", path], text=True)
    for line in out.splitlines():
        m = re.match(r"\s*LOAD\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+0x[0-9a-f]+\s+"
                     r"(0x[0-9a-f]+)\s+(0x[0-9a-f]+)", line)
        if not m:
            continue
        off, v, filesz = int(m.group(1), 16), int(m.group(2), 16), int(m.group(3), 16)
        if v <= vaddr < v + filesz:
            return off + (vaddr - v)
    sys.exit("vaddr 0x%x not in any LOAD segment" % vaddr)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    src = sys.argv[1]
    dst = sys.argv[2] if len(sys.argv) > 2 else src
    objdump = find_tool("llvm-objdump")
    readelf = find_tool("llvm-readelf")

    out = subprocess.check_output([objdump, "-d", "--start-address=0", src],
                                  text=True, stderr=subprocess.DEVNULL)
    # fall back to full dump when --start-address is rejected on some builds
    if "__cfi_slowpath@plt>:" not in out:
        out = subprocess.check_output([objdump, "-d", src], text=True,
                                      stderr=subprocess.DEVNULL)
    m = re.search(r"^([0-9a-f]+) <__cfi_slowpath@plt>:", out, re.M)
    if not m:
        sys.exit("__cfi_slowpath@plt not found in %s" % src)
    vaddr = int(m.group(1), 16)
    off = vaddr_to_offset(readelf, src, vaddr)

    data = bytearray(open(src, "rb").read())
    before = bytes(data[off:off + 16])
    if before[0:4] == bytes.fromhex("c0035fd6"):
        print("already patched at 0x%x" % off)
    else:
        data[off:off + 16] = bytes.fromhex("c0035fd6") + b"\x00" * 12
        open(dst, "wb").write(data)
        print("patched __cfi_slowpath@plt vaddr=0x%x file=0x%x: %s -> %s"
              % (vaddr, off, before.hex(), bytes(data[off:off + 16]).hex()))
    if dst != src:
        print("wrote", dst)


if __name__ == "__main__":
    main()