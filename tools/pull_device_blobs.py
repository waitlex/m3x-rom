#!/usr/bin/env python3
"""
Pull every blob listed in device/meizu/m3x/proprietary-files.txt out of the
connected M3X into a local system dump:

    build/dump/system/<path>

The dump is what device/meizu/m3x/extract-files.sh consumes as SRC so that
LineageOS' extract_utils.sh (Android.bp / Android.mk / m3x-vendor.mk generation,
pin checks, fixups) runs unchanged.

Why not let extract_utils pull straight from the device: Flyme 5.2.8.3A ships a
locked-down adbd where the shell user cannot stat /system/bin/<file>, so
`adb pull /system/...` fails even though the files are world-readable. Going
through `su -c cat` over `adb exec-out` sidesteps that.

Usage:
    python3 tools/pull_device_blobs.py [--serial SERIAL] [--jobs 4]
"""
import argparse
import concurrent.futures as cf
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, "device", "meizu", "m3x", "proprietary-files.txt")
DUMP = os.path.join(ROOT, "build", "dump", "system")


def read_list():
    out = []
    for raw in open(LIST, encoding="utf-8"):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        # spec is "src[:dst][;args][|sha1]" - the source side is what we pull
        spec = line.split("|")[0].strip()
        src = spec.split(";")[0].split(":")[0].lstrip("-")
        if src:
            out.append(src)
    return out


def pull_one(serial, rel):
    dst = os.path.join(DUMP, rel)
    if os.path.exists(dst) and os.path.getsize(dst) > 0:
        return rel, True, 0
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    cmd = ["adb"] + (["-s", serial] if serial else []) + [
        "exec-out", "su", "-c", "cat /system/" + rel
    ]
    tmp = dst + ".part"
    with open(tmp, "wb") as f:
        res = subprocess.run(cmd, stdout=f, stderr=subprocess.DEVNULL, timeout=300)
    if res.returncode != 0 or not os.path.exists(tmp) or os.path.getsize(tmp) == 0:
        if os.path.exists(tmp):
            os.unlink(tmp)
        return rel, False, 0
    os.replace(tmp, dst)
    return rel, True, os.path.getsize(dst)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--serial", default=os.environ.get("ANDROID_SERIAL", ""))
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()

    files = read_list()
    print("pulling %d blobs -> %s" % (len(files), DUMP), file=sys.stderr)
    ok = fail = total = 0
    failed = []
    with cf.ThreadPoolExecutor(max_workers=args.jobs) as ex:
        futs = [ex.submit(pull_one, args.serial, f) for f in files]
        for i, fut in enumerate(cf.as_completed(futs), 1):
            rel, good, size = fut.result()
            if good:
                ok += 1
                total += size
            else:
                fail += 1
                failed.append(rel)
            if i % 50 == 0 or i == len(files):
                print("  [%d/%d] ok=%d fail=%d %.1f MB" %
                      (i, len(files), ok, fail, total / 1048576.0), file=sys.stderr)
    if failed:
        print("MISSING (%d):" % len(failed), file=sys.stderr)
        for f in sorted(failed)[:40]:
            print("  " + f, file=sys.stderr)
    print("done: %d ok, %d missing, %.1f MB" % (ok, fail, total / 1048576.0), file=sys.stderr)
    sys.exit(0 if fail == 0 else 1)


if __name__ == "__main__":
    main()
