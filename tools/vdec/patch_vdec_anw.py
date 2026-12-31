#!/usr/bin/env python3
"""Patch libMtkOmxVdecEx.so so MediaCodec's default Surface/metadata HW decode path works.

Android 10 ACodec configures the output port in metadata/native-buffer mode as:
  nBufferCountActual = mOutputPortDef.nBufferCountMin + minUndequeued(6) + extra(3) = 12
  (then native_window_set_buffer_count(12) and 12 x OMX UseBuffer calls).

This Flyme Android 6 MTK vdec overrides the caller's output count in
MtkOmxVdec::SetParameter:
  - 0x14610: rejects nBufferCountActual > current value (BadParameter).
  - 0x149cc: overwrites output nBufferCountActual with MaxDPB(16) + 6 = 22.
  - 0x14a3e: resets output nBufferCountActual to mOutputBufExtra(3) + 3 = 6.
The 22/6 combination either fails ACodec (0.3 s fallback to ByteBuffer hwdec,
which is what PiliPlus shows as the "无法加载解码器" toast) or leaves vdec
waiting forever for 22 buffers when only 12 are supplied.

Replace those three 4-byte instructions with NOPs so the vdec keeps the
nBufferCountActual chosen by MediaCodec (12) and reaches output port populated.

Usage:
    python3 patch_vdec_anw.py [path/to/libMtkOmxVdecEx.so]

The default file is vendor/meizu/m3x/proprietary/lib/libMtkOmxVdecEx.so in the
ROM tree. Running it on an already-patched file is a no-op (idempotent).
"""
import hashlib
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEFAULT_LIB = os.path.join(
    ROOT, "vendor", "meizu", "m3x", "proprietary", "lib", "libMtkOmxVdecEx.so"
)

PATCHES = {
    0x14610: (bytes.fromhex("00f20b84"), "bhi.w -> nop (count increase guard)"),
    0x149CC: (bytes.fromhex("c4f8f461"), "str.w r6,[r4,#0x1f4] -> nop (MaxDPB+6 overwrite)"),
    0x14A3E: (bytes.fromhex("c4f8f411"), "str.w r1,[r4,#0x1f4] -> nop (reset to 6)"),
}
NOP = bytes.fromhex("00bf00bf")


def main() -> int:
    path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_LIB
    with open(path, "rb") as f:
        data = bytearray(f.read())

    changed = False
    for off, (orig, why) in PATCHES.items():
        cur = bytes(data[off:off + 4])
        if cur == NOP:
            print(f"0x{off:x}: already nop")
        elif cur == orig:
            data[off:off + 4] = NOP
            print(f"0x{off:x}: patched ({why})")
            changed = True
        else:
            print(
                f"0x{off:x}: unexpected bytes {cur.hex()} (want {orig.hex()} or nop)",
                file=sys.stderr,
            )
            return 1

    if changed:
        tmp = path + ".tmp"
        with open(tmp, "wb") as f:
            f.write(data)
        os.chmod(tmp, os.stat(path).st_mode & 0o7777)
        os.replace(tmp, path)
        print("wrote", path)
    else:
        print("no changes needed")

    print("md5:", hashlib.md5(data).hexdigest())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
