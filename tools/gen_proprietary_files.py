#!/usr/bin/env python3
"""
Generate device/meizu/m3x/proprietary-files.txt for the Meizu M3X (M682Q).

Not invented from scratch: it starts from the curated blob list of the Meizu M3S
(meizucustoms/android_device_meizu_m3s, same vendor/SoC family), then verifies
every entry against the *actual* M3X /system tree over adb and augments it with
the M3X-specific files that the M3S list does not know about.

Usage:
    python3 tools/gen_proprietary_files.py [--serial SERIAL] [--out PATH]
"""
import argparse
import os
import re
import shlex
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_OUT = os.path.join(ROOT, "device", "meizu", "m3x", "proprietary-files.txt")
M3S_LIST = os.path.join(
    ROOT, "refs", "meizucustoms_android_device_meizu_m3s", "proprietary-files.txt"
)

# Directories on the device that hold vendor files (relative to /system).
SCAN_DIRS = ["vendor", "bin", "xbin", "lib", "lib64", "etc/firmware",
             "etc/wifi", "etc/bluetooth", "etc/audio_param", "etc/nxp"]

# MTK/Meizu specific binaries by name (Android 6 Flyme layout).
MTK_BIN_RE = re.compile(
    r"^(aee|atci|atcid|audiocmdservice_atci|mtk|mtkrild|mtkmal|md_|muxreport|"
    r"ccci_|emdlogger|gsm0710|nvram_|wmt_|wlan|thermal|thermald|thermalloadalgod|"
    r"thermal_manager|thermalindicator|netdiag|hostapd|wpa_supplicant|wpa_cli|"
    r"fuelgauged|guiext|matv|mobile_log_d|dmlog|MtkCodecService|boot_logo_updater|"
    r"fsck_msdos_mtk|meta_tst|6620)",
    re.I,
)

# Vendor libraries that are clearly from MTK / Meizu / DRM / fixed vendor stack.
VENDOR_LIB_RE = re.compile(
    r"(mtk|mediatek|mali|meizu|mz|nvram|dirac|dolby|lifevibes|wv|drm|"
    r"mhal|atci|aee|guiext|mtkfb|gemini|ged|mmsupport|sensorhub|"
    r"libfeatureio|libcameracustom|libcamdrv|libcamalgo|libdpframework|"
    r"libion|libm4u|libgralloc|libhwcomposer|libaud|libfm|libbt|libbluetooth|"
    r"libwifi|libwlan|libnl80211|libipsec|libtee|libtrustonic|libtci|"
    r"libmcclient|libmcupm|libmtkaudio|libaudiocust|libaudio_param)",
    re.I,
)

# Static config files that always belong to the vendor blob set.
ETC_PREFIXES = (
    "etc/firmware/", "etc/wifi/", "etc/bluetooth/", "etc/audio_param/",
    "etc/nxp/", "etc/permissions/com.meizu", "etc/permissions/mediatek",
    "etc/permissions/com.mediatek", "etc/sensor", "etc/thermal",
)
ETC_FILES = {
    "etc/apns-conf.xml", "etc/ecc_list.xml", "etc/spn-conf.xml",
    "etc/audio_policy.conf", "etc/audio_device.xml", "etc/audio_em.xml",
    "etc/audio_effects.conf", "etc/media_codecs.xml",
    "etc/media_codecs_google_audio.xml", "etc/media_codecs_google_video_le.xml",
    "etc/media_codecs_mediatek_audio.xml", "etc/media_codecs_mediatek_video.xml",
    "etc/media_codecs_performance.xml", "etc/media_profiles.xml",
    "etc/mtk_omx_core.cfg", "etc/mtklog-config.prop", "etc/hals.conf",
    "etc/diracmobile.config", "etc/dirac_types.xml", "etc/agps_profiles_conf2.xml",
    "etc/voicemail-conf.xml",
}
# Files in lib/lib64 that must NOT be pulled from stock as blobs: our build
# replaces them (shims, AOSP libs, bluetooth/wpa stack, HIDL glue).
EXCLUDE_RE = re.compile(
    r"(^|/)(libc\.so|libm\.so|libdl\.so|liblog\.so|libstdc\+\+\.so|libz\.so|"
    r"libutils\.so|libcutils\.so|libbinder\.so|libbase\.so|libhardware\.so|"
    r"libui\.so|libgui\.so|libEGL\.so|libGLESv2\.so|libGLESv1_CM\.so|"
    r"libandroid_runtime\.so|libstagefright\.so|libart\.so|"
    r"wpa_supplicant|hostapd|libwpaclient|libwpa_client|lib_driver_cmd)",
    re.I,
)


