#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stddef.h>
#include <time.h>
#include <dlfcn.h>

static uint32_t rd32(const unsigned char *p){ return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24); }
static void wr32(unsigned char *p, uint32_t v){ p[0]=v&0xff; p[1]=(v>>8)&0xff; p[2]=(v>>16)&0xff; p[3]=(v>>24)&0xff; }
static void logts(const char *s){ struct timespec ts; clock_gettime(CLOCK_REALTIME,&ts); fprintf(stderr,"[%ld.%03ld] %s\n",(long)ts.tv_sec,ts.tv_nsec/1000000,s); fflush(stderr); }

static unsigned g_netid = 108;
static char g_iface[32] = "ccmni1";
static unsigned g_pscport = 5060;
static unsigned g_pscproto = 0;
static unsigned g_psclayout = 0;

static int hexval(int c){ if(c>='0'&&c<='9')return c-'0'; if(c>='a'&&c<='f')return c-'a'+10; if(c>='A'&&c<='F')return c-'A'+10; return -1; }
static int parse_v6(const char *dotted, unsigned char out[16]) {
    /* MTK CGCONTRDP IPv6 dotted-decimal octets e.g. 36.14.1.135... */
    const char *p = dotted; int n = 0;
    while (*p && n < 16) {
        int v = 0;
        while (*p >= '0' && *p <= '9') v = v*10 + (*p++ - '0');
        out[n++] = (unsigned char)v;
        if (*p == '.') p++; else break;
    }
    return n == 16 ? 0 : -1;
}
static int parse_colon_v6(const char *s, unsigned char out[16]) {
    unsigned char tmp[16]; memset(tmp,0,16);
    const char *p = s; int i = 0; int gap = -1;
    while (*p) {
        if (*p == ':') { if (p[1]==':') { gap = i; p += 2; continue; } p++; continue; }
        unsigned v = 0; int d = 0;
        while (hexval(*p) >= 0) { v = (v<<4) | hexval(*p++); d++; }
        if (d > 4 || i + 2 > 16) return -1;
        tmp[i++] = v >> 8; tmp[i++] = v & 0xff;
        if (*p == '.') { break; }
    }
    if (gap < 0) { if (i != 16) return -1; memcpy(out,tmp,16); return 0; }
    int tail = 16 - i;
    if (tail < 0) return -1;
    if (tail > 0) memmove(tmp + gap + tail, tmp + gap, i - gap);
    memset(tmp + gap, 0, tail);
    memcpy(out,tmp,16);
    return 0;
}

static int send_msg(int fd, uint32_t id, const unsigned char *payload, uint32_t len){
    unsigned char buf[1024];
    wr32(buf, id); wr32(buf+4, len);
    if (len > sizeof(buf)-8) len = sizeof(buf)-8;
    if (len) memcpy(buf+8, payload, len);
    ssize_t w = write(fd, buf, 8+len);
    return w == (ssize_t)(8+len) ? 0 : -1;
}

/* Late-bound runtime args written by m3x_ims_boot2.sh once imsnet reports the
 * live IMS netId/iface.  imspa_cli_new is started BEFORE the PDN request so it
 * is already connected to IMSM when IMSM emits 900008 (PDN_ACT_IND); the old
 * ordering lost that one-shot indication and the VoLTE stack never got SIM /
 * IMPI config ("Reg[0] Disconnect cause=7" forever). */
