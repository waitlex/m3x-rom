#!/usr/bin/env python3
"""Apply the M3X FT8716 touchscreen DTB fixes to a p25 boot payload.

The CI kernel Image.gz-dtb ships the upstream mz6757_66_92_m DTB, which
describes a Goodix GT1151 at 0x5d.  The real Meizu M3X (M682Q) uses a
FocalTech FT8716 at 0x38 with RST on GPIO56 (both RST pinmux entries).
Every time a boot image is repacked from a CI kernel, these five bytes must
be patched back:

  - DTB strings:            "cap_touch@5d" -> "cap_touch@38"
  - /i2c@11007000/cap_touch@38:reg   0x5d -> 0x38
  - /pinctrl@10005000/rstoutput0/pins_cmd_dat:pins 0x0a00 -> 0x3800
  - /pinctrl@10005000/rstoutput1/pins_cmd_dat:pins 0x0a00 -> 0x3800

The SIM1 hotplug EINT fix (interrupts [0,8]) is checked but not modified
here; apply it separately if the input DTB still has [0,4].

Usage:
    python3 fix_p25_dtb_touch.py <p25_payload.bin> <out.bin>

<p25_payload.bin> is the p25 partition read with `dd bs=2048 skip=1`
(i.e. the 2048-byte boot image header is already stripped).
"""
import hashlib
import struct
import sys

FDT_MAGIC = b"\xd0\x0d\xfe\xed"


def find_dtb(data):
    off = data.find(FDT_MAGIC)
    if off < 0:
        raise SystemExit("no FDT magic found in payload")
    totalsize = struct.unpack(">I", data[off + 4:off + 8])[0]
    return off, totalsize


def walk(fdt):
    """Yield (path, prop_name, value_abs_offset, value) for every property."""
    off_struct = struct.unpack(">I", fdt[8:12])[0]
    off_strings = struct.unpack(">I", fdt[12:16])[0]
    q = off_struct
    path = []
    while q < off_strings:
        tok = struct.unpack(">I", fdt[q:q + 4])[0]
        if tok == 1:  # BEGIN_NODE
            end = fdt.find(b"\x00", q + 4)
            path.append(fdt[q + 4:end].decode("utf-8", "replace"))
            q = (end + 1 + 3) & ~3
        elif tok == 2:  # END_NODE
            if path:
                path.pop()
            q += 4
        elif tok == 3:  # PROP
            ln, nameoff = struct.unpack(">II", fdt[q + 4:q + 12])
            end = fdt.find(b"\x00", off_strings + nameoff)
            name = fdt[off_strings + nameoff:end].decode("utf-8", "replace")
            yield "/".join(path), name, q + 12, fdt[q + 12:q + 12 + ln]
            q += 12 + ((ln + 3) & ~3)
        elif tok == 4:  # NOP
            q += 4
        elif tok == 9:  # END
            break
        else:
            raise SystemExit("unexpected FDT token 0x%x at 0x%x" % (tok, q))


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    src, dst = sys.argv[1], sys.argv[2]
    orig = open(src, "rb").read()
    out = bytearray(orig)
    dtb_off, dtb_size = find_dtb(orig)
    fdt = orig[dtb_off:dtb_off + dtb_size]

    reg_off = None
    pins_offs = []
    for path, name, voff, val in walk(fdt):
        if path.endswith("cap_touch@5d") and name == "reg":
            reg_off = (voff, val)
        elif path.endswith("cap_touch@38") and name == "reg":
            # already idempotent-patched
            if val == b"\x00\x00\x00\x38":
                reg_off = (voff, val)
        elif ("/rstoutput0/pins_cmd_dat" in path or
              "/rstoutput1/pins_cmd_dat" in path) and name == "pins":
            pins_offs.append((voff, path, val))

    if reg_off is None:
        raise SystemExit("cap_touch reg property not found")
    if len(pins_offs) != 2:
        raise SystemExit("expected 2 rstoutput pins properties, got %d" % len(pins_offs))

    # 1) reg 0x5d -> 0x38
    voff, val = reg_off
    cur = val[-1]
    if cur == 0x5d:
        out[dtb_off + voff + len(val) - 1] = 0x38
        print("reg 0x5d -> 0x38 at payload+0x%x" % (dtb_off + voff + len(val) - 1))
    elif cur != 0x38:
        raise SystemExit("unexpected cap_touch reg byte 0x%02x" % cur)

    # 2) rst pins 0x0a00 -> 0x3800
    for voff, path, val in pins_offs:
        if val == b"\x00\x00\x0a\x00":
            out[dtb_off + voff + 2:dtb_off + voff + 4] = b"\x38\x00"
            print("%s: 0x0a00 -> 0x3800" % path)
        elif val != b"\x00\x00\x38\x00":
            raise SystemExit("%s: unexpected pins %s" % (path, val.hex()))

    # 3) strings cap_touch@5d -> cap_touch@38 (equal length, 1 occurrence)
    pos = fdt.find(b"cap_touch@5d\x00")
    if pos >= 0:
        out[dtb_off + pos:dtb_off + pos + len(b"cap_touch@5d\x00")] = b"cap_touch@38\x00"
        print("node name cap_touch@5d -> cap_touch@38 at payload+0x%x" % (dtb_off + pos))
    elif fdt.find(b"cap_touch@38\x00") < 0:
        raise SystemExit("cap_touch node name not found")

    # verify EINT state (informational)
    eint_ok = any(path.endswith("MD1_SIM1_HOT_PLUG_EINT@0") and name == "interrupts"
                  and val == b"\x00" * 7 + b"\x08"
                  for path, name, _, val in walk(fdt))
    print("SIM1 hotplug EINT [0,8]:", "OK" if eint_ok else "NOT PATCHED (fix separately)")

    open(dst, "wb").write(out)
    diffs = [i for i in range(len(out)) if out[i] != orig[i]]
    print("wrote %s  md5=%s  changed_bytes=%d" %
          (dst, hashlib.md5(out).hexdigest(), len(diffs)))


if __name__ == "__main__":
    main()