def adb(serial, *args, binary=False, timeout=120):
    cmd = ["adb"] + (["-s", serial] if serial else []) + list(args)
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                         timeout=timeout)
    if binary:
        return res.stdout
    return res.stdout.decode("utf-8", "replace")


def list_device_files(serial):
    """Return the set of file paths (relative to /system) present on the device."""
    script = (
        "cd /system && find %s \\( -type f -o -type l \\) 2>/dev/null"
        % " ".join(SCAN_DIRS)
    )
    out = adb(serial, "shell", "su -c " + shlex.quote(script))
    paths = set()
    for line in out.splitlines():
        line = line.strip()
        if line.startswith("/system/"):
            line = line[len("/system/"):]
        elif line.startswith("/"):
            continue
        if line and not line.startswith("["):
            paths.add(line)
    return paths


def read_m3s_list():
    entries = []
    if not os.path.exists(M3S_LIST):
        return entries
    for raw in open(M3S_LIST, encoding="utf-8", errors="replace"):
        line = raw.strip()
        if not line or line.startswith("#") or line.startswith("["):
            continue
        # strip inline comments and pin markers
        line = line.split(" #")[0].strip()
        line = line.lstrip("-")
        if not line or line.startswith("vendor/"):
            # m3s vendor/ paths are Treble-style; M3X uses /system/vendor
            if line.startswith("vendor/"):
                entries.append(line)  # still test below
            continue
        entries.append(line)
    return entries


def is_candidate(path):
    if EXCLUDE_RE.search(path):
        return False
    if path in ETC_FILES:
        return True
    if path.startswith(ETC_PREFIXES):
        return True
    if path.startswith(("vendor/", "lib/hw/", "lib64/hw/", "lib/egl/", "lib64/egl/")):
        return True
    if path.startswith("bin/") and MTK_BIN_RE.search(os.path.basename(path)):
        return True
    if path.startswith(("lib/", "lib64/")):
        base = os.path.basename(path)
        if base.startswith("lib") and VENDOR_LIB_RE.search(base):
            return True
    return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--serial", default=os.environ.get("ANDROID_SERIAL", ""))
    ap.add_argument("--out", default=DEFAULT_OUT)
    args = ap.parse_args()

    dev = list_device_files(args.serial)
    print("device files scanned:", len(dev), file=sys.stderr)

    selected = set()
    # 1) curated M3S entries that really exist on this M3X
    for p in read_m3s_list():
        cand = p
        if cand.startswith("vendor/") and cand not in dev:
            cand = "vendor/" + cand[len("vendor/"):]  # same path on M3X
        if cand in dev and not EXCLUDE_RE.search(cand):
            # skip vendor blobs that m3s stores under vendor/ but M3X keeps
            # inside /system/vendor/... (vendor/ prefix is already correct)
            selected.add(cand)
    # 2) everything from /system/vendor (tiny, 11 files on M3X)
    for p in dev:
        if p.startswith("vendor/") and not EXCLUDE_RE.search(p):
            selected.add(p)
    # 3) pattern-matched MTK/Meizu blobs
    for p in dev:
        if is_candidate(p) and p not in selected:
            selected.add(p)

    # Never ship the bluetooth/wpa userspace stack as a prebuilt blob.
    selected = {p for p in selected if not EXCLUDE_RE.search(p)}

    groups = {
        "MTK / Meizu binaries": [],
        "MTK / Meizu libraries (32-bit)": [],
        "MTK / Meizu libraries (64-bit)": [],
        "Vendor libraries": [],
        "Firmware & configuration": [],
    }
    for p in sorted(selected):
        if p.startswith("bin/") or p.startswith("xbin/"):
            groups["MTK / Meizu binaries"].append(p)
        elif p.startswith("vendor/"):
            groups["Vendor libraries"].append(p)
        elif p.startswith("lib64/"):
            groups["MTK / Meizu libraries (64-bit)"].append(p)
        elif p.startswith("lib/"):
            groups["MTK / Meizu libraries (32-bit)"].append(p)
        else:
            groups["Firmware & configuration"].append(p)

    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        f.write("# Proprietary blobs for Meizu M3X (M682Q, mt6757, Flyme 5.2.8.3A)\n")
        f.write("# Generated by tools/gen_proprietary_files.py from the live device\n")
        f.write("# (base list adapted from meizucustoms/android_device_meizu_m3s)\n\n")
        for title, items in groups.items():
            if not items:
                continue
            f.write("# %s\n" % title)
            for p in items:
                f.write(p + "\n")
            f.write("\n")
    print("wrote %s (%d entries)" % (args.out, len(selected)), file=sys.stderr)
    for title, items in groups.items():
        print("  %-32s %d" % (title, len(items)), file=sys.stderr)


if __name__ == "__main__":
    main()