static int load_args_file(void) {
    FILE *f = fopen("/data/local/tmp/m3x_ims_args", "r");
    if (!f) return -1;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char *cr = strchr(line, '\r'); if (cr) *cr = 0;
        char *eq = strchr(line, '='); if (!eq) continue;
        *eq = 0;
        const char *k = line, *v = eq + 1;
        if (!*v) continue;
        if (!strcmp(k, "netid")) { g_netid = (unsigned)strtoul(v, 0, 0); setenv("M3X_NETID", v, 1); }
        else if (!strcmp(k, "iface")) { snprintf(g_iface, sizeof(g_iface), "%s", v); setenv("M3X_IFACE", v, 1); }
        else if (!strcmp(k, "ackif")) setenv("M3X_ACK_IFACE", v, 1);
        else if (!strcmp(k, "cid")) setenv("M3X_CID", v, 1);
        else if (!strcmp(k, "local6")) setenv("M3X_LOCAL6", v, 1);
        else if (!strcmp(k, "emerg")) setenv("M3X_EMERG", v, 1);
        else if (!strcmp(k, "pdptype")) setenv("M3X_PDPTYPE", v, 1);
        else if (!strcmp(k, "type")) setenv("M3X_TYPE", v, 1);
        else if (!strcmp(k, "v4")) setenv("M3X_V4", v, 1);
        else if (!strcmp(k, "pcscf1")) setenv("M3X_PCSCF1", v, 1);
        else if (!strcmp(k, "pcscf2")) setenv("M3X_PCSCF2", v, 1);
        else if (!strcmp(k, "pcscfmethod")) setenv("M3X_PCSCFM", v, 1);
    }
    fclose(f);
    return 0;
}


/* M3X: synthesize the datamngr IMS PDN state (global state=2) right before
 * acknowledging 900008, because IMSM calls mal_dm_pass_ims_pdn_info on each
 * 100516 which resets datamngr state back to 1.  Calling mal_setup_data_call_resp
 * here pushes an event 354 with a 0xb34c payload and flips state to 2 again. */
static int g_dm_loaded = 0;
static int (*g_dm_fn)(void *) = NULL;
static unsigned char *g_dm_buf = NULL;
static int setup_dm_resp(void) {
    if (!g_dm_buf) {
        g_dm_buf = (unsigned char *)calloc(1, 0x1200);
        if (!g_dm_buf) return -1;
        int32_t *ip = (int32_t *)g_dm_buf;
        ip[0] = 0; ip[1] = 0; ip[2] = 5; ip[3] = 1;
        char **pp = (char **)(g_dm_buf + 0x10);
        const char *loc6 = getenv("M3X_LOCAL6");
        if (!loc6 || !*loc6) loc6 = "240e:57f:600:31e:18f5:5ad2:d93c:3b8c";
        static char pcscflist[160];
        const char *p1 = getenv("M3X_PCSCF1"); if (!p1 || !*p1) p1 = "240e:f8:f805::22";
        const char *p2 = getenv("M3X_PCSCF2"); if (!p2 || !*p2) p2 = "240e:187:c280:400::84";
        snprintf(pcscflist, sizeof(pcscflist), "%s %s", p1, p2);
        static char loc6d[96], pcscfd[320];
        unsigned char b6[16];
        if (parse_colon_v6(loc6, b6) == 0) {
            int o=0;
            for (int i=0;i<16;i++) o += snprintf(loc6d+o, sizeof(loc6d)-o, "%s%u", i?".":"", b6[i]);
        } else snprintf(loc6d, sizeof(loc6d), "%s", loc6);
        {
            char t1[96], t2[96];
            if (parse_colon_v6(p1, b6) == 0) { int o=0; for (int i=0;i<16;i++) o += snprintf(t1+o, sizeof(t1)-o, "%s%u", i?".":"", b6[i]); } else snprintf(t1,sizeof(t1),"%s",p1);
            if (parse_colon_v6(p2, b6) == 0) { int o=0; for (int i=0;i<16;i++) o += snprintf(t2+o, sizeof(t2)-o, "%s%u", i?".":"", b6[i]); } else snprintf(t2,sizeof(t2),"%s",p2);
            snprintf(pcscfd, sizeof(pcscfd), "%s %s", t1, t2);
        }
        pp[0] = (char *)"IPV4V6";
        pp[1] = (char *)g_iface;
        pp[2] = loc6d;
        pp[3] = (char *)"36.14.0.31.0.1.0.1.0.0.0.0.0.0.0.1";
        pp[4] = (char *)"254.128.0.0.0.0.0.0.0.0.0.0.0.0.0.1";
        pp[5] = pcscfd;
        *(int32_t *)(g_dm_buf + 0x28) = 1500;
        *(int32_t *)(g_dm_buf + 0x2c) = 0;
    }
    if (!g_dm_loaded) {
        g_dm_loaded = 1;
        void *h = dlopen("/system/lib/libmal.so", RTLD_NOW);
        if (h) g_dm_fn = (int (*)(void *))dlsym(h, "mal_setup_data_call_resp");
        if (!g_dm_fn) { logts("dlopen/dlsym mal_setup_data_call_resp failed"); }
    }
    if (!g_dm_fn) return -1;
    int r = g_dm_fn(g_dm_buf);
    char lb[128]; snprintf(lb,sizeof(lb),"called mal_setup_data_call_resp ret=%d",r); logts(lb);
    return r;
}


