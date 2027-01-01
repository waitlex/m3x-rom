/*
 * libshim_ril_netutils.so — MTK vendor extensions of the Android 6
 * libnetutils.so that the Flyme RIL blobs (mtk-ril.so / mtk-rilmd2.so)
 * link against.  LineageOS 17.1 ships AOSP libnetutils, which no longer
 * exports these three helpers (they only existed in MediaTek's fork):
 *
 *   ifc_ccmni_md_cfg(const char* ifname, int md_id)
 *       u_int32 ioctl(fd, 0x89f1, &ifr) with ifr_name=ifname, ifru=md_id
 *   ifc_set_txq_state(const char* ifname, int state)
 *       ioctl(fd, 0x89f0, &ifr) with ifr_name=ifname, ifru=state
 *   ifc_ipv6_trigger_rs(const char* ifname)
 *       write "1" then "0" to /proc/sys/net/ipv6/conf/<if>/disable_ipv6,
 *       then "1" to .../ra_info_flag (router solicitation trigger)
 *
 * The implementations below mirror the stock libnetutils.so behaviour
 * (verified by disassembling the Flyme blob, see COORDINATION.md).
 */
#include <fcntl.h>
#include <net/if.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define SHIM_EXPORT __attribute__((visibility("default")))

#define SIOC_CCMNI_SET_TXQ_STATE 0x89f0
#define SIOC_CCMNI_SET_MD_CFG    0x89f1

static int32_t ccmni_ioctl(const char* ifname, int32_t value, unsigned long req) {
    struct ifreq ifr;
    if (ifname == 0) return -1;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    *(int32_t*)&ifr.ifr_ifru = value;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int32_t rc = ioctl(fd, req, &ifr);
    close(fd);
    return rc;
}

SHIM_EXPORT int32_t ifc_set_txq_state(const char* ifname, int32_t state) {
    return ccmni_ioctl(ifname, state, SIOC_CCMNI_SET_TXQ_STATE);
}

SHIM_EXPORT int32_t ifc_ccmni_md_cfg(const char* ifname, int32_t md_id) {
    int32_t rc = ccmni_ioctl(ifname, md_id, SIOC_CCMNI_SET_MD_CFG);
    return rc < 0 ? -1 : 0;
}

static int32_t write_sysctl(const char* path, const char* value) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t n = write(fd, value, 1);
    close(fd);
    return n == 1 ? 0 : -1;
}

SHIM_EXPORT int32_t ifc_ipv6_trigger_rs(const char* ifname) {
    char path[256];
    int32_t rc;
    if (ifname == 0) return -1;
    snprintf(path, sizeof(path), "/proc/sys/net/ipv6/conf/%s/disable_ipv6", ifname);
    write_sysctl(path, "1");
    write_sysctl(path, "0");
    snprintf(path, sizeof(path), "/proc/sys/net/ipv6/conf/%s/ra_info_flag", ifname);
    rc = write_sysctl(path, "1");
    return rc;
}