#include <dirent.h>
static unsigned long find_mtkmal_base(int *out_pid) {
    DIR *d = opendir("/proc");
    if (!d) return 0;
    struct dirent *de; unsigned long base = 0; int pid = 0;
    char path[128];
    while ((de = readdir(d))) {
        if (de->d_name[0] < '0' || de->d_name[0] > '9') continue;
        snprintf(path, sizeof(path), "/proc/%s/maps", de->d_name);
        FILE *f = fopen(path, "r"); if (!f) continue;
        char line[512];
        while (fgets(line, sizeof(line), f)) {
            if (strstr(line, "libmal_datamngr.so")) {
                unsigned long s = 0, e = 0, off = 0;
                if (sscanf(line, "%lx-%lx %*s %lx", &s, &e, &off) == 3 && off == 0) {
                    base = s; pid = atoi(de->d_name); break;
                }
            }
        }
        fclose(f);
        if (base) break;
    }
    closedir(d);
    if (out_pid) *out_pid = pid;
    return base;
}
static void slot_fixup(void) {
    int pid = 0;
    unsigned long base = find_mtkmal_base(&pid);
    if (!base || !pid) { logts("slot_fixup: mtkmal base not found"); return; }
    /* slot5 payload = base + 0x26190 + 0xb6a4 + 0x2c0.
     * dm_get_ims_pdn_req converts response+0xA3F8/+0xA3FC via get_cid2mid();
     * get_cid2mid scans only 11 entries whose free-bit (mask at +0x3cee4)
     * is set, skipping them; initially mask=0x7ff, table all zero -> -1.
     * Mark entry 0 as free with cid=5 and write cid/p_cid=5 into payload. */
    unsigned long pay = base + 0x26190UL + 0xb6a4UL + 0x2c0UL;
    char path[64]; snprintf(path, sizeof(path), "/proc/%d/mem", pid);
    int fd = open(path, O_RDWR);
    if (fd < 0) { logts("slot_fixup: open mem failed"); return; }
    /* M3X-20261228: the live datamngr pdn_info table already contains the
     * real IMS bearer: entry 1 has valid=1 at +0x18, cid=1 at +0x8,
     * ifname="ccmni1" at +0x24.  Map mid 0 to cid 1 instead of the old
     * synthetic cid 5 so find_pdn_info_by_cid() hits the real record and
     * dm_bear_req copies its 0xed0-byte payload from entry+0x238. */
    uint32_t cid = 1;
    const char *cidenv = getenv("M3X_CID");
    if (cidenv && *cidenv) cid = (uint32_t)strtoul(cidenv, 0, 0);
    uint32_t emer = 0;
    const char *em = getenv("M3X_EMERG");
    if (em && *em) emer = (uint32_t)strtoul(em, 0, 0);
    uint32_t pdp_type = 1; /* 0=IPv4(33), 1=IPv6(87), 2=IPv4v6 */
    const char *pt = getenv("M3X_PDPTYPE");
    if (pt && *pt) pdp_type = (uint32_t)strtoul(pt, 0, 0);
    char ifn[16]; memset(ifn, 0, sizeof(ifn)); strncpy(ifn, g_iface, sizeof(ifn)-1);
    ssize_t wif = pwrite64(fd, ifn, 16, (off64_t)(pay + 0x1cUL));
    ssize_t w0 = pwrite64(fd, &emer, 4, (off64_t)(pay + 0xA3ECUL)); /* is_emergency from M3X_EMERG, default 0 */
    ssize_t wpt = pwrite64(fd, &pdp_type, 4, (off64_t)(pay + 0x18UL)); /* IMSM imsm_update_pdn_info reads response+0x18: 0=IPv4, 1=IPv6, 2=IPv4v6 */
    /* dm_get_ims_pdn_req builds the IMS IPv6 address as [prefix prop first 8B] + [response+0xA8 .. +0xAF].
     * The slot's +0xA8 IID area is zero, so seed the lower 64 bits with the real ccmni1 global address. */
    unsigned char g6[16]; ssize_t wiid = -1;
    { const char *g6s = getenv("M3X_LOCAL6");
      if (g6s && *g6s && parse_colon_v6(g6s, g6) == 0) wiid = pwrite64(fd, g6 + 8, 8, (off64_t)(pay + 0xA8UL)); }
    ssize_t w1 = pwrite64(fd, &cid, 4, (off64_t)(pay + 0xA3F8UL));
    ssize_t w2 = pwrite64(fd, &cid, 4, (off64_t)(pay + 0xA3FCUL));
    ssize_t w3 = pwrite64(fd, &cid, 4, (off64_t)(base + 0x3cee8UL));
    uint32_t mask = 0x7fe;
    ssize_t w4 = pwrite64(fd, &mask, 4, (off64_t)(base + 0x3cee4UL));
    close(fd);
    char lb[220]; snprintf(lb, sizeof(lb), "slot_fixup pid=%d base=%lx pay=%lx cid=%u pdp_type=%u wiid=%zd w=%zd/%zd/%zd/%zd/%zd/%zd errno=%d", pid, base, pay, cid, pdp_type, wiid, w0, wpt, w1, w2, w3, w4, errno); snprintf(lb+strlen(lb), sizeof(lb)-strlen(lb), " wif=%zd(%s)", wif, g_iface); logts(lb);
}

int main(int argc, char **argv) {
    uint32_t enable = argc > 1 ? (uint32_t)strtoul(argv[1], 0, 0) : 900003;
    if (argc > 2) g_netid = (unsigned)strtoul(argv[2], 0, 0);
    if (argc > 3) snprintf(g_iface, sizeof(g_iface), "%s", argv[3]);
    if (argc > 4) g_pscport = (unsigned)strtoul(argv[4], 0, 0);
    if (argc > 5) g_pscproto = (unsigned)strtoul(argv[5], 0, 0);
    if (argc > 6) g_psclayout = (unsigned)strtoul(argv[6], 0, 0);
    const char *ackif_env = getenv("M3X_ACK_IFACE");
    if (!ackif_env || !*ackif_env) ackif_env = g_iface;
    const char *e1 = getenv("M3X_PCSCF1"); if (!e1 || !*e1) e1 = "240e:187:c280:400::64";
    const char *e2 = getenv("M3X_PCSCF2"); if (!e2 || !*e2) e2 = "240e:f8:f005:1000::4";
    unsigned char a1[16], a2[16];
    if (parse_colon_v6(e1, a1) != 0) {
        if (parse_v6(e1, a1) != 0) { fprintf(stderr, "bad pcscf1 %s\n", e1); return 1; }
    }
    if (parse_colon_v6(e2, a2) != 0) {
        if (parse_v6(e2, a2) != 0) memset(a2, 0, 16);
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return 1; }
    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    const char *name = "/dev/socket/volte_imsm";
    strcpy(sa.sun_path, name);
    socklen_t sl = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + strlen(name) + 1);
    if (connect(fd, (struct sockaddr *)&sa, sl) != 0) { perror("connect"); return 2; }
    unsigned char payload = 1;
    if (send_msg(fd, enable, &payload, 4) != 0) { perror("write enable"); return 3; }
    logts("sent ENABLE_IND(900003) payload=1, holding socket open");
    static unsigned char acc[65536];
    size_t acc_len = 0;
    int force_method = -1;
    { const char *e = getenv("M3X_PCSCFM"); if (e && *e) force_method = atoi(e); }
    for (;;) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        int pr = poll(&p, 1, 1000);
        if (pr == 0) continue;
        if (pr < 0) { if (errno==EINTR) continue; perror("poll"); break; }
        if (acc_len >= sizeof(acc)) acc_len = 0;
        ssize_t r = read(fd, acc + acc_len, sizeof(acc) - acc_len);
        if (r <= 0) { logts("socket closed/error"); break; }
        acc_len += (size_t)r;
        size_t off = 0;
        while (off + 8 <= acc_len) {
            uint32_t id = rd32(acc+off), len = rd32(acc+off+4);
            if (len > 65536) { logts("bad frame len, drop buffer"); off = acc_len; break; }
            if (off + 8 + len > acc_len) break;
            unsigned char *pl = acc+off+8;
            char line[768]; int n = snprintf(line,sizeof(line),"rx id=%u(0x%x) len=%u data=",id,id,len);
            if (len <= 64) {
                for (uint32_t i=0;i<len && n<(int)sizeof(line)-4;i++) n += snprintf(line+n,sizeof(line)-n,"%02x",pl[i]);
            } else n += snprintf(line+n,sizeof(line)-n,"...");
            logts(line);
            if (id == 900008 && len >= 4) {
                unsigned txid = pl[0];
                if (!(g_netid > 0 && argc > 2 && strtoul(argv[2], 0, 0) > 0)) {
                    for (int w = 0; w < 60; w++) {
                        load_args_file();
                        if (g_netid > 0) break;
                        usleep(50000);
                    }
                }
                const char *ackif_now = getenv("M3X_ACK_IFACE");
                if (!ackif_now || !*ackif_now) ackif_now = (ackif_env && *ackif_env) ? ackif_env : g_iface;
                unsigned char ack[24];
                memset(ack, 0, sizeof(ack));
                ack[0] = (unsigned char)txid;
                wr32(ack+4, g_netid);
                strncpy((char*)ack+8, ackif_now, 16);
                if (!getenv("M3X_NODM")) setup_dm_resp();
                else logts("skip setup_dm_resp (M3X_NODM)");
                slot_fixup();
                int pad4 = (getenv("M3X_PAD4") != NULL);
                int send_ok = -1;
                if (pad4) {
                    unsigned char b[36]; memset(b, 0, 4); wr32(b+4, 900009); wr32(b+8, 24); memcpy(b+12, ack, 24);
                    send_ok = (write(fd, b, 36) == 36) ? 0 : -1;
                } else send_ok = send_msg(fd, 900009, ack, 24);
                if (send_ok == 0) {
                    char l2[160]; snprintf(l2,sizeof(l2),"sent PDN_ACT_ACK(900009) txid=%u netId=%u iface=%s (mal_if=%s)", txid, g_netid, ackif_env, g_iface);
                    logts(l2);
                } else logts("send PDN_ACT_ACK failed");
            } else if (id == 900011 && len >= 4) {
                unsigned txid = pl[0];
                unsigned char ack[24];
                memset(ack, 0, sizeof(ack));
                ack[0] = (unsigned char)txid;
                ack[1] = 0; /* cause */
                strncpy((char*)ack+4, ackif_env, 16);
                if (send_msg(fd, 900012, ack, 24) == 0) {
                    char l2[160]; snprintf(l2,sizeof(l2),"sent PDN_DEACT_ACK(900012) txid=%u cause=0 iface=%s", txid, g_iface);
                    logts(l2);
                } else logts("send PDN_DEACT_ACK failed");
            } else if (id == 900403 && len >= 105) {
                load_args_file();
                unsigned txid = pl[0];
                unsigned method = pl[104];
                unsigned rmethod = (force_method >= 0) ? (unsigned)force_method : method;
                unsigned char resp[292];
                memset(resp, 0, sizeof(resp));
                /* 100534 payload (IMSM forwards this verbatim from 900404):
                 * +0 u8 txid, +1 u8 method, +4 u32 result=1, +8 u32 token,
                 * +0xc u8, +0xd u8 type(1..6), +0xe pcscf list:
                 *   [0] u8 v4count, +4 v4 entries 8B each,
                 *   [0x54] u8 v6count, +0x58 v6 entries 20B each. */
                resp[0] = (unsigned char)txid;
                resp[1] = (unsigned char)rmethod;
                wr32(resp + 4, 1);
                wr32(resp + 8, txid);
                resp[0xd] = 4;
                { const char *pt = getenv("M3X_TYPE"); if (pt && *pt) resp[0xd] = (unsigned char)strtoul(pt, 0, 0); }
                { const char *pe = getenv("M3X_PROBE_C"); if (pe && *pe) resp[0xc] = (unsigned char)strtoul(pe, 0, 0); }
                /* IMCB copies ack payload from offset 4 as pcscf_list (0x120B). */
                unsigned char *list = resp + 0x04;
                const char *v4env = getenv("M3X_V4");
                int use_v4 = (v4env && *v4env) ? atoi(v4env) : 1;
                list[0] = use_v4 ? 1 : 0;            /* num_of_ipv4_pcscf_addr */
                unsigned char *v4 = list + 4;
                if (!use_v4) {
                    memset(v4, 0, 8);
                } else if (g_psclayout == 0) {
                    v4[0] = g_pscport & 0xff; v4[1] = (g_pscport >> 8) & 0xff;
                    v4[2] = g_pscproto & 0xff; v4[3] = (g_pscproto >> 8) & 0xff;
                    v4[4] = 10; v4[5] = 0; v4[6] = 0; v4[7] = 1;
                } else {
                    /* Actual IMCB layout: u16 family/proto, u16 port LE, addr bytes */
                    v4[0] = 0; v4[1] = 0;
                    v4[2] = g_pscport & 0xff; v4[3] = (g_pscport >> 8) & 0xff;
                    v4[4] = 10; v4[5] = 0; v4[6] = 0; v4[7] = 1;
                }
                list[0x54] = 2;         /* num_of_ipv6_pcscf_addr */
                unsigned char *ent = list + 0x58;
                for (int i = 0; i < 2; i++) {
                    unsigned char *e = ent + i * 20;
                    const unsigned char *a = (i == 0) ? a1 : a2;
                    if (g_psclayout == 0) {
                        e[0] = g_pscport & 0xff; e[1] = (g_pscport >> 8) & 0xff;
                        e[2] = g_pscproto & 0xff; e[3] = (g_pscproto >> 8) & 0xff;
                        memcpy(e + 4, a, 16);
                    } else {
                        e[0] = 0; e[1] = 0;
                        e[2] = g_pscport & 0xff; e[3] = (g_pscport >> 8) & 0xff;
                        memcpy(e + 4, a, 16);
                    }
                }
                { const char *p3 = getenv("M3X_PROBE3"); if (p3 && *p3) { unsigned char va[16]={0x24,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01}; memcpy(resp+0xc, va, 16); resp[0x62]=0; } }
                { const char *p2 = getenv("M3X_PROBE2"); if (p2 && *p2) { resp[0x12]=1; resp[0x13]=2; resp[0x14]=3; resp[0x15]=4; resp[0x16]=0; resp[0x17]=0; resp[0x18]=0; resp[0x19]=0; resp[0x62]=0; } }
                if (send_msg(fd, 900404, resp, sizeof(resp)) == 0) {
                    char l2[200]; snprintf(l2,sizeof(l2),"sent PCSCF_ACK(900404) txid=%u reqmethod=%u resmethod=%u port=%u proto=%u layout=%u", txid, method, rmethod, g_pscport, g_pscproto, g_psclayout);
                    logts(l2);
                } else logts("send PCSCF_ACK failed");
            }
            off += 8 + len;
        }
        if (off) { memmove(acc, acc + off, acc_len - off); acc_len -= off; }
    }
    close(fd);
    return 0;
}
